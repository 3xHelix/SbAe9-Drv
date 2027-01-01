// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (c) 2026 3xHelix
//
// Sound Blaster AE-7 (experimental): the board, its checks, its start
// after the firmware, its controls and their apply, its part of the AE-9
// lifecycle (shutdown, suspend, resume). #included at the end of
// creative_ae9_core.c, so it uses core.c's helpers (the router-chip waits,
// the stream drain, the DSP health line, the "Card Answering" and "Driver
// Health" controls) without exporting them.
//
// Opt-in: the id_table stays the AE-9's, so an AE-7 comes here only by a
// driver_override (the opt-in udev rule, ae-ae7-enable), and is run only
// with the option ae7=1; with ae7=0 ae9_board_lookup() (core.c) refuses it.
//
// The AE-5 and AE-5 Plus (experimental, the option ae5=1 and
// ae-ae5-enable, the same way): the AE-7's board ops and sequences with the
// AE-5's constants where its Windows capture (2026-12-16) differs
// (ae9_is_ae5(); creative_ae7.h's AE5_*), its own identify checks
// (creative_ae5_bringup_check(), creative_ae5_codecs_check()).
//

#include "creative_ae7.h"

/*
 * ae7= (the probe guard reads it, the AE-7's bring-up sets its level from
 * it): 0 = an AE-7 sent here is refused, the default; 1 = run it; 2-5 =
 * the test kits' values (their levels: identify, DSP-mode stereo, 6
 * channels, Direct Mode; 5 = kit 8's), run as 1 with one log line.
 */
int ae9_ae7_opt;
module_param_named(ae7, ae9_ae7_opt, int, 0444);
MODULE_PARM_DESC(ae7, "Sound Blaster AE-7, experimental: 0 = leave an AE-7 alone (default), 1 = run it (docs/AE7.md; ae-ae7-enable sets it); 2-5 (test kits) = 1");

/* the AE-7's level (AE7_MODE_*): set at each bring-up (creative_ae7_level()) */
int ae9_ae7_mode;

/*
 * ae5= (the probe guard reads it): 0 = an AE-5 / AE-5 Plus sent here is
 * refused, the default; 1 = run it; any other value is off, as 0: the
 * probe guard takes the card only with 1 and creative_ae5_bringup_check()
 * checks the same (whole-0.15 review N6: ae5=2 used to pass the guard
 * and then fail the probe). A plain on/off as ae7=, not an address
 * as zxr=: the AE-5's PCI subsystems (1102:0051, 1102:0191) are its own,
 * where the ZxR shares 1102:0010 with the Z; the bring-up then checks the
 * card's own IDs (BAR2+0x4, codec 1's subsystem) before it writes anything
 * else, so a ZxR (codec 0x11020033) is never taken for one.
 */
int ae9_ae5_opt;
module_param_named(ae5, ae9_ae5_opt, int, 0444);
MODULE_PARM_DESC(ae5, "Sound BlasterX AE-5 / AE-5 Plus support, experimental, opt-in: 0 = leave an AE-5 alone (default), 1 = run it (any other value: off); ae-ae5-enable sets it (docs/AE5.md)");

#ifdef AE9_TEST
/*
 * Test builds: the test kits' narrower levels on an AE-7 that ae7= runs
 * (1 identify, 2 DSP-mode stereo, 3 6 channels in DSP mode); 0 = ae7=1's
 */
static int ae7_test;
module_param(ae7_test, int, 0444);
MODULE_PARM_DESC(ae7_test, "Test build: an AE-7's test level (with ae7=1): 0 = as ae7=1 (default), 1 = identify it and stop, 2 = stereo in DSP mode only, 3 = 6 channels in DSP mode only");
#endif

/* the level ae7= (and a test build's ae7_test=) gives the card */
static int creative_ae7_level(void)
{
#ifdef AE9_TEST
	if (ae7_test >= AE7_MODE_IDENTIFY && ae7_test < AE7_MODE_DIRECT)
		return ae7_test;
#endif
	return AE7_MODE_DIRECT;
}

/*
 * ae7_lanes= (kit 10; an option of test builds only): the CA0132 DAC
 * ports for stream 0x0c's lanes c0..c5 (the DSP's processed output: front,
 * centre/LFE, rear by the AE-9's order), the second half (c6..cb, the 96
 * kHz second samples) the same + 8. Release builds keep the default. Default: Windows' map (AltDACMapping: e0,e1,e4,e5,e2,e3). Only
 * a permutation of e0..e5 with c0/c1 on e0/e1 is taken (the front lanes
 * never move, so a value can only move what the Rear and C/Sub jacks play
 * between them); anything else is ignored with a warning. 0644: a change
 * takes effect at the next DSP-mode stream start (the DAC muted and
 * checked, stream 0x0c's slots walked again, then the gate) or the next
 * bring-up; debugfs state's remap line says "as Windows" or "custom".
 */
static u8 ae7_lanes_want[6] = { 0xe0, 0xe1, 0xe4, 0xe5, 0xe2, 0xe3 };
static unsigned int ae7_lanes_gen;

/* six ports: c0/c1 on e0/e1, c2..c5 each of e2..e5 once */
static bool ae7_lanes_ok(const u8 *p)
{
	unsigned int k, seen = 0;

	if (p[0] != 0xe0 || p[1] != 0xe1)
		return false;
	for (k = 2; k < 6; k++) {
		if (p[k] < 0xe2 || p[k] > 0xe5 || (seen & BIT(p[k] - 0xe0)))
			return false;
		seen |= BIT(p[k] - 0xe0);
	}
	return true;
}

#ifdef AE9_TEST
/* "e0,e1,e4,e5,e2,e3" (hex, 0x optional): stored for the next start; -EINVAL: ignored */
static int ae7_lanes_store(const char *val)
{
	u8 p[6];
	char junk;

	if (sscanf(val, "%hhx,%hhx,%hhx,%hhx,%hhx,%hhx %c", &p[0], &p[1], &p[2], &p[3], &p[4],
		   &p[5], &junk) != 6 || !ae7_lanes_ok(p)) {
		pr_warn("snd-hda-codec-creative-ae9: ae7_lanes=%s ignored: six DAC ports for lanes c0..c5, a permutation of e0..e5 with c0/c1 on e0/e1 (Windows': e0,e1,e4,e5,e2,e3)\n",
			val);
		return -EINVAL;
	}
	memcpy(ae7_lanes_want, p, sizeof(p));
	WRITE_ONCE(ae7_lanes_gen, ae7_lanes_gen + 1);
	return 0;
}

static int ae7_lanes_set(const char *val, const struct kernel_param *kp)
{
	ae7_lanes_store(val);
	return 0;	/* ignored, not refused: a bad value must not stop the module's load */
}

static int ae7_lanes_get(char *buf, const struct kernel_param *kp)
{
	const u8 *p = ae7_lanes_want;

	return sysfs_emit(buf, "%02x,%02x,%02x,%02x,%02x,%02x\n", p[0], p[1], p[2], p[3], p[4], p[5]);
}

static const struct kernel_param_ops ae7_lanes_ops = {
	.set = ae7_lanes_set,
	.get = ae7_lanes_get,
};
module_param_cb(ae7_lanes, &ae7_lanes_ops, NULL, 0644);
MODULE_PARM_DESC(ae7_lanes, "Test build: AE-7, the CA0132 DAC ports of the DSP's lanes c0..c5 (Rear and C/Sub jacks), a permutation of e0..e5 with c0/c1 on e0/e1 (default Windows' e0,e1,e4,e5,e2,e3); takes effect at the next stream start in DSP mode");
#endif

/*
 * ae7_lanes= into the walk's table (both halves) when it changed since the
 * table was set; checked again (a write while copying: next time). true =
 * the table changed.
 */
static bool ae7_lanes_apply(struct creative_chip *chip)
{
	unsigned int gen = READ_ONCE(ae7_lanes_gen), k;
	u8 p[6];

	if (gen == chip->ae7.lanes_gen)
		return false;
	memcpy(p, ae7_lanes_want, sizeof(p));
	if (!ae7_lanes_ok(p))
		return false;
	chip->ae7.lanes_gen = gen;
	for (k = 0; k < 6; k++) {
		chip->ae7.lane_port[k] = p[k];
		chip->ae7.lane_port[k + 6] = p[k] + 8;
	}
	return true;
}

/* ------------------------------------------------------------------ */
/* Identify								  */
/* ------------------------------------------------------------------ */

static void ae7_plug_work(struct work_struct *w);
static void ae7_plug_controls_add(struct creative_chip *chip);
static void ae7_plugs_show(struct seq_file *m, struct creative_chip *chip);

/* the AE-7's settings at its first bring-up: the safe defaults */
static void creative_ae7_defaults(struct creative_chip *chip)
{
	if (chip->ae7.inited)
		return;
	chip->ae7.inited = true;
	mutex_init(&chip->ae7.path_mutex);
	INIT_DELAYED_WORK(&chip->ae7.plug_work, ae7_plug_work);
	chip->hu_att = AE7_ATT_DEFAULT;			/* -36 dB */
	chip->hu_att_out[0] = chip->hu_att_out[1] = AE7_ATT_DEFAULT;
	chip->hu_mute = 0;
	/* headphones (s3boun3t's ACM); the AE-5 the speakers, its Windows
	 * start's output */
	chip->ae7.out = ae9_is_ae5(chip) ? 0 : 1;
	chip->hu_output = chip->ae7.out;
	chip->ae7.gain = AE7_GAIN_DEFAULT;		/* Low */
	chip->ae7.filter = 0;				/* Fast, the K2M's power-on filter */
	chip->dac_filter = 0;
	chip->dac_filter_bits = ae7_filter_bits[0];
	chip->ae7.ch = ae9_ae7_mode == AE7_MODE_6CH ? 6 : 2;
	chip->ae7.direct_want = false;			/* DSP mode, the start-up's path */
	chip->ae7.dac01 = chip->ae7.dac0a = chip->ae7.dac0b = chip->ae7.dac40 = -1;
	chip->ae7.pin43 = chip->ae7.i2s_clk = chip->ae7.i2s_rate = chip->ae7.tx_ctl = -1;
	chip->ae7.out_sent = chip->ae7.gain_sent = chip->ae7.filter_sent = -1;
	chip->ae7.input = AE7_IN_MIC;			/* Windows' default */
	chip->ae7.input_sent = -1;
	chip->ae7.line_level = AE7_LINE_0DB;		/* W6's first Line-In switch: 0 dB */
	chip->ae7.att_sent = -1;
	chip->ae7.pins_state = -1;
	chip->ae7.sw_status = -ENODATA;			/* the AE-5's 30/f0: not read yet */
	memcpy(chip->ae7.lane_port, ae7_lane_win, sizeof(chip->ae7.lane_port));
}

#ifdef AE9_TEST
/*
 * Test level 1 (ae7_test=1): the transport check only. The controller
 * reset, the codec detect through the immediate-command interface
 * (STATESTS, codec 1's IDs), the controller back in reset. No BAR2 write,
 * no codec write, no DSP.
 */
static int creative_ae7_identify_only(struct creative_chip *chip)
{
	u32 want = ae9_is_ae5(chip) ? AE5_CODEC_SSID(chip->board->subsys) : AE7_CODEC_SSID;
	u32 ssid = 0;
	int ret;

	ret = creative_ae9_hw_reset(chip);
	if (ret < 0)
		goto out;
	creative_hda_writel(chip, AZX_REG_GCTL, AZX_GCTL_RESET | AZX_GCTL_UNSOL);
	msleep(CREATIVE_CODEC_PROBE_DELAY_MS);
	creative_hda_writeb(chip, AZX_REG_IRS, 0x5);
	creative_hda_writeb(chip, AZX_REG_IRS, 0x0);
	creative_hda_writeb(chip, AZX_REG_IRS, 0x4);
	chip->last_irs_ack = 0x6;
	creative_ae9_detect_codecs(chip);
	if (chip->codec_ok_mask & BIT(1))
		creative_ae9_icw_send_verb(chip, creative_ae9_verb(1, 1, AC_VERB_GET_SUBSYSTEM_ID, 0),
					   &ssid);
out:
	creative_hda_writel(chip, AZX_REG_GCTL, 0);	/* the controller back in reset */
	dev_info(chip->dev, "%s identify only (ae7_test=1): BAR2+0x4 0x%08x, BAR2+0x8 0x%x, STATESTS mask 0x%x (want 0x%x), codec 1 subsystem 0x%08x (want 0x%08x)%s; nothing else done. Load without ae7_test to run it\n",
		 ae7_short(chip), chip->bar2_id[2], chip->ae7.bar2_rev, chip->codec_mask,
		 AE7_CODEC_MASK, ssid, want,
		 ret < 0 ? ", controller reset FAILED" :
		 chip->codec_mask == AE7_CODEC_MASK && ssid == want ?
		 (ae9_is_ae5(chip) ? ": an AE-5, answering" : ": an AE-7, answering") :
		 ": NOT as expected");
	return -ENODEV;
}
#endif

/*
 * The bring-up's first step on an AE-7 (hw_bringup()'s bringup_check op):
 * BAR2+0x4 must read 0x0081xx (Windows reads it too; s3boun3t's card
 * 0x00810009), before any write; BAR2+0x8 picks the DAC's THD row. No bus
 * reset unless bus_reset=1: the AE-7's codec reports its own subsystem
 * without one (the AE-9's doesn't), and s3boun3t's working driver never
 * does one. Test level 1 stops after the identify. The gate on the board
 * ID is this one (before anything is written); core.c's "card alive" check
 * (after the bus reset if bus_reset=1, else right after this) reads it
 * again into the same chip->bar2_id[2] and only confirms it against the board's bar2_id (0x0081), besides its
 * own DesignWare I2C ID check, which stops the bring-up as on the AE-9.
 */
static int creative_ae7_bringup_check(struct creative_chip *chip, bool *do_reset)
{
	u32 id = creative_ext_readl(chip, AE7_BAR2_ID);
	u32 rev = creative_ext_readl(chip, AE7_BAR2_REV);

	if (ae9_ae7_opt < 1 || ae9_ae7_opt > AE7_OPT_MAX) {
		ae7_err(chip, "ae7=%d is not a valid value (0 off, 1 on): leaving the card alone\n",
			ae9_ae7_opt);
		return -ENODEV;
	}
	if (!chip->ae7.inited && ae9_ae7_opt > 1)
		dev_info(chip->dev, "ae7=%d is a test-kit value, treated as 1\n", ae9_ae7_opt);
	ae9_ae7_mode = creative_ae7_level();
	creative_ae7_defaults(chip);
	*do_reset = bus_reset > 0;
	chip->bar2_id[2] = id;		/* ae9_bar2_alive() reads it again (after the bus reset, if any) */
	chip->ae7.bar2_rev = rev;
	chip->ae7.thd_row = (rev >> 2) & 7;
	if ((id & AE7_BAR2_ID_MASK) != AE7_BAR2_ID_WANT) {
		ae7_err(chip, "BAR2+0x4 reads 0x%08x, not an AE-7's 0x0081xxxx: leaving the card alone\n",
			id);
		return -ENODEV;
	}
	dev_info(chip->dev, "AE-7 (experimental%s): BAR2+0x4 0x%08x (board revision 0x%02x), BAR2+0x8 0x%x (DAC row %u), bus reset %s\n",
		 ae9_ae7_mode == AE7_MODE_DIRECT ? "" : ", a test level", id, id & 0xff, rev,
		 chip->ae7.thd_row, *do_reset ? "on (bus_reset=1)" : "off");
#ifdef AE9_TEST
	if (ae9_ae7_mode == AE7_MODE_IDENTIFY)
		return creative_ae7_identify_only(chip);
#endif
	return 0;
}

/*
 * Codec 1's subsystem ID for the identity checks below, read after the
 * codec detect through the immediate-command interface (the CORB isn't
 * running yet). With the right codec mask, a failed read or an answer
 * that ok() doesn't take is read once more, AE7_SSID_RETRY_MS later,
 * with the interface armed again first (the IRS sequence the probe sends
 * before the codec detect), and both reads are logged; the caller
 * refuses the card only when the second read fails or is wrong too, so a
 * wrong card is still refused (after two reads). Seen on an AE-7
 * (2026-12-31, loaded in the same second it was unloaded): the detect's
 * subsystem read answered the vendor ID again and the next two reads, 200
 * ms apart without the interface armed again, got no answer; the card was
 * refused, and one reload later it came up. A wrong mask is not retried:
 * a second read can't change it. Returns the last read's result (0 or <0).
 */
#define AE7_SSID_RETRY_MS	100

static int ae7_codec1_ssid(struct creative_chip *chip, bool (*ok)(u32 ssid), u32 *ssid)
{
	u32 verb = creative_ae9_verb(1, 1, AC_VERB_GET_SUBSYSTEM_ID, 0);
	int ret;

	*ssid = 0;
	ret = creative_ae9_icw_send_verb(chip, verb, ssid);
	if (chip->codec_mask != AE7_CODEC_MASK || (!ret && ok(*ssid)))
		return ret;
	if (ret < 0)
		ae7_warn(chip, "codec 1 subsystem read failed (%d): reading it again in %u ms\n",
			 ret, AE7_SSID_RETRY_MS);
	else
		ae7_warn(chip, "codec 1 subsystem 0x%08x is not an %s's: reading it again in %u ms\n",
			 *ssid, ae7_short(chip), AE7_SSID_RETRY_MS);
	msleep(AE7_SSID_RETRY_MS);
	creative_hda_writeb(chip, AZX_REG_IRS, 0x5);
	creative_hda_writeb(chip, AZX_REG_IRS, 0x0);
	creative_hda_writeb(chip, AZX_REG_IRS, 0x4);
	chip->last_irs_ack = 0x6;
	*ssid = 0;
	ret = creative_ae9_icw_send_verb(chip, verb, ssid);
	if (!ret && ok(*ssid))
		ae7_info(chip, "codec 1 subsystem 0x%08x on the second read: taken\n", *ssid);
	else if (ret < 0)
		ae7_warn(chip, "codec 1 subsystem: the second read failed too (%d)\n", ret);
	return ret;
}

static bool ae7_ssid_ok(u32 ssid)
{
	return ssid == AE7_CODEC_SSID;
}

/* after the codec detect: codec 1 alone, with the AE-7's subsystem ID */
static int creative_ae7_codecs_check(struct creative_chip *chip)
{
	u32 ssid;

	ae7_codec1_ssid(chip, ae7_ssid_ok, &ssid);
	if (chip->codec_mask == AE7_CODEC_MASK && ae7_ssid_ok(ssid))
		return 0;
	ae7_err(chip, "codec mask 0x%x (want 0x%x), codec 1 subsystem 0x%08x (want 0x%08x): stopping\n",
		chip->codec_mask, AE7_CODEC_MASK, ssid, AE7_CODEC_SSID);
	return -ENODEV;
}

/* an AE-5 family ID (BAR2+0x4's high half, a PCI subsystem): the AE-5's or the AE-5 Plus's */
static bool ae5_family_id(u32 sub)
{
	return sub == CREATIVE_SUBSYS_AE5 || sub == CREATIVE_SUBSYS_AE5_PLUS;
}

/*
 * The AE-5's first step (hw_bringup()'s bringup_check op), as the AE-7's:
 * ae5= must be 1; BAR2+0x4 read before any write, its high half an AE-5's
 * (the AE-5 Plus's capture: 0x01910002, Windows reads it too); the AE-7's
 * defaults, the level ae7= would give (creative_ae7_level(): one level for
 * the driver), no bus reset unless bus_reset=1 (Windows' AE-5 start has
 * none: its codec reported 0x11020191 at once). BAR2+0x8 (0x2 on the
 * tester's card) is logged, not used: the AE-5's THD block is fixed.
 */
static int creative_ae5_bringup_check(struct creative_chip *chip, bool *do_reset)
{
	u32 id = creative_ext_readl(chip, AE7_BAR2_ID);
	u32 rev = creative_ext_readl(chip, AE7_BAR2_REV);

	if (ae9_ae5_opt != 1) {
		dev_err(chip->dev, "AE-5: ae5=%d is not a valid value (0 off, 1 on): leaving the card alone\n",
			ae9_ae5_opt);
		return -ENODEV;
	}
	ae9_ae7_mode = creative_ae7_level();
	creative_ae7_defaults(chip);
	*do_reset = bus_reset > 0;
	chip->bar2_id[2] = id;		/* ae9_bar2_alive() reads it again (after the bus reset, if any) */
	chip->ae7.bar2_rev = rev;
	chip->ae7.thd_row = 0;		/* not used on the AE-5 (ae7_thd()) */
	if (!ae5_family_id(id >> 16)) {
		dev_err(chip->dev, "AE-5: BAR2+0x4 reads 0x%08x, not an AE-5's 0x0051xxxx or 0x0191xxxx: leaving the card alone\n",
			id);
		return -ENODEV;
	}
	dev_info(chip->dev, "%s (experimental%s): BAR2+0x4 0x%08x (board revision 0x%02x), BAR2+0x8 0x%x, bus reset %s\n",
		 chip->board->subsys == CREATIVE_SUBSYS_AE5_PLUS ? "AE-5 Plus" : "AE-5",
		 ae9_ae7_mode == AE7_MODE_DIRECT ? "" : ", a test level", id, id & 0xff, rev,
		 *do_reset ? "on (bus_reset=1)" : "off");
	if ((id >> 16) != chip->board->subsys)
		dev_info(chip->dev, "AE-5: BAR2+0x4 names subsystem 0x%04x, the PCI subsystem is 0x%04x: run as an AE-5 (both are)\n",
			 id >> 16, chip->board->subsys);
#ifdef AE9_TEST
	if (ae9_ae7_mode == AE7_MODE_IDENTIFY)
		return creative_ae7_identify_only(chip);
#endif
	return 0;
}

/* an AE-5 codec subsystem: Creative's, with an AE-5 family ID */
static bool ae5_ssid_ok(u32 ssid)
{
	return (ssid >> 16) == PCI_VENDOR_ID_CREATIVE && ae5_family_id(ssid & 0xffff);
}

/*
 * after the codec detect: codec 1 alone, its subsystem ID an AE-5's
 * (0x11020191 on the AE-5 Plus; 0x11020051 expected on the AE-5, unseen:
 * either is taken). With the PCI subsystem the probe guard checked
 * (0x0051 / 0x0191), this is the second of the two IDs the AE-5 is known
 * by: the Recon3D, Z and ZxR share its PCI device (1102:0012), never these
 * codec IDs (the ZxR's 0x11020033).
 */
static int creative_ae5_codecs_check(struct creative_chip *chip)
{
	u32 ssid;

	ae7_codec1_ssid(chip, ae5_ssid_ok, &ssid);
	if (chip->codec_mask == AE7_CODEC_MASK && ae5_ssid_ok(ssid)) {
		if (ssid != AE5_CODEC_SSID(chip->board->subsys))
			dev_info(chip->dev, "AE-5: codec 1 subsystem 0x%08x on PCI subsystem 0x%04x: run as an AE-5 (both are)\n",
				 ssid, chip->board->subsys);
		return 0;
	}
	dev_err(chip->dev, "AE-5: codec mask 0x%x (want 0x%x), codec 1 subsystem 0x%08x (want 0x%08x or 0x%08x): not an AE-5, stopping\n",
		chip->codec_mask, AE7_CODEC_MASK, ssid, AE5_CODEC_SSID(CREATIVE_SUBSYS_AE5),
		AE5_CODEC_SSID(CREATIVE_SUBSYS_AE5_PLUS));
	return -ENODEV;
}

/*
 * The card's jacks that sense a plug (kit 10; L0a on the tester's AE-7:
 * bit 31 of GET_PIN_SENSE on pins 0x0b, 0x0f, 0x11 and 0x12; the
 * Center / Subwoofer jack's pin 0x10 never senses), by Creative's names,
 * with the unsolicited tag the start-up gives each pin (creative_ae7_seq.c:
 * 0x12 tag 1, 0x11 tag 2, 0x0b / 0x0f / 0x10 tag 5). The Audio Control
 * Module's leads plug into the last two (its headphone lead into
 * Headphone / Headset-out, its mic lead into Line-in / Mic-in; its own
 * jacks are passive). Their controls are "... Plugged", never "... Jack":
 * PipeWire switches outputs on those.
 * The AE-5 (ae7_plugs()) also reports the front-panel header's headphone
 * jack: pin 0x10 senses it (an AE-5 Plus tester's plug test; tag-5 events
 * on each front plug on the developer's card, 2026-12-24; the kernel's
 * ca0132 and Windows watch pin 0x10 for it too). The rear C/Sub jack
 * doesn't sense on the AE-5 either (a plug there gave no event, 2026-12-24).
 * A report only, as the others: no output switch, no GPIO change (Windows
 * drives the headphone amp's GPIO from this plug; ours keeps it on the
 * output select).
 * The AE-5's pin 0x11 jack has its own Creative name: the AE-5 guide calls
 * it the "Headphone Jack" (no headset), the AE-7's "Headphone /
 * Headset-out": ae5_name / ae5_ctl, used on an AE-5 when set (the
 * control without "Jack", as all of them).
 */
static const struct {
	u8 nid, tag;
	const char *where;	/* the log line's: "card " for the card's own jacks */
	const char *name;	/* the log's and debugfs state's */
	const char *ctl;	/* its read-only control */
	const char *ae5_name, *ae5_ctl;	/* the AE-5's, when it differs */
} ae7_jacks[AE7_PLUGS_MAX] = {
	{ 0x0b, 5, "card ", "Front", "Card Front Plugged" },
	{ 0x0f, 5, "card ", "Rear", "Card Rear Plugged" },
	{ 0x11, 2, "card ", "Headphone / Headset-out", "Card Headphone Headset-out Plugged",
	  "Headphone", "Card Headphone Plugged" },
	{ 0x12, 1, "card ", "Line-in / Mic-in", "Card Line-in Mic-in Plugged" },
	{ AE5_NID_FP_HP, 5, "", "front-panel headphone", "Front Panel Headphone Plugged" },	/* the AE-5 */
};

/* a jack's name (log, debugfs state) and its control's, by the board */
static const char *ae7_jack_name(const struct creative_chip *chip, unsigned int i)
{
	return ae9_is_ae5(chip) && ae7_jacks[i].ae5_name ? ae7_jacks[i].ae5_name : ae7_jacks[i].name;
}

static const char *ae7_jack_ctl(const struct creative_chip *chip, unsigned int i)
{
	return ae9_is_ae5(chip) && ae7_jacks[i].ae5_ctl ? ae7_jacks[i].ae5_ctl : ae7_jacks[i].ctl;
}

/* plug_work in AE7_PLUG_MS, while armed (from the start-up's end to a cancel) */
static void ae7_plug_kick(struct creative_chip *chip)
{
	if (READ_ONCE(chip->ae7.plug_armed) && !READ_ONCE(chip->unloading))
		queue_delayed_work(chip->wq, &chip->ae7.plug_work, msecs_to_jiffies(AE7_PLUG_MS));
}

/* ------------------------------------------------------------------ */
/* Optical Out Mirror (W7)						  */
/* ------------------------------------------------------------------ */

/* SPDIF1_SOURCE sent and counted; a send not read back holding it leaves
 * the card's value unknown (-1: sent again at the next apply) */
static void ae7_src_send(struct creative_chip *chip, bool on)
{
	chip->ae7.src_sends++;
	if (creative_ae7_spdif_src_send(chip, on, &chip->ae7.src_was) < 0) {
		chip->ae7.src_fails++;
		chip->ae7.src_sent = -1;
		return;
	}
	chip->ae7.src_sent = on;
}

/*
 * The board's spdif_source op (pcm.c's
 * ae9_spdif_out_apply_locked(), spdif_mutex held). pcm.c asks for 1 while
 * "Optical Out Mirror Switch" and "Optical Out Playback Switch" are on and
 * the optical PCM (device 4) has no stream, else 0: the mirror yields to
 * device 4 before 0x05 is bound (Windows never had both: what 1 does with
 * 0x05 bound is unknown). Direct Mode doesn't change it: Windows keeps 1
 * through Direct Mode on and off (W7.6-W7.8), and so does this (the S/PDIF
 * transmitter's hold only unbinds 0x05). Sent when it differs from what the
 * card holds; a failed send is tried again at the next apply. Not while the
 * card is down: creative_ae7_spdif_src_restore() sends it at the bring-up.
 */
static void creative_ae7_spdif_source(struct creative_chip *chip, bool on)
{
	unsigned int errs = 0;
	bool prime;

	chip->ae7.src_want = on;
	if (creative_ae9_dead(chip) || !chip->corb_buf || chip->suspended)
		return;
	/*
	 * The first 1 after a bring-up: converter 0x05 set up and let go
	 * first, as before every 1 that played (kit 16); not during optical
	 * out's hold (native DSD, and the AE-5's Direct Mode at 44.1/88.2 kHz:
	 * 0x05 stays unbound), then at the next 1. A 1 sent during the hold
	 * gets its set-up when the hold ends (its refresh asks for 1 again,
	 * which the card already holds): 0 first, as the bring-up's set-up has
	 * it, then the set-up, then 1 again. Without it the mirror switched on
	 * during the hold, or after it, stayed silent after the hold (found in
	 * a pre-release review). A set-up with a refused
	 * verb is tried once more, at the next apply (pcm.c applies at every
	 * prepare and release), then taken as done: no set-up at every stream.
	 */
	prime = on && !chip->ae7.src_primed && !READ_ONCE(chip->ae7.spdif_hold);
	if (chip->ae7.src_sent == on && !prime)
		return;
	if (prime) {
		if (chip->ae7.src_sent != 0) {
			ae7_src_send(chip, false);
			errs += chip->ae7.src_sent != 0;
		}
		errs += creative_ae7_spdif_prime(chip, true);
		ae9_8051_wait_idle(chip, "AE-7: after the optical converter's bind");
		errs += creative_ae7_spdif_prime(chip, false);
		ae9_8051_wait_idle(chip, "AE-7: after the optical converter's unbind");
		chip->ae7.src_primed = !errs || ++chip->ae7.src_prime_tries >= AE7_SRC_PRIME_TRIES;
	}
	ae7_src_send(chip, on);
}

/*
 * The start-up wrote SPDIF1_SOURCE = 0 (creative_ae7_seq.c): the mirror
 * again after every bring-up (load, resume, recovery) when it is on, with
 * converter 0x05 set up first (a resume's card lost it: kit 16, s3boun3t,
 * the mirror silent after a deep suspend though the card held 1). The
 * first playback start after it sends 1 once more
 * (creative_ae7_spdif_src_recheck()).
 */
static void creative_ae7_spdif_src_restore(struct creative_chip *chip)
{
	mutex_lock(&chip->spdif_mutex);
	chip->ae7.src_sent = 0;
	chip->ae7.src_primed = false;
	chip->ae7.src_prime_tries = 0;
	if (chip->ae7.src_want)
		creative_ae7_spdif_source(chip, true);
	WRITE_ONCE(chip->ae7.src_recheck, chip->ae7.src_sent == 1);
	mutex_unlock(&chip->spdif_mutex);
}

/*
 * The first playback start after a bring-up that sent the mirror's 1 (its
 * path set up: creative_ae7_play_start(), path_mutex held; spdif_mutex
 * after it, as ae7_spdif_hold_end()): the value read and 1 sent again,
 * once, the read logged. At boot the mirror was switched on after streams
 * had run; after the bring-up its 1 comes before the heartbeat's output
 * block and the first stream (kit 16).
 */
static void creative_ae7_spdif_src_recheck(struct creative_chip *chip)
{
	if (!READ_ONCE(chip->ae7.src_recheck))
		return;
	mutex_lock(&chip->spdif_mutex);
	if (chip->ae7.src_recheck && chip->ae7.src_want && chip->ae7.src_sent == 1) {
		chip->ae7.src_sent = -1;
		creative_ae7_spdif_source(chip, true);
		ae7_info(chip, "optical mirror: SPDIF1_SOURCE sent again at the first playback after the bring-up (it read 0x%x, holds %d)\n",
			 chip->ae7.src_was, chip->ae7.src_sent);
	}
	WRITE_ONCE(chip->ae7.src_recheck, false);
	mutex_unlock(&chip->spdif_mutex);
}

/* ------------------------------------------------------------------ */
/* AE-5 on-card LEDs (ae5_led, on by default)			  */
/* ------------------------------------------------------------------ */

/*
 * ae5_led= (read at probe): 1 = the controls "AE-5 On-Card LEDs" (15 bytes:
 * R, G, B per LED, LED 0 first; the kernel's ca0132 name and layout), "LED
 * Switch" and "LED Brightness" (0-100 %), on the card interface (the
 * default since 0.15.3); 0 = no LED controls and GPIO pins 2/3 never
 * written (the default until 0.15.2). LED 0 is the one farthest from the
 * bracket (the front-panel header's end), LED 4 the one nearest it: the
 * five sit behind the logo along the card's top edge, in order. With the
 * controls, nothing is sent until one of them changes: the card keeps the
 * colour it powered up with (red), or the one Windows left (the LEDs hold
 * their colour while the card has power), so the default changes nothing
 * on the card by itself.
 * alsactl restore writes the controls at boot, so a colour set once comes
 * back at every boot; it is sent again after every bring-up (a resume: the
 * card may have lost power). Nothing is sent at shutdown or unload, as
 * Windows: a warm reboot keeps the colour. Card-tested on an AE-5 Plus.
 */
static bool ae5_led = true;
module_param(ae5_led, bool, 0444);
MODULE_PARM_DESC(ae5_led, "Sound BlasterX AE-5 / AE-5 Plus: the on-card LED controls (\"AE-5 On-Card LEDs\", \"LED Switch\", \"LED Brightness\"); 1 = add them (default; the LEDs stay as they are until one is written), 0 = none, the LEDs never written");

/*
 * ae5_led_global= (debug): the 5-bit global brightness in every LED word's
 * header, 0-31. 31 (full) is the only value Windows sends: it dims by
 * scaling the colours, as "LED Brightness" does. Read at each frame. The
 * lower values work (1 = very dim, seen on an AE-5 Plus): a finer dimming
 * below what scaling the colours gives.
 */
static int ae5_led_global = 31;
module_param(ae5_led_global, int, 0644);
MODULE_PARM_DESC(ae5_led_global, "AE-5 LEDs (ae5_led=1), debug: the LED words' 5-bit global brightness, 0-31 (default 31, Windows' value); read at each frame");

/*
 * One GPIO pin (a 0x320 write names its pin: the others keep their level),
 * then the register read back: the write has landed and the level held
 * about a microsecond before the next one (Windows reads it back three
 * times after each write).
 */
static void ae5_led_pin(struct creative_chip *chip, u8 pin, bool on)
{
	writew((on ? 0x100 : 0) | pin, chip->ext_regs + AE5_BAR2_GPIO);
	(void)readw(chip->ext_regs + AE5_BAR2_GPIO);
}

/* 32 bits, most significant first: the data pin, then a clock pulse (the
 * APA102 takes the data at the clock's rising edge) */
static void ae5_led_word(struct creative_chip *chip, u32 w)
{
	int i;

	for (i = 31; i >= 0; i--) {
		ae5_led_pin(chip, AE5_LED_DAT, (w >> i) & 1);
		ae5_led_pin(chip, AE5_LED_CLK, true);
		ae5_led_pin(chip, AE5_LED_CLK, false);
	}
}

/* a colour byte at pct %, rounded (Windows dims this way, the header at 31) */
static u32 ae5_led_scale(u8 c, unsigned int pct)
{
	return (c * pct + 50) / 100;
}

/*
 * One frame, as Windows sends it (seen in a capture): 32 zero bits, the
 * five LED words (0b111 and the 5-bit global brightness, then Blue, Green,
 * Red; LED 0 first: the one farthest from the bracket), 32 zero bits (more
 * than the 3 extra clocks five LEDs need, and zeros can never read as a
 * sixth LED's header). "LED Switch" off sends black, as Windows' Lighting
 * off does. Ends with both pins low (the last bit is a 0, the clock's last
 * write low). 224 bits, 672 writes and as many reads: a few ms, process
 * context.
 */
static void ae5_led_frame(struct creative_chip *chip, const u8 *rgb, unsigned int pct, bool on)
{
	u32 hdr = AE5_LED_HDR | (u32)clamp_t(int, READ_ONCE(ae5_led_global), 0, 31) << 24;
	unsigned int i, k = on ? pct : 0;

	ae5_led_word(chip, 0);
	for (i = 0; i < AE5_LEDS; i++)
		ae5_led_word(chip, hdr | ae5_led_scale(rgb[3 * i + 2], k) << 16 |
			     ae5_led_scale(rgb[3 * i + 1], k) << 8 | ae5_led_scale(rgb[3 * i], k));
	ae5_led_word(chip, 0);
}

/*
 * led_work's body: the controls' state on the LEDs, when it is owed and
 * the card is up. Not while a bring-up runs or the card sleeps (dsp_done
 * 0, suspended), is gone or unloading: left owed, and the next bring-up's
 * end sends it (ae5_led_bringup(), then the heartbeat: ae5_led_tick()).
 * Not either when pins 2/3 aren't outputs (BAR2 0x304, which the bring-up
 * sets for every pin and nothing clears): read only, never written here,
 * so this can't undo a bring-up's read-modify-write of it. No lock with
 * the other GPIO writers (pin 0, the amp; pin 1): each write names its
 * pin, so theirs can fall between these without moving pins 2/3. A
 * bring-up or suspend that began during the frame leaves it owed again.
 */
static void ae5_led_run(struct creative_chip *chip)
{
	const u8 pins = BIT(AE5_LED_DAT) | BIT(AE5_LED_CLK);
	u8 rgb[AE5_LED_BYTES], oe;
	unsigned int pct;
	bool on;

	mutex_lock(&chip->ae7.led_mutex);
	if (!chip->ae7.led_owed) {
		mutex_unlock(&chip->ae7.led_mutex);
		return;
	}
	if (!chip->dsp_done || READ_ONCE(chip->suspended) || READ_ONCE(chip->unloading) ||
	    creative_ae9_dead(chip)) {
		chip->ae7.led_skips++;
		mutex_unlock(&chip->ae7.led_mutex);
		return;
	}
	oe = readb(chip->ext_regs + AE5_BAR2_GPIO_OE);
	if ((oe & pins) != pins) {
		chip->ae7.led_skips++;
		if (!chip->ae7.led_oe_warned)
			ae7_warn(chip, "LEDs: GPIO pins 2/3 not outputs (BAR2 0x304 = 0x%02x); frame not sent, left for the next bring-up\n",
				 oe);
		chip->ae7.led_oe_warned = true;
		mutex_unlock(&chip->ae7.led_mutex);
		return;
	}
	chip->ae7.led_owed = false;
	memcpy(rgb, chip->ae7.led_rgb, sizeof(rgb));
	pct = chip->ae7.led_pct;
	on = chip->ae7.led_on;
	mutex_unlock(&chip->ae7.led_mutex);

	ae5_led_frame(chip, rgb, pct, on);

	mutex_lock(&chip->ae7.led_mutex);
	chip->ae7.led_frames++;
	if (!chip->dsp_done || READ_ONCE(chip->suspended) || creative_ae9_dead(chip))
		chip->ae7.led_owed = true;
	if (!chip->ae7.led_logged)
		ae7_info(chip, "LEDs: the first frame sent (ae5_led=1): the controls drive the on-card LEDs from now on\n");
	chip->ae7.led_logged = true;
	dev_dbg(chip->dev, "AE-5: LEDs: frame %u, %s, %u%%, LED 0 %02x%02x%02x\n",
		chip->ae7.led_frames, on ? "on" : "off", pct, rgb[0], rgb[1], rgb[2]);
	mutex_unlock(&chip->ae7.led_mutex);
}

/* a bring-up's end (post_fw): the card may have lost power or been reset,
 * so a state set by a control goes out again (the heartbeat sends it) */
static void ae5_led_bringup(struct creative_chip *chip)
{
	if (!chip->ae7.led_inited)
		return;
	mutex_lock(&chip->ae7.led_mutex);
	if (chip->ae7.led_set)
		chip->ae7.led_owed = true;
	mutex_unlock(&chip->ae7.led_mutex);
}

/* the heartbeat (card up): an owed frame to led_work */
static void ae5_led_tick(struct creative_chip *chip)
{
	if (chip->ae7.led_inited && READ_ONCE(chip->ae7.led_owed) && !READ_ONCE(chip->unloading))
		queue_delayed_work(chip->wq, &chip->ae7.led_work, 0);
}

/* ------------------------------------------------------------------ */
/* After the firmware							  */
/* ------------------------------------------------------------------ */

/*
 * The AE-7's start after its firmware (creative_ae9_post_fw()'s op): the
 * boot handshake if not done, the stream drain (ours: a warm card holds
 * the last run's references), Windows' AE-7 set-up (creative_ae7_tail()),
 * the summary and DSP health lines, the failed DSP messages again; then
 * the first output select, after the ASI pin group (the DAC answers from
 * there), the volume, the DAC's mute gate, the LED, BAR2 0x1c (Windows'
 * last write of its first select). Nothing of the AE-9's head unit or
 * Direct Mode start. The DSP's output block and the effects follow from
 * the heartbeat (kit 10: one bracket, creative_ae7_fx.c), and in DSP mode
 * the gate waits for them; on a resume the fx state is the user's again.
 */
static void creative_ae7_post_fw(struct creative_chip *chip)
{
	struct ae9_tail tail;
	unsigned int dbg = 0, out;
	int ret, bad;

	creative_dsp_chipio_read(chip, 0x100e30, &dbg);
	if (!chip->hs_done) {
		ret = creative_dsp_boot_handshake(chip);
		dev_info(chip->dev, "fw_split: boot handshake %s (%d)\n",
			 ret ? "INCOMPLETE" : "complete", ret);
	}
	ae9_streams_drain(chip, ae9_is_ae5(chip) ? "before the AE-5 start-up, left by an earlier run" :
			  "before the AE-7 start-up, left by an earlier run");
	ae7_lanes_apply(chip);		/* ae7_lanes= for the start-up's walk */
	chip->ae7.sw_status = -ENODATA;	/* the AE-5's 30/f0: this start-up's read */
	creative_ae7_tail(chip, &tail);
	creative_dsp_chipio_read(chip, 0x100e30, &dbg);
	ae7_info(chip,
		 "start-up done: %u SCP msgs (%u failed, %u skipped), %u verbs (%u failed); DBGCNTL 0x%08x\n",
		 tail.msgs, tail.msg_err, tail.msg_skipped, tail.verbs, tail.verb_err, dbg);
	creative_ae9_dsp_health(chip, dbg);
	creative_ae9_tail_resend(chip, &tail);
	/* the AE-5's front-panel header, as the start-up read it (Windows reads
	 * it once there; nothing else follows from it here) */
	if (ae9_is_ae5(chip) && chip->ae7.sw_status < 0)
		ae7_info(chip, "front-panel header: not read (30/f0 not answered)\n");
	else if (ae9_is_ae5(chip))
		ae7_info(chip, "front-panel header: %s (30/f0 0x%02x, bit 2 %s)\n",
			 chip->ae7.sw_status & SW_STATUS_FP_ABSENT ? "not connected" : "connected",
			 chip->ae7.sw_status, chip->ae7.sw_status & SW_STATUS_FP_ABSENT ? "set" : "clear");

	/* the start-up's path: DSP mode at 96 kHz, as Windows' (phase 2's
	 * switches start from here; a resume's bring-up too) */
	chip->ae7.direct = false;
	chip->ae7.path_rate = AE7_DSP_RATE;
	WRITE_ONCE(chip->ae7.spdif_hold, false);	/* optical free again (kit 12) */
	chip->ae7.spdif_reclock = false;
	chip->ae7.path_ok = true;
	chip->ae7.bound = false;
	chip->ae7.s14 = false;
	chip->ae7.walked = chip->ae7.walk_want = 0;
	chip->ae7.levels_set = false;
	chip->ae7.dsp_ch = 0;		/* the start-up's DSP path: no stream bound yet */
	chip->ae7.dsd_path = false;	/* and not native DSD's (the start-up wrote 30/2b = 0) */
	chip->ae7.dsd_left = false;
	chip->ae7.sw_dsd = false;	/* (so the next start doesn't send it again, or refuse on it) */
	chip->ae7.mute_owed = false;	/* the start-up's DAC init muted it (ae7_dac_init()) */
	/* the DSP's output block: from the heartbeat, after the probe's
	 * (probe_done) or, on a resume, now's fx state; the gate waits for it */
	chip->ae7.block_sent = false;
	if (chip->ae7.fx_armed) {
		mutex_lock(&chip->ae7.path_mutex);
		chip->fx.dead = chip->dsp_halted;
		chip->fx.fails = 0;
		creative_ae7_fx_direct(chip, false);
		chip->ae7.fx_pending = chip->ae7.cal_pending = true;
		mutex_unlock(&chip->ae7.path_mutex);
	}
	out = READ_ONCE(chip->ae7.out);
	bad = creative_ae7_select(chip, out, false);
	bad += creative_ae7_volume(chip, out);
	chip->ae7.filter_sent = chip->ae7.filter;	/* every 48/07 carries it (dsp.c) */
	/* the start-up wrote 30/28 = 0 (ae7_dsp_loaded()): Line-In, when it is
	 * the mode, from the heartbeat (or a recording's open, first) */
	chip->ae7.input_sent = AE7_IN_MIC;
	/* the select wrote Low's trim (Windows' first); a saved gain other than
	 * Low comes from the heartbeat, and the gate after it */
	if (!bad && (chip->ae7.out_sent != 1 || chip->ae7.gain_sent == chip->ae7.gain))
		creative_ae7_unmute(chip);
	creative_ae7_led(chip, true);
	creative_ext_writel(chip, CREATIVE_REG_1C, AE7_BAR2_CTL_1C);
	creative_ae7_spdif_src_restore(chip);	/* optical mirror (W7) */
	/* the heartbeat applies whatever is still pending, and retries */
	queue_delayed_work(chip->wq, &chip->hb_work, msecs_to_jiffies(200));
	/* every jack read (at a resume: what changed while asleep), then on its events */
	atomic_set(&chip->ae7.plug_pending, BIT(ae7_plugs(chip)) - 1);
	WRITE_ONCE(chip->ae7.plug_armed, true);
	ae7_plug_kick(chip);
	ae5_led_bringup(chip);	/* the AE-5's LEDs, if a control set them (ae5_led=1) */
}

/* ------------------------------------------------------------------ */
/* Playback start (creative_ae7_pcm.c)					  */
/* ------------------------------------------------------------------ */

/*
 * The bind as the AE-9's DSP-mode start does it, without its router work
 * (0x18b008 is sent before, creative_ae7_hold_off(): in Direct Mode
 * Windows' stage 2 comes between the two): the router chip idle, the
 * format, the bind, idle again, the
 * format the router chip cached checked (the AE-9's 2026-11-07 fix: a quick
 * reopen at another format could leave the old one), repaired once. Returns
 * the format byte the router chip holds (< 0 unread).
 */
static int ae7_bind_checked(struct creative_chip *chip, u16 format)
{
	int got;

	ae9_8051_wait_idle(chip, "AE-7: before the bind");
	creative_ae7_bind(chip, format);
	chip->ae7.bound = true;
	ae9_8051_wait_idle(chip, "AE-7: after the bind");
	got = ae9_8051_xram_byte(chip, AE9_8051_LINK_HOST_FMT);
	if (got >= 0 && got != (format & 0xff)) {
		ae7_info(chip, "router chip kept the old stream format (0x%02x, stream 0x%02x): unbind and bind again\n",
			 got, format & 0xff);
		creative_ae7_unbind(chip);
		ae9_8051_wait_idle(chip, "AE-7: after the repair unbind");
		creative_ae9_dsp_rebind(chip, format);
		ae9_8051_wait_idle(chip, "AE-7: after the repair bind");
		got = ae9_8051_xram_byte(chip, AE9_8051_LINK_HOST_FMT);
	}
	return got;
}

/*
 * A stream's start in DSP mode (once per open, from the prepare): the DSP's
 * output unmuted, 0x18b008, the bind checked (ae7_bind_checked()); capture
 * B's six DSP-mode starts, the first after Direct Mode off too, are these
 * four steps only (the switch itself had re-clocked the I2S)
 */
void creative_ae7_stream_start(struct creative_chip *chip, u16 format)
{
	int got;

	creative_ae7_stream_unmute(chip);
	creative_ae7_hold_off(chip);
	got = ae7_bind_checked(chip, format);
	ae7_info(chip, "playback start, format 0x%04x (router chip 0x%02x%s)\n",
		 format, got & 0xff, got == (format & 0xff) ? "" : ", WRONG");
}

/* ------------------------------------------------------------------ */
/* Controls and their apply						  */
/* ------------------------------------------------------------------ */

/* the heartbeat applies a control change AE7_KICK_MS later (Windows' volume thread: 20 ms after a change) */
static void creative_ae7_kick(struct creative_chip *chip)
{
	if (!READ_ONCE(chip->unloading))
		mod_delayed_work(chip->wq, &chip->hb_work, msecs_to_jiffies(AE7_KICK_MS));
}

/* the heartbeat again in AE7_LOCK_POLL_MS: the gate waits for the DAC's lock (creative_ae7_unmute()) */
static void ae7_lock_poll(struct creative_chip *chip)
{
	if (!READ_ONCE(chip->unloading))
		queue_delayed_work(chip->wq, &chip->hb_work, msecs_to_jiffies(AE7_LOCK_POLL_MS));
}

/*
 * The gate at a start's end (the prepare, the stream not running yet), so
 * a path confirmed there plays from its first sample. Kit 8's first starts
 * unmuted ~110 ms after the path (the heartbeat 20 ms later, then the
 * gate's three DAC reads) with the stream already running: the login
 * sound lost its start. Only when the heartbeat has nothing to apply
 * before its gate (the output asked is the one selected, the volume and on
 * the headphones the gain acknowledged, the filter sent, the remap done,
 * the path confirmed, in DSP mode the output block sent); the gate's own
 * checks, unchanged, then decide. Not
 * so, refused, the level changed since it was sent (-ESTALE), or waiting
 * for the DAC's lock: the heartbeat, as before (its gate retries; the lock
 * poll).
 */
static void ae7_gate_at_start(struct creative_chip *chip)
{
	bool settled, stale;
	u8 want_att;
	int ret;

	if (chip->ae7.unmuted) {
		creative_ae7_kick(chip);
		return;
	}
	/* the output selected is the one picked, its level acknowledged, no
	 * Master write waiting (creative_ae7_want_att()) */
	want_att = creative_ae7_want_att(chip, chip->ae7.out_sent, NULL, &stale);
	settled = chip->ae7.out_sent >= 0 && !stale && chip->ae7.att_sent == want_att &&
		  (chip->ae7.out_sent != 1 || chip->ae7.gain_sent == chip->ae7.gain) &&
		  chip->ae7.filter_sent == chip->ae7.filter &&
		  chip->ae7.remapped == AE7_REMAP_SLOTS && chip->ae7.path_ok &&
		  (chip->ae7.direct || chip->ae7.block_sent);
	ret = settled ? creative_ae7_unmute(chip) : -EIO;
	if (ret == -EAGAIN)
		ae7_lock_poll(chip);
	else if (ret)
		creative_ae7_kick(chip);
}

/* ------------------------------------------------------------------ */
/* Phase 2: the playback path, Direct Mode or DSP (level 4)	  */
/* ------------------------------------------------------------------ */

/* a CA0132 read-back for the log and debugfs state: hex, "-" when not read */
static const char *ae7_rbw(char *buf, size_t n, int v)
{
	if (v < 0)
		return "-";
	snprintf(buf, n, "0x%x", v);
	return buf;
}

/*
 * The AE-5's volume after its path changed (into Direct Mode, back to DSP
 * mode), the DAC muted: the level moves between converter 0x02 and the DAC
 * (ae7_dac_vol()), so it is sent again for the output selected (the gate
 * then reads the new DAC bytes back). Not acknowledged: att_sent stays -1
 * and the heartbeat sends it again.
 */
static void ae5_path_volume(struct creative_chip *chip)
{
	if (!ae9_is_ae5(chip))
		return;
	chip->ae7.att_sent = -1;
	if (chip->ae7.out_sent >= 0)
		creative_ae7_volume(chip, chip->ae7.out_sent);
}

/*
 * Optical out held (converter 0x05 unbound) while Direct Mode plays 44.1 or
 * 88.2 kHz through the S/PDIF transmitter: the AE-5 only. The AE-7 plays
 * optical out alongside (card-tested); native DSD holds it on both.
 */
static bool ae7_spdif_hold_pcm(struct creative_chip *chip)
{
	return ae9_is_ae5(chip);
}

/*
 * A stream's start in Direct Mode (from its prepare: the stream not
 * running), in Windows' AE-7 order (capture B: 13 starts at 48 kHz, the
 * first after the switch with the clock, the 12 others without, all else
 * the same; capture Bw: 32 starts at all six rates, the first after each
 * rate change with the clock, the same-rate ones without; docs/dev/AE7.md
 * "Phase 2"), with ours around it:
 * - ours: a switch (into Direct Mode, or another rate) mutes the DAC first
 *   and confirms the mute by reading 48/07 back; unconfirmed, no switch
 *   (-EIO: the prepare fails, nothing changed). The gate
 *   (creative_ae7_unmute(): at the start's end, ae7_gate_at_start(), else
 *   from the heartbeat) unmutes only after all of the below went through,
 *   read back, and the DAC reports lock (waited for: AE7_LOCK_WAIT_MS;
 *   its first dac_lock_wait_ms here, before the stream runs, after a
 *   switch and at every 44.1 kHz-family start: creative_ae7_lock_wait());
 * - the generic stream start's first part: the DSP's output unmuted
 *   (Windows' parity), 0x18b008 (creative_ae7_hold_off());
 * - stage 2: the DSP's output stream 0x18 stopped where it runs (at every
 *   start, as Windows; Windows' SetDirect(1) stopped it at the switch,
 *   ours at the first start after it: creative_ae7_dsp_out_off()); ours,
 *   when it was stopped or the card wasn't in Direct Mode: the 8051 idle,
 *   no DSP route left on an I2S port (creative_ae7_ports_off()); stream
 *   0x05 to the DAC's I2S point (0x91, the S/PDIF transmitter, for the
 *   44.1 kHz family) and stream 0x14 (creative_ae7_direct_route());
 * - the generic start's second part: the format and the bind, checked
 *   (ae7_bind_checked());
 * - stage 3: the clocks and the DAC's input for the rate when it changed
 *   (creative_ae7_rate_clock()); the router walk of stream 0x05's slots
 *   (I2S rates; creative_ae7_direct_walk()); stream 0x14 on, ASI 7
 *   (creative_ae7_direct_on());
 * - ours: 48/01, 48/0a (48/0b), the CA0132's data pin and on I2S its
 *   clock descriptors read back (creative_ae7_path_check()); on S/PDIF the
 *   transmitter's control (creative_ae7_direct_on());
 * - into Direct Mode (from DSP mode): an fx bracket with the Direct block
 *   and the effects off (creative_ae7_fx_apply(), fx.direct on: kit 10).
 * A same-rate start that goes wrong mutes the DAC after (still before the
 * stream runs). Returns 0, or < 0 when nothing was switched.
 */
static int ae7_direct_start(struct creative_chip *chip, const struct ae7_rate *row, u16 format)
{
	bool change = !chip->ae7.direct || chip->ae7.path_rate != row->rate;
	unsigned int walked = 0, off = 0;
	int bad = 0, rb, got, s18;
	char p43[12], c1[12], c2[12], clk[40];

	if (change && creative_ae7_mute_checked(chip)) {
		chip->ae7.path_fails++;
		ae7_warn(chip, "Direct Mode at %u Hz refused: the DAC's mute isn't confirmed (48/07); nothing switched\n",
			 row->rate);
		return -EIO;
	}
	chip->ae7.path_ok = false;
	if (change)
		chip->ae7.path_switches++;
	/* the 44.1 kHz family goes through the S/PDIF transmitter. On the
	 * AE-7 optical out keeps playing alongside: converter 0x05 stays bound
	 * and the fibre keeps its own 48 kHz clock (card-tested at 44.1 and
	 * 88.2 kHz, either stream first, the analog output clean). The AE-5
	 * keeps the hold (converter 0x05 unbound before the transmitter is set
	 * up, ae7_spdif_hold_end() lets it go when the path changes) until it
	 * is tested on one; native DSD keeps it on both (creative_ae7_dsd_start()) */
	if (row->spdif && ae7_spdif_hold_pcm(chip)) {
		if (!chip->ae7.spdif_hold) {
			WRITE_ONCE(chip->ae7.spdif_hold, true);
			creative_ae9_spdif_out_refresh(chip);
		}
		/* the unbind read back at every such start (one verb): 0x05
		 * still bound leaves the path unconfirmed, so the gate keeps
		 * the DAC muted */
		bad += creative_ae9_spdif_out_check_unbound(chip) != 0;
	}
	creative_ae7_stream_unmute(chip);
	creative_ae7_hold_off(chip);
	s18 = creative_ae7_dsp_out_off(chip, &bad);
	if (!chip->ae7.direct || s18) {
		if (chip->ae7.direct)
			ae7_warn(chip, "Direct Mode: the DSP's output (stream 0x18) found running (Active 0x%02x): stopped\n",
				 s18 & 0xff);
		chip->ae7.direct = true;
		ae9_8051_wait_idle(chip, "AE-7: after stream 0x18's stop");
		mutex_lock(&chip->replay_mutex);
		off = creative_ae7_ports_off(chip, 0xc0, 0xe0);
		mutex_unlock(&chip->replay_mutex);
	}
	bad += creative_ae7_direct_route(chip, row);
	got = ae7_bind_checked(chip, format);
	bad += got != (format & 0xff);
	bad += creative_ae7_rate_clock(chip, row);
	chip->ae7.walk_want = row->spdif ? 0 : row->slots;
	if (!row->spdif) {
		mutex_lock(&chip->replay_mutex);
		walked = creative_ae7_direct_walk(chip, row->slots);
		mutex_unlock(&chip->replay_mutex);
	}
	chip->ae7.walked = walked;
	bad += creative_ae7_direct_on(chip, row);
	rb = creative_ae7_path_check(chip, row);
	chip->ae7.path_ok = !bad && !rb && walked == chip->ae7.walk_want;
	if (!chip->ae7.path_ok) {
		chip->ae7.path_fails++;
		if (!change)
			creative_ae7_mute_checked(chip);
	}
	if (row->spdif)
		snprintf(clk, sizeof(clk), "transmitter %s",
			 ae7_rbw(c1, sizeof(c1), chip->ae7.tx_ctl));
	else
		snprintf(clk, sizeof(clk), "I2S %s/%s", ae7_rbw(c1, sizeof(c1), chip->ae7.i2s_clk),
			 ae7_rbw(c2, sizeof(c2), chip->ae7.i2s_rate));
	ae7_info(chip, "Direct Mode, %u Hz (%s), format 0x%04x: router chip 0x%02x, %u of %u slots, DAC 48/01 0x%02x 48/0a 0x%02x, pin 0x43 %s, %s%s, %u DSP route(s) left on a DAC port switched off; %s\n",
		 row->rate, row->spdif ? "S/PDIF input" : "I2S", format, got & 0xff, walked,
		 chip->ae7.walk_want, chip->ae7.dac01 & 0xff, chip->ae7.dac0a & 0xff,
		 ae7_rbw(p43, sizeof(p43), chip->ae7.pin43), clk, change ? ", switched" : "", off,
		 chip->ae7.path_ok ? "path confirmed" :
		 "path NOT confirmed: the DAC stays muted (stop and start playback to try again)");
	/* into Direct Mode: the DSP's Direct block, its effects off (Windows'
	 * SetDirect(1) and the block after it), the DAC still muted */
	if (!chip->fx.direct) {
		creative_ae7_fx_direct(chip, true);
		creative_ae7_fx_apply(chip);
		ae5_path_volume(chip);
	}
	/* the DAC's lock is waited for from here: first at the prepare,
	 * before the stream runs (dac_lock_wait_ms, creative_ae7_lock_wait()),
	 * then by the gate for the rest of AE7_LOCK_WAIT_MS (creative_ae7_unmute()) */
	chip->ae7.lock_from = jiffies;
	if (chip->ae7.path_ok)
		creative_ae7_lock_wait(chip, row, change);
	ae7_gate_at_start(chip);
	return 0;
}

/*
 * Back to DSP mode (a DSP-mode rate's start with Direct Mode off, from its
 * prepare): the DAC muted and confirmed first (else -EIO, nothing
 * switched), stream 0x14 off if it still runs (stage 0), Windows'
 * SetDirect(0) (creative_ae7_dsp_path()), ours: the 8051 idle, any host
 * slot left on an I2S port switched off (creative_ae7_ports_off()), 48/01 =
 * 0x80, 48/0a = 0x05, PLL/PMU 0x43 = 0xc7 and the 96 kHz descriptors read
 * back; an fx bracket before (fx.direct still on: the effects zeroed) and
 * one after (DSP mode's output block, the effects back: kit 10). The gate
 * reopens through the heartbeat. Not
 * confirmed: the card counts as still in Direct Mode (muted), so the next
 * DSP-mode start leaves it again from the top.
 */
static int ae7_direct_leave(struct creative_chip *chip)
{
	unsigned int off;
	int bad, rb;

	if (creative_ae7_mute_checked(chip)) {
		chip->ae7.path_fails++;
		ae7_warn(chip, "Direct Mode off refused: the DAC's mute isn't confirmed (48/07); nothing switched\n");
		return -EIO;
	}
	chip->ae7.path_ok = false;
	chip->ae7.path_switches++;
	/* Windows zeroes the effects before SetDirect(0) and sends the output
	 * block after it (W2): a bracket with fx.direct still on, one after
	 * (the AE-5's first one: 80/04 = 1.0, ae7.leaving). The AE-5 sends
	 * the first one only with SBX on (cruise D); with SBX off there are
	 * no effects to zero and Windows sends none (own card 2026-12-20,
	 * 01:59:50). fx.sbx can't change here: the SBX switch is locked
	 * while fx.direct is on */
	chip->ae7.block_sent = false;
	if (!ae9_is_ae5(chip) || READ_ONCE(chip->fx.sbx)) {
		chip->ae7.leaving = true;
		creative_ae7_fx_apply(chip);
		chip->ae7.leaving = false;
	}
	creative_ae7_direct_stop(chip);
	bad = creative_ae7_dsp_path(chip);
	ae9_8051_wait_idle(chip, "AE-7: after the DSP path");
	mutex_lock(&chip->replay_mutex);
	off = creative_ae7_ports_off(chip, 0x00, 0x20);
	mutex_unlock(&chip->replay_mutex);
	chip->ae7.walked = chip->ae7.walk_want = 0;
	/* the Direct route left stream 0x05 at 2 channels; stream 0x18 runs
	 * fresh (a 6-channel stream's start sets 0x05's count, no rebuild) */
	chip->in05_ch = 2;
	chip->ae7.dsp_ch = 0;
	rb = creative_ae7_path_check(chip, NULL);
	chip->ae7.path_ok = !bad && !rb;
	chip->ae7.direct = !chip->ae7.path_ok;
	if (!chip->ae7.path_ok)
		chip->ae7.path_fails++;
	if (!chip->ae7.direct) {
		creative_ae7_fx_direct(chip, false);
		creative_ae7_fx_apply(chip);
		ae5_path_volume(chip);
	}
	ae7_info(chip, "Direct Mode off: DSP path at 96 kHz, DAC 48/01 0x%02x 48/0a 0x%02x, %u host slot(s) left on a DAC port switched off; %s\n",
		 chip->ae7.dac01 & 0xff, chip->ae7.dac0a & 0xff, off,
		 chip->ae7.path_ok ? "path confirmed" :
		 "path NOT confirmed: the DAC stays muted, the next stream leaves Direct Mode again");
	return 0;
}

/*
 * A DSP-mode stream with another channel count than the last one since the
 * DSP path was built (level 4: 2 <-> 6; kit 10): the AE-9's rule (restarting
 * stream 0x05 alone at the new count played static on the front,
 * 2026-11-04; its fix goes through Direct Mode and back) done the way a
 * Direct Mode round trip does it on the AE-7: the DAC (and the Rear/C-Sub
 * converters) muted and checked, else -EIO and nothing switched; the DSP's
 * output (stream 0x18) stopped, 150 ms (Windows' wait after leaving DSP
 * mode), the 8051 idle, no DSP route left on a DAC port, Windows'
 * SetDirect(0) (creative_ae7_dsp_path(): stream 0x05 to the DSP, stream
 * 0x18 started again), the path read back; the output block's bracket
 * again (as after Direct Mode off). The stream's start then sets stream
 * 0x05's count, binds, and the gate reopens. Not confirmed: muted, and the
 * next start rebuilds again.
 */
static int ae7_dsp_rebuild(struct creative_chip *chip, unsigned int ch)
{
	unsigned int off;
	int bad = 0, rb;

	if (creative_ae7_mute_checked(chip)) {
		chip->ae7.path_fails++;
		ae7_warn(chip, "%u-channel stream refused: the DAC's mute isn't confirmed (48/07); nothing switched\n",
			 ch);
		return -EIO;
	}
	chip->ae7.path_ok = false;
	chip->ae7.path_switches++;
	creative_ae7_dsp_out_off(chip, &bad);
	msleep(150);
	ae9_8051_wait_idle(chip, "AE-7: after stream 0x18's stop (channel count)");
	mutex_lock(&chip->replay_mutex);
	off = creative_ae7_ports_off(chip, 0xc0, 0xe0);
	mutex_unlock(&chip->replay_mutex);
	bad += creative_ae7_dsp_path(chip);
	ae9_8051_wait_idle(chip, "AE-7: after the DSP path (channel count)");
	rb = creative_ae7_path_check(chip, NULL);
	chip->ae7.path_ok = !bad && !rb;
	if (!chip->ae7.path_ok)
		chip->ae7.path_fails++;
	chip->ae7.dsp_ch = chip->ae7.path_ok ? 0 : chip->ae7.dsp_ch;
	ae7_info(chip, "stream now %u channels (was %u): DSP path rebuilt, %u DSP route(s) left on a DAC port switched off; %s\n",
		 ch, chip->in05_ch, off, chip->ae7.path_ok ? "path confirmed" :
		 "path NOT confirmed: the DAC stays muted, the next stream rebuilds again");
	/* the DSP's output block again, as after Direct Mode off */
	chip->ae7.block_sent = false;
	creative_ae7_fx_apply(chip);
	return 0;
}

/*
 * ae7_lanes= changed since the last walk (a DSP-mode start, kit 10): the
 * DAC (and the Rear/C-Sub converters) muted and checked, else -EIO and
 * nothing changed; the new table, stream 0x0c's slots walked again (the
 * heartbeat's walk: its checks, its 12-of-12 count for the gate, which
 * reopens after the start)
 */
static int ae7_lanes_rewalk(struct creative_chip *chip)
{
	unsigned int n;

	if (creative_ae7_mute_checked(chip)) {
		ae7_warn(chip, "ae7_lanes= not applied: the DAC's mute isn't confirmed (48/07)\n");
		return -EIO;
	}
	if (!ae7_lanes_apply(chip))
		return 0;
	mutex_lock(&chip->replay_mutex);
	n = creative_ae7_remap(chip);
	mutex_unlock(&chip->replay_mutex);
	ae7_info(chip, "ae7_lanes=%02x,%02x,%02x,%02x,%02x,%02x (%s): stream 0x0c's slots walked again, %u of %u\n",
		 chip->ae7.lane_port[0], chip->ae7.lane_port[1], chip->ae7.lane_port[2],
		 chip->ae7.lane_port[3], chip->ae7.lane_port[4], chip->ae7.lane_port[5],
		 memcmp(chip->ae7.lane_port, ae7_lane_win, AE7_REMAP_SLOTS) ? "custom" : "Windows'",
		 n, AE7_REMAP_SLOTS);
	return 0;
}

/*
 * A playback start (the prepare, once per open, rate and format): Direct
 * Mode at level 4 when its switch is on, or for a rate DSP mode doesn't
 * play (192/384 kHz: creative_ae7_dsp_rate(); the open offered those only
 * with the switch on: a stream opened so stays in Direct Mode until it
 * stops); else DSP mode, leaving Direct Mode first if
 * the card is in it. A start sent before on this open (a restart after a
 * Direct Mode switch, or new hw_params) is stopped first. -EINVAL: a rate
 * the level refuses (creative_ae7_rate_row()). A 6-channel stream (level 4,
 * kit 10) is DSP mode's whatever the switch says (Direct Mode is stereo);
 * a DSP-mode stream with another count than the last since the DSP path
 * was built rebuilds it first (ae7_dsp_rebuild()). After native DSD64
 * (creative_ae7_dsd_stop() left the path unknown: path_rate 0, not
 * confirmed) every start sets its path up from the top; the switch
 * chip's DSD route goes off first if DSD's stop didn't get it
 * acknowledged (Windows' SetFormat with isDSD = 0, FUN_0003be94 ->
 * FUN_0003e2dc(0)): refused, -EIO and nothing switched (the DAC stays
 * muted since DSD's stop).
 */
static int ae7_play_start(struct creative_chip *chip, const struct ae7_rate *row, u16 format)
{
	/* 6 channels: the link format's count (a DSP-mode stream: 44.1-96 kHz;
	 * 384 kHz stereo is 4 channels at 192 kHz on the link) */
	unsigned int ch = (format & 0xf) == 5 ? 6 : 2;
	bool direct = ae9_ae7_mode >= AE7_MODE_DIRECT && ch == 2 &&
		      (READ_ONCE(chip->ae7.direct_want) || !creative_ae7_dsp_rate(row->rate, ae9_ae7_mode));
	int err;

	creative_ae7_play_stop(chip);
	if (chip->ae7.sw_dsd) {
		if (ae7_dac(chip, AE7_SW, SW_DSD, 0)) {
			chip->ae7.path_fails++;
			ae7_warn(chip, "playback refused: the switch chip's DSD route off (30/2b = 0) isn't acknowledged; nothing switched\n");
			return -EIO;
		}
		chip->ae7.sw_dsd = false;
	}
	chip->ae7.dsd_left = false;
	chip->ae7.stay_logged = false;
	chip->ae7.start_direct = direct;
	chip->ae7.lock_wait = false;
	/* every start gives the gate its full budget again (10 retries 200
	 * ms apart): a path that once ran it out (a DAC slow to lock) would
	 * otherwise get one try per start (R2's D3) */
	chip->ae7.gate_fails = 0;
	if (direct)
		return ae7_direct_start(chip, row, format);
	if (chip->ae7.direct) {
		err = ae7_direct_leave(chip);
		if (err < 0)
			return err;
	} else if (ae9_ae7_mode >= AE7_MODE_DIRECT && chip->ae7.dsp_ch && chip->ae7.dsp_ch != ch) {
		err = ae7_dsp_rebuild(chip, ch);
		if (err < 0)
			return err;
	}
	if (READ_ONCE(ae7_lanes_gen) != chip->ae7.lanes_gen && !ae9_is_ae5(chip)) {
		err = ae7_lanes_rewalk(chip);
		if (err < 0)
			return err;
	}
	if ((format & 0xf) == 1 || chip->in05_ch == 2)
		creative_ae9_dsp_in_channels(chip, format);
	creative_ae7_stream_start(chip, format);
	chip->in05_ch = ch;
	chip->ae7.dsp_ch = ch;
	if (!chip->ae7.unmuted)
		ae7_gate_at_start(chip);
	return 0;
}

/*
 * Optical out's hold ends at a PCM start that no longer needs it: on the
 * AE-7 any PCM start after native DSD; on the AE-5 a start on another path
 * or rate than Direct Mode at 44.1/88.2 kHz. Converter 0x05 may play again
 * (pcm.c)
 */
static void ae7_spdif_hold_end(struct creative_chip *chip)
{
	/* (in Direct Mode a rate of 0 is unknown: a clock set-up that went
	 * wrong, or native DSD's stop; the hold stays until a start confirms
	 * a rate) */
	if (!chip->ae7.spdif_hold || chip->ae7.dsd_path || (chip->ae7.direct &&
	    (!chip->ae7.path_rate || (ae7_spdif_hold_pcm(chip) &&
	     (chip->ae7.path_rate == 44100 || chip->ae7.path_rate == 88200)))))
		return;
	WRITE_ONCE(chip->ae7.spdif_hold, false);
	creative_ae9_spdif_out_refresh(chip);
}

int creative_ae7_play_start(struct creative_chip *chip, unsigned int rate, u16 format)
{
	const struct ae7_rate *row = creative_ae7_rate_row(rate, ae9_ae7_mode);
	int err;

	if (!row) {
		ae7_info(chip, "%u Hz refused (it plays %s)\n", rate,
			 ae9_ae7_mode >= AE7_MODE_DIRECT ? "44.1/48/88.2/96/192/384 kHz" : "48 kHz");
		return -EINVAL;
	}
	mutex_lock(&chip->ae7.path_mutex);
	err = ae7_play_start(chip, row, format);
	ae7_spdif_hold_end(chip);
	if (!err)
		creative_ae7_spdif_src_recheck(chip);
	mutex_unlock(&chip->ae7.path_mutex);
	return err;
}

/*
 * A start's stop (the stream's release, a restart, the power-down):
 * converter 0x02 unbound (Windows at a stream's stop), and in Direct Mode
 * stream 0x14 stopped (stage 0)
 */
void creative_ae7_play_stop(struct creative_chip *chip)
{
	if (!chip->ae7.bound)
		return;
	creative_ae7_unbind(chip);
	chip->ae7.bound = false;
	if (chip->ae7.direct)
		creative_ae7_direct_stop(chip);
}

/* ------------------------------------------------------------------ */
/* Native DSD64 (pcm_dsd, Direct Mode; creative_ae7_pcm.c)		  */
/* ------------------------------------------------------------------ */

/*
 * The card's side of a native DSD64 stream's start (its prepare, once per
 * open; the caller holds dsd_mutex). Windows plays DSD64 on the AE-7 with
 * the AE-9's code: CtxDsd64.dll (no board check) through CtxHda's DSD
 * stream class (FUN_0012fa08; SetState RUN -> run prep FUN_0002d694 with
 * isDSD = 1), the board class being the AE-7's (CBoard vtable 0x114870;
 * codec slot 0x38 FUN_0003159c = "DSD capable"). The stream is the
 * AE-9's: 6 x 16 bit at 88.2 kHz (0x4815), taken by the CA0113's I2S
 * wrapper in BAR2 (channels 2/3, data on GPIO 6/7), pcm.c's packing. The
 * order, from the AE-7 board's functions (decompiled; no AE-7 DSD capture
 * yet):
 * - ours: the DAC muted and the mute confirmed (creative_ae7_mute_checked(),
 *   else -EIO and nothing switched);
 * - SetState RUN's first step (FUN_0012ff98 -> FUN_00022778, before the
 *   SetFormat): 0x18b008 read, bit 3 cleared, written back
 *   (creative_ae7_hold_off(), as every AE-7 start and the AE-9's DSD
 *   start); not the PCM start's DSP output unmute (SCP 0x96/0x3a, which
 *   Windows' DSD stream class skips);
 * - ours: BAR2 0x100/0x104 saved and the I2S
 *   output off until the stream runs (the AE-9's: Windows' first DSD start
 *   after boot finds it on); optical out's converter 0x05 held unbound, as
 *   in Direct Mode at 88.2 kHz (the S/PDIF transmitter is on this path);
 * - SetFormat (FUN_0003be94) with isDSD: 48/01 = 0x83 (the K2M's DSD
 *   input, FUN_000387e8(1, 0x83)), then the switch chip's 0x2b = 0x3f (board
 *   slot 0x250, FUN_0003e2dc -> item 0xd), where the AE-9 sets GPIO pin 1;
 * - stage 2 (FUN_0003c318): stream 0x18 stopped (FUN_00039a48(0);
 *   creative_ae7_dsp_out_off(); ours, as a Direct start: no DSP route left
 *   on an I2S port); stream 0x05 0x43 -> 0x91 (the S/PDIF transmitter: dst
 *   0x91 "for DSD") with the SetFormat's 6 channels, 0x91 at 88.2 kHz;
 *   stream 0x14 0x43 -> 0, 0 at 96 kHz, 2 channels (creative_ae7_dsd_route());
 * - converter 0x02's format 0x4815 and the bind (FUN_000206ec,
 *   FUN_000203a4; ae7_bind_checked(): the router chip's copy checked);
 * - stage 3 (FUN_0003c4a4): FUN_0003c8cc(88200) when the card's clocks
 *   aren't there yet: FUN_0003cbcc (the 44.1 kHz family clock and the
 *   transmitter's words, k = 1), 48/0a = 0x05, no 48/01 in DSD
 *   (creative_ae7_dsd_clock()), and the I2S wrapper's 16-bit words and rate
 *   code 88.2 kHz (BAR2 0x100 bits 28, 31:29; Windows' slots 0x38 / 0x40,
 *   with the clock only, ours always: the AE-9's); the transmitter's control
 *   read and written back (+0x60, the 44.1 kHz family; creative_ae7_dsd_tx());
 *   "enter DSD routing" (FUN_0003c71c: GPIO 6/7 to their I2S function,
 *   channels 2/3 flushed, 0x104 = the stream's slots 0 and 2, 0x100 bits
 *   6/7 then 14/15; creative_ae7_dsd_i2s_route()), 48/01 = 0x83 again; no
 *   stream 0x14 start in DSD; ASI 7 (creative_ae7_dsd_asi(); the AE-9's
 *   board sends 0x0f there);
 * - ours: 48/01, 48/0a and the DAC's data pin read back
 *   (creative_ae7_dsd_check()); coming from DSP mode, the fx bracket into
 *   Direct Mode, as a Direct start's.
 * The DAC stays muted here. Windows' stage 4 unmutes it and its slot 0xd8
 * (FUN_0002d878 -> FUN_00035680(1)) turns the I2S output on after RUN; ours:
 * the trigger turns the output on and kicks the heartbeat, whose gate
 * (creative_ae7_unmute()) unmutes only while the stream runs, with the
 * volume read back and the DAC locked to its DSD input. Returns 0, or < 0
 * when nothing was switched.
 */
int creative_ae7_dsd_start(struct creative_chip *chip)
{
	const struct ae7_rate *row = creative_ae7_rate_row(AE7_DSD_RATE, ae9_ae7_mode);
	unsigned int ports = 0;
	int bad = 0, rb, got, ran;
	char p43[12];

	if (!row)
		return -EINVAL;
	mutex_lock(&chip->ae7.path_mutex);
	/* a PCM start on this open (new hw_params without a release): its
	 * stop first; on Windows a DSD stream is a stream of its own */
	creative_ae7_play_stop(chip);
	chip->ae7.stay_logged = false;
	chip->ae7.start_direct = true;
	chip->ae7.gate_fails = 0;
	if (creative_ae7_mute_checked(chip)) {
		chip->ae7.path_fails++;
		mutex_unlock(&chip->ae7.path_mutex);
		ae7_warn(chip, "DSD64 refused: the DAC's mute isn't confirmed (48/07); nothing switched\n");
		return -EIO;
	}
	creative_ae7_hold_off(chip);
	chip->ae7.path_ok = false;
	chip->ae7.path_switches++;
	chip->ae7.dsd_path = true;
	chip->ae7.dsd_left = false;
	chip->ae7.lock_wait = false;
	WRITE_ONCE(chip->dsd_running, false);
	creative_ae7_dsd_i2s_save(chip);
	if (!chip->ae7.spdif_hold) {
		WRITE_ONCE(chip->ae7.spdif_hold, true);
		creative_ae9_spdif_out_refresh(chip);
	}
	bad += creative_ae9_spdif_out_check_unbound(chip) != 0;

	/* SetFormat, isDSD: the DAC's DSD input, the switch chip's DSD route */
	chip->ae7.sw_dsd = true;
	bad += ae7_dac(chip, AE7_DAC, K2M_INPUT, K2M_IN_DSD);
	bad += ae7_dac(chip, AE7_SW, SW_DSD, AE7_SW_ON);

	/* stage 2 */
	ran = creative_ae7_dsp_out_off(chip, &bad);
	if (ran || !chip->ae7.direct) {
		chip->ae7.direct = true;
		ae9_8051_wait_idle(chip, "AE-7: DSD64, after stream 0x18's stop");
		mutex_lock(&chip->replay_mutex);
		ports = creative_ae7_ports_off(chip, 0xc0, 0xe0);
		mutex_unlock(&chip->replay_mutex);
	}
	bad += creative_ae7_dsd_route(chip, row);

	/* converter 0x02: the format, the bind */
	got = ae7_bind_checked(chip, AE7_DSD_FMT);
	bad += got != (AE7_DSD_FMT & 0xff);

	/* stage 3 */
	bad += creative_ae7_dsd_clock(chip, row);
	creative_ae7_dsd_i2s_words(chip);
	chip->ae7.walked = chip->ae7.walk_want = 0;
	bad += creative_ae7_dsd_tx(chip, row);
	creative_ae7_dsd_i2s_route(chip, true);
	bad += ae7_dac(chip, AE7_DAC, K2M_INPUT, K2M_IN_DSD);
	bad += creative_ae7_dsd_asi(chip);

	rb = creative_ae7_dsd_check(chip, row);
	chip->ae7.path_ok = !bad && !rb;
	if (!chip->ae7.path_ok)
		chip->ae7.path_fails++;
	WRITE_ONCE(chip->dsd_active, true);	/* the trigger reads it */
	ae7_info(chip, "DSD64: native DSD on (DSD_U32_BE 2 ch at %u Hz = 2.8224 MHz, link format 0x%04x): router chip 0x%02x, DAC 48/01 0x%02x 48/0a 0x%02x, pin 0x43 %s, %u DSP route(s) left on a DAC port switched off; %s\n",
		 AE7_DSD_RATE, AE7_DSD_FMT, got & 0xff, chip->ae7.dac01 & 0xff,
		 chip->ae7.dac0a & 0xff, ae7_rbw(p43, sizeof(p43), chip->ae7.pin43), ports,
		 chip->ae7.path_ok ? "path confirmed; the DAC unmutes once the stream runs" :
		 "path NOT confirmed: the DAC stays muted (stop and start playback to try again)");
	/* from DSP mode: the DSP's Direct block, its effects off, as a Direct start */
	if (!chip->fx.direct) {
		creative_ae7_fx_direct(chip, true);
		creative_ae7_fx_apply(chip);	/* the Direct block (the DAC still muted) */
	}
	mutex_unlock(&chip->ae7.path_mutex);
	return 0;
}

/*
 * Native DSD64's stop, the card's side (creative_ae7_dsd_exit(), under
 * dsd_mutex; the stream stopped): Windows' DSD STOP (FUN_0012ff98: the I2S
 * output off first, FUN_00035680(0); converter 0x02 unbound, FUN_000203a4
 * with tag 0; board stage 0, FUN_0003c0f4(0) in DSD: "leave DSD routing"
 * FUN_0003c62c alone, no stream 0x14 stop), then what Windows' next PCM
 * SetFormat sends (FUN_0003be94 with isDSD = 0): the DAC's input
 * (FUN_0003b8ac(2): 48/01 = 0x81, 48/0b = 0x12, the input the 88.2 kHz
 * clocks DSD leaves feed; 48/01 = 0x80 for the other rates comes with the
 * next start's clock) and the switch chip's 0x2b = 0 (FUN_0003e2dc(0)).
 * Ours around it, as the AE-9's: the DAC muted (checked) first, BAR2's I2S
 * wrapper back as it was before DSD (creative_ae7_dsd_i2s_route()). The
 * path then counts as unknown (path_rate 0, not confirmed): the next start
 * sets its own up from the top (the clocks and 48/01 with it), and until
 * then the gate keeps the DAC muted, quietly (dsd_left). A mute that isn't
 * confirmed is owed (ae7.mute_owed): the heartbeat sends it again, as its
 * other DAC writes, until it is (or the next start's own mute confirms
 * it). reachable false (the card stopped answering, suspended, its DSP not
 * up): nothing sent, the state only (a bring-up starts from its own path,
 * 30/2b = 0).
 */
void creative_ae7_dsd_stop(struct creative_chip *chip, bool reachable)
{
	bool muted, sw_on;
	int bad = 0;

	mutex_lock(&chip->ae7.path_mutex);
	chip->ae7.dsd_path = false;
	chip->ae7.dsd_left = true;
	chip->ae7.path_ok = false;
	chip->ae7.path_rate = 0;	/* the next start sets the clocks and 48/01 again */
	chip->ae7.lock_wait = false;
	if (!reachable) {
		chip->ae7.bound = false;	/* a bring-up starts unbound (post_fw) */
		mutex_unlock(&chip->ae7.path_mutex);
		return;
	}
	muted = !creative_ae7_mute_checked(chip);
	if (!muted)
		chip->ae7.mute_owed = true;
	creative_ae7_dsd_i2s_out(chip, false);
	creative_ae7_unbind(chip);
	chip->ae7.bound = false;
	creative_ae7_dsd_i2s_route(chip, false);
	bad += ae7_dac(chip, AE7_DAC, K2M_INPUT, K2M_IN_SPDIF);
	bad += ae7_dac(chip, AE7_DAC, K2M_SPDIF_SRC, K2M_SPDIF_DATA2);
	if (ae7_dac(chip, AE7_SW, SW_DSD, 0))
		bad++;
	else
		chip->ae7.sw_dsd = false;
	sw_on = chip->ae7.sw_dsd;
	mutex_unlock(&chip->ae7.path_mutex);
	if (!muted) {
		ae7_warn(chip, "DSD64 stop: the DAC's mute isn't confirmed (48/07): the heartbeat sends it again; %d other DAC/switch command(s) not acknowledged; the next start sets the path up again%s\n",
			 bad, sw_on ? " (the switch chip's 30/2b = 0 first)" : "");
		creative_ae7_kick(chip);
	} else if (bad) {
		ae7_warn(chip, "DSD64 stop: %d DAC/switch command(s) not acknowledged; the DAC stays muted, the next start sets the path up again%s\n",
			 bad, sw_on ? " (the switch chip's 30/2b = 0 first)" : "");
	}
}

/*
 * The AE-7's heartbeat (creative_ae9_hb_work()'s op): only when something
 * is pending (no traffic when idle, as Windows). In order: an output
 * switch (the DAC muted first, then the new output's volume, then the
 * select), the headphone gain, the DSP's output block with the effects (a
 * bring-up's or a switch's: creative_ae7_fx.c), the filter, the volume,
 * the router remap
 * again while the start-up's was incomplete, a Direct Mode switch for a
 * started stream (level 4: the DAC muted, the stream restarted), then the
 * DAC's mute gate while it is shut. A refused command tries again 200 ms
 * later, up to 10 times in a row; a gate waiting for the DAC's lock (a
 * Direct start's first AE7_LOCK_WAIT_MS) polls every AE7_LOCK_POLL_MS
 * instead, outside that count; a gate that found the level changed since
 * it was sent (-ESTALE: Master written during the tick, an output picked
 * since) runs again AE7_KICK_MS later, no refusal counted. All of it under
 * ae7.path_mutex, which a stream's start on its path
 * (creative_ae7_play_start()) holds too. The levels are the outputs' own
 * (creative_ae7_want_att()): the switch sends the new output's, the
 * volume step the selected output's, read again after the bracket.
 *
 * Every switch mutes the Rear/C-Sub converters and the DAC (48/07 bits
 * 1:0) and shuts the gate before anything else: the new output plays only after the gate has seen its
 * volume (and on headphones the gain) acknowledged and read back, so a
 * refused 48/0f/10 can't leave the headphones at the line-out level. A
 * refused mute: no switch and no level this time (the old output keeps its
 * own, known level); the heartbeat tries again.
 */
static void ae7_tick(struct creative_chip *chip)
{
	unsigned long flags;
	int want_out, bad = 0;
	bool retry = false, poll = false, stale = false;
	u8 want_att;

	spin_lock_irqsave(&chip->lock, flags);
	want_out = chip->ae7.out;
	spin_unlock_irqrestore(&chip->lock, flags);
	/* a Master write is taken here, AE7_KICK_MS after it (the kick), for
	 * the output picked now, not after the bracket below */
	want_att = creative_ae7_want_att(chip, want_out, NULL, NULL);

	/* native DSD64: the DAC muted (checked) as its stream stops (its
	 * trigger kicks this; the AE-9's rule: DSD unmuted only while it
	 * runs); the gate below opens it again after the next RUN. A mute
	 * not confirmed (here or at DSD's stop) is owed: sent again from
	 * here, as the other DAC writes, until it is (the mute clears
	 * ae7.unmuted before it writes, so that flag can't tell) */
	if (chip->ae7.dsd_path && !READ_ONCE(chip->dsd_running))
		chip->ae7.lock_wait = false;
	if ((chip->ae7.dsd_path && !READ_ONCE(chip->dsd_running) && chip->ae7.unmuted) ||
	    chip->ae7.mute_owed) {
		if (creative_ae7_mute_checked(chip)) {
			chip->ae7.mute_owed = true;
			bad++;
		}
	}

	/* (Line Out Virtualization moving the headphones between
	 * their jack and the Front jack is a switch too, Windows' whole select) */
	if (want_out != chip->ae7.out_sent ||
	    (want_out == 1 && creative_ae7_lov_want(chip) != chip->ae7.lov_sent)) {
		/* the Rear/C-Sub converters first, then the DAC */
		if (creative_ae7_conv_mute(chip) || ae7_dac07(chip, 0, K2M_MUTE)) {
			bad++;
			goto done;
		}
		chip->ae7.unmuted = false;
		/* the new output's own level */
		if (chip->ae7.att_sent != want_att)
			bad += creative_ae7_volume(chip, want_out);
		bad += creative_ae7_select(chip, want_out, true);
		/* the new output's block (and the speakers' levels and delays) */
		chip->ae7.block_sent = false;
		chip->ae7.fx_pending = chip->ae7.cal_pending = true;
	}
	if (chip->ae7.out_sent == 1 && chip->ae7.gain_sent != chip->ae7.gain)
		bad += creative_ae7_gain(chip);
	/* the DSP's output block and the effects in one bracket (kit 10): after
	 * a bring-up (probe_done, a resume) or an output switch; DSP mode's
	 * gate waits for it. A preset that went wrong unselects the output:
	 * the next try selects again */
	if (!chip->ae7.direct && !chip->ae7.block_sent)
		chip->ae7.fx_pending = true;
	if (chip->ae7.fx_armed && chip->ae7.fx_pending && chip->ae7.out_sent >= 0) {
		creative_ae7_fx_apply(chip);
		bad += chip->ae7.out_sent < 0;
	}
	if (chip->ae7.filter_sent != chip->ae7.filter)
		bad += creative_ae7_filter(chip);
	/* the input select, never under a recording (the control refuses one;
	 * the recording's open applies a pending mode itself) */
	if (chip->ae7.input_sent != chip->ae7.input && !chip->capture_substream)
		bad += creative_ae7_input(chip);
	/* read again here: a Master write during the bracket (~0.3 s) goes
	 * out in this tick, at the level the gate below wants (kit 10's load
	 * compared a reading from before the bracket with the gate's own: a
	 * Master restored during it was refused) */
	if (chip->ae7.att_sent != creative_ae7_want_att(chip, want_out, NULL, NULL))
		bad += creative_ae7_volume(chip, want_out);
	if (chip->ae7.remapped != AE7_REMAP_SLOTS) {
		/* the start-up's walk didn't find all of stream 0x0c's slots:
		 * again, while the gate's retries last (the list comes late) */
		mutex_lock(&chip->replay_mutex);
		creative_ae7_remap(chip);
		mutex_unlock(&chip->replay_mutex);
	}
	/*
	 * Phase 2: the Direct Mode switch moved while a stream is started for
	 * the other path (start_direct: what its start asked for, so a start
	 * whose switch failed isn't restarted again). The DAC muted (checked) and the stream stopped with
	 * an xrun (core.c's creative_ae9_pb_restart_work(), as the AE-9's
	 * Direct Mode switch does it): its player prepares it again and the
	 * prepare switches (creative_ae7_play_start()); the gate waits for that
	 * start. A stream at 192 or 384 kHz has no DSP path: it stays in Direct Mode
	 * until it stops; a 6-channel stream (kit 10) has no Direct path: it
	 * stays in DSP mode until it stops. Native DSD64 isn't restarted here:
	 * Direct Mode off stops it (ae7_direct_put(): creative_ae9_dsd_abort()).
	 */
	if (ae9_ae7_mode >= AE7_MODE_DIRECT && chip->ae7.bound && chip->pcm_start_sent &&
	    !chip->ae7.dsd_path &&
	    READ_ONCE(chip->ae7.direct_want) != chip->ae7.start_direct) {
		if (!chip->ae7.direct_want && !creative_ae7_dsp_rate(chip->pcm_start_rate, ae9_ae7_mode)) {
			if (!chip->ae7.stay_logged)
				ae7_info(chip, "Direct Mode off: the stream plays at %u Hz, which only Direct Mode plays; it stays in Direct Mode until it stops\n",
					 chip->pcm_start_rate);
			chip->ae7.stay_logged = true;
		} else if (chip->ae7.direct_want && (chip->pcm_start_fmt & 0xf) == 5) {
			if (!chip->ae7.stay_logged)
				ae7_info(chip, "Direct Mode on: the stream plays 6 channels, which only DSP mode plays; it stays in DSP mode until it stops\n");
			chip->ae7.stay_logged = true;
		} else if (creative_ae7_mute_checked(chip)) {
			bad++;
		} else {
			/* the old path stays as it is (and confirmed) until the
			 * re-prepare switches; the gate waits for that start */
			chip->pcm_start_sent = 0;
			ae7_info(chip, "Direct Mode %s: DAC muted, the stream restarts on the new path\n",
				 chip->ae7.direct_want ? "on" : "off");
			if (!READ_ONCE(chip->unloading))
				queue_work(chip->wq, &chip->pb_restart_work);
		}
	}
	/* not while a restart for a path switch is pending (its start reopens it) */
	if (!chip->ae7.unmuted && !(chip->ae7.bound && !chip->pcm_start_sent)) {
		int ret = creative_ae7_unmute(chip);

		poll = ret == -EAGAIN;
		/* -EBUSY: waiting for the output block, which the fx step
		 * sends; -ESTALE: Master or the output changed since the
		 * volume was sent (not a refusal): the next tick sends it */
		stale = ret == -ESTALE;
		retry = ret < 0 && !poll && !stale && ret != -EBUSY;
	}
done:
	if (bad) {
		retry = true;
		if (chip->ae7.vol_fails++ == 10)
			ae7_warn(chip, "DAC commands still not acknowledged after 10 tries; left until the next change\n");
	} else if (!retry) {
		chip->ae7.vol_fails = 0;
	}
	if (retry && chip->ae7.vol_fails <= 10 && chip->ae7.gate_fails <= 10)
		queue_delayed_work(chip->wq, &chip->hb_work, msecs_to_jiffies(AE7_GATE_RETRY_MS));
	else if (poll)
		ae7_lock_poll(chip);
	else if (stale && !bad)
		creative_ae7_kick(chip);
}

static void creative_ae7_tick(struct creative_chip *chip)
{
	if (!chip->dsp_done || chip->suspended || !chip->corb_buf || creative_ae9_dead(chip))
		return;
	ae5_led_tick(chip);
	mutex_lock(&chip->ae7.path_mutex);
	ae7_tick(chip);
	mutex_unlock(&chip->ae7.path_mutex);
}

/* "Master Playback Volume": 0 to -90 dB in 0.5 dB steps, the DAC's (48/0f, 48/10) */
static const DECLARE_TLV_DB_SCALE(ae7_vol_tlv, -9000, 50, 0);

static int ae7_vol_info(struct snd_kcontrol *kc, struct snd_ctl_elem_info *ui)
{
	ui->type = SNDRV_CTL_ELEM_TYPE_INTEGER;
	ui->count = 1;
	ui->value.integer.min = 0;
	ui->value.integer.max = AE7_ATT_MAX;
	return 0;
}

/*
 * Volume per output (kit 11; the AE-9's since 0.12.15): hu_att_out[] holds
 * each output's level, written only where the heartbeat and the gate read
 * it (creative_ae7_want_att()); an output switch never moves a level from
 * one output to the other. "Master Playback Volume" reads and writes
 * hu_att: the level of the output picked (ae7.out), or a write not taken
 * yet. A write is taken AE7_KICK_MS after it, for the output picked then;
 * a switch to the speakers within that time takes it along, a switch to
 * the headphones never does (the write stays the level of the output
 * left). So the headphones' level is only ever a Master value written
 * while they were picked, kept picked until it was taken. Kit 10 stored a
 * write for the output picked at once: alsactl restores Master before
 * "Head Unit Output" (the order below), so a state saved on Speakers put
 * the speakers' level into the headphones' (picked at load) and loaded
 * their -36 dB default for the speakers; a later switch to Headphones
 * played the speakers' level there (2026-11-23, kit 10 reload 1). A
 * script's Master, then Headphones (on the speakers) keeps the level the
 * speakers'. Only Master and the output are saved: after a load the
 * output not picked starts at -36 dB. chip->lock: the puts, the take and
 * the switch, one at a time.
 */
static int ae7_vol_get(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);
	unsigned long flags;

	spin_lock_irqsave(&chip->lock, flags);
	uv->value.integer.value[0] = AE7_ATT_MAX - min_t(unsigned int, chip->hu_att, AE7_ATT_MAX);
	spin_unlock_irqrestore(&chip->lock, flags);
	return 0;
}

static int ae7_vol_put(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);
	long v = uv->value.integer.value[0];
	unsigned long flags;
	bool changed;

	if (creative_ae9_dead(chip))
		return -ENODEV;
	if (v < 0 || v > AE7_ATT_MAX)
		return -EINVAL;
	spin_lock_irqsave(&chip->lock, flags);
	changed = chip->hu_att != AE7_ATT_MAX - v;
	if (changed) {
		chip->hu_att = AE7_ATT_MAX - v;
		chip->ae7.att_new = true;
		chip->ae7.att_at = jiffies;
	}
	spin_unlock_irqrestore(&chip->lock, flags);
	if (!changed)
		return 0;
	creative_ae7_kick(chip);
	return 1;
}

static int ae7_mute_get(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	uv->value.integer.value[0] = !((struct creative_chip *)snd_kcontrol_chip(kc))->hu_mute;
	return 0;
}

static int ae7_mute_put(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);
	unsigned int mute = !uv->value.integer.value[0];
	unsigned long flags;
	bool changed;

	if (creative_ae9_dead(chip))
		return -ENODEV;
	spin_lock_irqsave(&chip->lock, flags);
	changed = mute != chip->hu_mute;
	chip->hu_mute = mute;
	spin_unlock_irqrestore(&chip->lock, flags);
	if (!changed)
		return 0;
	creative_ae7_kick(chip);
	return 1;
}

/*
 * "Head Unit Output" (the AE-9's control and items): Speakers (the Front
 * jack, line out) / Headphones (the ACM); each keeps its volume (above:
 * a switch loads the new output's level into Master; a Master write not
 * taken yet goes along to the speakers, never to the headphones). Kits 1-7
 * called it "Output Select", an element PipeWire's ACP knows
 * (analog-output.conf.common: options Speakers and "Headphone"): with our
 * "Headphones" unknown to it, ACP set Speakers each time it set up the
 * path (kit 7's card, 2026-11-22)
 */
#define AE7_OUT_CTL		"Head Unit Output"
#define AE7_OUT_SPEAKERS	"Speakers"
#define AE7_OUT_HEADPHONES	"Headphones"

static int ae7_out_info(struct snd_kcontrol *kc, struct snd_ctl_elem_info *ui)
{
	static const char * const names[] = { AE7_OUT_SPEAKERS, AE7_OUT_HEADPHONES };

	return snd_ctl_enum_info(ui, 1, 2, names);
}

static int ae7_out_get(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);

	uv->value.enumerated.item[0] = READ_ONCE(chip->ae7.out);
	return 0;
}

static int ae7_out_put(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);
	unsigned int v = uv->value.enumerated.item[0], cur;
	unsigned long flags;

	if (creative_ae9_dead(chip))
		return -ENODEV;
	if (v > 1)
		return -EINVAL;
	spin_lock_irqsave(&chip->lock, flags);
	cur = chip->ae7.out;
	if (v != cur) {
		/* a Master write not taken yet: a switch to the headphones
		 * (1) leaves it the level of the output left; one to the
		 * speakers takes it along (alsactl's Master, then Speakers) */
		if (chip->ae7.att_new && v == 1) {
			chip->hu_att_out[cur] = chip->hu_att;
			chip->ae7.att_new = false;
		}
		chip->ae7.out = v;
		if (!chip->ae7.att_new)
			chip->hu_att = chip->hu_att_out[v];
	}
	spin_unlock_irqrestore(&chip->lock, flags);
	if (v == cur)
		return 0;
	if (chip->hu_vol_ctl)
		snd_ctl_notify(chip->card, SNDRV_CTL_EVENT_MASK_VALUE, &chip->hu_vol_ctl->id);
	creative_ae7_kick(chip);
	return 1;
}

/* "Headphone Gain": Windows' "Headphone Load" (Low 16-31, Normal 32-149, High 150-600 ohm) */
static int ae7_gain_info(struct snd_kcontrol *kc, struct snd_ctl_elem_info *ui)
{
	static const char * const names[AE7_GAINS] = { "Low", "Normal", "High" };

	return snd_ctl_enum_info(ui, 1, AE7_GAINS, names);
}

static int ae7_gain_get(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	uv->value.enumerated.item[0] = ((struct creative_chip *)snd_kcontrol_chip(kc))->ae7.gain;
	return 0;
}

static int ae7_gain_put(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);
	unsigned int v = uv->value.enumerated.item[0];

	if (creative_ae9_dead(chip))
		return -ENODEV;
	if (v >= AE7_GAINS)
		return -EINVAL;
	if (v == chip->ae7.gain)
		return 0;
	chip->ae7.gain = v;
	creative_ae7_kick(chip);
	return 1;
}

/* "DAC Filter": the K2M's three (bits 6:5 of register 7) */
static int ae7_filter_info(struct snd_kcontrol *kc, struct snd_ctl_elem_info *ui)
{
	static const char * const names[AE7_FILTERS] = {
		"Fast Roll Off", "Slow Roll Off", "Minimum Phase",
	};

	return snd_ctl_enum_info(ui, 1, AE7_FILTERS, names);
}

static int ae7_filter_get(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	uv->value.enumerated.item[0] = ((struct creative_chip *)snd_kcontrol_chip(kc))->ae7.filter;
	return 0;
}

static int ae7_filter_put(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);
	unsigned int v = uv->value.enumerated.item[0];

	if (creative_ae9_dead(chip))
		return -ENODEV;
	if (v >= AE7_FILTERS)
		return -EINVAL;
	if (v == chip->ae7.filter)
		return 0;
	chip->ae7.filter = v;
	chip->dac_filter = v;
	chip->dac_filter_bits = ae7_filter_bits[v];
	creative_ae7_kick(chip);
	return 1;
}

/*
 * "Multipurpose Input Select" (Creative's name; W5/W6): Microphone (the
 * default) or Line-In for the Line-in / Mic-in jack. Refused (-EBUSY) while
 * a recording is open: Windows stops the recording at every switch (W5
 * §2), and the two modes record from different converters (ADC 0x07 /
 * 0x08, W6). The heartbeat applies it (creative_ae7_input()), or a
 * recording's open first. The AE-5's has a third item, Front Microphone
 * (the front-panel header's mic: Creative's AE-5 guide, and the kernel's
 * ca0132 "Input Source" items), and all three record on ADC 0x07; the
 * same rule while recording (the mic path changes under it).
 */
static int ae7_input_info(struct snd_kcontrol *kc, struct snd_ctl_elem_info *ui)
{
	static const char * const names[] = { "Microphone", "Line-In", "Front Microphone" };

	return snd_ctl_enum_info(ui, 1, ae9_is_ae5((struct creative_chip *)snd_kcontrol_chip(kc)) ?
				 3 : 2, names);
}

static int ae7_input_get(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	uv->value.enumerated.item[0] = ((struct creative_chip *)snd_kcontrol_chip(kc))->ae7.input;
	return 0;
}

static int ae7_input_put(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);
	unsigned int v = uv->value.enumerated.item[0];
	int ret = 1;

	if (creative_ae9_dead(chip))
		return -ENODEV;
	if (v > (ae9_is_ae5(chip) ? AE5_IN_FRONT_MIC : AE7_IN_LINE))
		return -EINVAL;
	mutex_lock(&chip->ae7.path_mutex);
	if (v == chip->ae7.input) {
		ret = 0;
	} else if (chip->capture_substream) {
		ae7_info_ratelimited(chip, "Multipurpose Input Select refused: a recording is open (close it first)\n");
		ret = -EBUSY;
	} else {
		chip->ae7.input = v;
	}
	mutex_unlock(&chip->ae7.path_mutex);
	if (ret > 0)
		creative_ae7_kick(chip);
	return ret;
}

/*
 * "Line-In Capture Volume" (with the input select, level 4): the Line-In
 * recording level, Line-In's own. Windows keeps a recording level per
 * endpoint (Microphone, Line-In), and a switch to Line-In applies the level
 * its slider left there (W6 seq 22047). Line-In's is ADC 0x08 and the DSP's
 * mic 2 (W6), on the mic's "Capture Volume" scale (core.c's info and TLV:
 * 0 mute, 1..99 = -89..+9 dB; Windows' slider tops out at +9 dB), default
 * 0 dB (Windows' first switch). Sent at once while the card holds Line-In,
 * else kept for the next switch to it (creative_ae7_input()); a refused one
 * has the heartbeat send the switch again. Under path_mutex, as the switch.
 * The AE-5's Line-In records on the mic's converter: its level is ADC 0x07
 * and the DSP's mic 1 level, the mic's own sender with this value
 * (creative_ae9_mic_level_apply(), AE9_CAP_LEVEL()).
 *
 * Its own control, always Line-In's: 0.14.1's first take had "Capture
 * Volume" follow the input select, but alsactl saves one value per control
 * and restores the select first, so one of the two levels was lost at every
 * restore (found in a pre-release review). "Capture Volume" is the mic's
 * again (0.14.0's), on both boards. Not "Line Capture Volume" (nor a "Mic
 * ..." name): PipeWire's analog-input path, the AE-7 profile set's, drops
 * the card's mic port while a mixer element "Line" or "Mic" exists
 * ([Element Line] / [Element Mic] required-absent = any); "Line-In" is
 * neither.
 */
static int ae7_line_level_get(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);

	uv->value.integer.value[0] = READ_ONCE(chip->ae7.line_level);
	return 0;
}

static int ae7_line_level_put(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);
	unsigned int v = clamp_t(long, uv->value.integer.value[0], 0, 99);
	bool again = false;
	int ret = 1;

	if (creative_ae9_dead(chip))
		return -ENODEV;
	mutex_lock(&chip->ae7.path_mutex);
	if (v == chip->ae7.line_level) {
		ret = 0;
	} else {
		WRITE_ONCE(chip->ae7.line_level, v);
		if (chip->ae7.input_sent == AE7_IN_LINE && ae9_is_ae5(chip)) {
			creative_ae9_mic_level_apply(chip);
		} else if (chip->ae7.input_sent == AE7_IN_LINE && creative_ae7_line_level(chip)) {
			chip->ae7.input_sent = -1;
			again = true;
		}
	}
	mutex_unlock(&chip->ae7.path_mutex);
	if (again)
		creative_ae7_kick(chip);
	return ret;
}

static const struct snd_kcontrol_new ae7_input_control = {
	.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
	.name = "Multipurpose Input Select",
	.info = ae7_input_info,
	.get = ae7_input_get,
	.put = ae7_input_put,
};

static const struct snd_kcontrol_new ae7_line_level_control = {
	.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
	.name = "Line-In Capture Volume",
	.access = SNDRV_CTL_ELEM_ACCESS_READWRITE | SNDRV_CTL_ELEM_ACCESS_TLV_READ,
	.info = mic_level_info,
	.get = ae7_line_level_get,
	.put = ae7_line_level_put,
	.tlv.p = mic_level_tlv,
};

/* the Line-in / Mic-in jack's two (level 4): the input select, then Line-In's level */
static void ae7_line_in_controls_add(struct creative_chip *chip)
{
	chip->ae7.input_ctl = snd_ctl_new1(&ae7_input_control, chip);
	if (snd_ctl_add(chip->card, chip->ae7.input_ctl) < 0)
		chip->ae7.input_ctl = NULL;
	snd_ctl_add(chip->card, snd_ctl_new1(&ae7_line_level_control, chip));
}

/*
 * "Direct Mode Switch" (level 4, ae7=1; the AE-9's control name): on, the
 * next stream plays straight to the DAC at its own rate, stereo; a
 * started stream is restarted on the new path by the heartbeat
 * (creative_ae7_tick()). Off at the first load (DSP mode, the start-up's
 * path); alsactl restores it after.
 */
static int ae7_direct_get(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	uv->value.integer.value[0] = READ_ONCE(((struct creative_chip *)snd_kcontrol_chip(kc))->ae7.direct_want);
	return 0;
}

static int ae7_direct_put(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);
	bool v = !!uv->value.integer.value[0];

	if (creative_ae9_dead(chip))
		return -ENODEV;
	if (v == chip->ae7.direct_want)
		return 0;
	WRITE_ONCE(chip->ae7.direct_want, v);	/* (Line Out Virtualization follows it) */
	ae7_info(chip, "Direct Mode Switch %s (%s)\n", v ? "on" : "off",
		 READ_ONCE(chip->dsd_active) && !v ? "the native DSD64 stream stops" :
		 chip->ae7.bound ? "the playing stream restarts on it" : "from the next stream");
	/* native DSD64 plays in Direct Mode only (the AE-9's rule, fx.c): its
	 * stream stops as an xrun and DSD goes down; the player's next prepare
	 * is refused (-EBUSY). The switch is set first: a prepare checks it
	 * under dsd_mutex, which the abort takes */
	if (!v)
		creative_ae9_dsd_abort(chip, "Direct Mode off");
	creative_ae7_kick(chip);
	return 1;
}

static const struct snd_kcontrol_new ae7_direct_control = {
	.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
	.name = "Direct Mode Switch",
	.info = snd_ctl_boolean_mono_info,
	.get = ae7_direct_get,
	.put = ae7_direct_put,
};

/*
 * "Line Out Virtualization Switch" on the AE-5 and, since 0.15, the AE-7
 * (the AE-9's control name; Sound Blaster Command's "Apply Headphone
 * Virtualization to Line Out", in both cards' guides):
 * on, with Headphones selected and Direct Mode Switch off, the DSP's
 * headphone mode plays on the Front jack and the headphone jack is
 * silent (creative_ae7_select(): Windows' select with HeadphoneOutput =
 * 1). The heartbeat switches (the DAC muted, the gate after it); the
 * level is the headphones'. Off at load; alsactl restores it.
 */
static int ae7_lov_get(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	uv->value.integer.value[0] = READ_ONCE(((struct creative_chip *)snd_kcontrol_chip(kc))->lo_virt);
	return 0;
}

static int ae7_lov_put(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);
	bool v = !!uv->value.integer.value[0];

	if (creative_ae9_dead(chip))
		return -ENODEV;
	if (v == chip->lo_virt)
		return 0;
	WRITE_ONCE(chip->lo_virt, v);
	dev_info(chip->dev, "%s: Line Out Virtualization %s%s\n", ae9_is_ae5(chip) ? "AE-5" : "AE-7",
		 v ? "on" : "off",
		 READ_ONCE(chip->ae7.out) != 1 ? " (takes effect on headphones)" :
		 READ_ONCE(chip->ae7.direct_want) ? " (takes effect with Direct Mode off)" : "");
	creative_ae7_kick(chip);
	return 1;
}

static const struct snd_kcontrol_new ae7_lov_control = {
	.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
	.name = "Line Out Virtualization Switch",
	.info = snd_ctl_boolean_mono_info,
	.get = ae7_lov_get,
	.put = ae7_lov_put,
};

/*
 * The AE-5's LED controls (ae5_led=1; the section "AE-5 on-card LEDs"
 * above). A put that changes the state marks it set and owed and queues
 * led_work AE5_LED_DELAY_MS later, so alsactl restore's writes go out as
 * one frame; a put that changes nothing returns 0 and sends nothing (a
 * restore of never-touched defaults leaves the LEDs alone).
 */
static void ae5_led_changed(struct creative_chip *chip)
{
	lockdep_assert_held(&chip->ae7.led_mutex);
	chip->ae7.led_set = true;
	chip->ae7.led_owed = true;
	if (!READ_ONCE(chip->unloading))
		queue_delayed_work(chip->wq, &chip->ae7.led_work, msecs_to_jiffies(AE5_LED_DELAY_MS));
}

static int ae5_led_rgb_info(struct snd_kcontrol *kc, struct snd_ctl_elem_info *ui)
{
	ui->type = SNDRV_CTL_ELEM_TYPE_BYTES;
	ui->count = AE5_LED_BYTES;
	return 0;
}

static int ae5_led_rgb_get(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);

	mutex_lock(&chip->ae7.led_mutex);
	memcpy(uv->value.bytes.data, chip->ae7.led_rgb, AE5_LED_BYTES);
	mutex_unlock(&chip->ae7.led_mutex);
	return 0;
}

static int ae5_led_rgb_put(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);
	int change;

	if (creative_ae9_dead(chip))
		return -ENODEV;
	mutex_lock(&chip->ae7.led_mutex);
	change = memcmp(chip->ae7.led_rgb, uv->value.bytes.data, AE5_LED_BYTES) != 0;
	if (change) {
		memcpy(chip->ae7.led_rgb, uv->value.bytes.data, AE5_LED_BYTES);
		ae5_led_changed(chip);
	}
	mutex_unlock(&chip->ae7.led_mutex);
	return change;
}

static int ae5_led_switch_get(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);

	uv->value.integer.value[0] = READ_ONCE(chip->ae7.led_on);
	return 0;
}

static int ae5_led_switch_put(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);
	bool on = uv->value.integer.value[0];
	int change;

	if (creative_ae9_dead(chip))
		return -ENODEV;
	mutex_lock(&chip->ae7.led_mutex);
	change = on != chip->ae7.led_on;
	if (change) {
		chip->ae7.led_on = on;
		ae5_led_changed(chip);
	}
	mutex_unlock(&chip->ae7.led_mutex);
	return change;
}

static int ae5_led_pct_info(struct snd_kcontrol *kc, struct snd_ctl_elem_info *ui)
{
	ui->type = SNDRV_CTL_ELEM_TYPE_INTEGER;
	ui->count = 1;
	ui->value.integer.min = 0;
	ui->value.integer.max = 100;
	ui->value.integer.step = 1;
	return 0;
}

static int ae5_led_pct_get(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);

	uv->value.integer.value[0] = READ_ONCE(chip->ae7.led_pct);
	return 0;
}

static int ae5_led_pct_put(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);
	long v = uv->value.integer.value[0];
	int change;

	if (creative_ae9_dead(chip))
		return -ENODEV;
	if (v < 0 || v > 100)
		return -EINVAL;
	mutex_lock(&chip->ae7.led_mutex);
	change = v != chip->ae7.led_pct;
	if (change) {
		chip->ae7.led_pct = v;
		ae5_led_changed(chip);
	}
	mutex_unlock(&chip->ae7.led_mutex);
	return change;
}

static const struct snd_kcontrol_new ae5_led_controls[] = {
	{
		.iface = SNDRV_CTL_ELEM_IFACE_CARD,
		.name = "AE-5 On-Card LEDs",
		.info = ae5_led_rgb_info,
		.get = ae5_led_rgb_get,
		.put = ae5_led_rgb_put,
	},
	{
		.iface = SNDRV_CTL_ELEM_IFACE_CARD,
		.name = "LED Switch",
		.info = snd_ctl_boolean_mono_info,
		.get = ae5_led_switch_get,
		.put = ae5_led_switch_put,
	},
	{
		.iface = SNDRV_CTL_ELEM_IFACE_CARD,
		.name = "LED Brightness",
		.info = ae5_led_pct_info,
		.get = ae5_led_pct_get,
		.put = ae5_led_pct_put,
	},
};

static void ae5_led_work(struct work_struct *w)
{
	ae5_led_run(container_of(to_delayed_work(w), struct creative_chip, ae7.led_work));
}

/* the AE-5's LED controls, with ae5_led=1 (creative_ae7_controls_add()):
 * switch on, 100 %, the colours unknown (all 0) until written */
static void ae5_led_controls_add(struct creative_chip *chip)
{
	unsigned int i;

	if (!ae9_is_ae5(chip) || !ae5_led)
		return;
	mutex_init(&chip->ae7.led_mutex);
	INIT_DELAYED_WORK(&chip->ae7.led_work, ae5_led_work);
	chip->ae7.led_on = true;
	chip->ae7.led_pct = 100;
	chip->ae7.led_inited = true;
	for (i = 0; i < ARRAY_SIZE(ae5_led_controls); i++)
		snd_ctl_add(chip->card, snd_ctl_new1(&ae5_led_controls[i], chip));
	ae7_info(chip, "LEDs: controls in (ae5_led=1); the LEDs stay as they are until one is written\n");
}

static const struct snd_kcontrol_new ae7_controls[] = {
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "Master Playback Volume",
		.access = SNDRV_CTL_ELEM_ACCESS_READWRITE | SNDRV_CTL_ELEM_ACCESS_TLV_READ,
		.info = ae7_vol_info,
		.get = ae7_vol_get,
		.put = ae7_vol_put,
		.tlv.p = ae7_vol_tlv,
	},
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "Master Playback Switch",
		.info = snd_ctl_boolean_mono_info,
		.get = ae7_mute_get,
		.put = ae7_mute_put,
	},
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = AE7_OUT_CTL,
		.info = ae7_out_info,
		.get = ae7_out_get,
		.put = ae7_out_put,
	},
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "Headphone Gain",
		.info = ae7_gain_info,
		.get = ae7_gain_get,
		.put = ae7_gain_put,
	},
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "DAC Filter",
		.info = ae7_filter_info,
		.get = ae7_filter_get,
		.put = ae7_filter_put,
	},
};

/*
 * The AE-7's controls (creative_ae9_hu_controls_add()'s op): Master
 * volume and switch, Head Unit Output, Headphone Gain, DAC Filter; at level
 * 4 Direct Mode Switch, Multipurpose Input Select and Line-In Capture
 * Volume; the AE-9's read-only Card Answering and Driver Health, and the
 * jacks' read-only "Card ... Plugged". Nothing of the head unit, SBX,
 * CrystalVoice or the mic's controls (probe gates those by board).
 */
static void creative_ae7_controls_add(struct creative_chip *chip)
{
	struct snd_kcontrol *kc[ARRAY_SIZE(ae7_controls)];
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(ae7_controls); i++) {
		kc[i] = snd_ctl_new1(&ae7_controls[i], chip);
		if (snd_ctl_add(chip->card, kc[i]) < 0)
			kc[i] = NULL;
	}
	chip->hu_vol_ctl = kc[0];
	chip->hu_mute_ctl = kc[1];
	chip->ae7.out_ctl = kc[2];
	chip->ae7.gain_ctl = kc[3];
	chip->ae7.filter_ctl = kc[4];
	/* Direct Mode (the AE-5: 48-384 kHz); the input select and Line-In's
	 * level (the AE-5's own switch: its 30/28 = 0x3f picks the front-panel
	 * mic, its Line-In is the mic's converter in line mode; ae5_input()) */
	if (ae9_ae7_mode >= AE7_MODE_DIRECT) {
		chip->ae7.direct_ctl = snd_ctl_new1(&ae7_direct_control, chip);
		if (snd_ctl_add(chip->card, chip->ae7.direct_ctl) < 0)
			chip->ae7.direct_ctl = NULL;
		ae7_line_in_controls_add(chip);
	}
	snd_ctl_add(chip->card, snd_ctl_new1(&ae7_lov_control, chip));	/* the AE-5's, the AE-7's (0.15) */
	ae5_led_controls_add(chip);	/* the AE-5 with ae5_led=1 */
	chip->answer_ctl = snd_ctl_new1(&answer_control, chip);
	if (snd_ctl_add(chip->card, chip->answer_ctl) < 0)
		chip->answer_ctl = NULL;
	chip->rt_free_true = -1;
	chip->health_ctl = snd_ctl_new1(&health_control, chip);
	if (snd_ctl_add(chip->card, chip->health_ctl) < 0)
		chip->health_ctl = NULL;
	ae7_plug_controls_add(chip);
}

/* ------------------------------------------------------------------ */
/* Plug reporting (kit 10)						  */
/* ------------------------------------------------------------------ */

/*
 * One unsolicited RIRB entry (the unsol op: rirb_unsol(), corb_mutex held,
 * so no verb from here): codec 1's, its tag in bits 31:26 (Windows got
 * 0x0a200001, tag 2, and 0x06400001, tag 1, on plugs, W3 part 1; the DSP's
 * reply notices 0x02c00001 are tag 0). A jack's tag marks its pins for
 * plug_work; anything else is left alone.
 */
static void creative_ae7_unsol(struct creative_chip *chip, u32 res, u32 fl)
{
	unsigned int tag = res >> 26, bits = 0, i;

	if ((fl & 0xf) != 1)
		return;
	for (i = 0; i < ae7_plugs(chip); i++)
		if (ae7_jacks[i].tag == tag)
			bits |= BIT(i);
	if (!bits)
		return;
	chip->ae7.plug_events++;
	chip->ae7.plug_last = res;
	atomic_or(bits, &chip->ae7.plug_pending);
	ae7_plug_kick(chip);
}

/*
 * A RIRB response interrupt (the rirb_irq op, hard IRQ). Only a verb's
 * sender reads the ring, and an idle AE-7 sends none (no polling, as
 * Windows), so a jack's unsolicited entry would wait there for the next
 * verb: plug_work scans it.
 */
static void creative_ae7_rirb_irq(struct creative_chip *chip)
{
	ae7_plug_kick(chip);
}

/*
 * The pending jacks' pins read (GET_PIN_SENSE bit 31; no trigger needed:
 * pin caps bit 1 clear on all four) and each change reported: the
 * control's value and event, one log line. Nothing else follows a plug: no
 * output, pin, switch-chip or GPIO write (Windows answers tag 2 with its
 * headset probe, which changes nothing used here, and tag 1 with nothing).
 * A read that fails keeps its jack pending for the next run.
 */
static void ae7_plugs_read(struct creative_chip *chip)
{
	unsigned int bits = atomic_xchg(&chip->ae7.plug_pending, 0), i;

	for (i = 0; i < ae7_plugs(chip); i++) {
		struct snd_kcontrol *kc;
		bool now, first;
		u32 r = 0;
		int ret;

		if (!(bits & BIT(i)))
			continue;
		mutex_lock(&chip->replay_mutex);
		ret = creative_ae9_corb_send_verb_sync(chip,
			creative_ae9_verb(1, ae7_jacks[i].nid, AC_VERB_GET_PIN_SENSE, 0), &r);
		mutex_unlock(&chip->replay_mutex);
		if (ret < 0) {
			atomic_or(BIT(i), &chip->ae7.plug_pending);
			continue;
		}
		chip->ae7.plug_reads++;
		now = r & AC_PINSENSE_PRESENCE;
		first = !(chip->ae7.plugs_read & BIT(i));
		if (!first && now == !!(chip->ae7.plugs & BIT(i)))
			continue;
		chip->ae7.plugs_read |= BIT(i);
		if (now)
			chip->ae7.plugs |= BIT(i);
		else
			chip->ae7.plugs &= ~BIT(i);
		ae7_info(chip, "%s%s jack: %s\n", ae7_jacks[i].where, ae7_jack_name(chip, i),
			 first ? (now ? "plugged (at load)" : "empty (at load)") :
			 now ? "plugged" : "unplugged");
		kc = READ_ONCE(chip->ae7.plug_ctl[i]);
		if (kc)
			snd_ctl_notify(chip->card, SNDRV_CTL_EVENT_MASK_VALUE, &kc->id);
	}
}

/* plug_work: the ring scanned (no verb sent), then the pending jacks read */
static void ae7_plug_scan(struct creative_chip *chip)
{
	if (!READ_ONCE(chip->ae7.plug_armed) || READ_ONCE(chip->unloading) || !chip->dsp_done ||
	    chip->suspended || !chip->corb_buf || creative_ae9_dead(chip))
		return;
	creative_ae9_corb_scan_unsol(chip);
	if (atomic_read(&chip->ae7.plug_pending))
		ae7_plugs_read(chip);
}

static void ae7_plug_work(struct work_struct *w)
{
	ae7_plug_scan(container_of(to_delayed_work(w), struct creative_chip, ae7.plug_work));
}

/* ae9_cancel_timed_works()'s op (suspend, shutdown, unload, a failed probe) */
static void creative_ae7_cancel_works(struct creative_chip *chip)
{
	if (!chip->ae7.inited)
		return;
	WRITE_ONCE(chip->ae7.plug_armed, false);
	cancel_delayed_work_sync(&chip->ae7.plug_work);
	/* after hb_work (ae9_cancel_timed_works()), whose tick queues it; a put
	 * after this finds the card suspended or unloading and leaves it owed */
	if (chip->ae7.led_inited)
		cancel_delayed_work_sync(&chip->ae7.led_work);
}

/* "Card ... Plugged" (read-only): the jack's pin sensed a plug at the last read */
static int ae7_plug_get(struct snd_kcontrol *kc, struct snd_ctl_elem_value *uv)
{
	struct creative_chip *chip = snd_kcontrol_chip(kc);

	uv->value.integer.value[0] = !!(READ_ONCE(chip->ae7.plugs) & BIT(kc->private_value));
	return 0;
}

static void ae7_plug_controls_add(struct creative_chip *chip)
{
	unsigned int i;

	for (i = 0; i < ae7_plugs(chip); i++) {
		const struct snd_kcontrol_new kn = {
			.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
			.name = ae7_jack_ctl(chip, i),
			.access = SNDRV_CTL_ELEM_ACCESS_READ | SNDRV_CTL_ELEM_ACCESS_VOLATILE,
			.info = snd_ctl_boolean_mono_info,
			.get = ae7_plug_get,
			.private_value = i,
		};
		struct snd_kcontrol *kc = snd_ctl_new1(&kn, chip);

		if (snd_ctl_add(chip->card, kc) < 0)
			kc = NULL;
		WRITE_ONCE(chip->ae7.plug_ctl[i], kc);
	}
}

/* debugfs state: the jacks as last read, the events */
static void ae7_plugs_show(struct seq_file *m, struct creative_chip *chip)
{
	unsigned int i;

	seq_printf(m, "%s jacks:", ae7_short(chip));
	for (i = 0; i < ae7_plugs(chip); i++)
		seq_printf(m, "%s %s %s", i ? "," : "", ae7_jack_name(chip, i),
			   !(chip->ae7.plugs_read & BIT(i)) ? "not read" :
			   chip->ae7.plugs & BIT(i) ? "plugged" : "empty");
	seq_printf(m, " (%s); %u jack events (last 0x%08x), %u reads%s\n",
		   ae9_is_ae5(chip) ? "pin 0x10 = the front-panel headphone sense; the C/Sub jack's sense untested" :
		   "Center / Subwoofer: no sense",
		   chip->ae7.plug_events, chip->ae7.plug_last, chip->ae7.plug_reads,
		   chip->ae7.plug_armed ? "" : "; not armed");
}

/* ------------------------------------------------------------------ */
/* Lifecycle								  */
/* ------------------------------------------------------------------ */

/* a stream descriptor's DMA and its interrupt off, its status cleared */
static void ae7_sd_off(struct creative_chip *chip, unsigned int base)
{
	unsigned long flags;
	u32 ctl;

	ctl = readl(chip->hda_regs + base + AZX_REG_SD_CTL);
	writel((ctl & ~SD_CTL_DMA_START) & SD_CTL_WMASK, chip->hda_regs + base + AZX_REG_SD_CTL);
	spin_lock_irqsave(&chip->lock, flags);
	writel(readl(chip->hda_regs + AZX_REG_INTCTL) & ~BIT((base - 0x80) / 0x20),
	       chip->hda_regs + AZX_REG_INTCTL);
	spin_unlock_irqrestore(&chip->lock, flags);
	writeb(SD_INT_DESC_ERR | SD_INT_FIFO_ERR | SD_INT_COMPLETE,
	       chip->hda_regs + base + AZX_REG_SD_STS);
}

/*
 * Before a power-down or a sleep (creative_ae9_streams_down()'s op): the
 * playback stream's DMA and its interrupt off (no period interrupt can
 * reach a handler that no longer acknowledges it), the start's stop
 * (converter 0x02 unbound; in Direct Mode stream 0x14 stopped); a
 * recording's the same way (kit 10: input stream 0, then Windows' record
 * stop, ADC 0x07 unbound; the AE-9's part of this step; the mic
 * monitor's hold of ADC 0x07 too, with no recording); kit 11: then
 * Voice Clarity's route out and the mic connections back at 96 kHz
 * (creative_ae9_cv_down(), as the AE-9's step). The DSP streams are the
 * power-down's (Windows' stop).
 */
static void creative_ae7_streams_down(struct creative_chip *chip)
{
	unsigned int base = chip->playback_stream_base;

	if (base)
		ae7_sd_off(chip, base);
	creative_ae7_play_stop(chip);
	chip->pcm_start_sent = 0;
	if (chip->cap_start_sent) {
		ae7_sd_off(chip, AE7_CAP_SD);
		creative_ae9_capture_seq(chip, false);
		chip->cap_start_sent = 0;
	} else if (chip->cv.mon_bound) {
		/* the mic monitor holding ADC 0x07 (no recording started):
		 * the AE-9's step, Windows' record stop, on ADC 0x07 even
		 * with a Line-In recording open but not prepared (cap_adc
		 * 0x08: the stop would unbind its ADC, leaving the
		 * monitor's bound; the same mix-up 0d417b7 fixed in the
		 * close; whole-0.15 review N2). Under path_mutex, as the
		 * open that sets cap_adc */
		u8 adc;

		mutex_lock(&chip->ae7.path_mutex);
		adc = chip->cap_adc;
		chip->cap_adc = 0;
		creative_ae9_capture_seq(chip, false);
		chip->cap_adc = adc;
		mutex_unlock(&chip->ae7.path_mutex);
	}
	chip->cv.mon_bound = false;
	creative_ae9_cv_down(chip);
}

/*
 * Suspend (the quiesce op, before the rings go): Windows' D3, the same
 * stop as a restart's (the DAC muted, the switch chip off, the LED and the
 * headphone amp off, the pins, the AFG to D3hot). The resume brings the
 * card up from the start, from resume_work (not in the PM callback), and
 * its start re-applies output, volume, gain and filter. Untested on an
 * AE-7 (docs/dev/AE7.md).
 */
static void creative_ae7_quiesce(struct creative_chip *chip)
{
	if (chip->corb_buf && chip->dsp_done && !creative_ae9_dead(chip))
		creative_ae7_power_down(chip, false);
}

/*
 * resume_work() after a good bring-up: the start already re-applied the
 * output side; the mic's boost and level as the AE-9's resume sends them
 * (the start-up set Windows' boot values: step 1, +3 dB; the next
 * recording's level block then ends at the user's level; the AE-5 with
 * Line-In picked: 0 dB and Line-In's level, then the heartbeat's switch
 * puts the card, which came up in Mic, back in Line-In); kit 11:
 * CrystalVoice as the AE-9's resume (the start-up sent its boot table,
 * switches off; resume_work() marked the presets unsent and the route out);
 * the mic monitor (resume_work() marked ADC 0x07 unbound)
 */
static void creative_ae7_resumed(struct creative_chip *chip)
{
	creative_ae9_mic_boost_apply(chip);
	if (AE9_CAP_LEVEL(chip) != 99)
		creative_ae9_mic_level_apply(chip);
	if (chip->cv.on)
		creative_ae9_cv_apply(chip);	/* takes path_mutex (the fx_lock op) */
	if (chip->cv.monitor) {		/* the mic monitor, as the AE-9's resume */
		mutex_lock(&chip->ae7.path_mutex);
		creative_ae9_mic_monitor_apply(chip);
		mutex_unlock(&chip->ae7.path_mutex);
	}
	snd_power_change_state(chip->card, SNDRV_CTL_POWER_D0);
	ae7_info(chip, "resume done, output %s, volume att 0x%02x%s, DAC %s\n",
		 chip->hu_output ? "headphones" : "speakers", chip->hu_att,
		 chip->hu_mute ? " (muted)" : "", chip->ae7.unmuted ? "unmuted" : "still muted");
}

/*
 * debugfs state, kit 11: CrystalVoice as the controls hold it (the Mic EQ
 * and Voice Morphing items by number: dsp.c has the names), whether an
 * effect routes the mic through the voice processor (16 kHz connections),
 * the route as last set, the presets the DSP holds (-1: sent again at the
 * next apply)
 */
static void ae7_cv_show(struct seq_file *m, struct creative_chip *chip)
{
	const struct creative_ae9_cv *cv = &chip->cv;

	seq_printf(m, "AE-7 CrystalVoice: Voice Clarity %s (Echo Cancellation %d, Noise Reduction %d, Smart Volume %d), Mic EQ item %u, Voice Morphing item %u; %s; voice processor %s the mic route; DSP holds Mic EQ %d, Voice Morphing %d\n",
		   cv->on ? "on" : "off", cv->fx[0], cv->fx[1], cv->fx[2], cv->miceq, cv->voicefx,
		   AE9_CV_WANT(chip) ? "an effect on (recordings at 48 kHz, 8 kHz band)" : "no effect on",
		   cv->route_on ? "in" : "out of", cv->sent_miceq, cv->sent_voicefx);
}

/*
 * debugfs state's reads through codec 1 (the pins, stream 0x0c's slots):
 * why not now, or NULL. As core.c's own codec part of the file: not while
 * the card is suspended, gone, stopped answering or has no rings, and not
 * while it comes back up from a suspend (ae9_dbg_starting(): the bring-up
 * sends its ChipIO and 8051 address and data verbs without replay_mutex, so
 * a read's address verbs could land between one of its addresses and its
 * data). This board's part of the file is printed before core.c's checks.
 */
static const char *ae7_dbg_unreadable(struct creative_chip *chip)
{
	if (chip->suspended || creative_ae9_dead(chip) || !chip->corb_buf)
		return "suspended, gone or not up";
	return ae9_dbg_starting(chip);
}

/*
 * debugfs state: the router remap, the last walk's count, and stream
 * 0x0c's slots as the card holds them now (its list walked again, each
 * slot read once), against the map in effect (Windows', or ae7_lanes=)
 */
static void creative_ae7_remap_show(struct seq_file *m, struct creative_chip *chip)
{
	const u8 *want = chip->ae7.lane_port;
	bool custom = memcmp(want, ae7_lane_win, AE7_REMAP_SLOTS) != 0;
	const char *why = ae7_dbg_unreadable(chip);
	unsigned int k, same = 0;
	int s;

	if (ae9_is_ae5(chip)) {
		seq_puts(m, "AE-5 router remap: none (Windows' AE-5 walks no slots: stream 0x0c's stay the 8051's own)\n");
		return;
	}
	seq_printf(m, "AE-7 router remap: %u of %u slots at the last walk (head 0x%02x, %u ms after the stream's start; %u walk(s) since load); stream 0x0c now:",
		   chip->ae7.remapped, AE7_REMAP_SLOTS, chip->ae7.remap_head,
		   chip->ae7.remap_ms, chip->ae7.remap_walks);
	if (why) {
		seq_printf(m, " not read now (%s)\n", why);
		return;
	}
	s = ae9_8051_xram_byte(chip, AE7_XRAM_PROC_HEAD);
	for (k = 0; k <= AE7_REMAP_SLOTS && s >= 0 && s < AE7_RT_SLOTS; k++) {
		u32 v = 0;
		int ret;

		mutex_lock(&chip->replay_mutex);
		creative_dsp_chipio_addr_invalidate();
		ret = creative_dsp_chipio_read(chip, 0x190000 + 4 * s, &v);
		creative_dsp_chipio_addr_invalidate();
		mutex_unlock(&chip->replay_mutex);
		if (ret < 0) {
			seq_printf(m, " %02x:?", s);
			break;
		}
		seq_printf(m, " %02x:%02x->%02x", s, v & 0xff, (v >> 8) & 0xff);
		if (k < AE7_REMAP_SLOTS && (v & 0xff) == 0xc0 + k && ((v >> 8) & 0xff) == want[k])
			same++;
		s = ae9_8051_xram_byte(chip, AE7_XRAM_SLOT_NEXT + s);
	}
	if (!k)
		seq_printf(m, s < 0 ? " head unread" : " no list (head 0x%02x)", s);
	if (!custom)
		seq_printf(m, "  %s\n", same == AE7_REMAP_SLOTS ? "as Windows" :
			   "NOT as Windows (c0..cb -> e0 e1 e4 e5 e2 e3 e8 e9 ec ed ea eb)");
	else
		seq_printf(m, "  %s (ae7_lanes=%02x,%02x,%02x,%02x,%02x,%02x; Windows': e0,e1,e4,e5,e2,e3)\n",
			   same == AE7_REMAP_SLOTS ? "custom" : "NOT as asked, custom",
			   want[0], want[1], want[2], want[3], want[4], want[5]);
}

/* a DAC read-back for debugfs state: hex, "-" when not read (or not answered) */
static const char *ae7_rb(char *buf, size_t n, int v)
{
	if (v < 0)
		return "-";
	snprintf(buf, n, "0x%02x", v & 0xff);
	return buf;
}

/*
 * debugfs state: codec 1's output pins as the card holds them now, each
 * read once (codec 1, GET_PIN_WIDGET_CONTROL, under replay_mutex): Windows' sets,
 * speakers 0x0b 0x40, 0x0f 0xc0, 0x10 0xc0 (the C/Sub jack's pin on since
 * kit 8), headphones 0x00, 0x00, 0xc0
 */
static void creative_ae7_pins_show(struct seq_file *m, struct creative_chip *chip)
{
	static const u8 nid[] = { 0x0b, 0x0f, 0x10 };
	bool readable = !ae7_dbg_unreadable(chip);
	unsigned int i;

	seq_puts(m, "AE-7 pins (read now):");
	for (i = 0; i < ARRAY_SIZE(nid); i++) {
		u32 r = 0;
		int ret = -ENODEV;

		if (readable) {
			mutex_lock(&chip->replay_mutex);
			ret = creative_ae9_corb_send_verb_sync(chip,
				creative_ae9_verb(1, nid[i], AC_VERB_GET_PIN_WIDGET_CONTROL, 0), &r);
			mutex_unlock(&chip->replay_mutex);
		}
		if (ret < 0)
			seq_printf(m, " 0x%02x -", nid[i]);
		else
			seq_printf(m, " 0x%02x 0x%02x", nid[i], r & 0xff);
	}
	seq_puts(m, " (0x0b Front, 0x0f Rear, 0x10 C/Sub; Windows: speakers 0x40 0xc0 0xc0, headphones 0x00 0x00 0xc0)\n");
}

/* debugfs state: the AE-7 line */
static void creative_ae7_state_show(struct seq_file *m, struct creative_chip *chip)
{
	char b01[8], b0a[8], b0b[8], b40[8], p43[12], clk[12], rate[12], tx[12];

	static const char * const gain[] = { "Low", "Normal", "High" };
	static const char * const filt[] = { "Fast", "Slow", "Minimum Phase" };

	if (ae9_is_ae5(chip))
		seq_printf(m, "board: %s (experimental, ae5=%d, level %d; the AE-7's code with the AE-5's constants), BAR2+0x4 0x%08x, BAR2+0x8 0x%x (not used)\n",
			   chip->board->name, ae9_ae5_opt, ae9_ae7_mode, chip->bar2_id[2],
			   chip->ae7.bar2_rev);
	else
		seq_printf(m, "board: Sound Blaster AE-7 (experimental, ae7=%d, level %d), BAR2+0x4 0x%08x, BAR2+0x8 0x%x (DAC row %u)\n",
			   ae9_ae7_opt, ae9_ae7_mode, chip->bar2_id[2], chip->ae7.bar2_rev, chip->ae7.thd_row);
	seq_printf(m, "%s: output %s (sent %d, pins %d), gain %s (sent %d), filter %s (sent %d), volume att 0x%02x%s (sent %d; speakers 0x%02x, headphones 0x%02x%s), DAC %s (gate refusals %u)%s, selects %u\n",
		   ae7_short(chip), chip->hu_output ? "headphones" : "speakers", chip->ae7.out_sent,
		   chip->ae7.pins_state, gain[chip->ae7.gain % AE7_GAINS], chip->ae7.gain_sent,
		   filt[chip->ae7.filter % AE7_FILTERS], chip->ae7.filter_sent, chip->hu_att,
		   chip->hu_mute ? " muted" : "", chip->ae7.att_sent, chip->hu_att_out[0],
		   chip->hu_att_out[1], chip->ae7.att_new ? "; a Master write pending" : "",
		   chip->ae7.mute_owed ? "mute NOT confirmed (the heartbeat sends it again)" :
		   chip->ae7.unmuted ? "unmuted" : "MUTED", chip->ae7.gate_blocks,
		   chip->ae7.amp_hold ? ", headphone amp HELD OFF" : "", chip->ae7.selects);
	if (ae9_is_ae5(chip)) {
		static const char * const in[] = { "Microphone", "Line-In", "Front Microphone" };

		seq_printf(m, "AE-5 input: Multipurpose Input Select %s (card holds %s); Mic Gain step %u sent as %u, level %u (Line-In %u, mic %u)\n",
			   in[chip->ae7.input % ARRAY_SIZE(in)],
			   chip->ae7.input_sent < 0 ? "unknown: switched at the next heartbeat or recording" :
			   in[chip->ae7.input_sent % ARRAY_SIZE(in)],
			   chip->mic_boost, AE9_MIC_BOOST(chip), AE9_CAP_LEVEL(chip), chip->ae7.line_level,
			   chip->mic_level);
		if (chip->ae7.sw_status < 0)
			seq_puts(m, "AE-5 front-panel header: not read at the last start-up (30/f0 not answered)");
		else
			seq_printf(m, "AE-5 front-panel header: %s at the last start-up (30/f0 0x%02x; bit 2 clear = connected, Windows' reading)",
				   chip->ae7.sw_status & SW_STATUS_FP_ABSENT ? "not connected" : "connected",
				   chip->ae7.sw_status);
		seq_printf(m, "; its headphone jack %s; it plays with Headphones selected (30/32 0x00, pin 0x10 0xc0)\n",
			   !(chip->ae7.plugs_read & BIT(AE7_PLUGS)) ? "not read" :
			   chip->ae7.plugs & BIT(AE7_PLUGS) ? "plugged" : "empty");
	}
	seq_printf(m, "%s: Line Out Virtualization Switch %s (in effect: %s; selected: %s)\n",
		   ae9_is_ae5(chip) ? "AE-5" : "AE-7",
		   chip->lo_virt ? "on" : "off", creative_ae7_lov_want(chip) ? "yes" : "no",
			   chip->ae7.out_sent == 1 && chip->ae7.lov_sent ?
			   "the headphones on the Front jack" : "no");
	seq_printf(m, "AE-7 path: %s, clocks at %u Hz, ASI class 0x%02x, %s; Direct Mode Switch %s; playback %u ch (DSP path's last %u ch); stream 0x05 slots %u of %u, stream 0x14 %s; DAC 48/01 %s 48/0a %s 48/0b %s 48/40 %s (last read-backs); switches %u, failed %u\n",
		   chip->ae7.dsd_path ? "native DSD64 (Direct Mode)" :
		   chip->ae7.direct ? "Direct Mode" : "DSP mode", chip->ae7.path_rate,
		   chip->ae7.asi_class, chip->ae7.path_ok ? "confirmed" : "NOT confirmed",
		   ae9_ae7_mode < AE7_MODE_DIRECT ? "n/a (a test level)" :
		   chip->ae7.direct_want ? "on" : "off",
		   chip->pcm_start_sent ? (chip->pcm_start_fmt & 0xf) + 1U : chip->ae7.ch,
		   chip->ae7.dsp_ch, chip->ae7.walked,
		   chip->ae7.walk_want, chip->ae7.s14 ? "on" : "off",
		   ae7_rb(b01, sizeof(b01), chip->ae7.dac01), ae7_rb(b0a, sizeof(b0a), chip->ae7.dac0a),
		   ae7_rb(b0b, sizeof(b0b), chip->ae7.dac0b), ae7_rb(b40, sizeof(b40), chip->ae7.dac40),
		   chip->ae7.path_switches, chip->ae7.path_fails);
	seq_printf(m, "AE-7 output block: %s (last: %s; %u since load)%s%s; Speaker Config code 0x80/0x04 per item %s\n",
		   !chip->ae7.fx_armed ? "not armed yet" :
		   chip->ae7.block_sent ? "sent" : "NOT sent (the gate waits in DSP mode)",
		   chip->ae7.block_kind ? chip->ae7.block_kind : "none", chip->ae7.blocks,
		   chip->ae7.fx_pending ? ", a bracket pending" : "",
		   chip->ae7.cal_pending ? ", the speakers' levels and delays pending" : "",
		   ae9_is_ae5(chip) ? "2.0 8 (1 with SBX on), 2.1 2, 4.0 5, 4.1 6, 5.1 8 (X-Bass held off with a sub)" :
		   "2.0 8 (1 with SBX on), 2.1 2, 4.0 5, 4.1 6, 5.1 8");
	if (ae9_is_ae5(chip))
		seq_printf(m, "AE-5 volume: %s\n", ae7_level_on_conv(chip) ?
			   "DSP mode: the DAC at 0 dB, the level on converter 0x02 (and 0x03/0x04, DSP 0x32)" :
			   "Direct Mode: the level on the DAC (48/0f / 48/10), converter 0x02 at 0 dB");
	seq_printf(m, "AE-7 Rear/C-Sub converters 0x03/0x04: %s, level amp 0x%02x fine 0x%02x%s\n",
		   chip->ae7.conv_on ? "unmuted" :
		   chip->hu_output ? "muted (headphones)" : "muted (the DAC's gate)",
		   chip->ae7.conv_amp, chip->ae7.conv_fine,
		   chip->ae7.conv_mute ? " (muted: master switch or -90 dB)" : "");
	seq_printf(m, "AE-7 lock (Direct Mode): %s; last wait %u ms; waits %u (%u past %u ms)\n",
		   !chip->ae7.direct ? "n/a (DSP mode)" :
		   chip->ae7.lock_wait ? "WAITING" : "not waiting", chip->ae7.lock_ms,
		   chip->ae7.lock_waits, chip->ae7.lock_late, AE7_LOCK_WAIT_MS);
	seq_printf(m, "AE-7 clocks: PLL/PMU 0x43 %s, I2S 0x189000 %s 0x189024 %s, S/PDIF transmitter 0x18a020 %s (last read-backs)%s\n",
		   ae7_rbw(p43, sizeof(p43), chip->ae7.pin43), ae7_rbw(clk, sizeof(clk), chip->ae7.i2s_clk),
		   ae7_rbw(rate, sizeof(rate), chip->ae7.i2s_rate), ae7_rbw(tx, sizeof(tx), chip->ae7.tx_ctl),
		   chip->ae7.spdif_reclock ? "; the next S/PDIF start re-clocks the I2S first" : "");
	seq_printf(m, "AE-7 optical mirror: SPDIF1_SOURCE %s (card holds %d); sends %u, failed %u\n",
		   chip->ae7.src_want ? "1 (the DSP's mix)" : "0 (converter 0x05)",
		   chip->ae7.src_sent, chip->ae7.src_sends, chip->ae7.src_fails);
	seq_printf(m, "AE-7 optical hold: %s\n", READ_ONCE(chip->ae7.spdif_hold) ?
		   (ae7_spdif_hold_pcm(chip) ?
		    "ON (native DSD, or Direct Mode 44.1/88.2 kHz, on the S/PDIF transmitter: converter 0x05 kept unbound, device 4 silent until a start at another rate or in DSP mode)" :
		    "ON (native DSD on the S/PDIF transmitter: converter 0x05 kept unbound, device 4 silent until the next PCM start)") :
		   "off");
	if (ae9_is_ae5(chip) && !chip->ae7.led_inited)
		seq_puts(m, "AE-5 LEDs: left alone (ae5_led=0)\n");
	else if (ae9_is_ae5(chip))
		seq_printf(m, "AE-5 LEDs: %s; switch %s, brightness %u%%, LED 0 %02x%02x%02x (R G B); frames sent %u, put off %u%s; global %d\n",
			   chip->ae7.led_set ? "set by the controls" : "untouched (no control written yet)",
			   chip->ae7.led_on ? "on" : "off", chip->ae7.led_pct, chip->ae7.led_rgb[0],
			   chip->ae7.led_rgb[1], chip->ae7.led_rgb[2], chip->ae7.led_frames,
			   chip->ae7.led_skips, chip->ae7.led_owed ? ", a frame owed" : "",
			   READ_ONCE(ae5_led_global));
	creative_ae7_pins_show(m, chip);
	ae7_plugs_show(m, chip);
	creative_ae7_remap_show(m, chip);
	ae7_cv_show(m, chip);
}

/* ------------------------------------------------------------------ */
/* The boards							  */
/* ------------------------------------------------------------------ */

static const struct ae9_board_ops ae7_ops = {
	.bringup_check	= creative_ae7_bringup_check,
	.codecs_check	= creative_ae7_codecs_check,
	.bar2_init	= creative_ae7_bar2_init,
	.predownload	= creative_ae7_predownload,
	.post_fw	= creative_ae7_post_fw,
	.power_down	= creative_ae7_power_down,
	.streams_down	= creative_ae7_streams_down,
	.quiesce	= creative_ae7_quiesce,
	.tick		= creative_ae7_tick,
	.controls_add	= creative_ae7_controls_add,
	.pcm_init	= creative_ae7_pcm_init,
	.resumed	= creative_ae7_resumed,
	.state_show	= creative_ae7_state_show,
	.fx_out_block	= creative_ae7_fx_out_block,
	.fx_out_done	= creative_ae7_fx_out_done,
	.fx_lock	= creative_ae7_fx_lock,
	.probe_done	= creative_ae7_probe_done,
	.unsol		= creative_ae7_unsol,
	.rirb_irq	= creative_ae7_rirb_irq,
	.cancel_works	= creative_ae7_cancel_works,
	.spdif_source	= creative_ae7_spdif_source,
	.dsd_exit	= creative_ae7_dsd_exit,
};

/*
 * The AE-5's: the AE-7's but for its identify checks (the start-up and
 * everything after it tell the boards apart with ae9_is_ae5())
 */
static const struct ae9_board_ops ae5_ops = {
	.bringup_check	= creative_ae5_bringup_check,
	.codecs_check	= creative_ae5_codecs_check,
	.bar2_init	= creative_ae7_bar2_init,
	.predownload	= creative_ae7_predownload,
	.post_fw	= creative_ae7_post_fw,
	.power_down	= creative_ae7_power_down,
	.streams_down	= creative_ae7_streams_down,
	.quiesce	= creative_ae7_quiesce,
	.tick		= creative_ae7_tick,
	.controls_add	= creative_ae7_controls_add,
	.pcm_init	= creative_ae7_pcm_init,
	.resumed	= creative_ae7_resumed,
	.state_show	= creative_ae7_state_show,
	.fx_out_block	= creative_ae7_fx_out_block,
	.fx_out_done	= creative_ae7_fx_out_done,
	.fx_lock	= creative_ae7_fx_lock,
	.probe_done	= creative_ae7_probe_done,
	.unsol		= creative_ae7_unsol,
	.rirb_irq	= creative_ae7_rirb_irq,
	.cancel_works	= creative_ae7_cancel_works,
	.spdif_source	= creative_ae7_spdif_source,
	.dsd_exit	= creative_ae7_dsd_exit,
};

/* the AE-9: no ops, every capability (the code as in a release build) */
const struct ae9_board ae9_board_ae9 = {
	.subsys = CREATIVE_SUBSYS_AE9,
	.name = "Sound Blaster AE-9",
	.caps = AE9_CAP_ALL,
	.bar2_id = AE9_BOARD_ID_AE9,
};

/*
 * Later phases (caps off, none of it reachable now); what each needs, from
 * the Windows driver's AE-7 paths (project notes, not published) and its
 * predictions for the paths no capture has yet (kit 10's: recording from
 * the Line-in / Mic-in jack, AE9_CAP_INPUTS, and What U Hear):
 * Phase 2 (Direct Mode, its rates) is in, at level 4 and without
 *	AE9_CAP_DIRECT (that cap turns on the AE-9's fx.direct readers): the
 *	AE-7's own path state is ae7.direct, debugfs state's "AE-7 path" line.
 * Native DSD64 (AE9_CAP_DSD, Direct Mode, pcm_dsd): the AE-9's I2S-wrapper
 *	path with 48/01 = 0x83 and 30/2b = 0x3f in place of GPIO pin 1 (report
 *	4.9 DSD, P8; creative_ae7_dsd_start(), creative_ae7_pcm.c). Decompile
 *	only: no AE-7 DSD capture yet, card-test it at a low level first;
 *	until then opt-in (ae7_dsd=1, creative_ae7_pcm.c, besides pcm_dsd).
 * Line-In on the combo jack ("Multipurpose Input Select", W5/W6): 30/28 =
 *	0x3f, pin 0x11 -> ADC 0x08 (creative_ae7_input(), the recording's
 *	converter by mode: creative_ae7_pcm.c). Its level isn't a control yet
 *	(0 dB, Windows' switch value).
 * Optical out (kit 12, W7): the AE-9's device 4 and controls on codec 1's
 *	converter 0x05 -> pin 0x0c (pcm.c's ae9_spdif_cad()); it plays alongside
 *	Direct Mode at 44.1/88.2 kHz (the S/PDIF transmitter; card-tested),
 *	held unbound only while native DSD uses the transmitter (ae7.spdif_hold;
 *	the AE-5 also at Direct 44.1/88.2 until tested). Its mirror (W7) is Windows': ChipIO SPDIF1_SOURCE = 1,
 *	0x05 idle (the spdif_source op). The encoder (Dolby / DTS) needs
 *	6-channel What U Hear first: not yet.
 * Kit 10: SBX, the EQ, the headphone profiles and Speaker Config on the
 *	AE-9's controls (AE9_CAP_SBX; creative_ae7_fx.c: the output block and
 *	the select's preset in every bracket); the Rear and C/Sub converters
 *	behind the DAC's gate. Kit 12 (W7): AE9_CAP_SPK_SETUP (Bass Redirect,
 *	its crossover and sub boost, the speakers' levels (cut only) and
 *	distances: the AE-9's controls; the output block sends the user's).
 *	Not yet: AE9_CAP_SURROUND (the jack map, L5/L51).
 * Kit 11: CrystalVoice on the AE-9's controls and code (AE9_CAP_CV; its
 *	boot table in creative_ae7_tail()). 0.15: AE9_CAP_MIC_MON (the DSP's
 *	mic monitor, 0x80/0x0d, the AE-9's and AE-5's code: Windows' AE-7
 *	"listen" is a host loop and its start-up sends 0x0d = 0, so ours, as
 *	on the AE-9 and the AE-5, whose card runs it, 2026-12-20).
 * TODO(ae7 P3): the pin 0x11 headset probe (4.11, P15). No LED control: Sound
 *	Blaster Command has none on the AE-7 (W7); GPIO pin 1 stays at Windows' on.
 */

/*
 * The AE-7 (phases 1 and 2, kit 10): DSP-mode playback on headphones and
 * the Front jack; Direct Mode with its rates (level 4); SBX / EQ /
 * headphone profiles / Speaker Config (AE9_CAP_SBX); recording from the
 * Line-in / Mic-in jack and What U Hear (AE9_CAP_INPUTS: "Capture Volume",
 * "Mic Gain Capture Volume" up to +20 dB); CrystalVoice (AE9_CAP_CV, kit
 * 11); "Multipurpose Input Select" and "Line-In Capture Volume" (Line-In
 * on ADC 0x08, W6; level 4's controls, creative_ae7_controls_add()); kit
 * 12: the speaker setup (AE9_CAP_SPK_SETUP) and optical out
 * (AE9_CAP_OPTICAL, PCM device 4); native DSD64 in Direct Mode
 * (AE9_CAP_DSD, pcm_dsd with ae7_dsd); 0.15: the DSP's mic monitor
 * (AE9_CAP_MIC_MON). Not yet: the encoder; its cap stays off
 * (docs/dev/AE7.md lists what it needs).
 * AE7_BOARD_CAPS (creative_ae9_board.h): tools/tablesc's glue uses the same.
 */
const struct ae9_board ae9_board_ae7 = {
	.subsys = CREATIVE_SUBSYS_AE7,
	.name = "Sound Blaster AE-7",
	.caps = AE7_BOARD_CAPS,
	.bar2_id = CREATIVE_SUBSYS_AE7,
	.ops = &ae7_ops,
};

/*
 * The AE-5 and AE-5 Plus (ae5=1; one board to every driver,
 * SB1740): DSP-mode playback (stereo or 6 channels, 44.1-96 kHz) on the
 * speakers (Front, Rear, C/Sub jacks) and the headphones, Master volume,
 * Headphone Gain, DAC Filter, SBX / EQ / Speaker Config, recording from the
 * Mic In / Line In jack (as a mic) and What U Hear, CrystalVoice, the
 * DSP's mic monitor (AE5_BOARD_CAPS). Named as Creative names them ("Card Model", the
 * card's short and long name); the ALSA card ID is "AE5" for both, set by
 * the probe (ALSA would take "Plus", the name's last word).
 */
const struct ae9_board ae9_board_ae5 = {
	.subsys = CREATIVE_SUBSYS_AE5,
	.name = "Sound BlasterX AE-5",
	.caps = AE5_BOARD_CAPS,
	.bar2_id = CREATIVE_SUBSYS_AE5,
	.ops = &ae5_ops,
	.ae5 = true,
};

const struct ae9_board ae9_board_ae5_plus = {
	.subsys = CREATIVE_SUBSYS_AE5_PLUS,
	.name = "Sound BlasterX AE-5 Plus",
	.caps = AE5_BOARD_CAPS,
	.bar2_id = CREATIVE_SUBSYS_AE5_PLUS,
	.ops = &ae5_ops,
	.ae5 = true,
};
