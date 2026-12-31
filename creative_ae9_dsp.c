// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (c) 2026 3xHelix
// Contains code adapted from the Linux kernel's CA0132 driver
// (sound/hda/codecs/ca0132.c, sound/pci/hda/patch_ca0132.c in older kernels):
//   Copyright (c) 2011, Creative Technology Ltd.
//   Based on patch_ca0110.c, Copyright (c) 2008 Takashi Iwai <tiwai@suse.de>
// and from Creative's own ca0132 build ("0.73_kernel18", GPL).
//
// Creative AE-9 CA0132 DSP firmware download (ChipIO / DSPIO / SCP / dspxfr).
//
// Ported/adapted from the mainline CA0132 driver's DSP machinery.
// The verb transport uses our ICW immediate-command path (creative_ae9_icw_
// send_verb) on the main codec (CAD 1):
//   - ChipIO  via WIDGET_CHIP_CTRL (node 0x15)
//   - DSPIO   via WIDGET_DSP_CTRL  (node 0x16)
//
// Goal: push the extracted FLS firmware (ctefx-desktop.bin) into the DSP so the
// audio path (HDA stream -> DAC node 0x02 -> DSP -> output) actually works.
//

#include <linux/bitops.h>
#include <linux/delay.h>
#include <linux/firmware.h>
#include <linux/jiffies.h>
#include <linux/ktime.h>
#include <linux/slab.h>
#include <linux/dma-mapping.h>
#include <sound/hda_register.h>
#include <sound/hdaudio.h>

#include <linux/moduleparam.h>
#include <sound/control.h>
#include "creative_ae9.h"
#include "ca0132_regs.h"

/*
 * 8051 PLL/PMU writes as the Windows capture does them (address via 0x70d,
 * data via 0x70c): 44=c8 43=cc 45=cb 40=c7 42=cd 41=ce 51=db, and only
 * 00=ff for clock enable. The old tables had address and data swapped
 * (c8=44 ...), plus 44=c2 and 05=0b/06=ff, none of which Windows writes.
 */

/*
 * SCP GET replies: Windows reads the reply header, then sends 0x704 p=0x02,
 * polls status and reads a count via 0xF04 before reading the data words.
 */
/*
 * 0x800000-0x8000fc holds the firmware's SCP queue pointers. It reads
 * 0x0bad0add on real hardware too, not only under QEMU. Zeroing it while
 * the firmware runs (as the old code did right after boot) wipes those
 * pointers. Windows never touches this region, and neither do we (the
 * sentinel_clear option that zeroed it was removed in 0.12.12).
 */

/*
 * SCP replies are handled the way the Windows capture does. The DSP
 * announces each reply with an unsolicited response; Windows only then
 * reads it (0x702/0xF01/0xF02 header, 0x704 p=2/0xF01/0xF04 count,
 * 0x702/0xF01/0xF02 per data word). In the capture all 160 post-reads
 * follow an announcement; our old path sent thousands speculatively
 * (queue drain before every message, polling for GET replies). See
 * scp_ev().
 */

#define DSPLOAD_BDL_BYTES	1024	/* room for 64 entries */

/*
 * During the boot handshake, after state 3, the overlay image
 * (ctefx-ae9-overlay.bin, the second FLS image in CtxHda.sys; see
 * extract_overlay.py) is transferred the way the cold-boot capture does
 * (seq 4468-4845).
 */
#define AE9_OVERLAY_FILE	"ctefx-ae9-overlay.bin"

/*
 * Windows' soft retry for a failed DSP load (CtxHda 0065 FUN_00012d6c,
 * 0x12e8c-0x12f5a): when the download (FUN_0012d914) or the boot handshake
 * (FUN_00014ea8: 0x0c = 3/4/5/0, each polled for 2 s) fails, it sends
 * DSP_INIT (DSPIO 0x703) until the reply isn't 1 (FUN_0001b024), waits
 * 0.5 s and downloads again: 3 downloads in all. No shutdown, no power
 * cycle. AE9_DSP_SOFT_TRIES = downloads per bring-up (before 0.12.4: 1;
 * the dsp_soft_tries option until 0.12.12).
 */
#define AE9_DSP_SOFT_TRIES	3

/*
 * Test only (a test build, make AE9_TEST=1): make the next DSP load(s) fail
 * on purpose, to exercise the retry. 1 = stop the download after its first
 * chunk (DSP never started), 2 = start the DSP but skip the boot handshake
 * (as a DSP that never answered). Cleared when used; set it again for each
 * test. Only acts with debug >= 1, so a stray setting can't fail a normal
 * start.
 */
#ifdef AE9_TEST
static unsigned int dsp_fail_inject;
module_param(dsp_fail_inject, uint, 0644);
MODULE_PARM_DESC(dsp_fail_inject, "Test (needs debug=1): fail the next DSP load once (1 = download, 2 = handshake); cleared when used");

/* true = fail this step (what: 1 = download, 2 = handshake), once */
static bool dsp_fail_inject_take(unsigned int what)
{
	if (dsp_fail_inject != what || !ae9_debug)
		return false;
	dsp_fail_inject = 0;
	return true;
}
#else
static inline bool dsp_fail_inject_take(unsigned int what)
{
	return false;
}
#endif

/* a retry (soft or a whole bring-up) comes after this attempt: don't sit
 * out every timeout */
static bool dsp_fail_fast(struct creative_chip *chip)
{
	return chip->resuming || chip->dsp_soft_left;
}

/*
 * Wait between a CA0113 command's value write and its commit: 20 ms for
 * the boot commands; volume changes (replay_quiet) use 4 ms (the
 * hu_cmd_settle_us option until 0.12.12).
 */
#define CA0113_SETTLE_US	20000
#define CA0113_VOL_SETTLE_US	4000

/*
 * After the voice processor is routed in (VIP source 1), the DSP takes no
 * messages for a while: with Voice Morphing every recording start's next
 * message found the command queue full (6 of 6), with Noise Reduction 5 of
 * 16, plain Voice Clarity 0 of 53 (journal 2026-11-08/09). Windows routes in,
 * binds the ADC 51-66 ms later and sends nothing to the DSP for >= 975 ms
 * (28 route-ins in 4 captures). Hold any DSP message this long after a
 * route-in (0 = off).
 */
/* Off: Windows' order (route-in just before the bind) and the
 * level block once per DSP load already end the route-in stalls (card
 * test 2026-11-09: 0 kicks in 12 takes with and without the hold; the
 * vc_quiet_ms option that set it was removed in 0.12.12) */
#define AE9_VC_QUIET_MS		0

#define CAD			1		/* main codec address */
/* the ChipIO and DSPIO vendor verbs and control ids: ca0132_regs.h */
#define MEM_CONNID_DSP			16
#define DMA_TRANSFER_FRAME_SIZE_NWORDS	8
#define INVALID_DMA_CHANNEL		(~0U)
#define INVALID_CHIP_ADDX		(~0U)

/* FLS image */
#define FLS_MAGIC	0x4c46584d
#define FLS_CHIP_ADDR_MAGIC	0xFFFFFF01

struct ae9_dsp_image_seg {
	u32 magic;
	u32 chip_addr;
	u32 count;
	u32 data[];
};

/*
 * Check a whole FLS image before anything walks it: every segment header
 * and its data must lie inside the file, every header must carry the
 * magic, and the image must end with a zero-count terminator. The segment
 * walks in the loaders trust count, so a short or corrupt file would
 * otherwise read past the end of the firmware buffer.
 */
static int fls_image_check(struct creative_chip *chip, const struct firmware *fw,
			   const char *name)
{
	size_t off = 0;

	while (off + sizeof(struct ae9_dsp_image_seg) <= fw->size) {
		const struct ae9_dsp_image_seg *p = (const void *)(fw->data + off);

		if (p->magic != FLS_MAGIC)
			break;
		if (p->count == 0)
			return 0;
		if (p->count > (fw->size - off - sizeof(*p)) / 4)
			break;
		off += sizeof(*p) + (size_t)p->count * 4;
	}
	dev_err(chip->dev, "%s: not a valid FLS image (size %zu, problem at offset %zu)\n",
		name, fw->size, off);
	return -EINVAL;
}

/* hda format field accessors */
#define get_hdafmt_chs(fmt)	((fmt) & 0xf)
#define get_hdafmt_rate(fmt)	(((fmt) >> 8) & 0x7f)

/* status codes */
#define VENDOR_STATUS_CHIPIO_OK		0x00
#define VENDOR_STATUS_DSPIO_OK		0x00
#define VENDOR_STATUS_DSPIO_BUSY	0x01
#define VENDOR_STATUS_DSPIO_SCP_COMMAND_QUEUE_FULL   0x02
#define VENDOR_STATUS_DSPIO_SCP_RESPONSE_QUEUE_EMPTY 0x03

#define SCP_SET 0
#define SCP_GET 1
#define SCP_MAX_DATA_WORDS 16
#define MASTERCONTROL 0x80
#define MASTERCONTROL_ALLOC_DMA_CHAN 10

#define DESKTOP_EFX_FILE "ctefx-desktop.bin"
#define DESKTOP_EFX_SIZE 655436		/* the tested AE-9 image */
#define AE9_OVERLAY_SIZE 432

/*
 * Creative's DSP images live in creative-ae9/ (ae9-get-firmware 0.10.1+).
 * "ctefx-desktop.bin" in the firmware root is also the AE-5/AE-7 file in
 * linux-firmware (Kaiba, 2026-11-07: clashed on Arch), so the old location
 * is used only as a fallback, and only if it's the AE-9 image's size.
 */
static int ae9_request_fw(struct creative_chip *chip, const struct firmware **fw,
			  const char *name, size_t size)
{
	char path[64];
	int ret;

	snprintf(path, sizeof(path), "creative-ae9/%s", name);
	if (!firmware_request_nowarn(fw, path, chip->dev))
		return 0;
	ret = request_firmware(fw, name, chip->dev);
	if (ret)
		return ret;
	if ((*fw)->size != size) {
		dev_err(chip->dev, "firmware %s is not the AE-9 image (%zu bytes, the AE-9's is %zu): probably the AE-5/AE-7 file from linux-firmware; run ae9-get-firmware\n",
			name, (*fw)->size, size);
		release_firmware(*fw);
		*fw = NULL;
		return -EINVAL;
	}
	dev_info_once(chip->dev, "firmware %s from its old location; ae9-get-firmware now installs it to creative-ae9/\n",
		      name);
	return 0;
}

/*
 * The firmware guard (0.15.2, the AE-5 and AE-7 only; core.c's
 * ae9_fw_guard()): are both DSP images there, where ae9_request_fw() finds
 * them? Called from the probe before anything is enabled or mapped: it only
 * opens the files, with no user-space fallback and no warning for a missing
 * one.
 */
bool creative_dsp_fw_present(struct device *dev)
{
	static const struct {
		const char *name;
		size_t size;
	} img[] = {
		{ DESKTOP_EFX_FILE, DESKTOP_EFX_SIZE },
		{ AE9_OVERLAY_FILE, AE9_OVERLAY_SIZE },
	};
	const struct firmware *fw;
	char path[64];
	unsigned int i;
	bool ok;

	for (i = 0; i < ARRAY_SIZE(img); i++) {
		snprintf(path, sizeof(path), "creative-ae9/%s", img[i].name);
		if (!request_firmware_direct(&fw, path, dev)) {
			release_firmware(fw);
			continue;
		}
		/* the old location: only the AE-9 image's size counts there */
		if (request_firmware_direct(&fw, img[i].name, dev))
			return false;
		ok = fw->size == img[i].size;
		release_firmware(fw);
		if (!ok)
			return false;
	}
	return true;
}

/* ------------------------------------------------------------------ */
/* Verb transport — CORB when available, ICW otherwise		  */
/* ------------------------------------------------------------------ */

/* Send one verb; route through CORB if chip->corb_buf is set,
 * fall back to ICW before corb_init runs.
 */
static int verb_send(struct creative_chip *chip, u32 verb, u32 *resp)
{
	if (chip->corb_buf)
		return creative_ae9_corb_send_verb_sync(chip, verb, resp);
	return creative_ae9_icw_send_verb(chip, verb, resp);
}

/* ------------------------------------------------------------------ */
/* ICW/CORB verb transport wrappers (return the codec response value) */
/* ------------------------------------------------------------------ */
static unsigned int dsp_read(struct creative_chip *chip, u8 nid,
			     u16 verb, u16 payload)
{
	u32 resp = 0;

	if (verb_send(chip, creative_ae9_verb(CAD, nid, verb, payload), &resp) < 0)
		return ~0U;
	return resp;
}

static void dsp_write(struct creative_chip *chip, u8 nid, u16 verb, u16 payload)
{
	u32 resp = 0;

	verb_send(chip, creative_ae9_verb(CAD, nid, verb, payload), &resp);
}

/* ------------------------------------------------------------------ */
/* ChipIO layer							  */
/* ------------------------------------------------------------------ */
static int chipio_send(struct creative_chip *chip, unsigned int reg,
		       unsigned int data)
{
	unsigned int res;
	unsigned long timeout;

	/* until the ChipIO status reads ready, up to 1 s (-EIO after) */
	timeout = jiffies + msecs_to_jiffies(1000);
	do {
		res = dsp_read(chip, WIDGET_CHIP_CTRL, reg, data);
		if (res == VENDOR_STATUS_CHIPIO_OK)
			return 0;
		usleep_range(500, 1000);
	} while (time_before(jiffies, timeout));

	return -EIO;
}

/*
 * No ChipIO address cache: every access sends its address. Many paths move
 * the hardware ChipIO address (raw verb replays, bursts, AFG resets), and
 * reads after firmware load came back with another register's or the
 * previous read's data while a cache skipped the address.
 */

static int chipio_write_address(struct creative_chip *chip,
				unsigned int chip_addx)
{
	int res;

	res = chipio_send(chip, VENDOR_CHIPIO_ADDRESS_LOW, chip_addx & 0xffff);
	if (res != -EIO)
		res = chipio_send(chip, VENDOR_CHIPIO_ADDRESS_HIGH,
				  chip_addx >> 16);
	return res;
}

static int chipio_write_data(struct creative_chip *chip, unsigned int data)
{
	int res;

	res = chipio_send(chip, VENDOR_CHIPIO_DATA_LOW, data & 0xffff);
	if (res != -EIO)
		res = chipio_send(chip, VENDOR_CHIPIO_DATA_HIGH, data >> 16);
	return res;
}

static int chipio_read_data(struct creative_chip *chip, unsigned int *data)
{
	int res;

	res = chipio_send(chip, VENDOR_CHIPIO_HIC_POST_READ, 0);
	if (res != -EIO)
		res = chipio_send(chip, VENDOR_CHIPIO_STATUS, 0);
	if (res != -EIO)
		*data = dsp_read(chip, WIDGET_CHIP_CTRL,
				 VENDOR_CHIPIO_HIC_READ_DATA, 0);
	return res;
}

int creative_dsp_chipio_write(struct creative_chip *chip,
			      unsigned int addx, unsigned int data)
{
	int err = chipio_write_address(chip, addx);

	if (err < 0)
		return err;
	return chipio_write_data(chip, data);
}

int creative_dsp_chipio_read(struct creative_chip *chip,
			     unsigned int addx, unsigned int *data)
{
	int err = chipio_write_address(chip, addx);

	if (err < 0)
		return err;
	return chipio_read_data(chip, data);
}

/* ------------------------------------------------------------------ */
/* DSPIO + SCP layer						  */
/* ------------------------------------------------------------------ */
static int dspio_send(struct creative_chip *chip, unsigned int reg,
		      unsigned int data)
{
	int res;
	unsigned long timeout;

	/*
	 * Sent again while the DSP answers busy, up to 1 s (-EIO after).
	 *
	 * HDA verb encoding: creative_ae9_verb(cad, nid, verb, payload) puts
	 * 'verb' in bits [19:8] (12 bits) and 'payload' in bits [7:0] (8 bits).
	 * For SCP writes, 'data' is a 16-bit value. Encoding only in payload
	 * would drop the upper 8 bits. The correct encoding — confirmed from
	 * cold-boot CORB capture — puts the upper byte in the verb field:
	 *   verb    = reg | (data >> 8)
	 *   payload = data & 0xff
	 * e.g. DATA_LOW(0x000) with value 0x2032: verb=0x020, payload=0x32.
	 * This matches exactly what the Windows driver sends (CORB L5201-5259).
	 */
	timeout = jiffies + msecs_to_jiffies(1000);
	do {
		res = dsp_read(chip, WIDGET_DSP_CTRL,
			       reg | ((data >> 8) & 0xff),
			       data & 0xff);
		if (res >= 0 && res != VENDOR_STATUS_DSPIO_BUSY)
			return res;
		usleep_range(500, 1000);
	} while (time_before(jiffies, timeout));

	return -EIO;
}

/*
 * The DSP's command queue, word by word (Windows: CtxHda FUN_00027af4;
 * mainline ca0132 dspio_write). Each word is the low half (verb 0x0) and
 * the high half (verb 0x1, which queues it), then the status (0xF01):
 * 1 = busy, 2 = "command queue full".
 *
 * What the router chip does (its 8051 program, PMEM 0x77AE, notes 63e):
 * the high half asks whether the DSP's ring has room; if not it SKIPS the
 * write and sets the status to 2, otherwise it writes the word and sets 0.
 * That 2 stays until the next word (or a 0x702 read): the DSP draining its
 * ring doesn't clear it. So:
 * - a word answered 2 did NOT go in (Windows and mainline agree: neither
 *   counts it as written), and sending it again is safe: it's either taken
 *   or refused again, never written twice
 * - a status of 2 before a word only describes the last word; it says
 *   nothing about room now. Waiting for it to clear never ends (0.12.5-rc1
 *   waited, so after one "full" every later word failed until a reload;
 *   0.12.4 wrote after 2 s, which is what cleared it). Sending is the only
 *   way to ask, so only busy (1) is waited out.
 * Windows never saw a 1 or a 2 (32354 words in 28 captures, notes 63e).
 *
 * Rules here:
 * - wait out busy (1) before a word, up to 2 s; never write into busy
 * - a word answered 2 is sent again (low + high half) after a short pause,
 *   1, 2, 4, 8, 16, then 20 ms, until it goes in or 2 s have passed (the
 *   old reading counted it as sent and the word was lost; switchable with
 *   scp_full_resend until 0.12.12)
 * - return 0 only for a word that went in, < 0 for one that did not; the
 *   caller (scp_send_words) keeps the rest of a cut message
 * - a status that can't be read (twice) is neither: AE9_SCP_UNSURE
 *   (dspio_word_status), the word counted as sent, the message goes on
 */

/* Test hook for the resend path (cards that never fill the queue), in a
 * test build only (make AE9_TEST=1): every Nth word's first send stops
 * after the low half and reports "full", as a word the router chip
 * refused. Needs debug=1; only after start-up (dsp_done), never before the
 * DSP's boot handshake. */
#ifdef AE9_TEST
static unsigned int scp_full_inject;
module_param(scp_full_inject, uint, 0644);
MODULE_PARM_DESC(scp_full_inject, "Test (needs debug=1): every Nth DSP word is treated as refused 'queue full' once, to exercise the resend (0 = off)");

/* true = this word's first send counts as refused */
static bool scp_full_inject_take(struct creative_chip *chip)
{
	static unsigned int inject_n;

	if (!scp_full_inject || !ae9_debug || !chip->dsp_done ||
	    ++inject_n < scp_full_inject)
		return false;
	inject_n = 0;
	return true;
}
#else
static inline bool scp_full_inject_take(struct creative_chip *chip)
{
	return false;
}
#endif

#define SCP_ROOM_WAIT_MS	2000	/* busy before a word / resends of a word */
#define SCP_RESEND_MAX_MS	20	/* longest pause between resends */

static int dspio_write_wait(struct creative_chip *chip, unsigned int ms)
{
	unsigned long start = jiffies;
	unsigned long timeout = start + msecs_to_jiffies(ms);
	int status;

	/*
	 * Go on anything but busy (1) or a failed read: 0 = OK, 3 = response
	 * queue empty, 2 = the last word was refused (sticky, see above; the
	 * next send asks again). Short polls first, then 20 ms ones.
	 */
	for (;;) {
		status = dsp_read(chip, WIDGET_DSP_CTRL, VENDOR_DSPIO_STATUS, 0);
		if (status == VENDOR_STATUS_DSPIO_OK ||
		    status == VENDOR_STATUS_DSPIO_SCP_RESPONSE_QUEUE_EMPTY ||
		    status == VENDOR_STATUS_DSPIO_SCP_COMMAND_QUEUE_FULL)
			return 0;
		if (chip->card_gone || chip->card_hung)
			return -ENODEV;
		if (!time_before(jiffies, timeout))
			break;
		if (time_before(jiffies, start + msecs_to_jiffies(50)))
			usleep_range(1000, 2000);
		else
			msleep(20);
	}
	/* never write into a busy queue */
	chip->scp_busy_words++;
	dev_warn_ratelimited(chip->dev, "DSP command queue still busy after %u ms (status 0x%x): word not sent (%u so far)\n",
			     ms, status, chip->scp_busy_words);
	return -EBUSY;
}

static void dspio_clear_response_queue(struct creative_chip *chip);
static int dsp_set_run_state(struct creative_chip *chip);
static int dsp_kick(struct creative_chip *chip);
/* Forward declarations for functions called during standup */

/*
 * The status after a word's high half, into *status: 0 = in, 2 = refused
 * (sent again). A failed read (dsp_read()'s ~0U: a verb timeout) is not
 * "in" (review s3boun3t 2026-12-01, #4; Windows fails the word then,
 * FUN_00027af4). The router chip keeps the status until the next word
 * (notes 63e), so it is read once more. Still unreadable: AE9_SCP_UNSURE,
 * counted (scp_unsure_words, debugfs state) and logged: whether the DSP
 * took the word is unknown. The card gone or stopped answering: -ENODEV.
 */
static int dspio_word_status(struct creative_chip *chip, unsigned int word,
			     unsigned int *status)
{
	unsigned int i;

	for (i = 0; i < 2; i++) {
		*status = dsp_read(chip, WIDGET_DSP_CTRL, VENDOR_DSPIO_STATUS, 0);
		if (*status != ~0U)
			return 0;
		if (chip->card_gone || chip->card_hung)
			return -ENODEV;
	}
	chip->scp_unsure_words++;
	dev_warn_ratelimited(chip->dev, "DSP word 0x%08x: its status can't be read: whether the DSP took it is unknown (%u so far)\n",
			     word, chip->scp_unsure_words);
	return AE9_SCP_UNSURE;
}

static int dspio_write(struct creative_chip *chip, unsigned int scp_data)
{
	unsigned long start = jiffies;
	unsigned int tries, pause = 1;
	bool kicked = false, inject;
	int status;

	status = dspio_write_wait(chip, SCP_ROOM_WAIT_MS);
	if (status < 0)
		return status;
	inject = scp_full_inject_take(chip);

	for (tries = 1; ; tries++) {
		/* dspio_send() returns -EIO for a half the DSP answers busy
		 * for 1 s */
		status = dspio_send(chip, VENDOR_DSPIO_SCP_WRITE_DATA_LOW,
				    scp_data & 0xffff);
		if (status < 0)
			return status;
		if (inject) {
			/* the test hook: the high half never sent = refused */
			inject = false;
			status = VENDOR_STATUS_DSPIO_SCP_COMMAND_QUEUE_FULL;
		} else {
			/*
			 * DATA_HIGH carries scp_data bits [31:16]; dspio_send()
			 * puts the upper byte in the verb field. Windows sends
			 * header 0x08180080 as verb 0x108 payload 0x18 (capture
			 * seq 4570). The Jun 3 change (bf7ab3d) took bits
			 * [23:20] instead and dropped bits [31:24].
			 */
			status = dspio_send(chip, VENDOR_DSPIO_SCP_WRITE_DATA_HIGH,
					    scp_data >> 16);
			if (status < 0)
				return status;
			{
				unsigned int st;

				status = dspio_word_status(chip, scp_data, &st);
				if (status)	/* unknown (> 0), or the card gone */
					return status;
				status = st;
			}
		}
		if (status != VENDOR_STATUS_DSPIO_SCP_COMMAND_QUEUE_FULL) {
			if (tries > 1)
				dev_info_ratelimited(chip->dev, "DSP word 0x%08x went in after %u resend(s) (%u ms)\n",
						     scp_data, tries - 1,
						     jiffies_to_msecs(jiffies - start));
			return 0;
		}
		if (!kicked) {
			unsigned int dbg = ~0U;

			chip->scp_full_words++;
			/*
			 * Once per word, look whether the DSP halted itself:
			 * since the boot handshake dsp_kick() only looks (a
			 * running DSP is left alone; a halted one is marked
			 * broken). Before the handshake it sets it running.
			 * DBGCNTL logged: before the handshake dsp_kick writes
			 * it, a suspect in the one Linux DSP halt (note 52d).
			 */
			creative_dsp_chipio_read(chip, DSP_DBGCNTL_INST_OFFSET, &dbg);
			dev_warn_ratelimited(chip->dev, "DSP command queue full after word 0x%08x (DBGCNTL 0x%08x): sending it again (%u so far)\n",
					     scp_data, dbg, chip->scp_full_words);
			kicked = true;
			if (dsp_kick(chip) == -EIO)
				return -EIO;	/* halted itself: don't wait */
		}
		if (chip->card_gone)
			return -ENODEV;
		if (!time_before(jiffies, start + msecs_to_jiffies(SCP_ROOM_WAIT_MS))) {
			chip->scp_busy_words++;
			dev_warn_ratelimited(chip->dev, "DSP word 0x%08x refused as 'queue full' for %u ms (%u sends): not sent\n",
					     scp_data, jiffies_to_msecs(jiffies - start),
					     tries);
			return -EBUSY;
		}
		if (pause < 2)
			usleep_range(1000, 1500);
		else
			msleep(pause);
		pause = min(pause * 2, (unsigned int)SCP_RESEND_MAX_MS);
	}
}

/*
 * Words of one message; *sent = how many went in (all of them on 0). A
 * word whose status is unknown (AE9_SCP_UNSURE) counts as sent and the
 * message goes on, as it always did (resending it could write it twice);
 * the message then returns AE9_SCP_UNSURE if nothing else failed.
 */
static int dspio_write_multiple(struct creative_chip *chip,
				const unsigned int *buffer, unsigned int size,
				unsigned int *sent)
{
	int status = 0;
	unsigned int count = 0;
	bool unsure = false;

	if (!buffer)
		return -EINVAL;
	while (count < size) {
		status = dspio_write(chip, *buffer++);
		if (status == AE9_SCP_UNSURE) {
			unsure = true;
			status = 0;
		}
		if (status != 0)
			break;
		count++;
	}
	*sent = count;
	return status ?: unsure ? AE9_SCP_UNSURE : 0;
}

/*
 * Send one SCP message (header + data words). A message cut after its
 * header leaves the DSP waiting for the rest: it would take the next
 * message's header as data and that message's data as a header (an
 * all-zero data word reads as header 0 -> error reply 0x04000000). So the
 * rest of a cut message is kept and goes out first, before any new header;
 * while it can't, no new message is started (-EBUSY, nothing written).
 * A message that failed at its first word left nothing behind.
 */
static int scp_send_words(struct creative_chip *chip, const u32 *w,
			  unsigned int n)
{
	unsigned int sent = 0;
	int ret;

	BUILD_BUG_ON(ARRAY_SIZE(chip->scp_rest) < SCP_MAX_DATA_WORDS + 1);
	if (n > ARRAY_SIZE(chip->scp_rest))
		return -EINVAL;
	if (chip->scp_rest_n) {
		unsigned int left = chip->scp_rest_n;

		ret = dspio_write_multiple(chip, chip->scp_rest, left, &sent);
		if (sent) {
			memmove(chip->scp_rest, chip->scp_rest + sent,
				(left - sent) * sizeof(u32));
			chip->scp_rest_n = left - sent;
		}
		if (ret < 0) {
			dev_warn_ratelimited(chip->dev, "scp: %u word(s) of a cut message still not sent (%d); message 0x%08x not started\n",
					     chip->scp_rest_n, ret, w[0]);
			return ret == -EIO || ret == -ENODEV ? ret : -EBUSY;
		}
		dev_info_ratelimited(chip->dev, "scp: the rest of a cut message (%u word(s)) went out\n",
				     left);
	}
	ret = dspio_write_multiple(chip, w, n, &sent);
	if (ret < 0 && sent) {
		memcpy(chip->scp_rest, w + sent, (n - sent) * sizeof(u32));
		chip->scp_rest_n = n - sent;
		dev_warn_ratelimited(chip->dev, "scp: message 0x%08x cut after %u of %u words (%d): the rest goes out before the next message\n",
				     w[0], sent, n, ret);
	}
	return ret;
}

static int dspio_read(struct creative_chip *chip, unsigned int *data)
{
	int status;

	status = dspio_send(chip, VENDOR_DSPIO_SCP_POST_READ_DATA, 0);
	if (status == -EIO)
		return status;
	status = dspio_send(chip, VENDOR_DSPIO_STATUS, 0);
	if (status == -EIO ||
	    status == VENDOR_STATUS_DSPIO_SCP_RESPONSE_QUEUE_EMPTY)
		return -EIO;

	*data = dsp_read(chip, WIDGET_DSP_CTRL, VENDOR_DSPIO_SCP_READ_DATA, 0);
	return 0;
}

static int dspio_read_multiple(struct creative_chip *chip, unsigned int *buffer,
			       unsigned int *buf_size, unsigned int size_count)
{
	int status = 0;
	unsigned int size = *buf_size;
	unsigned int count = 0, skip_count, dummy;

	if (!buffer)
		return -1;
	while (count < size && count < size_count) {
		status = dspio_read(chip, buffer++);
		if (status != 0)
			break;
		count++;
	}
	skip_count = count;
	if (status == 0) {
		while (skip_count < size) {
			status = dspio_read(chip, &dummy);
			if (status != 0)
				break;
			skip_count++;
		}
	}
	*buf_size = count;
	return 0;
}

/*
 * Drain any stale SCP responses so the queue isn't reported FULL (0x02) when
 * we start a new transaction. Mirrors mainline dspio_clear_response_queue.
 * Reads responses until the status reports the queue is empty (0x03) or we
 * time out. Live debugging showed the DSPIO status stuck at 0x02 (queue full)
 * after failed standup attempts; draining returns it to 0x00/0x03.
 */
static void scp_drain_announced(struct creative_chip *chip);

/* Recover from a late SCP reply instead of reading every later reply one
 * behind (see dspio_scp_unlocked). 0 = old behaviour, for comparison. */

/* The DSP announces SCP replies through the RIRB: without running rings
 * (before they start, or after corb_free) poll instead. */
static bool scp_ev(struct creative_chip *chip)
{
	return chip->corb_buf;
}

static void dspio_clear_response_queue(struct creative_chip *chip)
{
	unsigned long timeout = jiffies + msecs_to_jiffies(1000);
	unsigned int dummy = 0;
	int status = -1;

	if (scp_ev(chip)) {
		scp_drain_announced(chip);
		return;
	}

	do {
		status = dspio_read(chip, &dummy);
	} while (status == 0 && time_before(jiffies, timeout));
}

/* SCP header build/extract */
static unsigned int make_scp_header(unsigned int target_id,
				    unsigned int source_id,
				    unsigned int get_flag, unsigned int req,
				    unsigned int device_flag,
				    unsigned int resp_flag,
				    unsigned int error_flag,
				    unsigned int data_size)
{
	unsigned int header = 0;

	header = (data_size & 0x1f) << 27;
	header |= (error_flag & 0x01) << 26;
	header |= (resp_flag & 0x01) << 25;
	header |= (device_flag & 0x01) << 24;
	header |= (req & 0x7f) << 17;
	header |= (get_flag & 0x01) << 16;
	header |= (source_id & 0xff) << 8;
	header |= target_id & 0xff;
	return header;
}

static void extract_scp_header(unsigned int header, unsigned int *resp_flag,
			       unsigned int *error_flag,
			       unsigned int *data_size)
{
	if (data_size)
		*data_size = (header >> 27) & 0x1f;
	if (error_flag)
		*error_flag = (header >> 26) & 0x01;
	if (resp_flag)
		*resp_flag = (header >> 25) & 0x01;
}

struct scp_msg {
	unsigned int hdr;
	unsigned int data[SCP_MAX_DATA_WORDS];
};

/*
 * DSP reply reads, the Windows way (decompile FUN_00027ce0 / FUN_00027e9c /
 * FUN_0001dae8; notes 14-17, 2026-11-07). One word: post the read (0x702,
 * again while it answers 1 = busy), read the status (0xF01, again while 1),
 * then 3 = queue empty (stop), anything else = read the word (0xF02). The
 * old reader went straight to 0xF02: while the DSP was still busy that read
 * 0, the real word came in the next read and every GET after was one reply
 * behind (Kaiba's silent DSP; the address 0 that wrote the EQ over Y memory).
 * Windows never read an empty header in 670 replies (15 captures), and at
 * least 0.6 ms passed between its 0x702 and 0xF02; we keep that gap too in
 * case the status never shows busy at full speed.
 */
#define SCP_BUSY_MS	50	/* Windows: 5 tries 10 ms apart */

static int scp_wait_not_busy(struct creative_chip *chip, unsigned int verb,
			     unsigned int parm, unsigned int *res)
{
	unsigned long until = jiffies + msecs_to_jiffies(SCP_BUSY_MS);

	for (;;) {
		*res = dsp_read(chip, WIDGET_DSP_CTRL, verb, parm);
		if (*res != VENDOR_STATUS_DSPIO_BUSY)
			return *res == ~0U ? -EIO : 0;
		if (!time_before(jiffies, until) || chip->card_gone ||
		    chip->card_hung)
			return -EBUSY;
		usleep_range(500, 1000);
	}
}

static int scp_read_word(struct creative_chip *chip, u32 *w)
{
	unsigned int r;
	int ret;

	ret = scp_wait_not_busy(chip, VENDOR_DSPIO_SCP_POST_READ_DATA, 0, &r);
	chip->scp_last_pr = r;
	if (ret)
		return ret;
	usleep_range(600, 800);	/* Windows' 0x702 -> 0xF02 was never under 0.6 ms */
	ret = scp_wait_not_busy(chip, VENDOR_DSPIO_STATUS, 0, &r);
	chip->scp_last_st = r;
	if (ret)
		return ret;
	if (r == VENDOR_STATUS_DSPIO_SCP_RESPONSE_QUEUE_EMPTY)
		return -ENODATA;
	if (r == VENDOR_STATUS_DSPIO_SCP_COMMAND_QUEUE_FULL)
		return -EIO;
	*w = dsp_read(chip, WIDGET_DSP_CTRL, VENDOR_DSPIO_SCP_READ_DATA, 0);
	return 0;
}

/*
 * Read one reply from the DSP's reply queue: header, the count (logged
 * only; Windows doesn't use it), then the header's number of words.
 * Returns the words stored, -EAGAIN if the queue is empty, -EBADMSG for a
 * header that can't be a reply (no reply flag, all-ones, too long: a
 * failed read would otherwise pull 31 words out of the queue), other
 * negatives on a failed read.
 */
static unsigned int scp_queue_words(struct creative_chip *chip)
{
	unsigned int r;

	if (scp_wait_not_busy(chip, 0x704, 0x02, &r) ||
	    scp_wait_not_busy(chip, VENDOR_DSPIO_STATUS, 0, &r) ||
	    r == VENDOR_STATUS_DSPIO_SCP_RESPONSE_QUEUE_EMPTY)
		return 0;
	r = dsp_read(chip, WIDGET_DSP_CTRL, 0xf04, 0);
	return r == ~0U ? 0 : r;
}

static bool scp_hdr_ok(u32 h)
{
	return h != ~0U && (h & BIT(25)) && ((h >> 27) & 0x1f) <= SCP_MAX_DATA_WORDS;
}

/*
 * Read one reply exactly as Windows does (FUN_00027ce0 / FUN_00027e9c):
 * header word, 704 p=2 / F01 / F04 (the words still queued: the rest of
 * this reply plus any later ones; Windows always saw 1), then the
 * header's number of words. No re-reads (Windows never re-reads F02:
 * 0 of 1324) and no skipping of strays (a data word like 0x3f800000
 * passes as a header). Returns the words stored, -EAGAIN if the queue
 * is empty, -EBADMSG for a word that can't be a header.
 */
static int scp_read_reply(struct creative_chip *chip, u32 *hdr, u32 *data,
			  unsigned int max)
{
	unsigned int size, i;
	u32 w;
	int ret;

	ret = scp_read_word(chip, hdr);
	if (ret == -ENODATA)
		return -EAGAIN;
	if (ret)
		return ret;
	if (!scp_hdr_ok(*hdr)) {
		/*
		 * The header read came back empty, but the header itself has
		 * left the queue: the next read gets this reply's data word
		 * (seen every time: hdr 0, then 0x1d5e; scpprobe and verb log,
		 * 2026-11-07). So discard what the queue count says is left of
		 * it, and the next GET starts in step. A count that reads 0
		 * skips this (the safe direction).
		 */
		unsigned int left = scp_queue_words(chip), k;

		for (k = 0; k < left && k < SCP_MAX_DATA_WORDS; k++)
			if (scp_read_word(chip, &w))
				break;
		dev_info_ratelimited(chip->dev, "scp: not a reply header 0x%08x (post-read 0x%x, status 0x%x); %u queued word(s) discarded\n",
				     *hdr, chip->scp_last_pr, chip->scp_last_st, k);
		return -EBADMSG;
	}
	size = (*hdr >> 27) & 0x1f;
	chip->scp_last_cnt = scp_queue_words(chip);
	for (i = 0; i < size; i++) {
		ret = scp_read_word(chip, &w);
		if (ret) {
			dev_info_ratelimited(chip->dev, "scp: reply 0x%08x word %u of %u not read (%d)\n",
					     *hdr, i, size, ret);
			return ret == -ENODATA ? -EBADMSG : ret;
		}
		if (i < max)
			data[i] = w;
	}
	return min(size, max);
}

/*
 * Before a message, if the DSP announced replies nobody read: read out the
 * reply queue (replies nobody waited for, e.g. the DSP's error replies to some SETs), stopping
 * at "queue empty" like Windows' work item (FUN_0001dae8). Safe now that
 * every read waits out busy and stops on status 3 (the blind version of
 * this broke DSP mode, build E08FCE05). Then the announcement count is
 * level again, so a miscount can't carry over to the next GET.
 *
 * Each reply cleared here, and each a GET drops as another request's, is
 * counted (scp_stray_replies, debugfs state): an error reply to a SET, or
 * a message the DSP bounced (a slip, as the AE-5's trace showed once),
 * which only the log told before. Nothing is sent again.
 */
static void scp_drain_announced(struct creative_chip *chip)
{
	unsigned int guard = 16;
	u32 hdr, junk[SCP_MAX_DATA_WORDS];
	int n;

	/* only when the DSP announced something nobody read, as Windows
	 * (its work item runs on an announcement with no GET waiting) */
	if ((int)(atomic_read(&chip->scp_unsol) - chip->scp_unsol_done) <= 0)
		return;
	while (guard--) {
		n = scp_read_reply(chip, &hdr, junk, ARRAY_SIZE(junk));
		if (n == -EAGAIN)
			break;
		if (n < 0)
			break;
		chip->scp_stray_replies++;
		dev_info_ratelimited(chip->dev,
			"scp: cleared a reply nobody waited for: hdr 0x%08x (%d words, first 0x%08x)\n",
			hdr, n, n > 0 ? junk[0] : 0);
	}
	chip->scp_unsol_done = atomic_read(&chip->scp_unsol);
}

/* simplified SCP send: we only need SET (no reply) and basic GET for dma_chan */
static int dspio_scp_unlocked(struct creative_chip *chip, int mod_id,
			      int src_id, int req, int dir, const void *data,
			      unsigned int len, void *reply,
			      unsigned int *reply_len);

/*
 * One SCP message at a time: playback start, capture start, the head-unit
 * heartbeat and control changes can all send from different threads, and
 * interleaved messages crossed their replies (failed sends, "drained
 * unexpected reply", multi-second stalls).
 */
static int dspio_scp(struct creative_chip *chip, int mod_id, int src_id,
		     int req, int dir, const void *data, unsigned int len,
		     void *reply, unsigned int *reply_len)
{
	int ret;

	mutex_lock(&chip->scp_mutex);
	if (chip->dsp_halted) {		/* dsp_kick: halted itself, logged once */
		mutex_unlock(&chip->scp_mutex);
		return -EIO;
	}
	/* the voice processor was just routed in: hold the message until the
	 * DSP had Windows' quiet time (creative_ae9_cv_route) */
	if (time_before(jiffies, chip->scp_quiet_until)) {
		unsigned long left = chip->scp_quiet_until - jiffies;

		if (left <= msecs_to_jiffies(AE9_VC_QUIET_MS)) {
			ae9_dbg(chip, "scp 0x%02x/0x%02x held %u ms (voice processor route-in)\n",
				mod_id, req, jiffies_to_msecs(left));
			msleep(jiffies_to_msecs(left));
		}
	}
	ret = dspio_scp_unlocked(chip, mod_id, src_id, req, dir, data, len,
				 reply, reply_len);
	/*
	 * The first failed message since the DSP started, in full: later
	 * failures are usually knock-on effects, the first one says how it
	 * began (note 52d: the DSP core halted, the replies were fine).
	 */
	if (ret < 0 && ret != -ENODEV && !chip->scp_fail_logged) {
		unsigned int dbg = ~0U, sts;

		chip->scp_fail_logged = true;
		sts = dsp_read(chip, WIDGET_DSP_CTRL, VENDOR_DSPIO_STATUS, 0);
		creative_dsp_chipio_read(chip, DSP_DBGCNTL_INST_OFFSET, &dbg);
		creative_dsp_chipio_addr_invalidate();
		dev_warn(chip->dev, "DSP: first failed message since start: %s mid 0x%02x src 0x%02x req 0x%02x (%u data words) -> %d; DSPIO status 0x%x, DBGCNTL 0x%08x, verb timeouts %u, replies announced %d/read %u, words busy %u/full %u, cut-message words left %u\n",
			 dir == SCP_GET ? "GET" : "SET", mod_id, src_id, req,
			 len / 4, ret, sts, dbg, chip->corb_timeouts,
			 atomic_read(&chip->scp_unsol), chip->scp_unsol_done,
			 chip->scp_busy_words, chip->scp_full_words,
			 chip->scp_rest_n);
	}
	mutex_unlock(&chip->scp_mutex);
	return ret;
}

static int dspio_scp_unlocked(struct creative_chip *chip, int mod_id,
			      int src_id, int req, int dir, const void *data,
			      unsigned int len, void *reply,
			      unsigned int *reply_len)
{
	if (chip->card_gone)
		return -ENODEV;
	struct scp_msg scp_send, scp_reply;
	unsigned int data_size = len / sizeof(unsigned int);
	unsigned int scp_send_size, i;
	int status;
	unsigned int resp_flag, error_flag, reply_data_size;

	memset(&scp_send, 0, sizeof(scp_send));
	memset(&scp_reply, 0, sizeof(scp_reply));

	if ((len != 0 && !data) || data_size > SCP_MAX_DATA_WORDS)
		return -EINVAL;

	/* Drain stale responses so the command queue isn't stuck FULL. */
	if (scp_ev(chip))
		scp_drain_announced(chip);
	else
		dspio_clear_response_queue(chip);

	scp_send.hdr = make_scp_header(mod_id, src_id, (dir == SCP_GET), req,
				       0, 0, 0, data_size);
	if (data && len)
		memcpy(scp_send.data, data, min_t(unsigned int,
						  sizeof(scp_send.data), len));

	scp_send_size = data_size + 1;	/* header + data words */

	/* arm wait for reply if GET */
	chip->dsp_wait_scp_header = scp_send.hdr & 0xffff0000;
	chip->dsp_wait_scp_header |= ((scp_send.hdr & 0xff) << 8) |
				     ((scp_send.hdr >> 8) & 0xff);
	chip->dsp_wait_scp = (dir == SCP_GET);

	status = scp_send_words(chip, (const u32 *)&scp_send, scp_send_size);
	if (status < 0) {
		chip->dsp_wait_scp = 0;
		return status;
	}

	/* a SET: 0, or AE9_SCP_UNSURE (a word's status unread); a GET's
	 * reply below settles it */
	if (dir != SCP_GET)
		return status;

	if (scp_ev(chip)) {
		unsigned long timeout = jiffies + msecs_to_jiffies(1000);
		unsigned long until;
		unsigned int dropped = 0;
		int got = -EAGAIN;

		chip->dsp_wait_scp = 0;
		/*
		 * Wait for the announcement. Some replies come without one
		 * (seen 2026-11-07 in DSP mode with music: 2 of 50 GETs; and
		 * DarkNikGr's AE-9 driver polls the queue for that reason),
		 * and an unannounced reply left in the queue piles up until
		 * the DSP stops answering. So after 200 ms without one, look in
		 * the queue too (status-checked reads, a few at most; the loop
		 * below stops at the first empty or bad header).
		 */
		{
			unsigned long quiet = jiffies + msecs_to_jiffies(200);
			unsigned int peeks = 0;

			while ((int)(atomic_read(&chip->scp_unsol) - chip->scp_unsol_done) <= 0) {
				if (time_after(jiffies, timeout)) {
					dev_info_ratelimited(chip->dev,
						"scp GET mid=0x%02x req=0x%02x: no reply announced (queue looked at %u times; post-read 0x%x, status 0x%x)\n",
						mod_id, req, peeks, chip->scp_last_pr,
						chip->scp_last_st);
					return -EIO;
				}
				if (creative_ae9_gone(chip, "SCP reply wait"))
					return -ENODEV;
				if (time_after(jiffies, quiet) && peeks < 3) {
					u32 h;

					peeks++;
					quiet = jiffies + msecs_to_jiffies(200);
					got = scp_read_reply(chip, &h, scp_reply.data,
							     SCP_MAX_DATA_WORDS);
					if (got == -EAGAIN)
						continue;
					if (got < 0)
						return -EIO;
					scp_reply.hdr = h;
					if (!((h ^ chip->dsp_wait_scp_header) & 0x00ffffff)) {
						dev_info_ratelimited(chip->dev,
							"scp GET mid=0x%02x req=0x%02x: reply found in the queue without an announcement\n",
							mod_id, req);
						goto have_reply;
					}
					dropped++;
					chip->scp_stray_replies++;
					dev_info_ratelimited(chip->dev,
						"scp GET mid=0x%02x req=0x%02x: dropped an unannounced reply for another request (hdr 0x%08x)\n",
						mod_id, req, h);
					continue;
				}
				/* no verb to the DSP while it prepares the reply */
				creative_ae9_corb_scan_unsol(chip);
				usleep_range(100, 200);
			}
		}
		/*
		 * Give the DSP 1.5 ms after the announcement before the first
		 * read: in DSP mode with music, reading at once lost 4 of 50
		 * headers, reading 1.5 ms later lost none (scpprobe, build
		 * E94FD65B, 2026-11-07 14:37). The verb log showed the same
		 * timing for good and lost reads, so it's odds, not a cliff.
		 */
		usleep_range(1500, 1700);
		/*
		 * Read replies until ours (header match), for up to 50 ms. A
		 * reply for another request (late, or an error reply to a SET)
		 * is dropped with its words and the next one read. Every read
		 * is status-checked, so nothing is read blind.
		 */
		until = jiffies + msecs_to_jiffies(50);
		for (;;) {
			got = scp_read_reply(chip, &scp_reply.hdr, scp_reply.data,
					     SCP_MAX_DATA_WORDS);
			if (got >= 0 &&
			    !((scp_reply.hdr ^ chip->dsp_wait_scp_header) & 0x00ffffff))
				break;
			if (got >= 0) {
				dropped++;
				chip->scp_stray_replies++;
				dev_info_ratelimited(chip->dev,
					"scp GET mid=0x%02x req=0x%02x: dropped a reply for another request (hdr 0x%08x)\n",
					mod_id, req, scp_reply.hdr);
			} else if (got != -EAGAIN) {
				break;
			}
			if (!time_before(jiffies, until) || dropped >= 8 ||
			    creative_ae9_gone(chip, "SCP reply read"))
				break;
			if (got == -EAGAIN)
				usleep_range(200, 400);
		}
have_reply:
		chip->scp_unsol_done = atomic_read(&chip->scp_unsol);
		if (got < 0 ||
		    ((scp_reply.hdr ^ chip->dsp_wait_scp_header) & 0x00ffffff)) {
			dev_info_ratelimited(chip->dev,
				"scp GET mid=0x%02x req=0x%02x: our reply not read (%d, last hdr 0x%08x, %u dropped; post-read 0x%x, status 0x%x)\n",
				mod_id, req, got, got >= 0 ? scp_reply.hdr : 0, dropped,
				chip->scp_last_pr, chip->scp_last_st);
			return -EIO;
		}
		/* words still queued after our reply = replies nobody read:
		 * read them out to "queue empty", as Windows' work item does,
		 * so nothing old is left for the next GET */
		if (chip->scp_last_cnt > (unsigned int)got && chip->scp_last_cnt <= 32) {
			u32 h, junk[SCP_MAX_DATA_WORDS];
			unsigned int k, left = chip->scp_last_cnt - got;

			for (k = 0; k < 8; k++) {
				int n = scp_read_reply(chip, &h, junk, ARRAY_SIZE(junk));

				if (n < 0)
					break;
				dev_info_ratelimited(chip->dev,
					"scp GET mid=0x%02x req=0x%02x: cleared a leftover reply 0x%08x (%u word(s) were queued after ours)\n",
					mod_id, req, h, left);
			}
			chip->scp_unsol_done = atomic_read(&chip->scp_unsol);
		}
		extract_scp_header(scp_reply.hdr, &resp_flag, &error_flag,
				   &reply_data_size);
		if (!resp_flag || error_flag)
			return -EIO;
		if (reply && reply_len) {
			unsigned int rl = min(*reply_len,
					      (unsigned int)got * (unsigned int)sizeof(u32));
			memcpy(reply, scp_reply.data, rl);
			*reply_len = rl;
		}
		return 0;
	}

	/* read the reply */
	{
		unsigned long timeout = jiffies + msecs_to_jiffies(1000);
		unsigned int hdr = 0;

		unsigned int reads = 0, last = 0;
		bool matched = false;

		do {
			if (creative_ae9_gone(chip, "SCP reply poll"))
				break;
			if (dspio_read(chip, &hdr) == 0) {
				reads++;
				last = hdr;
				if ((hdr & 0x00ffffff) == chip->dsp_wait_scp_header) {
					matched = true;
					break;
				}
			}
			msleep(20);
		} while (time_before(jiffies, timeout));

		chip->dsp_wait_scp = 0;
		if (!matched)
			dev_info_ratelimited(chip->dev,
				"scp GET mid=0x%02x req=0x%02x: no reply (want 0x%06x, %u reads, last 0x%08x)\n",
				mod_id, req, chip->dsp_wait_scp_header, reads, last);
		scp_reply.hdr = hdr;
		reply_data_size = hdr >> 27;
		if (reply_data_size > SCP_MAX_DATA_WORDS)
			reply_data_size = SCP_MAX_DATA_WORDS;
		if (matched && reply_data_size) {
			/* Windows: 0x704 p=0x02, status, count via 0xF04 */
			unsigned int cnt;

			dsp_read(chip, WIDGET_DSP_CTRL, 0x704, 0x02);
			dsp_read(chip, WIDGET_DSP_CTRL, VENDOR_DSPIO_STATUS, 0);
			cnt = dsp_read(chip, WIDGET_DSP_CTRL, 0xf04, 0);
			if (cnt != reply_data_size)
				dev_info_ratelimited(chip->dev,
					"scp GET mid=0x%02x req=0x%02x: count 0x%x, header says %u\n",
					mod_id, req, cnt, reply_data_size);
		}
		{
			unsigned int rsz = reply_data_size;

			dspio_read_multiple(chip, scp_reply.data, &rsz,
					    reply_data_size);
		}
	}

	extract_scp_header(scp_reply.hdr, &resp_flag, &error_flag,
			   &reply_data_size);
	if (!resp_flag || error_flag)
		return -EIO;

	if (reply && reply_len) {
		unsigned int rl = min(*reply_len,
				      reply_data_size * (unsigned int)sizeof(u32));
		memcpy(reply, scp_reply.data, rl);
		*reply_len = rl;
	}
	(void)i;
	return 0;
}

/*
 * Debug probe (debugfs "scpprobe <mid> <req> <count> <wait_us>"): send the
 * same GET <count> times and log the raw facts of each reply, bypassing the
 * normal resync: time to the announcement, the status read right before the
 * header read, header, 0xf04 count, first data word. After an empty header
 * it watches 50 ms for a second announcement and logs the status values seen
 * meanwhile (without reading). Caller holds replay_mutex. For finding why
 * replies go one behind (2026-11-07).
 */
int creative_dsp_scp_probe(struct creative_chip *chip, unsigned int mid,
			   unsigned int req, unsigned int count,
			   unsigned int wait_us)
{
	unsigned int i, ok = 0, empty = 0, other = 0, none = 0, bad = 0;
	/* Windows: src 0x00 for MASTERCONTROL, 0x20 for the effect modules */
	unsigned int src = mid == MASTERCONTROL ? 0 : 0x20;

	if (!scp_ev(chip) || !chip->dsp_done)
		return -ENODEV;
	mutex_lock(&chip->scp_mutex);
	scp_drain_announced(chip);
	for (i = 0; i < count && !chip->card_gone; i++) {
		struct scp_msg m = { 0 };
		u32 want, hdr = 0, data[SCP_MAX_DATA_WORDS] = { 0 };
		ktime_t t0;
		s64 t_ann;
		int n, tries = 0;

		m.hdr = make_scp_header(mid, src, 1, req, 0, 0, 0, 0);
		want = (m.hdr & 0xffff0000) | ((m.hdr & 0xff) << 8) | ((m.hdr >> 8) & 0xff);
		t0 = ktime_get();
		if (scp_send_words(chip, &m.hdr, 1) < 0) {
			dev_info(chip->dev, "scpprobe %u: send failed\n", i);
			break;
		}
		while ((int)(atomic_read(&chip->scp_unsol) - chip->scp_unsol_done) <= 0 &&
		       ktime_us_delta(ktime_get(), t0) < 500000) {
			creative_ae9_corb_scan_unsol(chip);	/* no verb, as Windows */
			usleep_range(100, 200);
		}
		t_ann = (int)(atomic_read(&chip->scp_unsol) - chip->scp_unsol_done) > 0 ?
			ktime_us_delta(ktime_get(), t0) : -1;
		if (t_ann < 0)
			none++;
		if (wait_us)
			usleep_range(wait_us, wait_us + 100);
		/* read with the driver's reader; unannounced: look anyway */
		do {
			n = scp_read_reply(chip, &hdr, data, ARRAY_SIZE(data));
			tries++;
			if (n == -EAGAIN)
				usleep_range(1000, 1500);
		} while (n == -EAGAIN && tries < 20);
		chip->scp_unsol_done = atomic_read(&chip->scp_unsol);
		if (n == -EAGAIN) {
			empty++;
		} else if (n < 0) {
			bad++;
		} else if (!((hdr ^ want) & 0x00ffffff)) {
			ok++;
			if (t_ann >= 0 && tries == 1)
				continue;
		} else {
			other++;
		}
		dev_info(chip->dev, "scpprobe %u: %s, hdr 0x%08x data 0x%08x, announced %s%lld us, %d read tries, post-read 0x%x status 0x%x\n",
			 i, n == -EAGAIN ? "QUEUE EMPTY" : n < 0 ? "READ FAILED" :
			 (hdr ^ want) & 0x00ffffff ? "NOT OURS" : "ok",
			 hdr, data[0], t_ann < 0 ? "NOT (" : "after ", t_ann, tries,
			 chip->scp_last_pr, chip->scp_last_st);
	}
	mutex_unlock(&chip->scp_mutex);
	dev_info(chip->dev, "scpprobe 0x%02x/0x%02x src 0x%02x x%u wait %u us: %u ok, %u queue empty, %u not ours, %u read failed, %u unannounced\n",
		 mid, req, src, count, wait_us, ok, empty, other, bad, none);
	return 0;
}

/*
 * Send one SCP message given as a raw header word plus data words, as
 * recorded in the Windows capture. GET replies are read and discarded.
 */
int creative_dsp_scp_send(struct creative_chip *chip, u32 hdr,
			  const u32 *data, unsigned int count)
{
	unsigned int mid = hdr & 0xff, src = (hdr >> 8) & 0xff;
	unsigned int req = (hdr >> 17) & 0x7f;
	bool get = (hdr >> 16) & 1;
	u32 reply[SCP_MAX_DATA_WORDS];
	unsigned int rl = sizeof(reply);

	return dspio_scp(chip, mid, src, req, get ? SCP_GET : SCP_SET,
			 count ? data : NULL, count * sizeof(u32),
			 get ? reply : NULL, get ? &rl : NULL);
}

/*
 * Where a path moved the hardware ChipIO address behind the driver's back
 * (raw verb replays, bursts, AFG resets). There is no cache to clear any
 * more (every access sends its address, above): the variable this cleared
 * was never read, and with two cards it was one for both (found by
 * s3boun3t, his ZxR fork). The calls stay as markers (tools/tablesc
 * records them in its traces).
 */
void creative_dsp_chipio_addr_invalidate(void)
{
}

static int scp_get_u32(struct creative_chip *chip, unsigned int mid,
		       unsigned int req, u32 *val)
{
	unsigned int rl = sizeof(*val);

	*val = ~0U;
	return dspio_scp(chip, mid, 0, req, SCP_GET, NULL, 0, val, &rl);
}

/*
 * Read the DSP output mute (0x96/0x3a, 1.0 = muted) the way Windows does
 * (CtxHda FUN_000196d0: GET from source 0x20 with one data word 0, reply
 * header 0x0a759620). *val = the reply's data word.
 */
int creative_dsp_out_mute_get(struct creative_chip *chip, u32 *val)
{
	u32 zero = 0;
	unsigned int rl = sizeof(*val);

	*val = ~0U;
	return dspio_scp(chip, 0x96, 0x20, 0x3a, SCP_GET, &zero, sizeof(zero),
			 val, &rl);
}

static int scp_set_u32(struct creative_chip *chip, unsigned int mid,
		       unsigned int req, u32 val)
{
	return dspio_scp(chip, mid, 0, req, SCP_SET, &val, sizeof(val),
			 NULL, NULL);
}

static bool seg_is_last(const struct ae9_dsp_image_seg *p);
static const struct ae9_dsp_image_seg *seg_next(const struct ae9_dsp_image_seg *p);

#define OVL_BUF_BYTES	0x8000		/* Windows: CBL 0x8000 */
#define OVL_BDL_ENTRIES	8		/* Windows: LVI 7 */
#define OVL_SD		0x100		/* stream descriptor 4, as Windows */
#define OVL_FMT		0x41		/* 2 ch, 32-bit, 48 kHz */

/* Program and start a DSP transfer stream (descriptor at BAR0 + sdoff,
 * stream tag) over the prepared buffer. Its reset not confirmed
 * (creative_ae9_sd_reset(), logged): not started, an error. */
static int xfer_stream_run(struct creative_chip *chip, unsigned int sdoff,
			   unsigned int tag, dma_addr_t bdl_dma)
{
	void __iomem *sd = chip->hda_regs + sdoff;
	int err = creative_ae9_sd_reset(chip, sdoff, SD_CTL_STREAM_RESET, 0, 50, 50,
					"DSP transfer start");

	if (err)
		return err;
	writel(tag << 20, sd + AZX_REG_SD_CTL);
	writel(OVL_BUF_BYTES, sd + AZX_REG_SD_CBL);
	writew(OVL_BDL_ENTRIES - 1, sd + AZX_REG_SD_LVI);
	writew(OVL_FMT, sd + AZX_REG_SD_FORMAT);
	writel(lower_32_bits(bdl_dma), sd + AZX_REG_SD_BDLPL);
	writel(upper_32_bits(bdl_dma), sd + AZX_REG_SD_BDLPU);
	wmb();
	writel((tag << 20) | SD_CTL_DMA_START, sd + AZX_REG_SD_CTL);
	wmb();
	return 0;
}

/*
 * Stop a transfer stream the way the HDA spec asks: clear RUN and wait
 * until it reads 0 (the engine finishes its fetch), then reset and wait
 * for SRST to read back 1 and then 0, then clear the BDL pointer. The
 * old stop used fixed 50 us pauses with no read-back; after a headphone
 * profile upload the card then wrote to memory we had already freed
 * (IOMMU page faults, 2026-11-07 12:42:34 and 12:50:17) and the DSP died.
 */
static bool xfer_stream_stop(struct creative_chip *chip, unsigned int sdoff,
			     unsigned int tag)
{
	void __iomem *sd = chip->hda_regs + sdoff;
	unsigned int i;
	u32 ctl = 0;

	writel(tag << 20, sd + AZX_REG_SD_CTL);
	for (i = 0; i < 1000; i++) {
		ctl = readl(sd + AZX_REG_SD_CTL);
		if (!(ctl & SD_CTL_DMA_START))
			break;
		udelay(10);
	}
	if (ctl & SD_CTL_DMA_START) {
		/* still fetching: leave it alone; the caller must not free
		 * its buffers (2026-11-07 14:45:14: freed under a running
		 * stream, the card wrote into them, IOMMU faults, dead DSP) */
		dev_warn(chip->dev, "transfer stream 0x%x: RUN still set after 10 ms (ctl 0x%x)\n",
			 sdoff, ctl);
		return false;
	}
	/* RUN reads 0: the buffers are safe whatever the reset's outcome
	 * (not confirmed: logged and counted there) */
	creative_ae9_sd_reset(chip, sdoff, SD_CTL_STREAM_RESET, 0, 0, 0, "DSP transfer stop");
	writel(0, sd + AZX_REG_SD_BDLPL);
	writel(0, sd + AZX_REG_SD_BDLPU);
	readl(sd + AZX_REG_SD_CTL);	/* flush the posted writes */
	return true;
}

static int dsp_overlay_xfer_once(struct creative_chip *chip, u32 *chan_out);

static int dsp_overlay_xfer(struct creative_chip *chip, u32 *chan_out)
{
	if (chip->card_gone)
		return -ENODEV;
	return dsp_overlay_xfer_once(chip, chan_out);
}

static int dsp_overlay_xfer_once(struct creative_chip *chip, u32 *chan_out)
{
	const struct firmware *fw;
	const struct ae9_dsp_image_seg *seg;
	void *buf = NULL;
	__le32 *bdl = NULL;
	dma_addr_t buf_dma = 0, bdl_dma = 0;
	unsigned int port, i, segno = 0, rl;
	u32 chan = ~0U, resp;
	bool stuck = false;	/* the transfer stream didn't stop: keep buf/bdl */
	int ret;

	ret = ae9_request_fw(chip, &fw, AE9_OVERLAY_FILE, AE9_OVERLAY_SIZE);
	if (ret) {
		dev_warn(chip->dev, "overlay: /lib/firmware/%s not available (%d), skipped; extract it with extract_overlay.py\n",
			 AE9_OVERLAY_FILE, ret);
		return ret;
	}
	if (fls_image_check(chip, fw, AE9_OVERLAY_FILE)) {
		release_firmware(fw);
		return -EINVAL;
	}
	buf = dma_alloc_coherent(chip->dev, ae9_dma_size(chip, OVL_BUF_BYTES), &buf_dma, GFP_KERNEL);
	bdl = dma_alloc_coherent(chip->dev, ae9_dma_size(chip, 16 * OVL_BDL_ENTRIES), &bdl_dma, GFP_KERNEL);
	if (!buf || !bdl) {
		ret = -ENOMEM;
		goto out;
	}
	for (i = 0; i < OVL_BDL_ENTRIES; i++) {
		dma_addr_t a = buf_dma + (dma_addr_t)i * (OVL_BUF_BYTES / OVL_BDL_ENTRIES);

		bdl[i * 4 + 0] = cpu_to_le32(lower_32_bits(a));
		bdl[i * 4 + 1] = cpu_to_le32(upper_32_bits(a));
		bdl[i * 4 + 2] = cpu_to_le32(OVL_BUF_BYTES / OVL_BDL_ENTRIES);
		bdl[i * 4 + 3] = 0;
	}

	/* ChipIO converter on tag 1, DMA channel, port (cold capture 4468-4505) */
	dsp_write(chip, WIDGET_CHIP_CTRL, VENDOR_CHIPIO_STREAM_FORMAT, OVL_FMT);
	dsp_write(chip, WIDGET_CHIP_CTRL, 0x706, 0x10);
	rl = sizeof(chan);
	ret = dspio_scp(chip, MASTERCONTROL, 0, 0x0a, SCP_GET, NULL, 0, &chan, &rl);
	dev_info(chip->dev, "overlay: alloc DMA chan ret=%d chan=0x%x\n", ret, chan);
	if (ret)
		goto unbind;
	dsp_write(chip, WIDGET_CHIP_CTRL, VENDOR_CHIPIO_PORT_ALLOC_CONFIG_SET, 0x01);
	dsp_write(chip, WIDGET_CHIP_CTRL, VENDOR_CHIPIO_PORT_ALLOC_SET, 0x10);
	port = dsp_read(chip, WIDGET_CHIP_CTRL, VENDOR_CHIPIO_PORT_ALLOC_GET, 0);
	/*
	 * 0xff now and then (2026-11-04: on both boots whose DSP mode came up
	 * with a strange router, never on the clean ones): the 8051 hadn't
	 * answered yet. 0 too (2026-11-04, 7.2.15: port 0 taken, the overlay
	 * never landed, DMA took 30-44 polls instead of 1). Every good boot
	 * and Windows read 3. Give it a moment and ask again before guessing.
	 */
	for (i = 0; (port == 0 || port > 0xf) && i < 10; i++) {
		msleep(5);
		port = dsp_read(chip, WIDGET_CHIP_CTRL, VENDOR_CHIPIO_PORT_ALLOC_GET, 0);
	}
	dev_info(chip->dev, "overlay: port read 0x%x (Windows: 3)%s\n", port,
		 i ? ((port == 0 || port > 0xf) ? ", still bad after retries" :
		      ", after a retry") : "");
	if (port == 0 || port > 0xf) {
		/* read came back as 0xff000000 once; Windows always got 3 */
		port = 3;
		dev_info(chip->dev, "overlay: implausible port, using 3\n");
	}

	for (seg = (const void *)fw->data;
	     (const u8 *)seg + sizeof(*seg) <= fw->data + fw->size && !seg_is_last(seg);
	     seg = seg_next(seg), segno++) {
		bool code = UC_RANGE(seg->chip_addr, 1);
		unsigned int rem = seg->count % 2;	/* 2 words per frame */
		unsigned int n = seg->count - rem;
		u32 a3a[2] = { port, code ? 0xffff8a00 : 0 };
		u32 a3b[2] = { (n << 16) | (((seg->chip_addr / 4) + rem) & 0xffff),
			       code ? 0x80000000 : 0 };
		u32 r = 0, v;
		unsigned int t;

		if (n * 4 > OVL_BUF_BYTES) {
			ret = -EINVAL;
			break;
		}
		memset(buf, 0, OVL_BUF_BYTES);
		memcpy(buf, &seg->data[rem], n * 4);
		wmb();

		/*
		 * GET 0x3a and 0x3b arm the DSP's DMA (afterwards its DMA
		 * registers read exactly as in Windows, channel started); then
		 * run the stream until the channel finishes. Running it before
		 * 0x3b left the channel waiting for data that had already gone.
		 */
		rl = sizeof(r);
		ret = dspio_scp(chip, MASTERCONTROL, 0, 0x3a, SCP_GET, a3a,
				sizeof(a3a), &r, &rl);
		rl = sizeof(r);
		ret |= dspio_scp(chip, MASTERCONTROL, 0, 0x3b, SCP_GET, a3b,
				 sizeof(a3b), &r, &rl);
		if (xfer_stream_run(chip, OVL_SD, 1, bdl_dma) < 0) {
			ret = -EIO;	/* not started (logged): its reset wasn't confirmed */
			break;
		}
		for (t = 0; t < 200; t++) {
			creative_dsp_chipio_read(chip, DSPDMAC_CHNLSTART_INST_OFFSET, &v);
			if (!(v & 0xfff))
				break;
			usleep_range(1000, 2000);
		}
		if (!xfer_stream_stop(chip, OVL_SD, 1)) {
			/* don't refill buf or restart a stream that won't stop */
			stuck = true;
			ret = -EIO;
			break;
		}
		/* leftover word(s) go in directly (Windows: 0x03f3a0 = 0x00800082) */
		for (i = 0; i < rem; i++)
			creative_dsp_chipio_write(chip, seg->chip_addr + 4 * i,
						  seg->data[i]);
		{
			unsigned int act = 0, f00 = 0, f04 = 0, f08 = 0;

			creative_dsp_chipio_read(chip, 0x110ff8, &act);
			creative_dsp_chipio_read(chip, 0x110f00, &f00);
			creative_dsp_chipio_read(chip, 0x110f04, &f04);
			creative_dsp_chipio_read(chip, 0x110f08, &f08);
			dev_info(chip->dev,
				 "overlay: seg%u chip 0x%06x %u words: 0x3a [%x %08x] 0x3b [%08x %08x] ret=%d, %s after %u polls (0x110ff0=0x%x ff8=0x%x f00=0x%x f04=0x%x f08=0x%x)\n",
				 segno, seg->chip_addr, seg->count, a3a[0], a3a[1],
				 a3b[0], a3b[1], ret, (v & 0xfff) ? "DMA NOT done" : "DMA done",
				 t, v, act, f00, f04, f08);
		}
	}

	dsp_write(chip, WIDGET_CHIP_CTRL, VENDOR_CHIPIO_PORT_FREE_SET, 0x10);
unbind:
	dsp_write(chip, WIDGET_CHIP_CTRL, 0x706, 0x00);
	creative_dsp_chipio_addr_invalidate();
	*chan_out = chan;
out:
	/* a stream that didn't stop could still fetch them: keep them, as
	 * hpeq_upload does (ultrareview 2, #7) */
	/* the caller's second try is still fine: xfer_stream_run resets the
	 * stream first (its one chance to free a stuck engine), and these
	 * buffers stay out of reach (never seen in 323 boots, 2026-11-15) */
	if (stuck) {
		dev_warn(chip->dev, "overlay: the transfer stream didn't stop; its buffer and BDL are kept, not freed (%d kept)\n",
			 atomic_inc_return(&chip->bdl_leaks));
		creative_ae9_health_notify(chip);
	}
	if (buf && !stuck)
		dma_free_coherent(chip->dev, ae9_dma_size(chip, OVL_BUF_BYTES), buf, buf_dma);
	if (bdl && !stuck)
		dma_free_coherent(chip->dev, ae9_dma_size(chip, 16 * OVL_BDL_ENTRIES), bdl, bdl_dma);
	release_firmware(fw);
	(void)resp;
	return ret;
}

/*
 * Headphone profile (Sound Blaster Command's headphone list): a speaker EQ
 * image for the DSP's Y memory, uploaded the way Windows does it at run
 * time (capture 2026-11-07, 00:58:52; notes 12/13): "use speaker EQ" off,
 * GET 0x80/0x3c = where the speaker EQ lives (Y word address; 0x1d5e with
 * our firmware), a converter on stream tag 2 (tag 1 is the playback),
 * a DMA channel (GET 0x0a), a port, GET 0x3a/0x3b to arm the DSP's DMA,
 * the data over stream descriptor 5, then port, converter and channel
 * free (SET 0x0a = channel). The image is Creative's (extracted from its
 * installer) or a custom one: one FLS segment of 1024 words (512 + 512) or
 * 1026 (513 + 513) at chip address 0x40000 (the start of Y memory); both
 * of the DSP's banks go over whole, 1026 words (hpeq_pack). The second
 * words of 0x3a/0x3b carry OUR channel
 * (Windows' builders, decompile FUN_00028b5c/FUN_00028cc0: 0x3a word 1 =
 * code << 31 | chan, 0x3b word 1 = code << 31 | Y memory << 30 | chan;
 * bits 4-29 there are uninitialised stack, hence Windows' 0x7fff9482).
 * Copying Windows' 0x40000002 armed channel 2, one of the playback's,
 * while ours was 4: all audio stalled until a power-off (2026-11-07).
 * The caller turns "use speaker EQ" on after.
 * Caller holds replay_mutex. A playback may be running (uploads are live,
 * fx.c): its DSP DMA channels keep going, so only our channel's bit is
 * waited on.
 *
 * Returns 0 when the image is in Y memory (read back), -EREMOTEIO when it
 * failed after GET 0x3a/0x3b armed (or may have armed) the DSP's DMA: the
 * DSP's state is unknown then, so the caller stops uploading until the
 * next bring-up. Any other error: nothing was armed, a retry is safe.
 */
#define HPEQ_SD		0x120	/* stream descriptor 5, as Windows */
#define HPEQ_TAG	2
#define HPEQ_BANK	513	/* coefficients per ear in the DSP (hpeq_pack) */
#define HPEQ_WORDS	(2 * HPEQ_BANK)	/* words sent: both banks whole */
#define HPEQ_IMG_WORDS	1024	/* Creative's images: 512 + 512 */
#define HPEQ_3B_YMEM	BIT(30)	/* 0x3b word 1: the target is Y memory */

static int dsp_dma_stop(struct creative_chip *chip, unsigned int dma_chan);

/* Every stream descriptor with RUN set (bit n = SD n; GCAP 0x6400: 4 in,
 * 6 out). Our own transfer streams count too, but none runs between uploads. */
u32 creative_ae9_streams_running(struct creative_chip *chip)
{
	u32 mask = 0;
	unsigned int n;

	if (!chip->hda_regs || chip->card_gone)
		return 0;
	for (n = 0; n < 10; n++)
		if (readl(chip->hda_regs + 0x80 + n * 0x20 + AZX_REG_SD_CTL) &
		    SD_CTL_DMA_START)
			mask |= BIT(n);
	return mask;
}

/*
 * After a failed upload that got as far as GET 0x3a/0x3b: the channel
 * may sit armed on our port. Freeing it like that left an armed DSP DMA
 * channel behind (note 54; Kaiba 2026-11-08: the next uploads didn't land
 * and the DSP's output stayed chopped until a power-off). Stop it first.
 */
static bool hpeq_chnlstart(struct creative_chip *chip, u32 *v)
{
	unsigned int k;

	for (k = 0; k < 2; k++) {
		*v = ~0U;
		if (creative_dsp_chipio_read(chip, DSPDMAC_CHNLSTART_INST_OFFSET, v) >= 0 &&
		    !(*v & ~0xfffU))
			return true;	/* a valid read: bits 0-11 only */
	}
	return false;
}

/* Returns true when the channel is off (safe to free with its port), false
 * when it may still be armed: then both stay allocated until the next
 * bring-up (note 54: a leak beats a live channel on a reused port). */
static bool hpeq_disarm(struct creative_chip *chip, unsigned int chan)
{
	u32 v, after;

	if (!hpeq_chnlstart(chip, &v)) {
		dev_warn(chip->dev, "headphone profile: DSP channel %u state unreadable; keeping it allocated\n",
			 chan);
		return false;
	}
	if (!(v & BIT(chan)))
		return true;
	dsp_dma_stop(chip, chan);
	usleep_range(1000, 1500);
	if (!hpeq_chnlstart(chip, &after) || (after & BIT(chan))) {
		dev_warn(chip->dev, "headphone profile: DSP DMA channel %u won't stop (CHNLSTART 0x%x -> 0x%x); keeping it allocated\n",
			 chan, v, after);
		return false;
	}
	dev_warn(chip->dev, "headphone profile: stopped DSP DMA channel %u (CHNLSTART 0x%x -> 0x%x)\n",
		 chan, v, after);
	return true;
}

/*
 * The port answer is a bit mask of the ports handed out. Every upload
 * that read back right got two neighbouring ports: 0x300 (3xHelix), 0x30
 * (Kaiba), 0x3 (the boot overlay, Windows too). Both single-port
 * answers (0x10, 0x1; Kaiba 2026-11-08) never landed.
 */
static bool hpeq_port_ok(unsigned int port)
{
	return port && port != ~0U && hweight32(port) == 2 && (port & (port >> 1));
}

/*
 * The DSP's FIR reads each ear as a 513-word bank: left at the speaker EQ
 * address, right 0x201 words after it (Kyrandar, from the DSP firmware:
 * constructor stride 0x201, coefficient ring 513 at the FIR kernel; banks
 * read back on an AE-7, 2026-12-22; a 1026-word upload read back whole and
 * a measurement after the FIR fits 513 taps per ear, his AE-7,
 * 2026-12-28). The AE-9, AE-7 and AE-5 run the same DSP image, speaker EQ
 * at Y 0x1d5e on all three. Both banks go over whole, 1026 words:
 *
 * - Creative's images (and ae-hp-profile's) hold 512 + 512 words, linear
 *   phase around word 256: tap k = tap 512 - k for k = 1..511 in all 35 of
 *   Creative's, so the 513th tap each image leaves out is the partner of
 *   tap 0, i.e. tap 0 again. Left = L0..L511 + L0, right = R0..R511 + R0.
 *   Windows sends the 1024 words as they are (0x3b = 0x04001d5e): the
 *   left bank then takes the right's first word as its tap 512 and the
 *   right bank starts one word in (the right ear one sample early). Until
 *   0.15.2 the driver sent left = L0..L511 + L0, right = R0..R510 in 1024
 *   words, and the right's last two taps kept what the DSP had there.
 * - Images of 513 + 513 words are each bank as it is (custom profiles
 *   with all 513 taps, any phase), sent unchanged.
 */
static void hpeq_pack(__le32 *dst, const __le32 *img, unsigned int words)
{
	if (words == HPEQ_WORDS) {
		memcpy(dst, img, HPEQ_WORDS * 4);
		return;
	}
	memcpy(dst, img, 512 * 4);
	dst[512] = img[0];
	memcpy(dst + HPEQ_BANK, img + 512, 512 * 4);
	dst[HPEQ_BANK + 512] = img[512];
}

/*
 * A headphone profile image: one FLS segment at the start of Y memory
 * (chip 0x40000) of 1024 words (512 + 512) or 1026 (513 + 513), then the
 * end marker and nothing else. Returns its word count, 0 when it isn't
 * one. Told apart by the segment's count only, never by the file's name.
 * fls_image_check() has checked the segment chain.
 */
static unsigned int hpeq_image_words(const struct firmware *fw)
{
	const struct ae9_dsp_image_seg *seg = (const void *)fw->data;

	if (fw->size < sizeof(*seg) || seg->magic != FLS_MAGIC || seg->chip_addr != 0x40000 ||
	    (seg->count != HPEQ_IMG_WORDS && seg->count != HPEQ_WORDS) ||
	    fw->size != 2 * sizeof(*seg) + 4 * (size_t)seg->count)
		return 0;
	return seg->count;
}

/* Words checked after an upload. Word 0 was left out because Apple
 * Earphone's read 0 on two cards; that was the cut-short transfer (note
 * 60): with the fixed end check it reads right (2026-11-08), so it's back.
 * 512 and 513: the ends of the two banks; 1023-1025: the right bank's
 * last three taps (1024 and 1025 weren't written before 0.15.2). */
static const u16 hpeq_check_words[] = {
	0, 1, 147, 293, 439, 512, 513, 585, 731, 877, 1023, 1024, 1025
};

int creative_dsp_hpeq_upload(struct creative_chip *chip, const char *name)
{
	const struct firmware *fw;
	const struct ae9_dsp_image_seg *seg;
	void *buf = NULL;
	__le32 *bdl = NULL;
	dma_addr_t buf_dma = 0, bdl_dma = 0;
	u32 addr = ~0U, chan = ~0U, r, v = 0, v0 = 0, a3a[2], a3b[2], zero = 0, busy = ~0U;
	bool stopped = true;
	unsigned int to0, bad = 0;
	u32 yfirst = 0, ylast = 0, port2 = ~0U;
	unsigned int port, rl, i, t, seen, match = 0, unread = 0;
	bool rb_bad = false, leak = false;
	u32 lpib = 0, matched = 0;
	unsigned int run_ms = 0, late0 = chip->rirb_late;
	u32 live = creative_ae9_streams_running(chip);	/* for the result line */
	unsigned int img_words;
	int ret;

	BUILD_BUG_ON(HPEQ_WORDS * 4 > OVL_BUF_BYTES);
	BUILD_BUG_ON(ARRAY_SIZE(hpeq_check_words) > 16);	/* matched, printed as 0x%04x */
	if (!chip->dsp_done || chip->card_gone)
		return -ENODEV;
	to0 = chip->corb_timeouts;
	ret = request_firmware(&fw, name, chip->dev);
	if (ret) {
		dev_warn(chip->dev, "headphone profile: /lib/firmware/%s not available (%d); %s\n",
			 name, ret, strstr(name, "/custom") ?
			 "make one with ae9-hp-profile" :
			 "extract the profiles with ae9-get-firmware");
		return ret;
	}
	seg = (const void *)fw->data;
	img_words = fls_image_check(chip, fw, name) ? 0 : hpeq_image_words(fw);
	if (!img_words) {
		dev_err(chip->dev, "headphone profile %s: unexpected image (chip 0x%x, %u words, %zu bytes; a profile is one segment of 1024 or 1026 words at 0x40000)\n",
			name, fw->size >= sizeof(*seg) ? seg->chip_addr : 0,
			fw->size >= sizeof(*seg) ? seg->count : 0, fw->size);
		ret = -EINVAL;
		goto out;
	}
	buf = dma_alloc_coherent(chip->dev, ae9_dma_size(chip, OVL_BUF_BYTES), &buf_dma, GFP_KERNEL);
	bdl = dma_alloc_coherent(chip->dev, ae9_dma_size(chip, 16 * OVL_BDL_ENTRIES), &bdl_dma, GFP_KERNEL);
	if (!buf || !bdl) {
		ret = -ENOMEM;
		goto out;
	}
	for (i = 0; i < OVL_BDL_ENTRIES; i++) {
		dma_addr_t a = buf_dma + (dma_addr_t)i * (OVL_BUF_BYTES / OVL_BDL_ENTRIES);

		bdl[i * 4 + 0] = cpu_to_le32(lower_32_bits(a));
		bdl[i * 4 + 1] = cpu_to_le32(upper_32_bits(a));
		bdl[i * 4 + 2] = cpu_to_le32(OVL_BUF_BYTES / OVL_BDL_ENTRIES);
		bdl[i * 4 + 3] = 0;
	}
	memset(buf, 0, OVL_BUF_BYTES);
	hpeq_pack(buf, (const __le32 *)seg->data, img_words);
	wmb();

	/* use speaker EQ: off, from src 0x20 as Windows (all 4 uploads) */
	dspio_scp(chip, 0x96, 0x20, 0x1f, SCP_SET, &zero, sizeof(zero), NULL, NULL);
	/*
	 * Ask twice; both answers must agree and be a real address. Once the
	 * DSP answered 0 with a correct header (2026-11-07, 12:29:41; every
	 * good answer before was 0x1d5e): 1024 words went over the start of
	 * Y memory and the DSP stopped answering until a power-off.
	 */
	ret = scp_get_u32(chip, MASTERCONTROL, 0x3c, &addr);
	if (!ret) {
		u32 again = ~0U;

		ret = scp_get_u32(chip, MASTERCONTROL, 0x3c, &again);
		if (!ret && again != addr) {
			dev_err(chip->dev, "headphone profile: speaker EQ address answers differ (0x%x, 0x%x)\n",
				addr, again);
			ret = -EIO;
		}
	}
	if (ret || addr == 0 || addr > 0x10000 - HPEQ_WORDS) {
		dev_err(chip->dev, "headphone profile: speaker EQ address query failed (ret %d, 0x%x); not uploading\n",
			ret, addr);
		ret = ret ?: -EIO;
		goto out;
	}
	dsp_write(chip, WIDGET_CHIP_CTRL, VENDOR_CHIPIO_STREAM_FORMAT, OVL_FMT);
	dsp_write(chip, WIDGET_CHIP_CTRL, 0x706, HPEQ_TAG << 4);
	/*
	 * The DSP channels already running (the playback's). Once GET 0x0a
	 * "gave" channel 0, the playback's own, because its data word read
	 * as 0 (2026-11-07 14:45:14): the profile went into the playback's
	 * channel and the DSP died. A data word of 0 can't be caught by its
	 * value, so check it against what the card says is busy.
	 */
	if (!hpeq_chnlstart(chip, &busy)) {
		/* can't tell which channels are the playback's (review B9) */
		dev_err(chip->dev, "headphone profile: DSP channel state unreadable (0x%x); not uploading\n",
			busy);
		ret = -EIO;
		goto unbind;
	}
	ret = scp_get_u32(chip, MASTERCONTROL, 0x0a, &chan);
	if (!ret && chan <= 7 && (busy & BIT(chan))) {
		/* not ours to free: whatever we really got stays allocated
		 * until the next bring-up (a leak beats freeing the playback's) */
		chip->hp_leaks++;
		dev_err(chip->dev, "headphone profile: DSP gave channel %u, which is busy (0x%x); not uploading (%u channel(s) lost so far)\n",
			chan, busy, chip->hp_leaks);
		ret = -EBUSY;
		goto unbind;
	}
	if (ret || chan > 7) {
		/* the DSP may have handed one out that we never saw: it stays
		 * allocated until the next bring-up (the DSP has 8) */
		chip->hp_leaks++;
		dev_err(chip->dev, "headphone profile: no DSP DMA channel (ret %d, 0x%x; %u channel(s) lost so far)\n",
			ret, chan, chip->hp_leaks);
		ret = ret ?: -EBUSY;
		goto unbind;
	}
	dsp_write(chip, WIDGET_CHIP_CTRL, VENDOR_CHIPIO_PORT_ALLOC_CONFIG_SET, 0x01);
	dsp_write(chip, WIDGET_CHIP_CTRL, VENDOR_CHIPIO_PORT_ALLOC_SET, 0x10);
	port = dsp_read(chip, WIDGET_CHIP_CTRL, VENDOR_CHIPIO_PORT_ALLOC_GET, 0);
	for (i = 0; (port == 0 || port == ~0U) && i < 10; i++) {
		msleep(5);
		port = dsp_read(chip, WIDGET_CHIP_CTRL, VENDOR_CHIPIO_PORT_ALLOC_GET, 0);
	}
	/* twice, and the two must agree: one bad read here sends the DMA to
	 * the wrong port */
	if (hpeq_port_ok(port))
		port2 = dsp_read(chip, WIDGET_CHIP_CTRL, VENDOR_CHIPIO_PORT_ALLOC_GET, 0);
	if (!hpeq_port_ok(port) || port2 != port) {
		dev_err(chip->dev, "headphone profile: ChipIO port 0x%x (again 0x%x) isn't a port pair; not uploading\n",
			port, port2);
		dsp_write(chip, WIDGET_CHIP_CTRL, VENDOR_CHIPIO_PORT_FREE_SET, 0x10);
		ret = -EBUSY;
		goto free_chan;
	}
	a3a[0] = port;
	a3a[1] = chan & 0xf;
	a3b[0] = (HPEQ_WORDS << 16) | (addr & 0xffff);
	a3b[1] = HPEQ_3B_YMEM | (chan & 0xf);
	/*
	 * GET 0x3a and 0x3b arm the DSP's DMA. Both must be answered before
	 * the data goes out. The first builds sent anyway (an empty 0x3a
	 * header left later GETs one reply behind, which the busy-aware reader now
	 * handles), but with the 0x3b reply lost while the command ring was
	 * choking, sending anyway ended in the card's DMA reading unmapped
	 * memory (IOMMU page fault) and a dead DSP (2026-11-07, 12:42:34).
	 */
	rl = sizeof(r);
	ret = dspio_scp(chip, MASTERCONTROL, 0, 0x3a, SCP_GET, a3a, sizeof(a3a), &r, &rl);
	if (!ret) {
		rl = sizeof(r);
		ret = dspio_scp(chip, MASTERCONTROL, 0, 0x3b, SCP_GET, a3b, sizeof(a3b), &r, &rl);
	}
	if (ret) {
		/* the DSP may have taken 0x3a and/or 0x3b anyway (note 54:
		 * it did, only the reply was lost) */
		dev_warn(chip->dev, "headphone profile: the DSP didn't confirm the transfer (0x3a/0x3b, %d; chan %u, port 0x%x); not sending\n",
			 ret, chan, port);
		leak = !hpeq_disarm(chip, chan);
		ret = -EREMOTEIO;
		goto free_port;
	}
	/*
	 * Windows reads the channel's DMA state back before RUN, and the
	 * channel's start bit was already on in all 4 of its uploads (0x3,
	 * 0xf, 0x3, 0x7; notes 20/25). If it isn't, the DSP didn't take the
	 * 0x3a/0x3b setup: don't start a transfer into nothing.
	 */
	if (!hpeq_chnlstart(chip, &v) || !(v & BIT(chan))) {
		dev_warn(chip->dev, "headphone profile: DSP channel %u not armed (0x%x, port 0x%x); not sending\n",
			 chan, v, port);
		leak = !hpeq_disarm(chip, chan);
		ret = -EREMOTEIO;
		goto free_port;
	}
	/* our transfer stream must be idle (no PCM uses SD5 today; Windows
	 * takes the lowest free output SD) */
	if (readl(chip->hda_regs + HPEQ_SD + AZX_REG_SD_CTL) & SD_CTL_DMA_START) {
		dev_warn(chip->dev, "headphone profile: stream descriptor 0x%x already running; not sending\n",
			 HPEQ_SD);
		leak = !hpeq_disarm(chip, chan);
		ret = -EBUSY;
		goto free_port;
	}
	if (xfer_stream_run(chip, HPEQ_SD, HPEQ_TAG, bdl_dma) < 0) {
		/* not started (logged): its reset wasn't confirmed */
		leak = !hpeq_disarm(chip, chan);
		ret = -EBUSY;
		goto free_port;
	}
	/*
	 * Wait for our channel's start bit to come on, then to go off. 4 KB
	 * at the stream's rate takes ~11 ms; Windows saw the bit on at its
	 * first read and off 13 ms later (0x7 -> 0x3). The first build
	 * stopped as soon as the bit read off, i.e. before the DSP had taken
	 * the channel: the transfer was cut and the DSP's DMA stalled (all
	 * audio silent until a power-off, 2026-11-07).
	 */
	/*
	 * Only VALID reads count (the register uses bits 0-11; 0x9000f
	 * after a verb timeout was taken as "done" after 2 polls, the
	 * stream was stopped mid-transfer and a half-written EQ went on:
	 * right channel silent, left metallic, 2026-11-07 14:51:11).
	 * Windows always saw the bit on for 5-9 polls (~12 ms).
	 */
	/*
	 * A read only counts if the channels busy before the upload are still
	 * set: a glitched read of 0 (they happen, note 58) took "our bit off"
	 * for the end of the transfer and the stream was stopped after ~4 ms
	 * of the ~11 the 4 KB need (Kaiba: HD 280 Pro 3 of 3, 3xHelix: P5,
	 * ATH-M50; note 60). Done = our bit off in 2 valid reads in a row,
	 * at least 11 ms after RUN, and the stream past the whole buffer.
	 */
	seen = 0;
	{
		u32 others = busy & ~BIT(chan);
		ktime_t t_run = ktime_get();
		unsigned int off = 0;

		for (t = 0; t < 300; t++) {
			if (creative_dsp_chipio_read(chip, DSPDMAC_CHNLSTART_INST_OFFSET, &v) < 0 ||
			    (v & ~0xfffU) || (v & others) != others) {
				bad++;
				usleep_range(500, 1000);
				continue;
			}
			if (t == 0)
				v0 = v;
			if (v & BIT(chan)) {
				seen++;
				off = 0;
			} else if (seen >= 3 && ++off >= 2 &&
				   ktime_ms_delta(ktime_get(), t_run) >= 11 &&
				   readl(chip->hda_regs + HPEQ_SD + AZX_REG_SD_LPIB) >= HPEQ_WORDS * 4) {
				break;
			}
			usleep_range(500, 1000);
		}
		lpib = readl(chip->hda_regs + HPEQ_SD + AZX_REG_SD_LPIB);
		run_ms = ktime_ms_delta(ktime_get(), t_run);
	}
	stopped = xfer_stream_stop(chip, HPEQ_SD, HPEQ_TAG);
	if (seen < 3 || (v & BIT(chan)) || (v & ~0xfffU))
		ret = -ETIMEDOUT;
	/* any verb timeout during the upload: don't trust it, keep the EQ off */
	if (!ret && chip->corb_timeouts != to0) {
		dev_warn(chip->dev, "headphone profile: %u verb timeout(s) during the upload; not using it\n",
			 chip->corb_timeouts - to0);
		ret = -EIO;
	}
	if (ret)
		leak = !hpeq_disarm(chip, chan);
	/*
	 * Read words back from Y memory (chip address = Y base + 4 * word).
	 * "done" with the wrong data in place happened 5 times in one session
	 * (Kaiba, 2026-11-08: all 0, the previous profile's last word, a
	 * single-port upload) and the EQ went on anyway. Every checked word
	 * must match; a word that won't read is tried once more.
	 */
	if (!ret) {
		creative_dsp_chipio_read(chip, 0x40000 + 4 * addr, &yfirst);
		for (i = 0; i < ARRAY_SIZE(hpeq_check_words); i++) {
			unsigned int w = hpeq_check_words[i], k;
			u32 want = le32_to_cpu(((__le32 *)buf)[w]), got = ~want;
			bool ok = false, wrong = false;

			/* two tries; one good read that differs = wrong (B5) */
			for (k = 0; k < 2 && !ok; k++) {
				got = ~want;
				if (creative_dsp_chipio_read(chip, 0x40000 + 4 * (addr + w), &got) < 0)
					continue;
				if (got == want)
					ok = true;
				else
					wrong = true;
			}
			if (ok) {
				match++;
				matched |= BIT(i);
			}
			else if (!wrong)
				unread++;
			if (w == HPEQ_WORDS - 1)
				ylast = got;
		}
		dev_info(chip->dev, "headphone profile: Y read-back %u/%zu words match%s (first 0x%08x, image 0x%08x; last 0x%08x, image 0x%08x)%s\n",
			 match, ARRAY_SIZE(hpeq_check_words),
			 unread ? " (some unreadable)" : "",
			 yfirst, le32_to_cpu(((__le32 *)buf)[0]),
			 ylast, le32_to_cpu(((__le32 *)buf)[HPEQ_WORDS - 1]),
			 bad ? " (some status reads were bad)" : "");
		rb_bad = match != ARRAY_SIZE(hpeq_check_words);
		if (rb_bad) {
			/* a cut transfer can leave the channel waiting for the
			 * rest: stop it before it's freed (note 60) */
			leak = !hpeq_disarm(chip, chan);
			dev_warn(chip->dev, "headphone profile: words matched 0x%04x (bit n = check word n), stream at %u of %u bytes\n",
				 matched, lpib, HPEQ_WORDS * 4);
		}
		if (rb_bad)
			ret = unread == ARRAY_SIZE(hpeq_check_words) - match ?
			      -EIO : -EREMOTEIO;
	} else {
		ret = -EREMOTEIO;
	}
	/* "still running" only when the last valid read had our bit on; the
	 * extra fields pin down cut or stalled transfers (notes 60/61) */
	dev_info(chip->dev, "headphone profile %s: %u words to Y 0x%x (from %u), chan %u, port 0x%x, %s after %u polls (first 0x%x, last 0x%x, channel on for %u; busy 0x%x, %u bad reads, %u verb timeout(s), stream at %u bytes after %u ms; streams running 0x%x, %u late RIRB entries)\n",
		 name, HPEQ_WORDS, addr, img_words, chan, port,
		 !ret ? "done" : rb_bad ? "FAILED (read-back differs)" :
		 (v & BIT(chan)) ? "FAILED (still running)" :
		 seen ? "FAILED (channel seen, end not confirmed)" :
		 "FAILED (channel never started)",
		 t, v0, v, seen, busy, bad, chip->corb_timeouts - to0, lpib, run_ms,
		 live, chip->rirb_late - late0);
free_port:
	if (!leak)
		dsp_write(chip, WIDGET_CHIP_CTRL, VENDOR_CHIPIO_PORT_FREE_SET, 0x10);
free_chan:
	dsp_write(chip, WIDGET_CHIP_CTRL, 0x706, 0x00);
	if (!leak) {
		scp_set_u32(chip, MASTERCONTROL, 0x0a, chan);	/* free the channel */
	} else {
		chip->hp_leaks++;
		dev_warn(chip->dev, "headphone profile: DSP channel %u and port 0x%x left allocated (%u lost so far)\n",
			 chan, port, chip->hp_leaks);
	}
	goto inval;
unbind:
	dsp_write(chip, WIDGET_CHIP_CTRL, 0x706, 0x00);
inval:
	creative_dsp_chipio_addr_invalidate();
out:
	if (!stopped) {
		/* the card may still read/write them: never free (small leak) */
		dev_err(chip->dev, "headphone profile: transfer stream didn't stop; keeping its buffers\n");
		/* armed and possibly still moving: not a "retry is safe" case (B3) */
		ret = -EREMOTEIO;
	} else {
		if (buf)
			dma_free_coherent(chip->dev, ae9_dma_size(chip, OVL_BUF_BYTES), buf, buf_dma);
		if (bdl)
			dma_free_coherent(chip->dev, ae9_dma_size(chip, 16 * OVL_BDL_ENTRIES), bdl, bdl_dma);
	}
	release_firmware(fw);
	return ret;
}

/*
 * Did the overlay land? Word 5 of its jump table at 0x3f3a0 reads
 * 0x04000086 once it has (see creative_ae9_dsp_health). ChipIO reads can
 * come back wrong now and then, so two reads must agree; a few tries.
 */
#define OVL_CHECK_ADDR	0x3f3b4
#define OVL_CHECK_WANT	0x04000086

static bool dsp_overlay_landed(struct creative_chip *chip, u32 *got)
{
	u32 a, b = 0;
	unsigned int i;

	creative_dsp_chipio_addr_invalidate();
	for (i = 0; i < 4; i++) {
		if (creative_dsp_chipio_read(chip, OVL_CHECK_ADDR, &a) < 0 ||
		    creative_dsp_chipio_read(chip, OVL_CHECK_ADDR, &b) < 0)
			continue;
		if (a == b)
			break;
	}
	creative_dsp_chipio_addr_invalidate();
	*got = b;
	return b == OVL_CHECK_WANT;
}

/*
 * MASTERCONTROL boot handshake, run by Windows straight after starting the
 * freshly downloaded firmware (capture seq 4576-5163, see
 * WINDOWS-CAPTURE-ANALYSIS.md). The overlay transfer Windows does between
 * the DMA channel alloc and free (GET 0x3a/0x3b) is reproduced with the
 * image extract_overlay.py takes from CtxHda.sys (its payload isn't in the
 * capture).
 */
int creative_dsp_boot_handshake(struct creative_chip *chip)
{
	static const struct { u8 req; u32 val; } states[] = {
		{ 0x0c, 3 }, { 0x0c, 4 }, { 0x0c, 5 }, { 0x0c, 0 },
	};
	unsigned int i, tries;
	unsigned long t0;
	int ret, err = 0;
	u32 v, chan;

	for (i = 0; i < ARRAY_SIZE(states); i++) {
		if (chip->card_gone)
			return -ENODEV;
		if (i == 1) {
			/* Between states 3 and 4: DMA channel alloc, overlay
			 * transfer, channel free, then 0x0b = 1, as Windows
			 * does.
			 */
			u32 chk = 0;
			bool landed;

			chan = ~0U;
			ret = dsp_overlay_xfer(chip, &chan);
			landed = dsp_overlay_landed(chip, &chk);
			if (!landed) {
				/* free the channel, then go again */
				dev_warn(chip->dev,
					 "overlay: didn't land (ret=%d, check word 0x%08x), sending it again\n",
					 ret, chk);
				if (chan != ~0U)
					scp_set_u32(chip, MASTERCONTROL, 0x0a, chan);
				chan = ~0U;
				ret = dsp_overlay_xfer(chip, &chan);
				landed = dsp_overlay_landed(chip, &chk);
				dev_info(chip->dev, "overlay: second try ret=%d, %s (check word 0x%08x)\n",
					 ret, landed ? "landed" : "STILL NOT landed", chk);
			}
			/* an SCP error with the data in place still counts */
			chip->overlay_sent = ret == 0 || landed;
			if (ret && chan == ~0U) {
				ret = scp_get_u32(chip, MASTERCONTROL, 0x0a, &chan);
				dev_info(chip->dev,
					 "boot handshake: alloc DMA chan ret=%d chan=0x%x\n",
					 ret, chan);
			}
			if (chan != ~0U)
				scp_set_u32(chip, MASTERCONTROL, 0x0a, chan);
			ret = scp_set_u32(chip, MASTERCONTROL, 0x0b, 1);
			dev_info(chip->dev, "boot handshake: 0x0b=1 ret=%d\n", ret);
		}

		ret = scp_set_u32(chip, MASTERCONTROL, states[i].req,
				  states[i].val);
		v = ~0U;
		t0 = jiffies;
		/* Each unanswered GET already waits up to 1s in dspio_scp(). */
		for (tries = 0; tries < 10; tries++) {
			if (scp_get_u32(chip, MASTERCONTROL, states[i].req,
					&v) == 0 && v == states[i].val)
				break;
			/* with a retry to come: Windows' 2 s per state
			 * (FUN_00029230), not ~11 s */
			if (i == 0 && dsp_fail_fast(chip) &&
			    time_after(jiffies, t0 + msecs_to_jiffies(2000)))
				break;
			/* Windows polls each state adaptively: a GET that
			 * disagrees, another 105-113 ms later. On the AE-9 the
			 * first GET after state 3 reads 1, the next 3 (15 of
			 * 15 AE-9 captures); on the AE-5 Plus that held in 1 of
			 * 3 cold / warm starts (the others read 0 first), and
			 * states 5 and 0 once lagged one poll each (deep dive
			 * A). Ours: 105 ms after state 3, 20 ms after the
			 * others, 10 tries: enough on both */
			msleep(i == 0 ? 105 : 20);
		}
		dev_info(chip->dev,
			 "boot handshake: 0x%02x=%u set ret=%d, DSP reports 0x%x after %u polls%s\n",
			 states[i].req, states[i].val, ret, v, tries,
			 v == states[i].val ? "" : " (NO MATCH)");
		if (v != states[i].val) {
			err = -ETIMEDOUT;
			/* a retry (soft or the whole bring-up) comes next:
			 * don't sit out every remaining timeout */
			if (dsp_fail_fast(chip) && i == 0)
				return err;
		}
	}
	return err;
}

/* ------------------------------------------------------------------ */
/* DSP DMA register layer (all via ChipIO)				  */
/* ------------------------------------------------------------------ */
static unsigned int dsp_chip_to_dsp_addx(unsigned int chip_addx,
					 bool *code, bool *yram)
{
	*code = *yram = false;
	if (UC_RANGE(chip_addx, 1)) {
		*code = true;
		return UC_OFF(chip_addx);
	} else if (X_RANGE_ALL(chip_addx, 1)) {
		return X_OFF(chip_addx);
	} else if (Y_RANGE_ALL(chip_addx, 1)) {
		*yram = true;
		return Y_OFF(chip_addx);
	}
	return INVALID_CHIP_ADDX;
}

/*
 * The DSP DMA channel's start bit: 1 running, 0 idle, -EIO the ChipIO read
 * failed (counted: dsp_dma_unread, debugfs state). A failed read is not
 * "idle" (review s3boun3t 2026-12-01, #3): the firmware download took it
 * for a finished chunk. Nor is an all-ones value "running": it is what a
 * read whose answer never came leaves (chipio_read_data() returns 0 with
 * dsp_read()'s ~0 then), so it counts as a failed read too, as the DSP
 * word status and the router chip's XRAM reads take all-ones (0.14.1).
 * The check after a chunk's start took it for a channel that started.
 */
static int dsp_dma_state(struct creative_chip *chip, unsigned int dma_chan)
{
	unsigned int reg = 0;
	int err = creative_dsp_chipio_read(chip, DSPDMAC_CHNLSTART_INST_OFFSET, &reg);

	if (err < 0 || reg == ~0U) {
		chip->dsp_dma_unread++;
		return -EIO;
	}
	return (reg & (1 << (DSPDMAC_CHNLSTART_EN_LOBIT + dma_chan))) != 0;
}

/* Read the channel's state again 1 ms later, to confirm a first read. */
static int dsp_dma_state_again(struct creative_chip *chip, unsigned int dma_chan)
{
	usleep_range(1000, 1500);
	return dsp_dma_state(chip, dma_chan);
}

/*
 * Wait (up to 2 s) for a firmware chunk's DSP DMA channel to go idle. A
 * single "idle" read can be wrong while the chunk is still running (seen
 * on resume: the loop stopped after 21 ms and the next read said busy), so
 * only trust "idle" when a second read 1 ms later agrees. A failed read is
 * neither: the wait goes on. -ENODEV for a card off the bus, else 0 (the
 * check after the stream's stop decides: dsp_dma_chunk_done()).
 */
static int dsp_dma_wait_idle(struct creative_chip *chip, unsigned int dma_chan,
			     unsigned int chip_addx)
{
	unsigned long timeout = jiffies + msecs_to_jiffies(2000);
	unsigned int flicker = 0, unread = 0;
	int st;

	do {
		if (creative_ae9_gone(chip, "firmware chunk"))
			return -ENODEV;
		st = dsp_dma_state(chip, dma_chan);
		if (!st) {
			st = dsp_dma_state_again(chip, dma_chan);
			if (!st)
				break;
			if (st > 0)
				flicker++;
		}
		if (st < 0)
			unread++;
		msleep(20);
	} while (time_before(jiffies, timeout));
	if (flicker)
		dev_info(chip->dev,
			 "dspxfr: chunk addx=0x%x: %u idle read(s) not confirmed, kept waiting\n",
			 chip_addx, flicker);
	if (unread)
		dev_warn(chip->dev,
			 "dspxfr: chunk addx=0x%x: %u DSP DMA status read(s) failed, kept waiting\n",
			 chip_addx, unread);
	return 0;
}

/*
 * After a chunk's stream stopped: did the DSP finish it? 0 = idle at the
 * first read, or at a second one 1 ms later; -ETIMEDOUT = running at both
 * (a partial firmware image); -EIO = not known (a failed read and no idle
 * one after it). Either error fails the load, and the bring-up starts over.
 */
static int dsp_dma_chunk_done(struct creative_chip *chip, unsigned int dma_chan)
{
	int st = dsp_dma_state(chip, dma_chan), again;

	if (!st)
		return 0;
	again = dsp_dma_state_again(chip, dma_chan);
	if (!again)
		return 0;
	return st > 0 && again > 0 ? -ETIMEDOUT : -EIO;
}

static int dsp_dma_setup_common(struct creative_chip *chip,
				unsigned int chip_addx, unsigned int dma_chan,
				unsigned int port_map_mask)
{
	unsigned int chnl_prop, active, dsp_addx;
	bool code, yram;
	int status;

	if (dma_chan >= DSPDMAC_DMA_CFG_CHANNEL_COUNT)
		return -EINVAL;
	status = dsp_dma_state(chip, dma_chan);	/* running, or not known */
	if (status)
		return status < 0 ? status : -EBUSY;
	dsp_addx = dsp_chip_to_dsp_addx(chip_addx, &code, &yram);
	if (dsp_addx == INVALID_CHIP_ADDX)
		return -ENXIO;

	chnl_prop = DSPDMAC_CHNLPROP_AC_MASK;
	active = 0;
	if (!code)
		chnl_prop &= ~(1 << (DSPDMAC_CHNLPROP_MSPCE_LOBIT + dma_chan));
	else
		chnl_prop |=  (1 << (DSPDMAC_CHNLPROP_MSPCE_LOBIT + dma_chan));
	chnl_prop &= ~(1 << (DSPDMAC_CHNLPROP_DCON_LOBIT + dma_chan));
	status = creative_dsp_chipio_write(chip, DSPDMAC_CHNLPROP_INST_OFFSET,
					   chnl_prop);
	if (status < 0)
		return status;

	active &= (~(1 << (DSPDMAC_ACTIVE_AAR_LOBIT + dma_chan))) &
		  DSPDMAC_ACTIVE_AAR_MASK;
	status = creative_dsp_chipio_write(chip, DSPDMAC_ACTIVE_INST_OFFSET,
					   active);
	if (status < 0)
		return status;
	status = creative_dsp_chipio_write(chip,
			DSPDMAC_AUDCHSEL_INST_OFFSET(dma_chan), port_map_mask);
	if (status < 0)
		return status;
	return creative_dsp_chipio_write(chip,
			DSPDMAC_IRQCNT_INST_OFFSET(dma_chan),
			DSPDMAC_IRQCNT_BICNT_MASK | DSPDMAC_IRQCNT_CICNT_MASK);
}

static int dsp_dma_setup(struct creative_chip *chip, unsigned int chip_addx,
			 unsigned int count, unsigned int dma_chan)
{
	bool code, yram;
	unsigned int dsp_addx, addr_field, incr_field = 0, dma_cfg, adr_ofs;
	unsigned int base_cnt, cur_cnt, xfr_cnt;
	const unsigned int max_dma_count = 1 <<
		(DSPDMAC_XFRCNT_BCNT_HIBIT - DSPDMAC_XFRCNT_BCNT_LOBIT + 1);
	int status;

	if (count > max_dma_count)
		return -EINVAL;
	dsp_addx = dsp_chip_to_dsp_addx(chip_addx, &code, &yram);
	if (dsp_addx == INVALID_CHIP_ADDX)
		return -ENXIO;

	addr_field = dsp_addx << DSPDMAC_DMACFG_DBADR_LOBIT;
	if (!code) {
		addr_field <<= 1;
		if (yram)
			addr_field |= (1 << DSPDMAC_DMACFG_DBADR_LOBIT);
		incr_field = (1 << DSPDMAC_DMACFG_AINCR_LOBIT);
	}
	dma_cfg = addr_field + incr_field;
	status = creative_dsp_chipio_write(chip,
			DSPDMAC_DMACFG_INST_OFFSET(dma_chan), dma_cfg);
	if (status < 0)
		return status;

	adr_ofs = (count - 1) << (DSPDMAC_DSPADROFS_BOFS_LOBIT + (code ? 0 : 1));
	status = creative_dsp_chipio_write(chip,
			DSPDMAC_DSPADROFS_INST_OFFSET(dma_chan), adr_ofs);
	if (status < 0)
		return status;

	base_cnt = (count - 1) << DSPDMAC_XFRCNT_BCNT_LOBIT;
	cur_cnt  = (count - 1) << DSPDMAC_XFRCNT_CCNT_LOBIT;
	xfr_cnt = base_cnt | cur_cnt;
	return creative_dsp_chipio_write(chip,
			DSPDMAC_XFRCNT_INST_OFFSET(dma_chan), xfr_cnt);
}

static int dsp_dma_start(struct creative_chip *chip, unsigned int dma_chan)
{
	return creative_dsp_chipio_write(chip, DSPDMAC_CHNLSTART_INST_OFFSET,
			1 << (dma_chan + DSPDMAC_CHNLSTART_EN_LOBIT));
}

static int dsp_dma_stop(struct creative_chip *chip, unsigned int dma_chan)
{
	return creative_dsp_chipio_write(chip, DSPDMAC_CHNLSTART_INST_OFFSET,
			1 << (dma_chan + DSPDMAC_CHNLSTART_DIS_LOBIT));
}

/*
 * DBGCNTL read for a write-back: three reads must agree on the control
 * bits (EXEC/SS/STATE, the low 16; the top half is a moving counter).
 * ChipIO reads glitch while audio plays (0.3-2.7% on two cards, 2026-11-08:
 * 0, 1, a neighbouring router entry, a stream format word). One bad read
 * here was written straight back into the DSP's control register: 0x1e1c1
 * (router entry 0x190034) reads as halt state 8 and became a 0x1e149
 * write (note 58; suspect for the 2026-11-07 22:25 DSP halt). A real
 * halt reads the same every time.
 */
static int dsp_dbgcntl_read_stable(struct creative_chip *chip, unsigned int *reg)
{
	unsigned int v[3] = { ~0U, ~0U, ~0U }, tries, i;

	for (tries = 0; tries < 4; tries++) {
		for (i = 0; i < 3; i++)
			if (creative_dsp_chipio_read(chip, DSP_DBGCNTL_INST_OFFSET, &v[i]) < 0)
				break;
		if (i == 3 && !((v[0] ^ v[1]) & 0xffff) && !((v[1] ^ v[2]) & 0xffff)) {
			*reg = v[2];
			return 0;
		}
	}
	dev_warn_ratelimited(chip->dev, "DBGCNTL reads disagree (0x%08x 0x%08x 0x%08x): DSP run state left alone\n",
			     v[0], v[1], v[2]);
	return -EIO;
}

static int dsp_set_run_state(struct creative_chip *chip)
{
	unsigned int reg, halt_state;
	int err;

	err = dsp_dbgcntl_read_stable(chip, &reg);
	if (err < 0)
		return err;
	halt_state = (reg & DSP_DBGCNTL_STATE_MASK) >> DSP_DBGCNTL_STATE_LOBIT;
	if (halt_state != 0)
		dev_info(chip->dev, "DSP halt state %u (DBGCNTL 0x%08x): setting it running\n",
			 halt_state, reg);
	if (halt_state != 0) {
		reg &= ~((halt_state << DSP_DBGCNTL_SS_LOBIT) &
			 DSP_DBGCNTL_SS_MASK);
		err = creative_dsp_chipio_write(chip, DSP_DBGCNTL_INST_OFFSET,
						reg);
		if (err < 0)
			return err;
		reg |= (halt_state << DSP_DBGCNTL_EXEC_LOBIT) &
		       DSP_DBGCNTL_EXEC_MASK;
		err = creative_dsp_chipio_write(chip, DSP_DBGCNTL_INST_OFFSET,
						reg);
		if (err < 0)
			return err;
	}
	return 0;
}

/*
 * The DSP halted itself (found by dsp_kick): stop all DSP traffic until
 * the next bring-up and say once what clears it. A warm re-start of a
 * card in this state went dark (2026-11-09 08:36, codec 1 silent);
 * sleep (S3 cuts the card's power) or a power-off brings it back.
 */
static void dsp_mark_halted(struct creative_chip *chip, unsigned int reg)
{
	unsigned int ovl = ~0U;

	if (chip->dsp_halted)
		return;
	chip->dsp_halted = true;
	chip->fx.dead = true;		/* no effect changes or profile uploads */
	creative_dsp_chipio_read(chip, 0x3f3b4, &ovl);	/* overlay check word */
	creative_dsp_chipio_addr_invalidate();
	dev_err(chip->dev, "DSP halted itself (DBGCNTL 0x%08x, halt state %u, overlay 0x%08x%s): no more DSP messages; sleep (sudo rtcwake -m mem -s 25) or power off\n",
		reg, (reg & DSP_DBGCNTL_STATE_MASK) >> DSP_DBGCNTL_STATE_LOBIT,
		ovl, ovl == 0x04000086 ? "" : ", firmware gone");
}

/*
 * Full SCP command queue. Before the DSP has answered its boot handshake
 * (bring-up: the June "standup" halts this was written for) set it
 * running as always. After that, never write DBGCNTL:
 * - halt state 0 (35 of the 36 kicks logged 2026-11-08/09, every Voice
 *   Clarity route-in stall): the DSP runs and is busy; nothing was ever
 *   written there, the caller just keeps waiting.
 * - halt state != 0 (2026-11-09 08:34:57, warm start #5: 0x...1860 then
 *   0x...3cf0 = halted, the state of a reset DSP): the DSP stopped by
 *   itself. Setting that running gave garbage (overlay 0xffffffff, every
 *   reply 0xffffffff) and the next start found codec 1 dark. Mark it
 *   halted instead and stop sending (-EIO).
 * Three agreeing reads (dsp_dbgcntl_read_stable): one glitched read can't
 * mark a running DSP halted. Unreadable: leave it alone, keep waiting.
 */
static int dsp_kick(struct creative_chip *chip)
{
	unsigned int reg, halt_state;

	if (!chip->hs_done || !chip->hs_ok)
		return dsp_set_run_state(chip);
	if (chip->dsp_halted)
		return -EIO;
	if (dsp_dbgcntl_read_stable(chip, &reg) < 0)
		return 0;
	halt_state = (reg & DSP_DBGCNTL_STATE_MASK) >> DSP_DBGCNTL_STATE_LOBIT;
	if (!halt_state)
		return 0;
	dsp_mark_halted(chip, reg);
	return -EIO;
}

/* Router ports (ChipIO) */
static int dsp_allocate_router_ports(struct creative_chip *chip,
				     unsigned int num_chans,
				     unsigned int ports_per_channel,
				     unsigned int start_device,
				     unsigned int *port_map)
{
	int status, res;
	u8 val;

	status = chipio_send(chip, VENDOR_CHIPIO_STATUS, 0);
	if (status < 0)
		return status;
	val = start_device << 6;
	val |= (ports_per_channel - 1) << 4;
	val |= num_chans - 1;
	dsp_write(chip, WIDGET_CHIP_CTRL, VENDOR_CHIPIO_PORT_ALLOC_CONFIG_SET, val);
	dsp_write(chip, WIDGET_CHIP_CTRL, VENDOR_CHIPIO_PORT_ALLOC_SET, MEM_CONNID_DSP);
	status = chipio_send(chip, VENDOR_CHIPIO_STATUS, 0);
	if (status < 0)
		return status;
	res = dsp_read(chip, WIDGET_CHIP_CTRL, VENDOR_CHIPIO_PORT_ALLOC_GET, 0);
	*port_map = res;
	return 0;
}

static int dsp_allocate_ports_format(struct creative_chip *chip,
				     unsigned short fmt, unsigned int *port_map)
{
	unsigned int num_chans = get_hdafmt_chs(fmt) + 1;
	unsigned int sample_rate_div = ((get_hdafmt_rate(fmt) >> 0) & 3) + 1;
	unsigned int sample_rate_mul = ((get_hdafmt_rate(fmt) >> 3) & 3) + 1;
	unsigned int rate_multi = sample_rate_mul / sample_rate_div;

	if (rate_multi != 1 && rate_multi != 2 && rate_multi != 4)
		return -EINVAL;
	return dsp_allocate_router_ports(chip, num_chans, rate_multi, 0,
					 port_map);
}

static void dspload_post_setup(struct creative_chip *chip)
{
	/* use_alt_functions is true for AE-series; mainline skips this block.
	 * Leave it out to match the AE path.
	 */
}

/* ------------------------------------------------------------------ */
/* Minimal stream-based DMA engine for the firmware transfer.	  */
/* Uses HDA output stream descriptor index 5 (BAR0+0x120), tag 7.	  */
/* ------------------------------------------------------------------ */
/* stream descriptor 5 / tag 7, or Windows' descriptor 4 / tag 1 */
#define DSPLOAD_STREAM_BASE	0x100	/* Windows: descriptor 4, as for playback */
#define DSPLOAD_STREAM_TAG	1
#define DSPLOAD_BUF_SIZE	(256 * 1024)

struct ae9_dma_engine {
	struct creative_chip *chip;
	void *buf;
	dma_addr_t buf_dma;
	void *bdl;
	dma_addr_t bdl_dma;
	size_t buf_size;
	unsigned short hda_format;
	unsigned char stream_tag;
};

/* Reset the download stream (read position back to 0) and reprogram it,
 * the same register steps as dma_prepare(). The reset not confirmed
 * (creative_ae9_sd_reset(), logged): an error, nothing programmed. */
static int dma_program(struct ae9_dma_engine *dma)
{
	struct creative_chip *chip = dma->chip;
	void __iomem *sd = chip->hda_regs + DSPLOAD_STREAM_BASE;
	u32 ctl;
	int err;

	ctl = readl(sd + AZX_REG_SD_CTL) & ~SD_CTL_DMA_START;
	err = creative_ae9_sd_reset(chip, DSPLOAD_STREAM_BASE,
				    (ctl | SD_CTL_STREAM_RESET) & SD_CTL_WMASK,
				    (ctl & ~SD_CTL_STREAM_RESET) & SD_CTL_WMASK, 50, 50,
				    "firmware chunk");
	if (err)
		return err;

	writel((dma->stream_tag & 0xf) << 20, sd + AZX_REG_SD_CTL);
	writel(dma->buf_size, sd + AZX_REG_SD_CBL);
	writew(63, sd + AZX_REG_SD_LVI);	/* 64 BDL entries, as Windows */
	writew(dma->hda_format, sd + AZX_REG_SD_FORMAT);
	writel(lower_32_bits(dma->bdl_dma), sd + AZX_REG_SD_BDLPL);
	writel(upper_32_bits(dma->bdl_dma), sd + AZX_REG_SD_BDLPU);
	wmb();
	return 0;
}

static int dma_prepare(struct ae9_dma_engine *dma)
{
	struct creative_chip *chip = dma->chip;
	__le32 *bdl;
	u32 ctl;
	int err;

	dma->buf = dma_alloc_coherent(chip->dev, ae9_dma_size(chip, DSPLOAD_BUF_SIZE),
				      &dma->buf_dma, GFP_KERNEL);
	if (!dma->buf)
		return -ENOMEM;
	dma->bdl = dma_alloc_coherent(chip->dev, ae9_dma_size(chip, DSPLOAD_BDL_BYTES), &dma->bdl_dma,
				      GFP_KERNEL);
	if (!dma->bdl) {
		dma_free_coherent(chip->dev, ae9_dma_size(chip, DSPLOAD_BUF_SIZE), dma->buf,
				  dma->buf_dma);
		dma->buf = NULL;
		return -ENOMEM;
	}
	dma->buf_size = DSPLOAD_BUF_SIZE;
	dma->stream_tag = DSPLOAD_STREAM_TAG;

	bdl = dma->bdl;
	/* 64 entries of 4 KB, as Windows (one entry broke partial chunks) */
	{
		unsigned int i, n = 64, len = dma->buf_size / 64;

		for (i = 0; i < n; i++) {
			dma_addr_t a = dma->buf_dma + (dma_addr_t)i * len;

			bdl[i * 4 + 0] = cpu_to_le32(lower_32_bits(a));
			bdl[i * 4 + 1] = cpu_to_le32(upper_32_bits(a));
			bdl[i * 4 + 2] = cpu_to_le32(len);
			bdl[i * 4 + 3] = cpu_to_le32(0);
		}
	}
	wmb();

	/* reset stream descriptor; not confirmed (logged): no download on
	 * it, the buffers go (they were never programmed into it) */
	ctl = readl(chip->hda_regs + DSPLOAD_STREAM_BASE + AZX_REG_SD_CTL) & SD_CTL_WMASK;
	ctl &= ~SD_CTL_DMA_START;
	err = creative_ae9_sd_reset(chip, DSPLOAD_STREAM_BASE, ctl | SD_CTL_STREAM_RESET,
				    ctl & ~SD_CTL_STREAM_RESET, 50, 50, "firmware download");
	if (err) {
		dma_free_coherent(chip->dev, ae9_dma_size(chip, DSPLOAD_BDL_BYTES), dma->bdl,
				  dma->bdl_dma);
		dma_free_coherent(chip->dev, ae9_dma_size(chip, DSPLOAD_BUF_SIZE), dma->buf,
				  dma->buf_dma);
		dma->buf = dma->bdl = NULL;
		return err;
	}

	/* program descriptor: tag, CBL, LVI, format (16-bit!), BDL ptr */
	writel((dma->stream_tag & 0xf) << 20,
	       chip->hda_regs + DSPLOAD_STREAM_BASE + AZX_REG_SD_CTL);
	writel(dma->buf_size,
	       chip->hda_regs + DSPLOAD_STREAM_BASE + AZX_REG_SD_CBL);
	writew(63, chip->hda_regs + DSPLOAD_STREAM_BASE + AZX_REG_SD_LVI);
	writew(dma->hda_format,
	       chip->hda_regs + DSPLOAD_STREAM_BASE + AZX_REG_SD_FORMAT);
	writel(lower_32_bits(dma->bdl_dma),
	       chip->hda_regs + DSPLOAD_STREAM_BASE + AZX_REG_SD_BDLPL);
	writel(upper_32_bits(dma->bdl_dma),
	       chip->hda_regs + DSPLOAD_STREAM_BASE + AZX_REG_SD_BDLPU);
	wmb();
	return 0;
}

static void dma_cleanup(struct ae9_dma_engine *dma)
{
	struct creative_chip *chip = dma->chip;
	u32 ctl;

	ctl = readl(chip->hda_regs + DSPLOAD_STREAM_BASE + AZX_REG_SD_CTL) & SD_CTL_WMASK;
	writel(ctl & ~SD_CTL_DMA_START,
	       chip->hda_regs + DSPLOAD_STREAM_BASE + AZX_REG_SD_CTL);
	wmb();
	/* Windows resets the download stream right after the transfer. Not
	 * confirmed (logged): the stream may still fetch them, so the buffers
	 * are kept, a small leak (as ae9_bdl_may_free() kept a BDL until 0.15.1) */
	if (creative_ae9_sd_reset(chip, DSPLOAD_STREAM_BASE, SD_CTL_STREAM_RESET, 0, 50, 50,
				  "firmware download end") == -EIO) {
		dev_warn(chip->dev, "dspxfr: the download stream's buffers are kept, not freed (%d kept)\n",
			 atomic_inc_return(&chip->bdl_leaks));
		creative_ae9_health_notify(chip);
		dma->buf = dma->bdl = NULL;
		return;
	}
	if (dma->buf)
		dma_free_coherent(chip->dev, ae9_dma_size(chip, DSPLOAD_BUF_SIZE), dma->buf,
				  dma->buf_dma);
	if (dma->bdl)
		dma_free_coherent(chip->dev, ae9_dma_size(chip, DSPLOAD_BDL_BYTES), dma->bdl,
				  dma->bdl_dma);
	dma->buf = dma->bdl = NULL;
}

static void dma_run(struct ae9_dma_engine *dma, bool run)
{
	struct creative_chip *chip = dma->chip;
	u32 ctl = readl(chip->hda_regs + DSPLOAD_STREAM_BASE + AZX_REG_SD_CTL);

	if (run)
		ctl |= SD_CTL_DMA_START;
	else
		ctl &= ~SD_CTL_DMA_START;
	writel((ctl) & SD_CTL_WMASK, chip->hda_regs + DSPLOAD_STREAM_BASE + AZX_REG_SD_CTL);
	wmb();
}

/* hda_format for DSP load: channels @ 32-bit @ sample_rate */
static unsigned short ae9_hda_format(unsigned int sample_rate,
				     unsigned short channels)
{
	return (unsigned short)snd_hdac_stream_format(channels, 32, sample_rate);
}

/* ------------------------------------------------------------------ */
/* dspxfr — transfer one FLS image (HCI + DMA segments)		  */
/* ------------------------------------------------------------------ */
static int dspxfr_hci_write(struct creative_chip *chip,
			    const struct ae9_dsp_image_seg *fls)
{
	const u32 *data;
	unsigned int count;
	int status;

	if (!fls || fls->chip_addr != FLS_CHIP_ADDR_MAGIC)
		return -EINVAL;
	count = fls->count;
	data = fls->data;
	while (count >= 2) {
		status = creative_dsp_chipio_write(chip, data[0], data[1]);
		if (status < 0)
			return status;
		count -= 2;
		data += 2;
	}
	return 0;
}

static bool seg_is_hci(const struct ae9_dsp_image_seg *p)
{
	return p->chip_addr == FLS_CHIP_ADDR_MAGIC;
}

static bool seg_is_last(const struct ae9_dsp_image_seg *p)
{
	return p->count == 0;
}

static const struct ae9_dsp_image_seg *
seg_next(const struct ae9_dsp_image_seg *p)
{
	return (const struct ae9_dsp_image_seg *)
		((const u8 *)p + sizeof(*p) + p->count * 4);
}

static int dspxfr_one_seg(struct creative_chip *chip,
			  const struct ae9_dsp_image_seg *fls,
			  struct ae9_dma_engine *dma, unsigned int dma_chan,
			  unsigned int port_map_mask)
{
	const u32 *data;
	unsigned int chip_addx, words_to_write, buffer_size_words;
	unsigned int hda_frame_size_words, remainder_words, run_size_words;
	const u32 *data_remainder;
	u32 chip_addx_remainder;
	const struct ae9_dsp_image_seg *hci_write = NULL;
	bool comm_done = false;
	int status;

	if (!fls)
		return -EINVAL;
	if (seg_is_hci(fls)) {
		hci_write = fls;
		fls = seg_next(fls);
	}
	if (hci_write && (!fls || seg_is_last(fls)))
		return dspxfr_hci_write(chip, hci_write);
	if (!fls || !port_map_mask)
		return -EINVAL;

	data = fls->data;
	chip_addx = fls->chip_addr;
	words_to_write = fls->count;
	if (!words_to_write)
		return hci_write ? dspxfr_hci_write(chip, hci_write) : 0;

	if (!UC_RANGE(chip_addx, words_to_write) &&
	    !X_RANGE_ALL(chip_addx, words_to_write) &&
	    !Y_RANGE_ALL(chip_addx, words_to_write))
		return -EINVAL;

	buffer_size_words = dma->buf_size / sizeof(u32);
	hda_frame_size_words = DMA_TRANSFER_FRAME_SIZE_NWORDS; /* 8ch @ rate1 */
	buffer_size_words = min(buffer_size_words,
				(unsigned int)(UC_RANGE(chip_addx, 1) ?
				65536 : 32768));
	buffer_size_words -= buffer_size_words % hda_frame_size_words;
	if (buffer_size_words < hda_frame_size_words)
		return -EINVAL;

	remainder_words = words_to_write % hda_frame_size_words;
	data_remainder = data;
	chip_addx_remainder = chip_addx;
	data += remainder_words;
	chip_addx += remainder_words * sizeof(u32);
	words_to_write -= remainder_words;

	while (words_to_write != 0) {
		u32 lpib0, lpib1;

		run_size_words = min(buffer_size_words, words_to_write);
		status = dma_program(dma);	/* read position back to 0 (Windows resets per chunk) */
		if (status < 0)
			return status;
		memcpy(dma->buf, data, run_size_words * sizeof(u32));
		if (!comm_done) {
			status = dsp_dma_stop(chip, dma_chan);
			if (status < 0)
				return status;
			status = dsp_dma_setup_common(chip, chip_addx, dma_chan,
						      port_map_mask);
			if (status < 0)
				return status;
			comm_done = true;
		}
		status = dsp_dma_setup(chip, chip_addx, run_size_words,
				       dma_chan);
		if (status < 0)
			return status;
		status = dsp_dma_start(chip, dma_chan);
		if (status < 0)
			return status;
		status = dsp_dma_state(chip, dma_chan);
		if (status <= 0) {
			dev_warn(chip->dev, "dspxfr: DSP DMA did not start%s\n",
				 status < 0 ? " (its status unreadable)" : "");
			return -EIO;
		}
		lpib0 = readl(chip->hda_regs + DSPLOAD_STREAM_BASE +
			      AZX_REG_SD_LPIB);
		dma_run(dma, true);
		usleep_range(2000, 3000);
		lpib1 = readl(chip->hda_regs + DSPLOAD_STREAM_BASE +
			      AZX_REG_SD_LPIB);
		dev_info(chip->dev,
			 "dspxfr chunk: addx=0x%x words=%u LPIB %x->%x sd_ctl=%x\n",
			 chip_addx, run_size_words, lpib0, lpib1,
			 readl(chip->hda_regs + DSPLOAD_STREAM_BASE +
			       AZX_REG_SD_CTL));
		if (creative_ae9_gone(chip, "firmware chunk start"))
			return -ENODEV;

		if (remainder_words != 0) {
			unsigned int i;

			for (i = 0; i < remainder_words; i++) {
				status = creative_dsp_chipio_write(chip,
					chip_addx_remainder + i * 4,
					data_remainder[i]);
				if (status < 0)
					return status;
			}
			remainder_words = 0;
		}
		if (hci_write) {
			status = dspxfr_hci_write(chip, hci_write);
			if (status < 0)
				return status;
			hci_write = NULL;
		}

		/* Wait for the DSP DMA channel to go idle */
		status = dsp_dma_wait_idle(chip, dma_chan, chip_addx);
		if (status < 0)
			return status;

		dma_run(dma, false);
		/*
		 * A chunk the DSP never finished is a partial firmware image:
		 * the DSP then boots but runs broken (seen as a clipped,
		 * full-scale XLR capture after a resume). Fail the load so the
		 * bring-up retry starts over, rather than carrying on. Two busy
		 * reads in a row, for the same reason as above; a chunk whose
		 * end can't be read is not taken as finished either.
		 */
		status = dsp_dma_chunk_done(chip, dma_chan);
		if (status == -ETIMEDOUT) {
			dev_warn(chip->dev,
				 "dspxfr: chunk addx=0x%x (%u words) did not complete (LPIB %x->%x); failing the firmware load\n",
				 chip_addx, run_size_words, lpib0, lpib1);
			return status;
		}
		if (status < 0) {
			dev_warn(chip->dev,
				 "dspxfr: chunk addx=0x%x (%u words): its DSP DMA status can't be read (LPIB %x->%x); failing the firmware load\n",
				 chip_addx, run_size_words, lpib0, lpib1);
			return status;
		}
		data += run_size_words;
		chip_addx += run_size_words * sizeof(u32);
		words_to_write -= run_size_words;
	}

	if (remainder_words != 0) {
		unsigned int i;

		for (i = 0; i < remainder_words; i++)
			creative_dsp_chipio_write(chip,
				chip_addx_remainder + i * 4, data_remainder[i]);
	}
	return 0;
}

/*
 * The download's clean-up verbs (the ports freed, the stream unbound): a
 * failure doesn't fail a load that went through, but is counted
 * (fw_cleanup_failed, debugfs state) and logged (review s3boun3t
 * 2026-12-01, #3)
 */
static void dspxfr_cleanup_verb(struct creative_chip *chip, u16 verb, u16 payload,
				const char *what)
{
	u32 response = 0;
	int err = verb_send(chip, creative_ae9_verb(CAD, WIDGET_CHIP_CTRL, verb, payload),
			    &response);

	if (err < 0) {
		chip->fw_cleanup_failed++;
		dev_warn(chip->dev, "dspxfr: %s after the download failed (%d); going on (%u so far)\n",
			 what, err, chip->fw_cleanup_failed);
	}
}

static int dspxfr_image(struct creative_chip *chip,
			const struct ae9_dsp_image_seg *fls_data,
			unsigned int sample_rate, unsigned short channels)
{
	struct ae9_dma_engine dma;
	unsigned short hda_format;
	unsigned int response, port_map_mask = 0;
	unsigned int dma_chan = 0;
	int status;

	memset(&dma, 0, sizeof(dma));
	dma.chip = chip;
	hda_format = ae9_hda_format(sample_rate, channels);
	dma.hda_format = hda_format;

	/* set node 0x15 (chip ctrl) converter format */
	verb_send(chip,
		creative_ae9_verb(CAD, WIDGET_CHIP_CTRL,
				  VENDOR_CHIPIO_STREAM_FORMAT,
				  hda_format & 0xffff), &response);

	status = dma_prepare(&dma);
	dev_info(chip->dev, "dspxfr: dma_prepare ret=%d\n", status);
	if (status < 0)
		return status;

	/* Windows binds node 0x15 to the load stream before allocating ports */
	verb_send(chip,
		  creative_ae9_verb(CAD, WIDGET_CHIP_CTRL, 0x706,
				    (dma.stream_tag << 4)), &response);

	status = dsp_allocate_ports_format(chip, hda_format, &port_map_mask);
	dev_info(chip->dev, "dspxfr: alloc_ports ret=%d port_map_mask=0x%x\n",
		 status, port_map_mask);
	if (status < 0)
		goto exit;
	/*
	 * If the DSP is cold (no firmware running yet), port allocation
	 * returns 0 because the ChipIO port allocator isn't initialised.
	 * The firmware-download DMA writes to UC/X/Y memory (not audio
	 * channels), so AUDCHSEL being 0 doesn't break the transfer.
	 * Use a non-zero fallback so dspxfr_one_seg doesn't bail early.
	 */
	if (!port_map_mask) {
		dev_info(chip->dev,
			 "dspxfr: port_map_mask=0 (DSP cold), using fallback 0xff\n");
		port_map_mask = 0xff;
	}

	/* walk all FLS segments */
	while (fls_data && !seg_is_last(fls_data)) {
		if (fls_data->magic != FLS_MAGIC) {
			dev_err(chip->dev, "FLS seg check fail\n");
			status = -EINVAL;
			break;
		}
		status = dspxfr_one_seg(chip, fls_data, &dma, dma_chan,
					port_map_mask);
		if (status < 0)
			break;
		if (dsp_fail_inject_take(1)) {
			dev_warn(chip->dev, "dspxfr: dsp_fail_inject=1: stopping the download after its first segment (test)\n");
			status = -ETIMEDOUT;
			break;
		}
		if (seg_is_hci(fls_data))
			fls_data = seg_next(fls_data);
		if (fls_data && !seg_is_last(fls_data))
			fls_data = seg_next(fls_data);
	}

	/* free the ports, then unbind, as Windows does (capture seq 4534-4538)
	 * and upstream ca0132's dspxfr_image does */
	dspxfr_cleanup_verb(chip, VENDOR_CHIPIO_PORT_FREE_SET, 0x10, "port free");
	dspxfr_cleanup_verb(chip, 0x706, 0, "unbind");
exit:
	dma_cleanup(&dma);
	return status;
}

static int dspload_image(struct creative_chip *chip,
			 const struct ae9_dsp_image_seg *fls)
{
	unsigned int sample_rate = 48000;
	unsigned short channels = DMA_TRANSFER_FRAME_SIZE_NWORDS;
	int status;

	while (channels > 16) {
		sample_rate *= 2;
		channels /= 2;
	}

	status = dspxfr_image(chip, fls, sample_rate, channels);
	if (status < 0)
		return status;
	dspload_post_setup(chip);
	/* the MASTERCONTROL boot handshake straight after the run, as Windows */
	{
		int r = dsp_set_run_state(chip);
		int hs;

		/*
		 * Windows waits 250 ms after starting the DSP before the first
		 * handshake message (decompile FUN_0002859c:
		 * KeDelayExecutionThread -2500000 = 250 ms; 251-266 ms of
		 * silence in all 15 cold-boot captures). We sent it at once,
		 * and the first bring-up failed on 5 of 13 boots (2026-11-07).
		 */
		msleep(250);
		if (dsp_fail_inject_take(2)) {
			dev_warn(chip->dev, "dspload: dsp_fail_inject=2: skipping the boot handshake (test)\n");
			msleep(2000);	/* Windows' wait for state 3 */
			hs = -ETIMEDOUT;
		} else {
			hs = creative_dsp_boot_handshake(chip);
		}

		chip->hs_done = 1;
		chip->hs_ok = !hs;
		dev_info(chip->dev,
			 "dspload: run ret=%d, immediate boot handshake %s (%d)\n",
			 r, hs ? "INCOMPLETE" : "complete", hs);
		if (hs && dsp_fail_fast(chip))
			return -EIO;
		return r;
	}
}

static bool dspload_is_loaded(struct creative_chip *chip)
{
	unsigned int data = 0;

	if (creative_dsp_chipio_read(chip, 0x40004, &data) < 0)
		return false;
	return data == 1;
}

/* ------------------------------------------------------------------ */
/* DSP parameter set (SCP) + output routing				  */
/* ------------------------------------------------------------------ */
#define FLOAT_ZERO	0x00000000
#define FLOAT_ONE	0x3f800000
#define FLOAT_EIGHT	0x41000000
#define SPEAKER_TUNING_USE_SPEAKER_EQ	0x1f
#define SPEAKER_TUNING_MUTE		0x3a

#define SR_96_000			0x0b
#define SR_48_000			0x09
#define MEM_CONNID_WUH			10

/*
 * The DACs' I2C bus: BAR2 0x800 is a Synopsys DW_apb_i2c (0x8fc =
 * 0x44570140, v1.10a; project notes). The CA0113 front end (0x204-0x210)
 * drives it; after each phase of a DAC command Windows reads three of its
 * read-to-clear registers, STOP_DET, TX_ABRT, then all interrupts, in that
 * order. 0x854 bit 0 = the transfer was aborted, on the AE-9 an I2C NACK:
 * 75 of Windows' 10186 cold-boot commands read 1, all sent while GPIO pin
 * 0 (the DACs' reset) was low, and no other; AE-7: 53 of 53 in its
 * pre-clock window. 0x860 and 0x840 always read 1 (no STOP yet would read
 * 0). TX_ABRT_SOURCE (0x880, the abort's cause: bit 0 address NACK, 3
 * data NACK, 11 master disabled, 12 arbitration lost) is cleared by the
 * 0x854 and 0x840 reads; Windows never reads it, so we read it, first,
 * only after debugfs "dacabrt 1" (dac_i2c.abrt_src).
 */
#define DW_I2C_CLR_INTR		0x840
#define DW_I2C_CLR_TX_ABRT	0x854
#define DW_I2C_CLR_STOP_DET	0x860
#define DW_I2C_TX_ABRT_SOURCE	0x880
/* ca0113_status() */
#define CA0113_ACK		0
#define CA0113_NACK		1	/* 0x854 bit 0: the DAC didn't acknowledge */
#define CA0113_UNFINISHED	2	/* 0x860 bit 0 clear: no STOP yet */
#define CA0113_GONE		3	/* all-ones: the card is off the bus, not a NACK */

static int ca0113_cmd(struct creative_chip *chip, u8 group, u8 reg, u8 val,
		      unsigned int settle_us);

/*
 * ca0113_list()'s out: what a list does with the head unit's output pair,
 * DAC 48/1d and 48/19 (chip->dac_1d; creative_dsp_ca0113_out(), below)
 */
#define CA0113_OUT_NONE		0	/* sent as given */
#define CA0113_OUT_SET		1	/* its 48/1d is the output's new value: kept in dac_1d */
#define CA0113_OUT_FOLLOW	2	/* its 48/1d and 48/19 as dac_1d says (when set) */

/*
 * Send a list of {group, reg, value} CA0113 commands, Windows protocol.
 * The whole list runs under ca0113_mutex: playback start (PipeWire's
 * thread) and the heartbeat's volume changes used to share an unlocked
 * "replaying" flag and settle time, so one path could drop the rest of the
 * other's list (output select included) or land a command between the
 * other's register write and commit.
 *
 * A command the DAC didn't acknowledge (NACK) is sent once more, 2 ms
 * later (a register write is idempotent); not in the AE-7's pre-clock
 * window (dac_i2c.expect), where the NACKs are Windows' too and it never
 * retries. Never on the card off the bus or no STOP yet.
 *
 * Returns the number of commands not acknowledged in the end
 * (ca0113_status(): a NACK, the card off the bus, no STOP yet). A NACK
 * after the bring-up (dsp_done) is a warning, counted as late (Driver
 * Health [8], with a change event); before it (the board-D0 step) and in
 * the pre-clock window a debug line: debugfs state counts them all.
 *
 * out: CA0113_OUT_NONE, or the head unit's output pair as
 * creative_dsp_ca0113_out() has it.
 *
 * keep07: the bits of a DAC 48/07 in the list taken from the last value
 * written (chip->dac48_07) inside the mutex, the rest from the list (0:
 * as given; creative_dsp_ca0113_list_rmw07()).
 */
static int ca0113_list(struct creative_chip *chip, const u8 (*cmds)[3],
		       size_t n, unsigned int settle_us, int out, u8 keep07)
{
	struct ae9_dac_i2c *s = &chip->dac_i2c;
	const char *again;
	int res, bad = 0;
	bool late;
	u32 late0;
	size_t i;

	mutex_lock(&chip->ca0113_mutex);
	late0 = s->late;
	for (i = 0; i < n; i++) {
		u8 grp = cmds[i][0], reg = cmds[i][1], val = cmds[i][2];

		/* DAC 48/07: bits 7:5 filter, bit 0 mute. Keep the user's
		 * "DAC Filter" choice through every replayed table. */
		if (grp == 0x48 && reg == 0x07) {
			val = (chip->dac48_07 & keep07) | (val & ~keep07);
			val = (val & 0x1f) | chip->dac_filter_bits;
			chip->dac48_07 = val;
		}
		/* the head unit's output pair: kept, or taken from what was kept */
		if (out == CA0113_OUT_SET && grp == 0x48 && reg == 0x1d)
			chip->dac_1d = val;
		else if (out == CA0113_OUT_FOLLOW && chip->dac_1d && grp == 0x48 && reg == 0x1d)
			val = chip->dac_1d;
		else if (out == CA0113_OUT_FOLLOW && chip->dac_1d && grp == 0x48 && reg == 0x19)
			val = chip->dac_1d == 0x80;
		res = ca0113_cmd(chip, grp, reg, val, settle_us);
		if (res != CA0113_NACK) {
			again = NULL;
		} else if (s->expect) {
			again = "";
		} else {
			s->retried++;
			usleep_range(2000, 2500);
			res = ca0113_cmd(chip, grp, reg, val, settle_us);
			s->recovered += res == CA0113_ACK;
			again = res == CA0113_ACK ? "; sent again: got through" :
						    "; sent again: not acknowledged either";
		}
		if (grp == 0x48 && reg == 0x07)
			s->d07_bad = res != CA0113_ACK;
		/* the output's 48/1d refused: the heartbeat sends it again */
		if (out != CA0113_OUT_NONE && chip->dac_1d && grp == 0x48 && reg == 0x1d) {
			chip->dac_1d_bad = res != CA0113_ACK;
			chip->dac_1d_failed += res != CA0113_ACK;
		}
		bad += res != CA0113_ACK;
		if (!again)
			continue;
		if (chip->dsp_done && !s->expect) {
			s->late++;
			dev_warn_ratelimited(chip->dev, "DAC %02x/%02x = 0x%02x not acknowledged (I2C NACK)%s\n",
					     grp, reg, val, again);
		} else {
			ae9_dbg(chip, "DAC %02x/%02x = 0x%02x not acknowledged (I2C NACK) %s%s\n",
				grp, reg, val, s->expect ? "(expected)" : "during the bring-up",
				again);
		}
	}
	late = s->late != late0;
	mutex_unlock(&chip->ca0113_mutex);
	if (late)	/* Driver Health [8] (core.c) */
		creative_ae9_health_notify(chip);
	return bad;
}

static int ca0113_list_log(struct creative_chip *chip, const u8 (*cmds)[3],
			   size_t n, const char *what, int out, u8 keep07)
{
	int bad = ca0113_list(chip, cmds, n, CA0113_SETTLE_US, out, keep07);

	if (chip->dsp_done)
		ae9_dbg(chip, "ca0113_windows: %s, %zu commands\n", what, n);
	else
		dev_info(chip->dev, "ca0113_windows: %s, %zu commands\n", what, n);
	return bad;
}

int creative_dsp_ca0113_list(struct creative_chip *chip, const u8 (*cmds)[3],
			     size_t n, const char *what)
{
	return ca0113_list_log(chip, cmds, n, what, CA0113_OUT_NONE, 0);
}

/* Same without the log line and with the short settle time (volume). */
int creative_dsp_ca0113_list_quiet(struct creative_chip *chip,
				   const u8 (*cmds)[3], size_t n)
{
	return ca0113_list(chip, cmds, n, CA0113_VOL_SETTLE_US, CA0113_OUT_NONE, 0);
}

/*
 * A list whose DAC 48/07 is a read-modify-write of the last value written
 * (chip->dac48_07): the bits in keep07 come from it, read inside the
 * list's ca0113_mutex section, the others from the list (bits 7:5 are the
 * user's filter in any case). The "DAC Filter" put (the filter bits; the
 * mute bit kept) and the DSD mute (bit 0; the rest kept) used to read
 * dac48_07 before the mutex, so one could send back the other's stale
 * mute bit: a DSD stream left muted, or unmuted across the DAC's input
 * change. what: logged and settled as creative_dsp_ca0113_list(); NULL:
 * as creative_dsp_ca0113_list_quiet().
 */
int creative_dsp_ca0113_list_rmw07(struct creative_chip *chip, const u8 (*cmds)[3],
				   size_t n, u8 keep07, const char *what)
{
	if (!what)
		return ca0113_list(chip, cmds, n, CA0113_VOL_SETTLE_US,
				   CA0113_OUT_NONE, keep07);
	return ca0113_list_log(chip, cmds, n, what, CA0113_OUT_NONE, keep07);
}

/*
 * The head unit's output pair on the front DAC (ES9038Q2M): 48/1d, 0x40 =
 * the card's RCA out plays, 0x80 = muted (bit 7, GPIO2); 48/19, THD
 * compensation C3's high byte, 1 with 0x80. The output switch and the jack
 * select send their 48/1d here (seq_run.c): kept in chip->dac_1d inside the
 * command's ca0113_mutex section. A playback start's DAC list
 * (creative_dsp_ca0113_list_out()) sends both as dac_1d says, inside its
 * own section: the start reads the output unlocked, before the switch has
 * set chip->hu_output (core.c sets it after the whole route), so one that
 * ran during a switch built its list for the old output and, sent after
 * the switch's 48/1d, left the RCA out muted on speakers (or playing on
 * headphones). Now whichever of the two takes the mutex first, the DAC
 * ends with the new output's pair; outside a switch the start's own
 * values are dac_1d's, so the commands are the same. Windows writes 48/1d
 * at every switch and in its start list, and never reads it back.
 *
 * One of these 48/1d writes the DAC didn't acknowledge, even sent once more
 * (ca0113_list()), sets dac_1d_bad: the heartbeat sends it again, write
 * only (core.c creative_ae9_hu_rca_resend(), through here).
 */
int creative_dsp_ca0113_out(struct creative_chip *chip, u8 val)
{
	const u8 cmd[1][3] = { { 0x48, 0x1d, val } };

	return ca0113_list(chip, cmd, 1, CA0113_VOL_SETTLE_US, CA0113_OUT_SET, 0);
}

/* the playback start's list (creative_dsp_ca0113_list()): 48/1d, 48/19 as dac_1d says */
int creative_dsp_ca0113_list_out(struct creative_chip *chip, const u8 (*cmds)[3],
				 size_t n, const char *what)
{
	return ca0113_list_log(chip, cmds, n, what, CA0113_OUT_FOLLOW, 0);
}

/*
 * The I2C block's status after a DAC command's phase, Windows' three reads
 * in its order (they clear it for the next command): what became of the
 * transfer. *src = TX_ABRT_SOURCE, read before them with dacabrt on, else 0.
 */
static int ca0113_status(struct creative_chip *chip, u32 *src)
{
	u32 stop, abrt;

	*src = chip->dac_i2c.abrt_src ? creative_ext_readl(chip, DW_I2C_TX_ABRT_SOURCE) : 0;
	stop = creative_ext_readl(chip, DW_I2C_CLR_STOP_DET);
	abrt = creative_ext_readl(chip, DW_I2C_CLR_TX_ABRT);
	creative_ext_readl(chip, DW_I2C_CLR_INTR);
	if (stop == ~0U || abrt == ~0U)
		return CA0113_GONE;
	if (abrt & 1)
		return CA0113_NACK;
	return (stop & 1) ? CA0113_ACK : CA0113_UNFINISHED;
}

/* a DAC command's status, counted per group (debugfs state) */
static void ca0113_count(struct creative_chip *chip, u8 grp, u8 reg, u8 val,
			 bool rd, int res, u32 src)
{
	struct ae9_dac_i2c *s = &chip->dac_i2c;
	unsigned int g = grp == 0x48 ? 0 : grp == 0x49 ? 1 : grp == 0x30 ? 2 : 3;

	s->cmds[g]++;
	if (res == CA0113_GONE) {
		s->gone++;
	} else if (res == CA0113_UNFINISHED) {
		s->unfinished++;
	} else if (res == CA0113_NACK) {
		s->nack[g]++;
		s->last_at = jiffies | 1;
		s->last_grp = grp;
		s->last_reg = reg;
		s->last_val = val;
		s->last_rd = rd;
		s->last_src = src;
	}
}

/*
 * One CA0113 register write to the card's DACs (group 0x48 = the front
 * ES9038Q2M, 0x49 = the rear SABRE9006A), byte-exact as Windows sends it:
 * unlock (0x210 = 0x7e, 0x5a), 0x20c = 0x800005 around the group (0x804)
 * and the register + value (0x204), a settle, three status reads, then
 * 0x20c = 0x800004 and lock (0x210 = 0). A read puts 0x800003 before 0x204
 * instead (ca0113_read_once, below; docs/DECODED-SEQUENCES.md). Returns the
 * status reads' verdict (ca0113_status()), counted.
 */
static int ca0113_cmd(struct creative_chip *chip, u8 group, u8 reg, u8 val,
		      unsigned int settle_us)
{
	u32 src;
	int res;

	chip->dac_start_key = 0;	/* DAC touched: next start sends all */
	/*
	 * dac_start_win (seq_run.c): the front DAC's input and sync (48/01,
	 * 0a, 0b) and its output group (48/0d, 11-14, 16-19, 1d) each known
	 * apart; the volume (48/0f, 10) and the filter and mute (48/07) are in
	 * neither, any other register clears both
	 */
	if (group == 0x48) {
		switch (reg) {
		case 0x01: case 0x0a: case 0x0b:
			chip->dac_rate_key = 0;
			break;
		case 0x07: case 0x0f: case 0x10:
			break;
		case 0x0d: case 0x11 ... 0x14: case 0x16 ... 0x19: case 0x1d:
			chip->dac_out_key = 0;
			break;
		default:
			chip->dac_out_key = 0;
			chip->dac_rate_key = 0;
		}
	}
	creative_ext_writel(chip, 0x210, 0x0000007e);
	creative_ext_readl(chip, 0x210);
	creative_ext_writel(chip, 0x210, 0x0000005a);
	creative_ext_readl(chip, 0x210);
	creative_ext_writel(chip, 0x20c, 0x00800005);
	creative_ext_writel(chip, 0x804, group);
	creative_ext_writel(chip, 0x20c, 0x00800005);
	creative_ext_writel(chip, 0x204, (reg & 0xff) | (val << 8));
	usleep_range(settle_us, settle_us + 500);
	res = ca0113_status(chip, &src);
	ca0113_count(chip, group, reg, val, false, res, src);
	creative_ext_writel(chip, 0x20c, 0x00800004);
	creative_ext_writel(chip, 0x210, 0x00000000);
	creative_ext_readl(chip, 0x210);
	return res;
}

/*
 * One CA0113 register READ, as Windows reads 48/07, 48/0b, 48/0e and 49/0e
 * (capture 6, notes 33/33v): mode 0x800003 before 0x204 (register only),
 * then 0x20c = 0x800003, 0x208 = 0xffff and two 0x208 reads: the first
 * returns the previous result, the second (Windows: 13-30 ms later) this
 * one in the low byte. Ends with 0x20c = 0x800002. Used by debugfs "dacr",
 * the ES9038 chip-ID check at codec start-up (log only) and the DAC's lock
 * wait at a Direct Mode start (seq_run.c ae9_pb_lock_wait(): after a rate
 * change, and at every 44.1 kHz-family start).
 *
 * The first 0x20c write only sets bit 0 on what 0x20c holds (CtxHdb
 * FUN_000144a0; the end, FUN_00014ad8, clears it again), so Windows sends
 * 0x800001, 0x800003 or 0x800005 there depending on the last transaction;
 * our fixed 0x800005 is what it sends after a write. Bits 2:1 are the byte
 * count: 1 (0x...3) for a read, 2 (0x...5) for a write. 28 coldboot
 * captures, 329 reads (project notes).
 *
 * After each phase Windows reads the I2C status as after a write (0x860,
 * 0x854, 0x840: after the register phase's wait, and before the last 0x208
 * read; capture 20261108_001026 04:10:49.385, .401); since 0.12.16 so do
 * we. A NACKed read leaves 0x208 at an older read's byte (Windows' 25 of
 * 25, AE-7's 5 of 5), and without the reads it left TX_ABRT pending for the
 * next write to be blamed for. Returns the first status of the two phases
 * that isn't an ACK (counted as a read); *val = the last 0x208 read.
 */
static int ca0113_read_once(struct creative_chip *chip, u8 group, u8 reg, u32 *first,
			    u32 *val)
{
	u32 src, src2;
	int res, res2;

	creative_ext_writel(chip, 0x210, 0x0000007e);
	creative_ext_readl(chip, 0x210);
	creative_ext_writel(chip, 0x210, 0x0000005a);
	creative_ext_readl(chip, 0x210);
	creative_ext_writel(chip, 0x20c, 0x00800005);
	creative_ext_writel(chip, 0x804, group);
	creative_ext_writel(chip, 0x20c, 0x00800003);
	creative_ext_writel(chip, 0x204, reg);
	usleep_range(5000, 6000);		/* Windows: ~4 ms here */
	res = ca0113_status(chip, &src);
	creative_ext_writel(chip, 0x20c, 0x00800003);
	creative_ext_writel(chip, 0x208, 0x0000ffff);
	*first = creative_ext_readl(chip, 0x208);
	usleep_range(20000, 21000);
	res2 = ca0113_status(chip, &src2);
	*val = creative_ext_readl(chip, 0x208);
	creative_ext_writel(chip, 0x20c, 0x00800002);
	creative_ext_writel(chip, 0x210, 0x00000000);
	creative_ext_readl(chip, 0x210);
	if (res == CA0113_ACK) {
		res = res2;
		src = src2;
	}
	ca0113_count(chip, group, reg, 0, true, res, src);
	chip->dac_i2c.read_bad += res == CA0113_NACK;
	return res;
}

/*
 * One read, checked. uv34 (2026-11-12, no settle after 0x204, no status
 * reads) had each read return the previous read's result and the first
 * after a pause junk, so until 0.12.16 every register was read three times
 * and the last counted. With the status reads after each phase (0.12.16)
 * the card gave the same byte on all three reads on every line (rc2,
 * 2026-11-21: dacr 48/40 = 0x71 three times, alternating registers too),
 * so since 0.12.17 one read, as Windows reads (raw[] = its two 0x208
 * values: the first, then the one that counts).
 *
 * Checked: the byte, or -EIO when the DAC didn't acknowledge either phase
 * (0x208 then holds an older read's byte), -ENODEV when the card is off
 * the bus.
 */
int creative_dsp_ca0113_read_checked(struct creative_chip *chip, u8 group, u8 reg, u32 raw[2])
{
	int res;

	mutex_lock(&chip->ca0113_mutex);
	res = ca0113_read_once(chip, group, reg, &raw[0], &raw[1]);
	mutex_unlock(&chip->ca0113_mutex);
	if (res == CA0113_GONE)
		return -ENODEV;
	if (res != CA0113_ACK)
		return -EIO;
	return raw[1] & 0xff;
}

/* worth a re-download: not a missing card, firmware file or memory */
static bool dsp_soft_retry_wanted(struct creative_chip *chip, int ret)
{
	return ret < 0 && ret != -ENODEV && ret != -ENOMEM && ret != -EINVAL &&
	       !chip->card_gone;
}

/*
 * Windows' dsp_reset between downloads (FUN_0001b024 via vt+0x198, then
 * KeDelayExecutionThread -5000000): DSPIO 0x703 (DSP_INIT) on node 0x16,
 * sent again while the DSP answers 1 (busy), then 0.5 s. dspio_send()
 * caps the busy loop at 1 s (Windows has no cap; ca0132's dsp_reset 20 s).
 */
static void dsp_soft_reset(struct creative_chip *chip, unsigned int attempt,
			   int why)
{
	int r;

	creative_dsp_chipio_addr_invalidate();
	r = dspio_send(chip, VENDOR_DSPIO_DSP_INIT, 0);
	dev_warn(chip->dev, "DSP load attempt %u failed (%d%s): DSP_INIT (0x703) -> %d%s, 0.5 s, downloading again (as Windows)\n",
		 attempt, why, chip->hs_done && !chip->hs_ok ? ", boot handshake" : "",
		 r, r == -EIO ? " (still busy after 1 s)" : "");
	msleep(500);
	creative_ae9_dl_prefix(chip);	/* Windows' verbs at the top of a download */
	creative_dsp_chipio_addr_invalidate();
	chip->hs_done = 0;
	chip->hs_ok = false;
	atomic_set(&chip->scp_unsol, 0);
	chip->scp_unsol_done = 0;
	chip->scp_rest_n = 0;	/* a cut message belongs to the old DSP */
}

/* ------------------------------------------------------------------ */
/* Public: download the DSP firmware					  */
/* ------------------------------------------------------------------ */
int creative_dsp_load_firmware(struct creative_chip *chip)
{
	const struct firmware *fw;
	const struct ae9_dsp_image_seg *fls;
	unsigned int attempt, tries = AE9_DSP_SOFT_TRIES;
	unsigned long timeout;
	int ret;

	chip->scp_rest_n = 0;	/* nothing half-sent goes to a new DSP */

	/* If the DSP already has firmware running (e.g. warm reboot — the DSP
	 * isn't power-cycled), don't try to reload over it (that crashes it).
	 * Check both 0x40004==1 (standard loaded flag) and 0x801c!=0 (audio
	 * loop counter — non-zero means the 8051 is already processing audio,
	 * which is an even stronger signal the DSP is live). Transferring
	 * firmware over a running DSP halts it (DBGCNTL halt_state=0xf) and
	 * then 0x40004 no longer reads 1, causing a spurious -ETIMEDOUT.
	 */
	{
		unsigned int loop_val = 0, dbgcntl = 0;
		int halt_state;

		creative_dsp_chipio_read(chip, 0x801c, &loop_val);
		creative_dsp_chipio_read(chip, DSP_DBGCNTL_INST_OFFSET, &dbgcntl);
		halt_state = (dbgcntl & DSP_DBGCNTL_STATE_MASK) >>
			     DSP_DBGCNTL_STATE_LOBIT;

		if (loop_val && loop_val == 0x0bad0add) {
			/* the firmware's own marker value, not a running
			 * counter (first seen under QEMU, normal on the card) */
			dev_info(chip->dev, "0x801c=0x%x: firmware marker, not a running loop\n",
				 loop_val);
			loop_val = 0;
		}

		/* halt=0xf with junk in 0x801c is what every cold card shows
		 * here; download normally (the old self-reset is gone) */
		if (loop_val && halt_state != 0) {
			dev_info(chip->dev, "halt=0x%x 0x801c=0x%x: downloading normally\n",
				 halt_state, loop_val);
			loop_val = 0;
		}

		/* Windows downloads every time (CtxHda, all captures); the
		 * old skips keyed on values a previous run leaves behind */
		if (loop_val && halt_state == 0)
			dev_info(chip->dev, "DSP audio loop was running (0x801c=0x%x): downloading anyway, as Windows\n",
				 loop_val);
	}
	if (dspload_is_loaded(chip))
		dev_info(chip->dev, "DSP firmware flag set from an earlier run: downloading anyway, as Windows\n");

	ret = ae9_request_fw(chip, &fw, DESKTOP_EFX_FILE, DESKTOP_EFX_SIZE);
	if (ret < 0) {
		dev_err(chip->dev, "firmware %s not found: %d\n",
			DESKTOP_EFX_FILE, ret);
		return ret;
	}

	if (fls_image_check(chip, fw, DESKTOP_EFX_FILE)) {
		release_firmware(fw);
		return -EINVAL;
	}
	fls = (const struct ae9_dsp_image_seg *)fw->data;

	dev_info(chip->dev, "downloading DSP firmware (%zu bytes)...\n",
		 fw->size);

	creative_dsp_prepare(chip);

	/*
	 * Clear the DSP firmware "loaded" flag at 0x40004 before downloading.
	 * After a self-reset the old Windows firmware left stale values in EXRAM
	 * (including 0x40004 from a previous session). The new firmware writes
	 * 0x40004=1 when it fully initialises. If the stale value is already 1,
	 * dspload_is_loaded() would return immediately — wrong state. More
	 * importantly, clearing it forces us to wait for the genuine firmware
	 * write, ensuring the 8051 actually started clean.
	 *
	 * Also clear 0x801c so the audio-loop counter starts at 0.
	 */
	/* (the clear above was the pre-Windows path, removed in cleanup
	 * round 3: Windows leaves both as found, and so do we) */

	dev_info(chip->dev, "dsp_load: calling dspload_image\n");
	for (attempt = 1; ; attempt++) {
		/* fail fast (2 s handshake) while another download can follow */
		chip->dsp_soft_left = tries - attempt;
		ret = dspload_image(chip, fls);
		chip->dsp_soft_left = 0;
		dev_info(chip->dev, "dsp_load: dspload_image ret=%d (download %u of %u)\n",
			 ret, attempt, tries);
		if (attempt >= tries || !dsp_soft_retry_wanted(chip, ret))
			break;
		dsp_soft_reset(chip, attempt, ret);
		creative_dsp_prepare(chip);
	}
	if (attempt > 1 && ret == 0)
		dev_info(chip->dev, "DSP load: download %u worked after DSP_INIT\n", attempt);
	release_firmware(fw);
	if (ret < 0) {
		dev_err(chip->dev, "DSP load failed: %d\n", ret);
		return ret;
	}

	timeout = jiffies + msecs_to_jiffies(8000); /* 8s: clean card needs more time */
	do {
		if (dspload_is_loaded(chip)) {
			dev_info(chip->dev, "DSP firmware downloaded and running\n");

			{
				unsigned int loop_val = 0, dbgcntl = 0;
				creative_dsp_chipio_read(chip, 0x801c, &loop_val);
				creative_dsp_chipio_read(chip, DSP_DBGCNTL_INST_OFFSET, &dbgcntl);
				dev_info(chip->dev,
					 "0x801c right after firmware: 0x%x%s DBGCNTL=0x%x halt=0x%x\n",
					 loop_val,
					 loop_val ? " (ALIVE!)" : " (dead)",
					 dbgcntl,
					 (dbgcntl & DSP_DBGCNTL_STATE_MASK) >> DSP_DBGCNTL_STATE_LOBIT);
			}

			/*
			 * 0x800000-0x8000fc (the firmware's SCP queue
			 * pointers, see the top of this file) is left alone
			 * after the boot, as Windows does. The old code zeroed
			 * it here when it read 0x0bad0add, which wiped those
			 * pointers (sentinel_clear, removed in 0.12.12).
			 */
			{
				unsigned int sentinel = 0;

				creative_dsp_chipio_read(chip, 0x800000,
							 &sentinel);
				if (sentinel == 0x0bad0add)
					dev_info(chip->dev,
						 "0x800000=0x0bad0add left alone after boot\n");
			}
			/*
			 * Wait for the 8051 to fully initialize its EXRAM
			 * SCP state after firmware boot. When EXRAM was zeroed
			 * (QEMU reset: 0x800000=0x0bad0add), the 8051 needs
			 * extra time to set up the SCP command/response queues.
			 * Poll VENDOR_DSPIO_STATUS until ready (up to 2s),
			 * then drain any stale responses.
			 */
			{
				unsigned int dspio_sts = 0;
				int t;
				for (t = 0; t < 200; t++) {
					msleep(10);
					dspio_sts = dsp_read(chip,
						WIDGET_DSP_CTRL,
						VENDOR_DSPIO_STATUS, 0);
					if (dspio_sts == VENDOR_STATUS_DSPIO_OK ||
					    dspio_sts == VENDOR_STATUS_DSPIO_SCP_RESPONSE_QUEUE_EMPTY)
						break;
				}
				dev_info(chip->dev,
					 "SCP ready after %dms (sts=0x%x)\n",
					 t * 10, dspio_sts);
			}
			dspio_clear_response_queue(chip);
			{
				unsigned int loop_val = 0, dspio_sts;
				creative_dsp_chipio_read(chip, 0x801c, &loop_val);
				dspio_sts = dsp_read(chip, WIDGET_DSP_CTRL,
						     VENDOR_DSPIO_STATUS, 0);
				dev_info(chip->dev,
					 "0x801c after SCP ready: 0x%x SCP=0x%x\n",
					 loop_val, dspio_sts);
			}
			return 0;
		}
		msleep(20);
	} while (time_before(jiffies, timeout));

	/*
	 * 0x40004 never became 1 — the 8051 started at a wrong PC due to a
	 * race in the CORB init verb replay during self-reset. The GCTL state
	 * is already clean from the first attempt, so a simple re-run of
	 * dsp_prepare + dspload_image will succeed reliably.
	 */
	dev_warn(chip->dev,
		 "DSP firmware load not confirmed — retrying once\n");
	{
		const struct firmware *fw2;
		const struct ae9_dsp_image_seg *fls2;

		if (ae9_request_fw(chip, &fw2, DESKTOP_EFX_FILE, DESKTOP_EFX_SIZE) == 0) {
			fls2 = (const struct ae9_dsp_image_seg *)fw2->data;
			if (!fls_image_check(chip, fw2, DESKTOP_EFX_FILE)) {
				unsigned long t2;

				dsp_soft_reset(chip, attempt, -ETIMEDOUT);
				creative_dsp_prepare(chip);
				creative_dsp_chipio_write(chip, 0x40004, 0);
				creative_dsp_chipio_write(chip, 0x801c,  0);
				if (dspload_image(chip, fls2) == 0) {
					t2 = jiffies + msecs_to_jiffies(8000);
					do {
						if (dspload_is_loaded(chip)) {
							dev_info(chip->dev,
								 "DSP firmware confirmed on retry\n");
							release_firmware(fw2);
							dspio_clear_response_queue(chip);
							return 0;
						}
						msleep(20);
					} while (time_before(jiffies, t2));
				}
			}
			release_firmware(fw2);
		}
	}
	dev_warn(chip->dev, "DSP firmware load not confirmed (0x40004 != 1)\n");
	return -ETIMEDOUT;
}

/* ------------------------------------------------------------------ */
/* Public: bring up DSP clocks + extensions (foundation test)	  */
/* ------------------------------------------------------------------ */
int creative_dsp_prepare(struct creative_chip *chip)
{
	/*
	 * Force-reset the firmware DMA stream before use.
	 * If a previous session crashed mid-transfer, the stream descriptor
	 * may be in an invalid state causing dma_prepare() to fail with
	 * -EINVAL. Explicitly stop and reset it here regardless of state.
	 */
	{
		u32 ctl = readl(chip->hda_regs + DSPLOAD_STREAM_BASE + AZX_REG_SD_CTL) & SD_CTL_WMASK;
		/* Stop DMA */
		writel(ctl & ~SD_CTL_DMA_START,
		       chip->hda_regs + DSPLOAD_STREAM_BASE + AZX_REG_SD_CTL);
		wmb();
		udelay(50);
		/* Assert stream reset, then deassert it; not confirmed: logged
		 * and counted, and the download's own reset (dma_prepare())
		 * fails the load if it still isn't */
		creative_ae9_sd_reset(chip, DSPLOAD_STREAM_BASE, ctl | SD_CTL_STREAM_RESET,
				      ctl & ~(SD_CTL_DMA_START | SD_CTL_STREAM_RESET), 100, 50,
				      "firmware stream before the download");
	}

	/* the pre-download replay already sent the codec verbs in Windows'
	 * order (CT extensions, clocks, flags, AFG resets, DSP init) */
	return 0;
}



/* ChipIO / DSPIO helpers used by Voice Clarity (restored after cleanup round 2) */
/*
 * One ChipIO control parameter. An id of 32 or more or a value of 8 or
 * more takes the two-verb form (0x717/0x718), sent once the ChipIO status
 * reads ready (chipio_send(): up to 1 s). Not ready by then: the pair is
 * dropped, as mainline's chipio_set_control_param() does, but no longer
 * silently: a dropped connection-point rate (Voice Clarity's MICOUT1, the
 * 96 kHz code) leaves the mic on its old rate until the next Voice Clarity
 * change.
 */
static void chipio_set_control_param(struct creative_chip *chip,
				     int param_id, int param_val)
{
	if (param_id < 32 && param_val < 8) {
		dsp_write(chip, WIDGET_CHIP_CTRL, VENDOR_CHIPIO_PARAM_SET,
			  (param_val << 5) | param_id);
	} else if (chipio_send(chip, VENDOR_CHIPIO_STATUS, 0) == 0) {
		dsp_write(chip, WIDGET_CHIP_CTRL,
			  VENDOR_CHIPIO_PARAM_EX_ID_SET, param_id);
		dsp_write(chip, WIDGET_CHIP_CTRL,
			  VENDOR_CHIPIO_PARAM_EX_VALUE_SET, param_val);
	} else {
		dev_warn_ratelimited(chip->dev, "ChipIO parameter 0x%02x = 0x%02x not sent: ChipIO not ready after 1 s\n",
				     param_id, param_val);
	}
}

static void chipio_set_conn_rate(struct creative_chip *chip, int connid,
				 int rate)
{
	chipio_set_control_param(chip, CONTROL_PARAM_CONN_POINT_ID, connid);
	chipio_set_control_param(chip, CONTROL_PARAM_CONN_POINT_SR, rate);
}

static int dspio_set_uint_param(struct creative_chip *chip, int mod_id,
				int req, unsigned int data)
{
	int ret = dspio_scp(chip, mod_id, 0x20, req, SCP_SET, &data,
			    sizeof(data), NULL, NULL);
	if (ret < 0) {
		u32 sts = dsp_read(chip, WIDGET_DSP_CTRL,
				   VENDOR_DSPIO_STATUS, 0);
		dev_info(chip->dev,
			 "set_uint_param mid=0x%x req=0x%x FAILED ret=%d sts=0x%x\n",
			 mod_id, req, ret, sts);
	}
	return ret;
}


/* ------------------------------------------------------------------ */
/* Voice Clarity and Voice Morphing (Creative's AE-9 names, Sound	  */
/* Blaster Command > Recording; the kernel's ca0132 calls the set	  */
/* CrystalVoice): the DSP's voice processing for the mic (XLR) path.	  */
/*									  */
/* The effects are DSP module 0x95 parameters, the same ones the	  */
/* kernel's ca0132 driver uses (Acoustic Echo Cancellation req 0, Noise */
/* Reduction 4, Smart Volume ("Mic SVM") 0x2c, Voice Morphing	  */
/* ("VoiceFX") 10-18; presets from ca0132.c). The AE-9 has no Voice	  */
/* Focus (Creative doesn't list it; ca0132 applies it to digital mics	  */
/* only). Windows sends them all with the effects off during recording */
/* (XLR recording capture, 2026-11-01), so the module is set up and	  */
/* only the switches change here.					  */
/*									  */
/* The master switch reroutes the mic: on, its connections run at	  */
/* 16 kHz through the voice processor (VIP source 1, module 0x80 req 5	  */
/* on); off, back to 96 kHz and module 0x80 req 0 = 3.0, Windows'	  */
/* recording value. The voice processor's output is 16 kHz data: with	  */
/* the mic-out connection at 96 kHz the DSP stretches it without	  */
/* filtering (mirror images above 8 kHz, metallic), at any other rate	  */
/* it passes it as is (a third of the data for a 48 kHz stream). So the */
/* recording runs at 16 kHz while Voice Clarity is on and the switch	  */
/* takes effect when a recording starts (tested 2026-11-05). Voice	  */
/* chat, not music: off by default.					  */
/* ------------------------------------------------------------------ */
#define CV_MID			0x95
#define CV_VOICEFX_REQ		0x0a	/* 9 values, reqs 10-18 */
#define MEM_CONNID_MICIN1	3
#define MEM_CONNID_MICOUT1	12
#define SR_16_000		0x04
#define FLOAT_THREE		0x40400000

/* The effects, by Creative's own enums (CtxHdC64.DLL, notes 13), ca0132's
 * map and Windows' capture 4 (unicorn VC report F4/F5, 2026-11-08; the
 * first map here was shifted by one): module 0x95 req 0x00 Acoustic Echo
 * Cancellation, 0x04 Noise Reduction (Windows sends 0x47/0x00 with it, as
 * ca0132 does), 0x2c Mic Smart Volume, 0x13 Mic EQ on (bands 0x14-0x1b). */
#define CV_AEC_REQ		0x00
#define CV_NR_REQ		0x04
#define CV_NR_LEVEL_REQ		0x05	/* Noise Reduction strength, 0.0 (Low) .. 1.0 (High) */
#define CV_SVM_REQ		0x2c
#define CV_MICEQ_ON_REQ		0x13
#define CV_MICEQ_REQ		0x14	/* 8 band gains in dB, 0x14-0x1b */

/* Voice Morphing: Sound Blaster Command's 18 voices (PresetConfig.json
 * VoiceFx, Creative's installer; names from its string table). Value 0 is
 * the on switch (0x95/0x0a), then Creative's 8 values for reqs 0x0b-0x12.
 * Robot matches Windows' captured values. */
static const struct { const char *name; u32 vals[9]; } cv_voicefx[] = {
	{ "Neutral",       { 0x00000000, 0x43C80000, 0x44AF0000, 0x44FA0000, 0x3F800000, 0x3F800000, 0x3F800000, 0x00000000, 0x00000000 } },
	{ "Male",          { 0x3F800000, 0x43C80000, 0x44AF0000, 0x44FA0000, 0x3F19999A, 0x3F866666, 0x3F800000, 0x00000000, 0x00000000 } },
	{ "Female",        { 0x3F800000, 0x43C80000, 0x44AF0000, 0x450AC000, 0x4017AE14, 0x3F6B851F, 0x3F800000, 0x00000000, 0x00000000 } },
	{ "Kid",           { 0x3F800000, 0x43C80000, 0x44AF0000, 0x44FA0000, 0x40400000, 0x3F28F5C3, 0x3F800000, 0x00000000, 0x00000000 } },
	{ "Elderly",       { 0x3F800000, 0x44324000, 0x44BB8000, 0x44E10000, 0x3FB33333, 0x3FB9999A, 0x3F800000, 0x3E3A29C7, 0x00000000 } },
	{ "Deep Voice",    { 0x3F800000, 0x43A9C5AC, 0x44AA4FDF, 0x44FFC000, 0x3EDBB56F, 0x3F99C4CA, 0x3F800000, 0x00000000, 0x00000000 } },
	{ "From Up North", { 0x3F800000, 0x43C80000, 0x44AF0000, 0x44FA0000, 0x3F800000, 0x3F800000, 0xBE538EF3, 0x00000000, 0x3E87676F } },
	{ "Unstable",      { 0x3F800000, 0x43C80000, 0x44AF0000, 0x44FA0000, 0x4017AE14, 0x3F6B851F, 0x40200000, 0x00000000, 0x00000000 } },
	{ "Emo",           { 0x3F800000, 0x43C80000, 0x44AF0000, 0x44FA0000, 0x3F800000, 0x3F800000, 0x3E4CCCCD, 0x00000000, 0x00000000 } },
	{ "Elf",           { 0x3F800000, 0x43C70000, 0x44AE6000, 0x45193000, 0x3F8E147B, 0x3F75C28F, 0x3F800000, 0x00000000, 0x00000000 } },
	{ "Dwarf",         { 0x3F800000, 0x43930000, 0x44BEE000, 0x45007000, 0x3F451EB8, 0x3F7851EC, 0x3F800000, 0x00000000, 0x00000000 } },
	{ "Demon",         { 0x3F800000, 0x43E28000, 0x44C10000, 0x45228000, 0x3F30A3D7, 0x40000000, 0x3F800000, 0x00000000, 0x00000000 } },
	{ "Infiltrator",   { 0x3F800000, 0x43480000, 0x44AB4000, 0x44FA0000, 0x3F9EB852, 0x3F87AE14, 0x3F800000, 0x3E051EB8, 0x00000000 } },
	{ "Brute",         { 0x3F800000, 0x43BF8000, 0x44B28000, 0x451F6000, 0x3F266666, 0x3FA7DB4D, 0x3F800000, 0x3CF5C28F, 0x00000000 } },
	{ "Orc",           { 0x3F800000, 0x43EA0000, 0x44A52000, 0x45098000, 0x3F28F5C3, 0x3FC00000, 0x3F800000, 0x00000000, 0x00000000 } },
	{ "Marine",        { 0x3F800000, 0x43C20000, 0x44906000, 0x44E70000, 0x3F4CCCCD, 0x3F8A3D71, 0x3F0A3D71, 0x00000000, 0x00000000 } },
	{ "Chipmunk",      { 0x3F800000, 0x43C80000, 0x44AF0000, 0x44FA0000, 0x3F800000, 0x3F1A043A, 0x3F800000, 0x00000000, 0x00000000 } },
	{ "Robot",         { 0x3F800000, 0x43C80000, 0x44AF0000, 0x44FA0000, 0x3FB26E98, 0x3F800000, 0xBC070111, 0x00000000, 0x00000000 } },
};

/* Mic EQ presets: 8 band gains (dB) for the bands Windows sets at boot
 * (0x1c-0x23 = 62 Hz ... 6 kHz). Captured: DM-1; the other nine presets
 * still to capture. */
/* Mic EQ: Sound Blaster Command's list and names (PresetConfig.json
 * VoiceEq + its string table, from Creative's installer), 8 band gains in
 * dB for module 0x95 reqs 0x14-0x1b. Captures: Preset 1 picked in session 3,
 * Preset DM-1 = the one Windows sent at boot (notes 05; "DM-1" there was
 * really Preset 10). "Off" = Mic EQ enable 0x95/0x13 off. */
static const struct { const char *name; s8 db[8]; } cv_miceq[] = {
	{ "Off",							{ 0, 0, 0, 0, 0, 0, 0, 0 } },
	{ "Preset 1 - Reduce Bass, harshness, improve clarity",	{ -3, -4, 0, 2, 3, -3, 4, 5 } },
	{ "Preset 2 - Reduce Bass, improve vocal and clarity",	{ -3, -4, 0, 2, 4, -2, 2, 4 } },
	{ "Preset 3 - Reduce harshness, improve vocal",		{ -2, -3, 3, 4, 4, -4, 3, 2 } },
	{ "Preset 4 - Reduce Bass, improve vocal",		{ -3, -5, 0, 4, 4, -3, 0, 0 } },
	{ "Preset 5 - Improve vocal, reduce harshness",		{ -2, -3, 2, 4, 4, 0, -3, 2 } },
	{ "Preset 6 - Reduce Bass, improve clarity",		{ -5, -4, -2, 0, 3, 4, 6, 7 } },
	{ "Preset 7 - Reduce vocal, improve bass/clarity",	{ 0, 3, -2, -4, -4, -2, 5, 7 } },
	{ "Preset 8 - Reduce harshness, improve vocal/clarity",	{ 0, 0, 2, 2, 3, -4, 2, 4 } },
	{ "Preset 9 - Reduce harshness, improve clarity",	{ 0, 0, 2, 2, -2, 0, -4, 4 } },
	{ "Preset 10 - Improve clarity",			{ 0, 2, -2, 0, 3, 5, 6, 5 } },
	{ "Preset DM-1 - Improve vocal and clarity",		{ 0, 8, 0, 12, 12, 4, 8, 10 } },
};

static u32 cv_float(int v)	/* small integer -> IEEE float bits */
{
	u32 sign = v < 0 ? 0x80000000 : 0, m = v < 0 ? -v : v, e = 0;

	if (!m)
		return 0;
	while (m >= 2 << e)
		e++;
	return sign | ((127 + e) << 23) | ((m << (23 - e)) & 0x7fffff);
}

/* The mic connections: Voice Clarity runs them at 16 kHz with module
 * 0x80 req 0 at 1.0; off puts them back at 96 kHz (Windows sends just
 * that, nothing to 0x80 or the DSP's mic streams). Caller holds
 * replay_mutex. */
/* Voice Clarity's DSP messages, paced as Windows sends them (2-3 ms
 * apart, capture 4 s8): sent back to back, a voice change (9 values) plus
 * the route-in filled the DSP's command queue (cv-morph, 2026-11-09:
 * "queue full ... kicking the DSP" on 3 of 6 voices). */
static int cv_set(struct creative_chip *chip, int mid, int req, u32 val)
{
	int ret = dspio_set_uint_param(chip, mid, req, val);

	usleep_range(2000, 3000);
	return ret;
}

/*
 * "Noise Reduction Capture Volume": Sound Blaster Command's Noise Reduction
 * slider on the AE-7 ("Low" .. "High"; s3boun3t's W3 part 2, seq
 * 15487-15511, and its Recording page): 0x95 req 0x05 = position / 100
 * (0.24, 0.11, 0 seen), sent alone while Noise Reduction is on, no switch
 * batch, no route change. 0 is its default (the slider's "Low" end, the
 * start-up table's 0.0), not Noise Reduction off (that is 0x95/0x04 +
 * 0x47/0x00). 100 = 1.0 ("High") follows from the /100 rule and the label:
 * not captured. The AE-9's start-up table sends the same 0x95/0x05 = 0, but
 * no AE-9 capture shows the slider: the AE-7 only for now.
 */
#define CV_NR_LEVEL_MAX		100
static bool cv_nr_level_board(const struct creative_chip *chip)
{
	return ae9_k2m_board(chip);	/* the AE-7's (and the AE-5's: the same Windows board class) */
}

/* v / 100 as IEEE-754 single bits, rounded to nearest (no FPU in the kernel):
 * Sound Blaster Command's values (24 -> 0x3e75c28f = 0.24f) */
static u32 cv_pct_f32(unsigned int v)
{
	u64 q;
	u32 mant;
	int p, e;

	if (!v)
		return 0;
	q = div_u64((u64)v << 40, 100);		/* v / 100 * 2^40 */
	p = fls64(q) - 1;
	e = p - 40;
	mant = (u32)((q + (1ULL << (p - 24))) >> (p - 23));	/* p >= 33: 24 bits, rounded */
	if (mant >> 24) {
		mant >>= 1;
		e++;
	}
	return ((u32)(e + 127) << 23) | (mant & 0x7fffff);
}

/* the strength, when Noise Reduction is on and the DSP doesn't hold it yet
 * (the start-up table leaves 0: cv.sent_nr); replay_mutex held */
static void cv_nr_level(struct creative_chip *chip)
{
	struct creative_ae9_cv *cv = &chip->cv;

	if (!cv->on || !cv->fx[1] || cv->sent_nr == (int)cv->nr_level)
		return;
	cv->sent_nr = cv_set(chip, CV_MID, CV_NR_LEVEL_REQ, cv_pct_f32(cv->nr_level)) ?
		      -1 : (int)cv->nr_level;
}

/*
 * The mic 1 mode (Windows' LineMic1Config apply, CtxHda FUN_00026f44):
 * 0x80/0x00 = 1.0 "mono mic into the voice processor" with the mic
 * connections at 16 kHz, 3.0 "mono mic, no voice processor" at 96 kHz (the
 * boot value). Voice Clarity off used to leave 1.0 with 96 kHz connections:
 * the hardware mic monitor then sounded crunchy (2026-11-09 uv1i A2).
 * The AE-5 with Line-In picked (ae9_ae5_line(); AE9_CV_WANT() is false
 * then): 0.0 at 96 kHz, the line mode, as Windows' and the kernel's ca0132
 * AE-5 Line-In set it, so a Voice Clarity change or a recording's stop
 * doesn't put the mic mode back under the line (creative_ae7_run.c,
 * ae5_input()). Returns the DSP message's result.
 */
static int cv_conns(struct creative_chip *chip, bool on)
{
	bool line = !on && ae9_ae5_line(chip);

	chipio_set_conn_rate(chip, MEM_CONNID_MICIN1, on ? SR_16_000 : SR_96_000);
	chipio_set_conn_rate(chip, MEM_CONNID_MICOUT1, on ? SR_16_000 : SR_96_000);
	return cv_set(chip, 0x80, 0x00, on ? FLOAT_ONE : line ? FLOAT_ZERO : 0x40400000 /* 3.0 */);
}

/*
 * The mic 1 mode as it stands now (cv_conns(): Voice Clarity's, the AE-5's
 * Line-In), replay_mutex taken here: the AE-5's input select sends it after
 * the switch chip, as Windows' does (creative_ae7_run.c, ae5_input()).
 * Returns 1 when the DSP didn't take the mode, else 0.
 */
int creative_ae9_cv_mic_mode(struct creative_chip *chip)
{
	int ret;

	if (!chip->dsp_done)
		return 0;
	mutex_lock(&chip->replay_mutex);
	ret = cv_conns(chip, AE9_CV_WANT(chip) || chip->cv.route_on);
	creative_dsp_chipio_addr_invalidate();
	mutex_unlock(&chip->replay_mutex);
	return ret < 0;
}

/* Recording start/stop with Voice Clarity on: the voice processor in
 * (module 0x80 req 5 = 1.0, VIP source 1) or out. Windows does this per
 * recording and never touches the DSP's mic streams 3/4 (switching those
 * on scrambled the 8051 router: tinny DSP mode, 2026-11-05 21:14).
 * Windows' timing: in ~0.1 s after the stream is set up, before the ADC
 * is bound; out ~30 ms after it is unbound; ~2-3 ms between messages. */
void creative_ae9_cv_route(struct creative_chip *chip, bool on)
{
	if (!chip->dsp_done)
		return;
	mutex_lock(&chip->replay_mutex);
	u32 st = 0;

	if (on) {
		cv_conns(chip, true);
		if (cv_set(chip, 0x80, 0x05, FLOAT_ONE) < 0)
			dev_warn(chip->dev, "Voice Clarity: the DSP didn't take the voice processor switch; this recording may be the plain mic\n");
		scp_get_u32(chip, MASTERCONTROL, 0x3d, &st);	/* Windows' status read */
		chipio_set_control_param(chip, CONTROL_PARAM_VIP_SOURCE, 1);
		/* the DSP now sets the voice processor up and takes no
		 * messages for a while: hold the next one (dspio_scp) */
		if (AE9_VC_QUIET_MS)
			chip->scp_quiet_until = jiffies + msecs_to_jiffies(AE9_VC_QUIET_MS);
	} else {
		/* Windows' recording stop (cap4 s8): VIP 0, 0x80/05 0, the
		 * status read, then the mic connections set to 16 kHz again and
		 * 0x80/00 back to 1.0. Without the last two a second route-in
		 * recorded the plain mic on the left and noise on the right
		 * (cv-order 2026-11-08, takes 5/6) */
		chipio_set_control_param(chip, CONTROL_PARAM_VIP_SOURCE, 0);
		cv_set(chip, 0x80, 0x05, FLOAT_ZERO);
		scp_get_u32(chip, MASTERCONTROL, 0x3d, &st);
		/* then the mic mode as it stands now (Windows' route-out,
		 * FUN_00016704: the source's config with the current master
		 * state): Voice Clarity still on = 16 kHz + 1.0 (a recording
		 * stop), off = 96 kHz + 3.0, here while the ADC is unbound.
		 * Setting 96 kHz only after the rebind left a running
		 * recording on the 16 kHz path (Kaiba, 0.12.3, 2026-11-09) */
		cv_conns(chip, AE9_CV_WANT(chip));
	}
	creative_dsp_chipio_addr_invalidate();
	mutex_unlock(&chip->replay_mutex);
	chip->cv.route_on = on;
	dev_info(chip->dev, "Voice Clarity: voice processor %s the recording (0x80/0x3d = 0x%x)\n",
		 on ? "in" : "out of", st);
	/* Windows binds the ADC 51-66 ms after the route-in (FUN_00016704's
	 * 50 ms wait; 18 route-ins at a recording start, 4 captures): the callers
	 * bind right after this */
	if (on)
		msleep(60);
}

/* Teardown (sleep, reboot, unload): the voice processor out of the mic
 * path, ~30 ms after the ADC unbind as at a recording stop, and the mic
 * connections back to 96 kHz (Voice Clarity off), so nothing of it is
 * left in the DSP or the router for the next start. */
void creative_ae9_cv_down(struct creative_chip *chip)
{
	bool conns = AE9_CV_WANT(chip) || chip->cv.route_on;

	if (!chip->dsp_done)
		return;
	if (chip->cv.route_on) {
		msleep(30);
		creative_ae9_cv_route(chip, false);
	}
	if (conns) {
		mutex_lock(&chip->replay_mutex);
		cv_conns(chip, false);
		creative_dsp_chipio_addr_invalidate();
		mutex_unlock(&chip->replay_mutex);
	}
}

/* Send the whole Voice Clarity state, in Windows' order: the master
 * (module 0x95 req 4 and module 0x47 req 0), Voice Morphing, each effect
 * (off unless the master is on), Mic EQ, then the mic connections. */
void creative_ae9_cv_apply(struct creative_chip *chip)
{
	struct creative_ae9_cv *cv = &chip->cv;
	bool routed_in = false;
	unsigned int i;

	if (!chip->dsp_done)
		return;
	AE9_CALL(chip, fx_lock, chip, true);	/* a board's lock before replay_mutex */
	mutex_lock(&chip->replay_mutex);
	/* Windows' order for every change (cap4 s8): Voice Morphing, Noise
	 * Reduction + 0x47/0x00, Echo Cancellation, Smart Volume, Mic EQ */
	/* the multi-value presets only when they change: resending all 17
	 * at every switch filled the DSP's command queue (cv-talk take 3,
	 * 2026-11-08); Windows sends them only on a preset change */
	/* a preset that didn't fully go out is sent again next time (-1) */
	if (cv->on && cv->voicefx) {
		if (cv->sent_voicefx != (int)cv->voicefx) {
			int err = 0;

			for (i = 0; i < 9; i++)
				err |= cv_set(chip, CV_MID, CV_VOICEFX_REQ + i,
					      cv_voicefx[cv->voicefx].vals[i]);
			cv->sent_voicefx = err ? -1 : (int)cv->voicefx;
		}
	} else {
		cv->sent_voicefx = cv_set(chip, CV_MID, CV_VOICEFX_REQ,
					  FLOAT_ZERO) ? -1 : 0;
	}
	cv_set(chip, CV_MID, CV_NR_REQ,
			     cv->on && cv->fx[1] ? FLOAT_ONE : FLOAT_ZERO);
	cv_set(chip, 0x47, 0x00,
			     cv->on && cv->fx[1] ? FLOAT_ONE : FLOAT_ZERO);
	cv_nr_level(chip);	/* the strength, if not the DSP's already */
	cv_set(chip, CV_MID, CV_AEC_REQ,
			     cv->on && cv->fx[0] ? FLOAT_ONE : FLOAT_ZERO);
	cv_set(chip, CV_MID, CV_SVM_REQ,
			     cv->on && cv->fx[2] ? FLOAT_ONE : FLOAT_ZERO);
	cv_set(chip, CV_MID, CV_MICEQ_ON_REQ,
			     cv->on && cv->miceq ? FLOAT_ONE : FLOAT_ZERO);
	if (cv->on && cv->sent_miceq != (int)cv->miceq) {
		int err = 0;

		for (i = 0; i < 8; i++)
			err |= cv_set(chip, CV_MID, CV_MICEQ_REQ + i,
				      cv_float(cv_miceq[cv->miceq].db[i]));
		cv->sent_miceq = err ? -1 : (int)cv->miceq;
	}
	creative_dsp_chipio_addr_invalidate();
	mutex_unlock(&chip->replay_mutex);
	/*
	 * A recording already running: switch the voice processor too, and
	 * set the mic connections after it. Going out, cv_route(false) leaves
	 * them at 16 kHz (Windows' recording stop), so the 96 kHz of "no
	 * effect" must come last, or every later plain recording ran through
	 * 16 kHz connections (unicorn mic report, 2026-11-08). Going in only
	 * on a 48 kHz stream (Windows records 0x31 with it), with the ADC
	 * bound again after the route, as at a recording start.
	 */
	/* not for the AE-7's Line-In recording: ADC 0x08 (cap_adc), no voice
	 * processor, and ADC 0x07 must stay unbound under it */
	if (chip->capture_substream && chip->cap_start_sent && !chip->cap_adc) {
		struct snd_pcm_runtime *rt = chip->capture_substream->runtime;

		bool in = AE9_CV_WANT(chip) && !cv->route_on && rt && rt->rate == 48000;
		bool out = !AE9_CV_WANT(chip) && cv->route_on;

		/* never with the ADC bound: unbind, switch, bind again */
		if (in || out) {
			u32 resp;

			creative_ae9_corb_send_verb_sync(chip, 0x10770600, &resp);
			msleep(20);	/* Windows: ~20 ms after the unbind */
			creative_ae9_cv_route(chip, in);	/* in: + Windows' 60 ms */
			creative_ae9_corb_send_verb_sync(chip, 0x10770600 |
							 (CREATIVE_CAP_STREAM_TAG << 4), &resp);
			routed_in = in;
		}
	}
	/* the route-in has just set the connections and 0x80/0x00 for Voice
	 * Clarity: sending them again would be the DSP message Windows never
	 * sends right after a route-in (dspio_scp would hold it 1 s) */
	if (!routed_in) {
		mutex_lock(&chip->replay_mutex);
		cv_conns(chip, AE9_CV_WANT(chip) || cv->route_on);
		creative_dsp_chipio_addr_invalidate();
		mutex_unlock(&chip->replay_mutex);
	}
	dev_info(chip->dev, "Voice Clarity %s (Acoustic Echo Cancellation %d, Noise Reduction %d, Smart Volume %d; Mic EQ %s; Voice Morphing %s)\n",
		 cv->on ? "on" : "off", cv->fx[0], cv->fx[1], cv->fx[2],
		 cv_miceq[cv->miceq].name, cv_voicefx[cv->voicefx].name);
	AE9_CALL(chip, fx_lock, chip, false);
}

/* private_value: 0 master, 1-3 effects, 4 Voice Morphing, 5 Mic EQ, 6 NR strength */
static int cv_info(struct snd_kcontrol *kc, struct snd_ctl_elem_info *ui)
{
	if (kc->private_value == 6) {
		ui->type = SNDRV_CTL_ELEM_TYPE_INTEGER;
		ui->count = 1;
		ui->value.integer.min = 0;
		ui->value.integer.max = CV_NR_LEVEL_MAX;
		return 0;
	}
	if (kc->private_value == 5) {
		static const char *names[ARRAY_SIZE(cv_miceq)];
		unsigned int i;

		for (i = 0; i < ARRAY_SIZE(cv_miceq); i++)
			names[i] = cv_miceq[i].name;
		return snd_ctl_enum_info(ui, 1, ARRAY_SIZE(cv_miceq), names);
	}
	if (kc->private_value == 4) {
		static const char *names[ARRAY_SIZE(cv_voicefx)];
		unsigned int i;

		for (i = 0; i < ARRAY_SIZE(cv_voicefx); i++)
			names[i] = cv_voicefx[i].name;
		return snd_ctl_enum_info(ui, 1, ARRAY_SIZE(cv_voicefx), names);
	}
	return snd_ctl_boolean_mono_info(kc, ui);
}

static int cv_get(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);
	unsigned long k = kc->private_value;

	if (k == 6)
		uv->value.integer.value[0] = chip->cv.nr_level;
	else if (k == 4)
		uv->value.enumerated.item[0] = chip->cv.voicefx;
	else if (k == 5)
		uv->value.enumerated.item[0] = chip->cv.miceq;
	else
		uv->value.integer.value[0] = k ? chip->cv.fx[k - 1] : chip->cv.on;
	return 0;
}

static int cv_put(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);
	struct creative_ae9_cv *cv = &chip->cv;
	unsigned long k = kc->private_value;

	if (creative_ae9_dead(chip))
		return -ENODEV;

	if (k == 6) {
		unsigned int v = clamp_t(long, uv->value.integer.value[0], 0, CV_NR_LEVEL_MAX);

		if (v == cv->nr_level)
			return 0;
		cv->nr_level = v;
		/* live while Noise Reduction is on (W3: alone); else stored,
		 * and cv_apply() sends it when Noise Reduction comes on */
		if (cv->on && cv->fx[1] && chip->dsp_done) {
			AE9_CALL(chip, fx_lock, chip, true);
			mutex_lock(&chip->replay_mutex);
			cv_nr_level(chip);
			creative_dsp_chipio_addr_invalidate();
			mutex_unlock(&chip->replay_mutex);
			AE9_CALL(chip, fx_lock, chip, false);
		}
		return 1;
	}
	if (k == 4 || k == 5) {
		unsigned int v = uv->value.enumerated.item[0];
		unsigned int *p = k == 4 ? &cv->voicefx : &cv->miceq;

		if (v >= (k == 4 ? ARRAY_SIZE(cv_voicefx) : ARRAY_SIZE(cv_miceq)))
			return -EINVAL;
		if (v == *p)
			return 0;
		*p = v;
	} else {
		bool v = !!uv->value.integer.value[0];
		bool *p = k ? &cv->fx[k - 1] : &cv->on;

		if (v == *p)
			return 0;
		*p = v;
	}
	/* effect changes only act with the master on; the master always */
	if (k == 0 || cv->on)
		creative_ae9_cv_apply(chip);
	return 1;
}

/*
 * Hardware mic monitoring (Windows' "LineMic1Monitor", CtxHda.sys
 * FUN_0002733c): one DSP message, module 0x80 req 0x0d = 1.0 / 0, sent
 * only with the DSP running; 0 at every boot. Windows re-applies the
 * voice processor route after it when that is in (FUN_000161fc). The DSP
 * mixes the mic into the output with no host round trip (zero delay).
 *
 * Monitor off after use, then SCP 0x37/0x23 = 1.0 (notes 68a-c, card test
 * uv32 2026-11-12, twice): 0x80/0x0d = 0 makes the DSP send 0x37/0x23 = 0,
 * which sets the mic tap's route word (module 0x44, S44+2) to 0 = nobody
 * drains its FIFO; 0x44 then returns before its left-to-right copy and
 * Voice Clarity records left ~20 dB low, right stale, until a DSP reload.
 * 0x23 = 1.0 puts the route back to 1, as a fresh DSP has it; the 0x37
 * mute stays 1.0 (monitor silent). Windows never turns this monitor on, so
 * it has no such message to copy.
 *
 * The AE-5 (AE9_CAP_MIC_MON since 2026-12-20): the same message on the same
 * DSP image (Windows' AE-5 start-up sends 0x80/0x0d = 0, capture 2026-12-16
 * post_dsp; LineMic1Monitor is CtxHda's generic DriverSettings value,
 * FUN_00015d64, no card check), its mic on ADC 0x07 too (pin 0x12). Sound
 * Blaster Command offers the AE-5 only Windows' "Listen to this device" (a
 * host loop), so this is ours, as on the AE-9. Its callers hold the board's
 * fx_lock (the AE-7 code's path_mutex: the record start/stop blocks it
 * sends run under it there): mic_monitor_put(), the AE-7 code's resume and
 * capture close.
 *
 * The AE-7 (since 0.15): the same, from the same evidence: Windows' AE-7
 * start-up sends 0x80/0x0d = 0 (W3 seq 5094, W5 seq 4914), Sound Blaster
 * Command has no switch for it (W3.12 and W5.9 were Windows' host loop),
 * the same DSP image, the mic on ADC 0x07 (pin 0x12). The monitor taps the
 * mic path: with "Multipurpose Input Select" on Line-In the jack goes to
 * pin 0x11 / ADC 0x08 and the monitor carries nothing [inf: 30/28 = 0x3f
 * moves the jack off pin 0x12]; uncaptured on the AE-7's card.
 * The AE-5's Line-In and Front Microphone stay on pin 0x12 / ADC 0x07, so
 * the monitor taps them as it taps the mic; whether it plays the line in
 * Line-In's mode (0x80/0x00 = 0.0) is untested [inf: it does; card step L8].
 */
void creative_ae9_mic_monitor_apply(struct creative_chip *chip)
{
	bool restored;

	if (!chip->dsp_done)
		return;
	/*
	 * The mic reaches the DSP only while ADC 0x07 is bound (2026-11-08:
	 * monitor with playback only was silent, with a recording open it
	 * played). Without a recording, bind it with Windows' record start
	 * block and no DMA; the headphone-profile wait checks running DMA,
	 * so it doesn't hold uploads back. A recording takes it over and
	 * its stop gives it back (creative_ae9_cap_hw_free).
	 *
	 * Order: on = bind the mic, let it settle, then mix it in; off = stop
	 * mixing, then release it. Mixing first played the half-started
	 * input for a moment: a split-second crunch at monitor-on
	 * (2026-11-09 uv1i A2).
	 */
	if (chip->cv.monitor && !chip->capture_substream && !chip->cv.mon_bound) {
		creative_ae9_capture_seq(chip, true);	/* level block once per DSP load */
		chip->cv.mon_bound = true;
		msleep(50);
	}
	mutex_lock(&chip->replay_mutex);
	dspio_set_uint_param(chip, 0x80, 0x0d,
			     chip->cv.monitor ? FLOAT_ONE : FLOAT_ZERO);
	creative_dsp_chipio_addr_invalidate();
	mutex_unlock(&chip->replay_mutex);
	restored = !chip->cv.monitor && chip->cv.mon_used;
	if (restored) {
		/* after the DSP's own rebuild for 0x0d (it sends 0x37/0x23 = 0);
		 * uv32 sent this seconds later, so give it a moment (uv37: route
		 * read back 1 after every off, 3 cycles) */
		msleep(50);
		mutex_lock(&chip->replay_mutex);
		dspio_set_uint_param(chip, 0x37, 0x23, FLOAT_ONE);	/* route back */
		creative_dsp_chipio_addr_invalidate();
		mutex_unlock(&chip->replay_mutex);
	}
	if (chip->cv.monitor)
		chip->cv.mon_used = true;	/* since this DSP load */
	if (!chip->cv.monitor && chip->cv.mon_bound && !chip->capture_substream) {
		creative_ae9_capture_seq(chip, false);
		chip->cv.mon_bound = false;
	}
	dev_info(chip->dev, "Mic Monitor %s%s%s\n", chip->cv.monitor ? "on" : "off",
		 chip->cv.mon_bound ? " (mic input held for it)" : "",
		 restored ? " (mic tap route restored: 0x37/0x23 = 1.0)" : "");
}

static int mic_monitor_get(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);

	uv->value.integer.value[0] = chip->cv.monitor;
	return 0;
}

static int mic_monitor_put(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);
	bool on = !!uv->value.integer.value[0];

	if (creative_ae9_dead(chip))
		return -ENODEV;

	if (on == chip->cv.monitor)
		return 0;
	chip->cv.monitor = on;
	AE9_CALL(chip, fx_lock, chip, true);	/* the AE-7 / AE-5: path_mutex (none on the AE-9) */
	creative_ae9_mic_monitor_apply(chip);
	AE9_CALL(chip, fx_lock, chip, false);
	return 1;
}

/*
 * Read-only, 0.12.3: "the monitor has been on since the DSP load, so Voice
 * Clarity records wrong with it off". Since 0.12.7 the monitor-off path
 * puts the DSP back (creative_ae9_mic_monitor_apply), so that never holds:
 * always 0. Kept so SbAe9-SBC (which shows a "power off" note while it
 * reads 1) and scripts reading it keep working.
 */
static int mic_monitor_used_get(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	uv->value.integer.value[0] = 0;
	return 0;
}

static const struct snd_kcontrol_new mic_monitor_used_control = {
	.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
	.name = "Mic Monitor Used Since Power-up",
	.access = SNDRV_CTL_ELEM_ACCESS_READ | SNDRV_CTL_ELEM_ACCESS_VOLATILE,
	.info = snd_ctl_boolean_mono_info,
	.get = mic_monitor_used_get,
};

static const struct snd_kcontrol_new mic_monitor_control = {
	.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
	.name = "Mic Monitor Playback Switch",
	.access = SNDRV_CTL_ELEM_ACCESS_READWRITE,
	.info = snd_ctl_boolean_mono_info,
	.get = mic_monitor_get,
	.put = mic_monitor_put,
};

int creative_ae9_cv_controls_add(struct creative_chip *chip)
{
	if (ae9_has(chip, AE9_CAP_MIC_MON))	/* the DSP's mic monitor: the AE-9's, AE-7's, AE-5's */
		snd_ctl_add(chip->card, snd_ctl_new1(&mic_monitor_control, chip));
	if (ae9_has(chip, AE9_CAP_MIC_MON)) {
		struct snd_kcontrol *kc = snd_ctl_new1(&mic_monitor_used_control, chip);

		if (kc)
			snd_ctl_add(chip->card, kc);	/* frees kc on error */
	}
	/* Creative's names (Sound Blaster Command > Recording) */
	static const char * const names[6] = {
		"Voice Clarity Capture Switch",
		"Acoustic Echo Cancellation Capture Switch",
		"Noise Reduction Capture Switch",
		"Mic Smart Volume Capture Switch",	/* "Smart Volume" there */
		"Voice Morphing Capture Enum",
		"Mic EQ Capture Enum",
	};
	struct snd_kcontrol_new kn = {
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.access = SNDRV_CTL_ELEM_ACCESS_READWRITE,
		.info = cv_info, .get = cv_get, .put = cv_put,
	};
	unsigned int i;
	int err;

	for (i = 0; i < ARRAY_SIZE(names); i++) {
		kn.name = names[i];
		kn.private_value = i;
		err = snd_ctl_add(chip->card, snd_ctl_new1(&kn, chip));
		if (err < 0)
			return err;
	}
	if (cv_nr_level_board(chip)) {	/* the slider under Noise Reduction (W3) */
		kn.name = "Noise Reduction Capture Volume";
		kn.private_value = 6;
		err = snd_ctl_add(chip->card, snd_ctl_new1(&kn, chip));
		if (err < 0)
			return err;
	}
	return 0;
}
