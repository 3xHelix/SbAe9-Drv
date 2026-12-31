/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 3xHelix */
/*
 * Creative Sound Blaster AE-9 / X-Fi (CA0132) HDA controller driver
 *
 * PCI BAR layout:
 *   BAR0 = standard HDA registers (16 KB)
 *   BAR2 = Creative extension registers (16 KB, via the Tundra Tsi381 or
 *   ASMedia bridge)
 *
 * Reference: docs/history/Creative.md, ae9_mmio_capture.txt
 */

#ifndef __CREATIVE_AE9_H
#define __CREATIVE_AE9_H

#include <linux/types.h>
#include <linux/io.h>
#include <linux/pci.h>
#include <linux/spinlock.h>
#include <linux/workqueue.h>
#include <linux/hrtimer.h>
#include <linux/bitmap.h>
#include <sound/core.h>
#include <sound/hda_register.h>
#include "creative_ae9_board.h"	/* the board layer: the AE-9, the AE-7 */

/*
 * MMIO trace hook (module param mmio_log, needs verb_log): every
 * readb/w/l and writeb/w/l in this driver goes through these wrappers, which
 * log accesses that fall inside the AE-9's BAR0/BAR2. debugfs verblog prints
 * them in QEMU's vfio_region_read/write trace format so they can be diffed
 * against a Windows capture's mmio_trace.log.
 */
void ae9_mmio_log(const volatile void __iomem *addr, u32 val, int size, bool write);

static inline u8 ae9_readb(const volatile void __iomem *a)
{ u8 v = ioread8((void __iomem *)a); ae9_mmio_log(a, v, 1, false); return v; }
static inline u16 ae9_readw(const volatile void __iomem *a)
{ u16 v = ioread16((void __iomem *)a); ae9_mmio_log(a, v, 2, false); return v; }
static inline u32 ae9_readl(const volatile void __iomem *a)
{ u32 v = ioread32((void __iomem *)a); ae9_mmio_log(a, v, 4, false); return v; }
static inline void ae9_writeb(u8 v, volatile void __iomem *a)
{ iowrite8(v, (void __iomem *)a); ae9_mmio_log(a, v, 1, true); }
static inline void ae9_writew(u16 v, volatile void __iomem *a)
{ iowrite16(v, (void __iomem *)a); ae9_mmio_log(a, v, 2, true); }
static inline void ae9_writel(u32 v, volatile void __iomem *a)
{ iowrite32(v, (void __iomem *)a); ae9_mmio_log(a, v, 4, true); }

#undef readb
#undef readw
#undef readl
#undef writeb
#undef writew
#undef writel
#define readb(a)	ae9_readb(a)
#define readw(a)	ae9_readw(a)
#define readl(a)	ae9_readl(a)
#define writeb(v, a)	ae9_writeb((v), (a))
#define writew(v, a)	ae9_writew((v), (a))
#define writel(v, a)	ae9_writel((v), (a))

#define CREATIVE_AE9_DRV_NAME		"snd-hda-codec-creative-ae9"
#define CREATIVE_AE9_DRV_VERSION	"0.15.2"
#define CREATIVE_AE9_DRV_DESC		"Creative Sound Blaster AE-9 (and AE-7 and AE-5, experimental) HDA controller"

/* ------------------------------------------------------------------ */
/* PCI BAR assignment (varies by device variant)			  */
/* ------------------------------------------------------------------ */
#define CREATIVE_HDA_BAR		0
#define CREATIVE_EXT_BAR		2

/* ------------------------------------------------------------------ */
/* Creative extension register offsets (relative to BAR2)		  */
/* ------------------------------------------------------------------ */
/* 0x1c (no Creative name for the register; "HW_CTRL" was ours): reset value
 * 0x880480. Bit 9 = second codec (SDI2) off (uv62: set, the next link reset
 * drops codec 2); bits 23:16 = Creative's MX_BSIZE byte (0x80 | 8); bit 7 =
 * UART enable; bit 10 open. */
#define CREATIVE_REG_1C			0x1c
#define   CREATIVE_1C_INIT		0x880480   /* ae9_mmio_capture.txt:65 */
#define   CREATIVE_1C_SDI2_OFF		0x200

#define CREATIVE_REG_STREAM_CTRL	0x100	/* main stream parameter ctrl */
#define CREATIVE_REG_STREAM_ENABLE	0x304	/* stream enable bitmask */
#define CREATIVE_REG_STREAM_RESET	0x305	/* stream reset bitmask */
#define CREATIVE_REG_STREAM_INT_BASE	0x454	/* per-stream int base addr */

/*
 * A playback stream's DMA FIFO, for debugfs (creative_ae9_pcm.c): SDnFIFOS
 * (AZX_REG_SD_FIFOSIZE, 0x10; the old CA0132_SD_FIFOS 0x20 here was the
 * next descriptor and unused) read at the start, with RUN set.
 */
struct ae9_fifo {
	u16		fifos_run;	/* read at the start (RUN set); 0 = not read */
	u16		fmt;		/* the SDnFMT it was read for */
	u16		frame_bytes;	/* bytes per frame in the DMA buffer (DSD: 12) */
	unsigned int	rate;
};

/* ------------------------------------------------------------------ */
/* CORB / RIRB constants						  */
/* ------------------------------------------------------------------ */
#define CREATIVE_CORB_ENTRIES		256
#define CREATIVE_RIRB_ENTRIES		256
#define CREATIVE_CORB_SIZE		(CREATIVE_CORB_ENTRIES * 4)
#define CREATIVE_RIRB_SIZE		(CREATIVE_RIRB_ENTRIES * 8)
#define CREATIVE_RIRB_RESP_THRESHOLD	0xc0

/* RIRB response entry format */
struct creative_rirb_entry {
	u32 response;
	u32 flags;	/* bit 4: unsolicited, bits 3:0: codec addr */
};

/* ------------------------------------------------------------------ */
/* Maximum timeouts (milliseconds)					  */
/* ------------------------------------------------------------------ */
#define CREATIVE_RESET_TIMEOUT_MS	1000
#define CREATIVE_CODEC_PROBE_DELAY_MS	200
#define CREATIVE_IC_CMD_TIMEOUT_MS	100

/* ------------------------------------------------------------------ */
/* Vendor / device IDs for Creative HDA controllers			  */
/* ------------------------------------------------------------------ */
#define PCI_VENDOR_ID_CREATIVE		0x1102

enum { DEVICE_AE7_AE9 = 0x0010,	/* every AE-9 and AE-7 seen (CA0132) */
       DEVICE_Z_AE5 = 0x0012 };	/* Recon3D, Z, ZxR, AE-5, AE-5 Plus */
/* Creative's INF also lists 0x0012 for the AE-9/AE-7 (never seen); its
 * DEV_0011/0013/0015 are HD-Audio codec IDs, not PCI (core.c PCI table) */

/* SD_CTL is 24 bits; byte 3 of the same dword is SD_STS, whose bits clear
 * when written with 1. Mask it out of every SD_CTL read-modify-write, or
 * the write-back acks pending status (e.g. a period interrupt). */
#define SD_CTL_WMASK	0x00ffffff
#define CREATIVE_SUBSYS_AE9		0x0071

/* ------------------------------------------------------------------ */
/* Per-device BAR layout descriptor					  */
/* ------------------------------------------------------------------ */
struct creative_ae9_bar_layout {
	unsigned int	hda_bar;
	unsigned int	ext_bar;
	unsigned int	hda_min_size;	/* bytes the driver may touch (probe checks) */
	unsigned int	ext_min_size;
};

/* ------------------------------------------------------------------ */
/* Main driver data structure					  */
/* ------------------------------------------------------------------ */
/*
 * A capture stream's reported position (creative_ae9_pcm.c, ae9_cap_pos()):
 * kept a few frames behind LPIB, never below the boundary of the last
 * period interrupt, never moving back. Reset at each trigger start (the
 * prepare before it reset the stream: LPIB 0).
 */
struct ae9_cap_pos {
	u32	last;	/* frames last reported, 0 .. buffer_size - 1 */
	u32	ioc;	/* LPIB (bytes) at the last period interrupt,
			 * | AE9_CAP_IOC_SET until the guarded LPIB reaches
			 * the boundary it passed (the IRQ handler sets it,
			 * the pointer clears it); | AE9_CAP_IOC_FLOOR once
			 * the pointer made it that boundary (frames) */
	u32	next;	/* the boundary (frames) the next period interrupt
			 * is for (the pointer's, under the stream lock);
			 * AE9_CAP_NEXT_FIRST after the reset: the first
			 * period's end */
	u32	blank;	/* the mic and What U Hear (ae9_cap_blank()):
			 * frames of this start cleared so far |
			 * AE9_CAP_BLANK_ON while some are left; 0 = done
			 * (the trigger start sets it, the pointer clears) */
};
#define AE9_CAP_IOC_SET		BIT(31)
#define AE9_CAP_IOC_FLOOR	BIT(30)
#define AE9_CAP_NEXT_FIRST	(~0U)
#define AE9_CAP_BLANK_ON	BIT(31)

struct creative_chip {
	struct pci_dev		*pci;
	struct device		*dev;
	struct snd_card		*card;

	void __iomem		*hda_regs;	/* BAR0 */
	bool			irq_on;		/* the IRQ handler is registered: GIE may be on */
	bool			unsol_parked;	/* corb_free switched unsolicited responses off */
	bool			card_gone;	/* dropped off the bus: registers and
						 * config space read all-ones */
	bool			dma_dumped;	/* stream DMA dumped at the first command timeout */
	bool			card_hung;	/* on the bus, but the codecs stopped
						 * answering commands (corb.c) */
	bool			dma_fenced;	/* bus mastering off: a stream's stop wasn't
						 * confirmed (pcm.c ae9_dma_fence()) */
	unsigned int		corb_to_run;	/* verb timeouts in a row */
	bool			unloading;	/* remove/probe failure/power-off: no
						 * dead_work or dead notice any more
						 * (the PCMs and card go away) */
	atomic_t		bdl_leaks;	/* BDLs kept: their stream didn't stop */
	bool			asmedia;	/* behind an ASMedia ASM1083/1085 bridge */
	u8			br_discards;	/* bridge log lines that found its discard timer
						 * expired (core.c; stops at 255) */
	bool			br_aer_seen;	/* br_aer holds a reading (core.c) */
	u32			br_aer;		/* the bridge's AER secondary uncorrectable
						 * status at the last bring-up log line */
	size_t			dma_pad;	/* spare bytes after every DMA buffer */
	void __iomem		*ext_regs;	/* BAR2 */

	spinlock_t		lock;
	struct mutex		corb_mutex;	/* serialise CORB verb sends */
	struct mutex		r51_mutex;	/* one router-chip param verb (wait, send, resend) at a time */
	struct mutex		scp_mutex;	/* one SCP message at a time */
	struct mutex		replay_mutex;	/* one captured verb block at a time */
	struct mutex		ca0113_mutex;	/* one CA0113 command list at a time */

	unsigned int		codec_mask;	/* bitmask from STATESTS */
	unsigned int		codec_count;
	unsigned int		codec_ok_mask;	/* codecs that answered at detection */

	/* ICW protocol state */
	u16			last_irs_ack;	/* ACK value for next IRS write */

	/* CORB / RIRB DMA buffers */
	void			*corb_buf;	/* CPU virtual address */
	dma_addr_t		corb_dma;	/* DMA bus address */
	void			*rirb_buf;	/* CPU virtual address */
	dma_addr_t		rirb_dma;	/* DMA bus address */

	/* CORB write pointer (tracked in memory) */
	u16			corb_wp;
	/* Last RIRB read pointer (for response processing) */
	u16			rirb_rp;
	/* RIRB slots given up on (not landed after RIRB_LATE_US) and watched
	 * until they land or the ring has moved on (corb.c, rirb_sweep) */
	DECLARE_BITMAP(rirb_watch, CREATIVE_RIRB_ENTRIES);
	unsigned int		rirb_nwatch;
	int			rirb_send_wp;	/* RIRBWP when the verb in flight was sent; -1 = none */
	int			rirb_wp0;	/* RIRBWP when the ring was marked at init, until rirb_rp is seeded; -1 = none */
	int			rirb_held;	/* rirb_inject (test build): slot whose landed entry is held back; -1 = none */
	u32			rirb_held_res, rirb_held_fl;
	ktime_t			rirb_held_until;

	/* IRQ */
	int			irq;

	/* PCM playback stream */
	struct snd_pcm		*pcm;
	struct snd_pcm		*pcms[6];	/* every PCM device (dead_work) */
	unsigned int		npcms;
	struct work_struct	dead_work;	/* PCMs to DISCONNECTED at a hang */
	struct snd_pcm_substream *substream;
	void			*playback_buf;	/* DMA audio buffer */
	dma_addr_t		playback_dma;
	void			*playback_bdl;	/* BDL descriptor list (aligned) */
	dma_addr_t		playback_bdl_dma; /* DMA address (aligned) */
	void			*playback_bdl_raw; /* raw alloc for free */
	size_t			playback_bdl_size;
	unsigned int		playback_buf_size;
	unsigned int		playback_period_size;
	unsigned int		playback_stream_tag;
	unsigned int		playback_stream_base; /* SDO offset in BAR0 */
	struct snd_pcm_substream *playback_substream; /* for period_elapsed */
	/* capture (input stream 0, XLR via codec 1 node 0x07) */
	struct snd_pcm_substream *capture_substream;
	void			*cap_bdl_raw;
	void			*cap_bdl;
	dma_addr_t		cap_bdl_dma;
	size_t			cap_bdl_size;
	unsigned int		cap_start_sent;
	u16			cap_format;	/* capture stream format for the start block */
	u8			cap_adc;	/* the converter recording now: 0 = ADC 0x07 (the
						 * mic, always on the AE-9; the AE-5's every
						 * input); the AE-7's Line-In 0x08 */
	struct ae9_cap_pos	cap_pos;	/* its reported position (ae9_cap_pos()) */
	/* optical (codec 2's S/PDIF converters, creative_ae9_pcm.c) */
	bool			spdif_out;	/* "Optical Out Playback Switch" */
	bool			spdif_mirror;	/* "Optical Out Mirror Switch" */
	u16			pb_format;	/* SD_FMT of the open playback, 0 none */
	u32			spdif_out_sent;	/* 0x05 binding last sent (0 = none) */
	struct mutex		spdif_mutex;	/* the 0x05 binding (main and optical prepare) */
	u8			spdif_aes[4];	/* "IEC958 Playback Default" (AES0-3) */
	/* separate optical playback PCM (PCM device 4) */
	struct snd_pcm_substream *opt_substream;
	void			*opt_bdl_raw;
	void			*opt_bdl;
	dma_addr_t		opt_bdl_dma;
	size_t			opt_bdl_size;
	unsigned int		opt_period_size;
	u16			opt_format;	/* SD_FMT of the open optical stream, 0 none */
	/* extra capture devices (creative_ae9_pcm.c): [0] optical in (PCM
	 * device 1), [1] What U Hear (device 2), [2] rear RCA in (device 3) */
	struct ae9_xcap_state {
		struct snd_pcm_substream *substream;
		void		*bdl_raw;
		void		*bdl;
		dma_addr_t	bdl_dma;
		size_t		bdl_size;
		/* optical in only: with no S/PDIF signal the stream never
		 * moves, so a timer plays the recording as silence instead
		 * ("silence clock"), and sense_work watches the signal */
		struct creative_chip *chip;
		bool		no_signal;	/* prepared without a signal */
		bool		sil_running;
		struct hrtimer	sil_timer;
		ktime_t		sil_t0;
		ktime_t		sil_period;
		struct delayed_work sense_work;
		struct ae9_cap_pos pos;	/* reported position (ae9_cap_pos()) */
		u32		last_lpib;
		unsigned int	irqs;		/* period interrupts (IRQ handler) */
		unsigned int	last_irqs;
		/* optical in, since load (debugfs state) */
		unsigned int	n_nosig;	/* prepared without a signal (silence) */
		unsigned int	n_came;		/* a signal came in: restarted on it */
		unsigned int	n_lost;		/* the signal went: restarted as silence */
		unsigned int	n_stopped;	/* stream stopped moving with a signal */
	} xcap[3];
	unsigned int		mic_boost;	/* node 0x12 input amp, 10 dB steps */
	unsigned int		mic_level;	/* 0..99 = mute, -89..+9 dB (default 99) */
	unsigned int		dac_filter;	/* index into dac_filters[] */
	u8			dac_filter_bits; /* reg 7 bits 7:5 for that filter */
	u8			dac48_07;	/* last value written to DAC 48/07 */
	struct creative_ae9_fx {		/* SBX effects, creative_ae9_fx.c */
		bool		direct;		/* Windows' Direct Mode (default on) */
		bool		sbx;		/* the SBX button; acts with Direct Mode off */
		bool		on[5];		/* Surround, Dialog+, Smart Vol, Crystalizer, Bass */
		u8		level[5];	/* 0..100 */
		u8		sv_mode;	/* Smart Volume: Normal, Loud, Night */
		bool		eq_on;
		s16		eq[11];		/* 0.1 dB: pre-gain, 31 Hz .. 16 kHz */
		u8		eq_preset;
		u8		spk;		/* index into spk_cfgs (fx.c) */
		/* speaker setup (Direct Mode off) */
		bool		bass_redirect;
		bool		hp_virt;	/* "Headphone Virtualization": DSP headphone mode (config 0) */
		u8		xover;		/* bass redirect crossover, Hz */
		s8		sub_gain;	/* dB */
		s8		spk_level[6];	/* dB: FL FR C LFE RL RR */
		u16		spk_dist[6];	/* cm of delay */
		bool		spk_stale;	/* a level or distance stored, not sent (fx_live_spk() false): the AE-7's next speaker block sends them */
		u8		hp_profile;	/* headphone profile (fx.c), 0 = off */
		u8		hp_loaded;	/* profile the DSP holds, 0 = none */
		unsigned int	hp_loaded_gen;	/* its custom slot's version then */
		bool		eq_dsp;		/* the EQ (0x09) last sent on; stays over a bring-up (a spare "off" at most) */
		bool		hp_on;		/* "use speaker EQ" (0x1f) last sent on */
		bool		hp_blocked;	/* an upload failed after the DSP's DMA was
						 * armed: no more until the next bring-up */
		bool		scout;
		bool		dead;		/* DSP stopped answering */
		unsigned int	fails;
		bool		saved_sv_on, saved_eq_on;	/* before Scout Mode */
		u8		saved_sv_level, saved_sv_mode;
		s16		saved_eq[11];
		struct snd_kcontrol *kc[48];
		unsigned int	nkc;
	} fx;
	struct creative_ae9_cv {		/* Voice Clarity / Voice Morphing, creative_ae9_dsp.c */
		bool		on;		/* "Voice Clarity": mic through the voice processor */
		bool		fx[3];		/* Acoustic Echo Cancellation, Noise Reduction, Smart Volume */
		unsigned int	voicefx;	/* Voice Morphing preset, 0 = Neutral (off) */
		unsigned int	miceq;		/* Mic EQ preset, 0 = Flat */
		bool		route_on;	/* mic route as last set: voice processor (16 kHz) */
		int		sent_voicefx;	/* last sent to the DSP, -1 = resend */
		int		sent_miceq;
		unsigned int	nr_level;	/* Noise Reduction strength 0..100 (the AE-7's slider; 0 = Low) */
		int		sent_nr;	/* the strength the DSP holds (the start-up table's 0), -1 = resend */
		bool		monitor;	/* "Mic Monitor": the DSP mixes the mic into the output */
		bool		mon_bound;	/* ADC 0x07 bound for the monitor, no recording */
		/* the monitor has been on since this DSP load: its off then also
		 * sends 0x37/0x23 = 1.0 (creative_ae9_mic_monitor_apply) */
		bool		mon_used;
	} cv;

	/* debugfs */
	struct dentry		*dbg_dir;

	/* Our own workqueue: the head-unit work sleeps (up to 600 ms on a
	 * knob hold), which doesn't belong on the shared system queue. */
	struct workqueue_struct	*wq;

	/* Delayed ACM head-unit re-init (MCU not ready at early boot) */
	struct delayed_work	acm_work;
	bool			acm_settled;

	/* Periodic head-unit heartbeat (keeps MCU/DAC alive) */
	struct delayed_work	hb_work;

	/* DSP DMA keepalive — fires every ~20ms during PCM playback.
	 * Sends the ChipIO/EXRAM verb sequence that drives the DSP DMA state
	 * machine (equivalent to the continuous CORB verb loop seen in Windows
	 * corb_during_play captures). Without it the DSP DMA freezes and
	 * 0x801c never increments. */
	atomic_t		dma_running;

	/* Deferred DSP standup (firmware + audio router + head unit), timed
	 * for ~20s so the DSP and head-unit MCU are ready.
	 */
	struct delayed_work	dsp_switch_work;	/* live switch to DSP mode */
	struct work_struct	pb_restart_work;	/* Direct Mode on: the playback to XRUN */
	struct delayed_work	hp_work;	/* headphone profile upload, debounced (fx.c) */
	struct delayed_work	spk_follow_work;	/* Speaker Config follows the stream, debounced */
	unsigned int		spk_follow_ch;	/* channels of the prepared playback */
	unsigned long		hp_last;	/* jiffies of the last profile upload */
	unsigned int		corb_timeouts;	/* verb timeouts so far (corb.c) */
	unsigned int		ring_unconfirmed;	/* command-ring steps not seen done (corb.c): logged, gone on */
	unsigned int		sd_reset_unconfirmed;	/* stream resets not confirmed (pcm.c creative_ae9_sd_reset()) */
	unsigned int		dsp_dma_unread;	/* DSP DMA status reads that failed (dsp.c, the firmware download) */
	unsigned int		fw_cleanup_failed;	/* port free / unbind after the firmware download failed (dsp.c) */
	u32			hung_verb;	/* the verb that made card_hung */
	unsigned int		hp_tries;	/* failed uploads in a row */
	unsigned int		hp_leaks;	/* DSP DMA channels we couldn't free (this bring-up) */
	bool			scp_fail_logged;	/* first failed DSP message logged (this bring-up) */
	/* the DSP halted itself after its boot handshake: no more DSP
	 * messages until the next bring-up (dsp.c, dsp_kick) */
	bool			dsp_halted;
	/* Windows' capture level block sent since this DSP load (Windows
	 * sends it once per stream setup, never per recording) */
	bool			cap_level_sent;
	/* jiffies: no DSP message before this (the voice processor was just
	 * routed in; Windows waits >= 975 ms, creative_ae9_cv_route) */
	unsigned long		scp_quiet_until;
	bool			dsp_switch_pending;
	bool			rt_ff_logged;	/* router 0xff line logged this bring-up */
	/* router slots our DSP-mode front/surround routes were moved to
	 * (ae9_rt_put: the usual slot held a recording route), switched off
	 * again when Direct Mode turns on and at shutdown */
	u8			rt_moved[6];
	u8			rt_moved_n;
	bool			rt_direct_swept;	/* Direct Mode: stale DSP -> DAC routes swept */
	int			dsp_done;
	unsigned int		scp_busy_words;	/* DSP words not sent: no room after 2 s */
	unsigned int		scp_full_words;	/* DSP words answered "command queue full" */
	unsigned int		scp_unsure_words;	/* DSP words whose status couldn't be read (twice) */
	unsigned int		scp_stray_replies;	/* DSP replies nobody waited for (scp_mutex) */
	unsigned int		unmute_resends;	/* DSP output unmutes resent: read back still muted (or the read failed) */
	unsigned int		unmute_stuck;	/* times it stayed muted after 10 unmutes */
	/* the DSP's six speaker volumes after a start-up (core.c, ae9_spkvol_fix()) */
	unsigned int		spkvol_fixed;	/* start-ups that found one off 0 dB (set back) */
	unsigned int		spkvol_unread;	/* start-ups that couldn't read them (set to 0 dB anyway) */
	u8			spkvol_last;	/* the channels found last time (bit 0 FL .. 5 RR) */
	unsigned int		rirb_late;	/* RIRB entries read again: RIRBWP was ahead of the entry in memory */
	unsigned int		rirb_late_max_us;	/* the longest wait for one */
	unsigned int		rirb_never;	/* entries that hadn't landed after RIRB_LATE_US */
	unsigned int		rirb_stray;	/* answers from the other codec, skipped */
	unsigned int		rirb_badwp;	/* RIRBWP read all-ones on a card still there */
	unsigned int		rirb_wlanded;	/* given-up slots that landed later (read and marked) */
	unsigned int		rirb_wanswer;	/* ...of which the answer to the verb in flight, used */
	unsigned int		rirb_wexpired;	/* watched slots that never landed (watch ended) */
	unsigned int		rirb_injected;	/* rirb_inject test give-ups (test build; else 0) */
	int			r51_sel;	/* router-chip param index the 8051 took last (0x717), -1 = none or lost */
	const void		*r51_owner;	/* task that sent that select (compared, never dereferenced) */
	unsigned int		r51_crossed;	/* values refused: another task's select came between */
	bool			r51_stuck;	/* its busy status never cleared: one status read per verb until it does */
	unsigned int		r51_refused;	/* router-chip param verbs refused busy and sent again */
	unsigned int		r51_lost;	/* ... still refused after the retries */
	unsigned int		r51_never_idle;	/* busy flag never cleared before a param verb */
	unsigned int		r51_waited;	/* param verbs that had to wait for the busy flag (sent blind,
						 * they could have been refused) */
	/* post-boot head-unit replay: frame count, frames without reply and
	 * the first ones (frame number from 1, the two bytes after the f0
	 * start byte), for debugfs */
	u16			hu_boot_frames;
	u16			hu_noreply_n;
	u16			hu_noreply_idx[8];
	u16			hu_noreply_head[8];
	/* the unsent rest of a cut SCP message (header + up to 16 data
	 * words): goes out before the next message (dsp.c, scp_send_words) */
	u32			scp_rest[17];
	unsigned int		scp_rest_n;
	int			pcm_started;  /* set after first PCM start — skips one-time ChipIO setup */
	int			relay_engaged; /* set after relay fires — skip on repeated prepares */

	/* DSP SCP messaging state */
	unsigned int		dsp_wait_scp;
	unsigned int		dsp_wait_scp_header;
	/* SCP replies announced by the DSP (unsolicited RIRB entries from
	 * codec 1) and how many of them we have read out */
	atomic_t		scp_unsol;
	unsigned int		hs_done;	/* boot handshake already run */
	unsigned int		pcm_start_sent;	/* pcm_windows start block sent since open */
	unsigned int		pcm_start_rate;	/* stream rate that block was sent for */
	u16			pcm_start_fmt;	/* and its stream format */
	bool			pcm_start_dsd;	/* and it was the native DSD start (pcm.c) */
	/*
	 * Native DSD64 (pcm.c, pcm_dsd; on by default): DSD on in the hardware
	 * (DAC 48/01 = 0xc3, GPIO pin 1 high, BAR2 I2S channels 2/3 fed by the
	 * playback stream), its stream running, DAC 48/07 bit 0 (mute) and
	 * BAR2 0x100/0x104 as they were before DSD came on, the lock for DSD
	 * on/off and the DAC mute after a trigger (process context)
	 */
	bool			dsd_active;
	bool			dsd_running;
	bool			dsd_dac_muted;
	u32			dsd_bar2_100, dsd_bar2_104;
	struct mutex		dsd_mutex;
	/* an output switch is running (core.c creative_ae9_hu_switch()): a
	 * DSD prepare waits for it on dsd_wq, so it starts on the new output */
	bool			dsd_switching;
	wait_queue_head_t	dsd_wq;
	struct delayed_work	dsd_mute_work;
	u32			dac_start_key;	/* rate row + output the DAC start commands
						 * were last sent for; 0 = unknown (any DAC
						 * command or a resume clears it) */
	u32			dac_out_key;	/* dac_start_win: the output the DAC's output
						 * group (48/1d, 0d, 11-14, 16-19) was last sent
						 * for; 0 = unknown (a write to one of those or
						 * an unknown DAC register, e.g. the power-down's
						 * 48/0e; board D0's DAC reset, a resume, the
						 * Direct Mode switch clear it) */
	u32			dac_rate_key;	/* dac_start_win: the rate row the DAC's input
						 * and sync (48/01, 0b, 0a) were last sent for;
						 * 0 = unknown (as dac_out_key) */
	u32			pb_i2s_clk;	/* the I2S clock descriptor the last playback
						 * start (or DSP mode, DSD64) set; 0 = unknown:
						 * after the load or a resume (the bring-up's own
						 * I2S set-up, 0x1f101, doesn't set it) */
	bool			spdif_tx_used;	/* the AE-9: the S/PDIF transmitter's words
						 * (0x18a020/24/28) written since the bring-up
						 * (44.1 kHz family, DSD64): the cold values back
						 * at power-down (seq_run.c; the AE-7 / AE-5:
						 * ae7.tx_used) */
	u32			spdif_clock_rate; /* the AE-9: the 44.1 kHz-family rate the
						 * S/PDIF transmitter and the DAC's data pin
						 * were last set up for; 0 = unknown (any I2S
						 * clock or pin write, a power-down or a resume
						 * clears it; seq_run.c ae9_pb_start_block()) */
	unsigned int		in05_ch;	/* DSP input stream 0x05 channels (DSP-mode bind), 0 = off */
	bool			dsp_primed;
	bool			dsp_active;	/* DSP mode routing is up */	/* a full start block ran since bring-up */
	unsigned int		pcm_bits;	/* 24 or 32, latched at open */
	unsigned int		scp_unsol_done;
	/* head unit (post_windows): volume as attenuation in 0.5 dB steps,
	 * mute, pending apply, heartbeat ticks, last reply per poll frame */
	unsigned int		hu_att;
	unsigned int		hu_mute;
	unsigned int		hu_dirty;
	unsigned int		hu_ticks;
	struct snd_kcontrol	*hu_vol_ctl;
	struct snd_kcontrol	*hu_mute_ctl;
	void			*corb_keep, *rirb_keep;	/* rings parked over suspend */
	dma_addr_t		corb_keep_dma, rirb_keep_dma;
	struct work_struct	resume_work;
	bool			suspended;
	bool			resuming;	/* bring-up from resume: fail fast */
	bool			hs_ok;		/* last boot handshake completed */
	unsigned int		dsp_soft_left;	/* DSP_INIT re-downloads still to come in
						 * this load: fail fast while > 0 */
	unsigned int		hu_output;	/* 0 speakers (RCA), 1 headphones */
	unsigned int		hu_att_out[2];	/* remembered volume per output */
	unsigned int		hu_name_until;	/* show "-SP-"/"-HP-" until this tick */
	char			hu_text[9];	/* debugfs "hutext": held display text */
	u8			hu_dbg_tx[48];	/* debugfs "huframe": frame(s) for the heartbeat to send, back to back */
	int			hu_dbg_len;	/* their total length, 0 = none pending */
	bool			hu_paused;	/* debugfs hupause: no head-unit poll */
	unsigned long		hu_pause_until;	/* (jiffies) and no GPIO 0x320 write */
	int			hu_phantom_req;	/* phantom power to send: 0/1, -1 = none */
	unsigned long		hu_phantom_hold; /* "on" requests ignored until (jiffies) */
	int			hu_switch_to;	/* pending output switch, -1 none */
	unsigned int		hu_att_for;	/* the output hu_att is the volume of: hu_output,
						 * or already the new one while a switch runs */
	bool			lo_virt;	/* "Line Out Virtualization": headphone mode on the line out */
	bool			lo_virt_phys;	/* the line out carries the headphone mode now */
	bool			hu_reroute;	/* pending: redo the headphone routing */
	unsigned int		hu_light;	/* knob light on */
	int			hu_light_sent;	/* knob light as last sent, -1 unknown */
	int			hu_sbx_led;	/* SBX LED as last sent, -1 unknown */
	bool			hu_sbx_press;	/* SBX button press to act on */
	bool			hu_display;	/* display on (SBX 5 s hold toggles) */
	int			hu_display_to;	/* pending display on/off, -1 none */
	struct snd_kcontrol	*hu_disp_ctl;
	struct snd_kcontrol	*answer_ctl;	/* "Card Answering" */
	struct snd_kcontrol	*health_ctl;	/* "Driver Health" */
	int			rt_free_true;	/* router slots in no router-chip list; -1 = not measured */
	unsigned long		rt_free_at;	/* jiffies of that measurement */
	bool			hu_st07_valid;
	u8			hu_st07;	/* 83 01 07 reply byte, logged on change */
	struct snd_kcontrol	*hu_out_ctl;
	unsigned int		hu_btn_down;
	unsigned long		hu_btn_since;
	unsigned long		hu_btn_seen;	/* last press seen by the fast poll */
	bool			hu_mute_logged;	/* mute state last logged */
	bool			hu_bit7_stuck;	/* 83 02 bit 7 stuck at held: use b1 reports */
	/* 83 01 02 status byte without bit 7 (knob button), for the plug
	 * log. Logged only; output switching stays manual. */
	bool			hu_status_valid;
	bool			hu_ae9_hold;	/* "AE-9" on the display: no text until */
	unsigned long		hu_ae9_until;	/* (jiffies), as Windows' AE-9 hold */
	bool			hu_unattached;	/* 0x2000 marker read 0xaaaaaaaa */
	bool			hu_quiet;	/* went quiet: status untrusted until a marker answers */
	unsigned int		hu_dark_polls;	/* polls in a row with most frames unanswered (log once) */
	unsigned int		hu_reattach_try; /* setup resends in a row */
	unsigned int		hu_reattaches;	/* setup resends since load */
	/* every head-unit frame since load (creative_ae9_hu_frame_note());
	 * debugfs state shows them */
	u64			hu_frames;
	unsigned int		hu_misses[4];	/* by why: AE9_HU_MISS_* */
	struct {
		unsigned long	at;		/* jiffies, 0 = empty */
		u8		cmd, why;
		u32		a, b;		/* creative_spi_frame_win()'s packing */
	}			hu_miss_ring[16];
	unsigned int		hu_miss_pos;
	/* status bit 6 (headphone amp) against our jack frame: since when it
	 * has disagreed (jiffies, 0 = agrees) and the full poll then (hu_ticks),
	 * the full poll after the last marker check that read attached, a
	 * resend due, resends in a row without it agreeing again (0.12.13) */
	unsigned long		hu_amp_since;
	unsigned int		hu_amp_tick;
	unsigned int		hu_att_tick;
	bool			hu_amp_fix;
	unsigned int		hu_amp_try;
	u8			hu_status;
	struct snd_kcontrol	*hu_plug_ctl[3];	/* phones, mic, phantom (read-only) */
	/* opt-in auto switch on the 3.5 mm headphone plug: a plug change waits
	 * until it has held still, then switches once */
	bool			hu_auto_hp;
	bool			hu_plug_pending;
	unsigned long		hu_plug_at;
	struct snd_kcontrol	*hu_auto_ctl;
	bool			overlay_sent;	/* overlay transfer ran this bring-up */
	unsigned long		hu_next_full;
	/*
	 * The DACs' I2C bus (0.12.16; dsp.c ca0113_status(), under
	 * ca0113_mutex; debugfs state). BAR2 0x800 is a Synopsys DW_apb_i2c
	 * (0x8fc = 0x44570140, v1.10a); the three status reads after each DAC
	 * command are its read-to-clear registers, and 0x854 (CLR_TX_ABRT)
	 * bit 0 = the transfer was aborted: on the AE-9 an I2C NACK (Windows'
	 * 10186 cold-boot commands: 1 exactly on the 75 sent while GPIO pin 0,
	 * the DACs' reset, was low). Counters only; nothing here touches the
	 * card.
	 */
	struct ae9_dac_i2c {
		u32		cmds[4], nack[4]; /* [0] 0x48, [1] 0x49, [2] 0x30 (AE-7), [3] other */
		u32		late;		/* write commands NACKed after the bring-up (dsp_done): 0 when healthy */
		u32		retried, recovered; /* NACKed writes sent again, and got through then */
		u32		unfinished;	/* 0x860 bit 0 clear: no STOP yet at the status read */
		u32		gone;		/* status read all-ones: card off the bus, not a NACK */
		u32		read_bad;	/* register reads NACKed in either phase */
		bool		expect;		/* AE-7 pre-clock window: count, no retry, no warning */
		bool		abrt_src;	/* debugfs "dacabrt 1": also read 0x880 (TX_ABRT_SOURCE) */
		bool		d07_bad;	/* last 48/07 write not acknowledged: dac48_07 unsure */
		bool		last_rd;	/* the last NACK was a read (no value) */
		u8		last_grp, last_reg, last_val;
		u32		last_src;	/* its 0x880, with abrt_src */
		unsigned long	last_at;	/* jiffies | 1 of the last NACK, 0 = none yet */
	} dac_i2c;
	/* a DAC command of the last switch to DSD not acknowledged (pcm.c,
	 * under dsd_mutex): the DAC stays muted, warned once per start */
	bool			dsd_dac_bad, dsd_dac_warned;
	/* volume lists not acknowledged in a row (core.c): the heartbeat
	 * sends the volume again up to HU_VOL_RESENDS times */
	unsigned int		hu_vol_fails;
	/* the DMA FIFOs of main playback (SD4) and optical out (SD6), pcm.c
	 * (last, so no field above moves) */
	struct ae9_fifo		pb_fifo, opt_fifo;
	/* the card's BAR2 ID registers at the last bring-up (core.c
	 * ae9_bar2_alive(): 0x8fc, 0xcfc, 0x4; last, so no field above moves) */
	u32			bar2_id[3];
	/* the board (creative_ae9_board.h): last, so no field above moves */
	const struct ae9_board	*board;
	struct ae7_state	ae7;
	/* the router chip's queue-depth reads that failed (core.c
	 * ae9_8051_wait_idle_q(): gone on as if idle), and whether the last
	 * one did (only the first of a run is logged); last, so no field
	 * above moves */
	unsigned int		r51_q_unread;
	bool			r51_q_failing;
	/*
	 * Two cards (0.14.1; last, so no field above moves). The DSP reply
	 * reads (dsp.c; scp_mutex, or the bring-up): the last post-read and
	 * status answers (for the logs) and the queue's word count after the
	 * last reply header (a GET reads out what is queued after its
	 * reply). Module-wide until 0.14.1, so another card's reply could set
	 * how many words a GET drained.
	 */
	unsigned int		scp_last_pr, scp_last_st, scp_last_cnt;
	/* debugfs cmd's result, for a read of the file (core.c; the
	 * module's one buffer until 0.14.1) */
	char			dbg_result[512];
	/*
	 * The front DAC's 48/1d for the head unit's output (0.14.1; dsp.c,
	 * under ca0113_mutex): 0x40 the card's RCA out plays (speakers, and
	 * headphones with Line Out Virtualization), 0x80 it is muted (bit 7,
	 * GPIO2: the headphone jack); 48/19 goes with it (1 with 0x80). The
	 * output switch and the jack select set it right before they send it
	 * (creative_dsp_ca0113_out()); a playback start's DAC list takes both
	 * from it (creative_dsp_ca0113_list_out()). 0x40 at every AE-9
	 * bring-up (it ends on speakers), 0 on the AE-7 (nothing taken).
	 * dac_1d_bad: the last of these 48/1d writes (the switch's, the jack
	 * select's, a start's, a resend's) not acknowledged, even sent once
	 * more (dsp.c); the heartbeat sends it again, HU_RCA_RESENDS times
	 * (dac_1d_tries; core.c creative_ae9_hu_rca_resend()), as it does
	 * once when "Head Unit Output" is set to the output already playing
	 * (dac_1d_ask, under chip->lock). Counted for debugfs state: such
	 * writes refused, heartbeat resends, resends asked for that way.
	 * Last, so no field above moves.
	 */
	u8			dac_1d;
	bool			dac_1d_bad;
	bool			dac_1d_ask;
	unsigned int		dac_1d_tries;
	u32			dac_1d_failed;
	u32			dac_1d_resent;
	u32			dac_1d_asked;
	/*
	 * The last start-up tail's waits for the router chip's DSP queue
	 * before each first level (seq.c, tl_r51_dspq_wait(); issue #5): the
	 * levels that waited, the longest wait, the levels sent after 20 ms
	 * without the queue drained, the waits whose reads failed. Set by the
	 * AE-9's tail only. Last, so no field above moves.
	 */
	unsigned int		r51_tq_waited;
	unsigned int		r51_tq_max_us;
	unsigned int		r51_tq_late;
	unsigned int		r51_tq_err;
#ifdef AE9_TEST
	/*
	 * debugfs readahead's DMA position buffer (pcm.c): one page, made on
	 * the first read and kept until the driver lets go of the card (dmam:
	 * freed after remove()'s pci_clear_master()), so once a read has set
	 * the controller's position address it never points at freed memory
	 * or 0. ra_slot: the 256-byte part of it the last read used. Last, so
	 * no field above moves.
	 */
	__le32			*ra_posbuf;
	dma_addr_t		ra_posbuf_dma;
	unsigned int		ra_slot;
#endif
};

/*
 * Has the card dropped off the bus? An ASMedia-bridge AE-9 (bugzilla
 * 219552 #81) vanishes during bring-up: every register and even config
 * space then read all-ones, and waiting on them spun the CPU until the
 * machine froze. Checked where a timeout or an all-ones read suggests it;
 * once set, every command path returns -ENODEV straight away.
 */
void creative_ae9_dead_notify(struct creative_chip *chip);
void creative_ae9_dma_dump(struct creative_chip *chip, const char *why);
void creative_ae9_dma_quiesce(struct creative_chip *chip);
void creative_ae9_sense_stop(struct creative_chip *chip);
unsigned int creative_ae9_dma_stop_all(struct creative_chip *chip);
unsigned int creative_ae9_sd_stop_running(struct creative_chip *chip, const char *why);
void creative_ae9_spdif_out_refresh(struct creative_chip *chip);
int creative_ae9_spdif_out_check_unbound(struct creative_chip *chip);
void creative_ae9_dead_work(struct work_struct *w);
void creative_ae9_health_notify(struct creative_chip *chip);
void creative_ae9_r51_reset(struct creative_chip *chip);

/* For control writes: the card dropped off the bus or stopped answering
 * (corb.c): nothing can be applied, say so (-ENODEV) instead of storing
 * a setting that never reaches it. */
static inline bool creative_ae9_dead(const struct creative_chip *chip)
{
	return chip->card_gone || chip->card_hung;
}

static inline bool creative_ae9_gone(struct creative_chip *chip, const char *where)
{
	u16 vid = 0;

	if (chip->card_gone || chip->card_hung)
		return true;
	if (readl(chip->hda_regs + 0x08) != 0xffffffff)	/* GCTL */
		return false;
	pci_read_config_word(chip->pci, PCI_VENDOR_ID, &vid);
	if (vid != 0xffff)
		return false;
	chip->card_gone = true;
	creative_ae9_dead_notify(chip);
	dev_err(chip->dev, "card dropped off the bus (%s): registers and config space read all-ones; stopping\n",
		where);
	return true;
}

/*
 * The ASMedia ASM1083 (rev 03) bridge reads ahead past the end of the
 * buffer the card is reading; through the IOMMU that read lands on an
 * unmapped page and faults (bugzilla 219552). Every DMA buffer gets
 * chip->dma_pad spare bytes after its end so the read-ahead stays mapped.
 */
static inline size_t ae9_dma_size(struct creative_chip *chip, size_t n)
{
	return n + chip->dma_pad;
}

/* ------------------------------------------------------------------ */
/* Function declarations						  */
/* ------------------------------------------------------------------ */

/* creative_ae9_corb.c */
int creative_ae9_corb_init(struct creative_chip *chip);
void creative_ae9_corb_free(struct creative_chip *chip);
int  creative_ae9_corb_send_verb(struct creative_chip *chip, u32 verb);
int creative_ae9_corb_send_verb_sync(struct creative_chip *chip,
				     u32 verb, u32 *resp);
/* debugfs: a router-chip value may follow a select sent by another process */
int creative_ae9_corb_send_verb_dbg(struct creative_chip *chip,
				    u32 verb, u32 *resp);

/* creative_ae9_i2c.c */
int creative_i2c_dsp_init(struct creative_chip *chip);
int creative_spi_frame_win(struct creative_chip *chip, const u8 *tx,
			   int tx_len, u8 *resp, int resp_len);
void creative_uart_wait_idle(struct creative_chip *chip, bool rx_ok);
/* why a head-unit frame went unanswered (creative_spi_frame_win) */
#define AE9_HU_MISS_TXFULL	0	/* transmit FIFO stayed full: dropped */
#define AE9_HU_MISS_NONE	1	/* no reply byte in 20 ms */
#define AE9_HU_MISS_NOF0	2	/* bytes, but none was f0 */
#define AE9_HU_MISS_SHORT	3	/* f0, but no f7 at its length */
void creative_ae9_hu_frame_note(struct creative_chip *chip, int ret, u8 cmd, u8 why,
				u32 a, u32 b);
int creative_i2c_raw_tx(struct creative_chip *chip, u8 reg,
			const u8 *data, u8 len);

/* creative_ae9_pcm.c */
int creative_ae9_pcm_init(struct creative_chip *chip);
/* a stream descriptor into reset and out again, confirmed (dsp.c's
 * transfer streams too) */
int creative_ae9_sd_reset(struct creative_chip *chip, unsigned int base, u32 in, u32 out,
			  unsigned int in_us, unsigned int out_us, const char *why);
/* native DSD64 (pcm_dsd): stop a DSD stream and take DSD down (Direct Mode
 * off, output switch, suspend, unload); the DAC mute after a trigger */
void creative_ae9_dsd_abort(struct creative_chip *chip, const char *why);
void creative_ae9_dsd_mute_work(struct work_struct *w);
/* the playback DMA FIFOs: debugfs state's line, debugfs "readahead" */
struct seq_file;
void creative_ae9_pcm_fifo_show(struct seq_file *m, struct creative_chip *chip);
void creative_ae9_pcm_debugfs(struct creative_chip *chip);

/* creative_ae9_core.c */
/* IRQ handler is static in core.c — not exported */
int creative_ae9_icw_send_verb(struct creative_chip *chip, u32 verb, u32 *resp);
u32 creative_ae9_verb(unsigned int cad, unsigned int nid,
		      unsigned int verb_id, unsigned int payload);
int creative_ae9_hw_reset(struct creative_chip *chip);

/*
 * The start-up tail (creative_ae9_seq.c, creative_ae9_tail()): what it sent,
 * for the summary line, and the DSP messages that failed or were skipped,
 * for creative_ae9_tail_resend()
 */
#define AE9_TAIL_RETRY_MAX	64

struct ae9_tail_msg {
	u32 hdr, val;
};

struct ae9_tail {
	unsigned int msgs, msg_err, msg_skipped, msg_dropped, verbs, verb_err;
	unsigned int consec_err;		/* DSP messages failed in a row */
	unsigned int nretry;
	struct ae9_tail_msg *retry;		/* AE9_TAIL_RETRY_MAX, or NULL: none kept */
};

/* a head-unit frame: f0 <command> <length> <length bytes> f7 (i2c.c; creative_ae9_seq_run.c) */
struct ae9_hu_frame {
	u8 len;
	u8 d[13];
};

/* creative_ae9_seq.c, creative_ae9_seq_run.c: Windows' command sequences, as code */
int creative_ae9_cold_verb(struct creative_chip *chip, u32 verb, u32 *resp);
#define AE9_RAMP_N	7	/* analog ramp status bytes (ae9_ramp_xram) */
extern const u16 ae9_ramp_xram[];	/* sized by its initializer, checked in seq.c */
bool ae9_ramp_failed(const int ramp[AE9_RAMP_N]);
bool creative_ae9_recovery_pass(struct creative_chip *chip, int ramp[AE9_RAMP_N]);
void creative_ae9_predownload(struct creative_chip *chip);
void creative_ae9_dl_prefix(struct creative_chip *chip);
void creative_ae9_cap_start(struct creative_chip *chip, bool route_vc);
void creative_ae9_capture_seq(struct creative_chip *chip, bool start);
void creative_ae9_playback_seq(struct creative_chip *chip, bool start,
			       unsigned int rate, u16 format);
void creative_ae9_dsp_route_on(struct creative_chip *chip, bool release18);
void creative_ae9_dsp_route_off(struct creative_chip *chip);
void creative_ae9_stream_release(struct creative_chip *chip, u8 sid);
void creative_ae9_dsp_in_channels(struct creative_chip *chip, u16 format);
void creative_ae9_dsp_bind(struct creative_chip *chip, u16 format);
void creative_ae9_dsp_unbind(struct creative_chip *chip);
void creative_ae9_dsp_rebind(struct creative_chip *chip, u16 format);
void creative_ae9_out_switch(struct creative_chip *chip, bool hp, bool lo_virt);
void creative_ae9_out_jack(struct creative_chip *chip, bool lo);
void creative_ae9_power_down(struct creative_chip *chip, bool cold);
void creative_ae9_post_dsp_setup(struct creative_chip *chip);
#define AE9_HU_POLL_FRAMES	15	/* Windows' head-unit poll: creative_ae9_hu_poll[] */
/* sized by its initializer, checked in seq_run.c */
extern const struct ae9_hu_frame *const creative_ae9_hu_poll[];
int creative_ae9_hu_setup_again(struct creative_chip *chip, bool light, bool jack_on,
				bool display);
void creative_ae9_bar2_init_windows(struct creative_chip *chip);
void creative_ae9_tail(struct creative_chip *chip, struct ae9_tail *t);
void creative_ae9_tail_resend(struct creative_chip *chip, struct ae9_tail *t);
void creative_ae9_gpio_set(struct creative_chip *chip, u8 pin, bool on);
void creative_ae9_dsd_start_block(struct creative_chip *chip, u16 format, bool hp);
void creative_ae9_dsd_rearm_block(struct creative_chip *chip);
void creative_ae9_dsd_asi_block(struct creative_chip *chip);
void creative_ae9_dsd_stop_block(struct creative_chip *chip);

/* creative_ae9_dsp.c */
int creative_dsp_chipio_write(struct creative_chip *chip,
			      unsigned int addx, unsigned int data);
int creative_dsp_chipio_read(struct creative_chip *chip,
			     unsigned int addx, unsigned int *data);
int creative_dsp_prepare(struct creative_chip *chip);
int creative_dsp_load_firmware(struct creative_chip *chip);
bool creative_dsp_fw_present(struct device *dev);
void creative_ae9_vlog(struct creative_chip *chip, u32 val, u32 ex, bool is_resp);
u16 creative_ae9_stream_format(unsigned int channels, unsigned int bits,
				unsigned int rate);
void creative_ae9_cap_irq(struct creative_chip *chip);
void creative_ae9_xcap_irq(struct creative_chip *chip, unsigned int i);
void creative_ae9_opt_irq(struct creative_chip *chip);
int creative_dsp_out_mute_get(struct creative_chip *chip, u32 *val);
/*
 * A DSP message: 0 = taken, < 0 = not (or the card is gone), > 0
 * (AE9_SCP_UNSURE, SETs only) = sent, but a word's status read failed twice:
 * whether the DSP took it is unknown. A GET's reply settles it (0 or < 0).
 */
#define AE9_SCP_UNSURE	1
int creative_dsp_scp_send(struct creative_chip *chip, u32 hdr,
			  const u32 *data, unsigned int count);
void creative_dsp_chipio_addr_invalidate(void);
int creative_dsp_boot_handshake(struct creative_chip *chip);

/*
 * debug=0 (default): startup, user actions and problems only. debug=1:
 * also the routine per-stream/per-step detail (command blocks, router,
 * volume steps). debug=2: plus the raw head-unit button state. Writable
 * at runtime: /sys/module/snd_hda_codec_creative_ae9/parameters/debug
 */
extern unsigned int ae9_debug;
extern unsigned int ae9_surround;	/* 5.1 (default on) */
#define ae9_dbg(chip, fmt, ...) do {					\
		if (ae9_debug)						\
			dev_info((chip)->dev, fmt, ##__VA_ARGS__);	\
	} while (0)
void creative_ae9_mic_level_apply(struct creative_chip *chip);
int creative_dsp_hpeq_upload(struct creative_chip *chip, const char *name);
u32 creative_ae9_streams_running(struct creative_chip *chip);
void creative_ae9_corb_scan_unsol(struct creative_chip *chip);
int creative_dsp_scp_probe(struct creative_chip *chip, unsigned int mid,
			   unsigned int req, unsigned int count, unsigned int wait_us);
void creative_ae9_fx_init(struct creative_chip *chip);
int creative_ae9_fx_controls_add(struct creative_chip *chip);
void creative_ae9_fx_remove(struct creative_chip *chip);
void creative_ae9_cv_apply(struct creative_chip *chip);
void creative_ae9_cv_route(struct creative_chip *chip, bool on);
void creative_ae9_cv_down(struct creative_chip *chip);
int creative_ae9_cv_controls_add(struct creative_chip *chip);
void creative_ae9_mic_monitor_apply(struct creative_chip *chip);
int creative_ae9_cv_mic_mode(struct creative_chip *chip);
/* Windows routes the voice processor in only while an effect is on; the
 * Voice Clarity master alone is UI-only (cap4: master on, nothing on ->
 * conns 96 kHz, no route). Never with the AE-5's Line-In picked
 * (ae9_ae5_line(): the mic's converter records the line, stereo) */
#define CREATIVE_CAP_STREAM_TAG	1	/* mic capture stream tag (ADC 0x07 bind) */
#define CREATIVE_PCM_STREAM_TAG	1	/* playback stream tag (converter 0x02 bind) */
#define AE9_CV_WANT(c)	((c)->cv.on && ((c)->cv.fx[0] || (c)->cv.fx[1] || \
			 (c)->cv.fx[2] || (c)->cv.miceq || (c)->cv.voicefx) && \
			 !ae9_ae5_line(c))
void creative_ae9_fx_restore(struct creative_chip *chip);
void creative_ae9_fx_defer(struct creative_chip *chip);
void creative_ae9_fx_dsp_reset(struct creative_chip *chip);
void creative_ae9_fx_sbx_toggle(struct creative_chip *chip);
void creative_ae9_fx_output_changed(struct creative_chip *chip);
void creative_ae9_fx_unmute(struct creative_chip *chip);
void creative_ae9_hu_reroute_request(struct creative_chip *chip);
void creative_ae9_fx_hp_work(struct work_struct *w);
void creative_ae9_fx_spk_follow(struct creative_chip *chip, unsigned int channels);
void creative_ae9_fx_spk_follow_work(struct work_struct *w);
void creative_ae9_dsp_switch_kick(struct creative_chip *chip);
/*
 * The rates a stream can play through the DSP: 48 and 96 kHz (pcm_open
 * offers only these with Direct Mode off). A stream at another rate (44.1,
 * 88.2, 192 or 384 kHz, or native DSD), opened in Direct Mode, stays direct
 * when Direct Mode goes off, and DSP mode waits for the next stream.
 */
static inline bool creative_ae9_dsp_rate(unsigned int rate)
{
	return rate == 48000 || rate == 96000;
}
void creative_ae9_dsp_mode(struct creative_chip *chip, bool dsp);
void creative_ae9_dsp_mode_start(struct creative_chip *chip, u16 format);
void creative_ae9_rt_direct_walk(struct creative_chip *chip, unsigned int nslots, bool six);
void creative_ae9_rt_dsp_dac_off_all(struct creative_chip *chip, const char *why);
int creative_ae9_streams_drain(struct creative_chip *chip, const char *why);
void creative_ae9_hu_ae9_hold(struct creative_chip *chip);
/* the audio router (ChipIO 0x190000..): 1 here applies the table after route changes */
#define AE9_RT_APPLY		0x19042c
int creative_dsp_ca0113_list(struct creative_chip *chip, const u8 (*cmds)[3],
			     size_t n, const char *what);
int creative_dsp_ca0113_list_quiet(struct creative_chip *chip,
				   const u8 (*cmds)[3], size_t n);
int creative_dsp_ca0113_list_rmw07(struct creative_chip *chip, const u8 (*cmds)[3],
				   size_t n, u8 keep07, const char *what);
int creative_dsp_ca0113_out(struct creative_chip *chip, u8 val);
int creative_dsp_ca0113_list_out(struct creative_chip *chip, const u8 (*cmds)[3],
				 size_t n, const char *what);
int creative_dsp_ca0113_read_checked(struct creative_chip *chip, u8 group, u8 reg, u32 raw[2]);

/* ------------------------------------------------------------------ */
/* MMIO accessor helpers (with mandated memory barriers)		  */
/* ------------------------------------------------------------------ */

/*
 * posted_flush: follow every MMIO write with a read, as Windows' driver
 * does (every write is followed by a read of the same register). An
 * ASMedia ASM1083 bridge wedges after a burst of ~14-18 back-to-back
 * posted writes with no read in between (DarkNikGr's sb-ae9 investigation,
 * 2026-09-03: one read between the bursts cured it). wmb() alone doesn't
 * flush anything on PCIe. BAR0 (HDA) writes read the same register back;
 * BAR2 writes read the card's ID register (0x4) instead, because reading
 * back the head-unit UART data register (0xc00) would lose a byte.
 * One switch for the module, set at probe and never cleared: on once any
 * card bound wants it (core.c ae9_posted_flush_pick(); two cards).
 */
extern bool ae9_posted_flush;

static inline void creative_hda_writel(struct creative_chip *chip,
				       unsigned int reg, u32 val)
{
	writel(val, chip->hda_regs + reg);
	if (ae9_posted_flush)
		(void)readl(chip->hda_regs + reg);
	wmb(); /* docs/history/Creative.md §2.2: barrier after every write */
}

static inline u32 creative_hda_readl(struct creative_chip *chip,
				     unsigned int reg)
{
	u32 val = readl(chip->hda_regs + reg);
	rmb(); /* barrier after read for status polling */
	return val;
}

static inline void creative_ext_writel(struct creative_chip *chip,
				       unsigned int reg, u32 val)
{
	writel(val, chip->ext_regs + reg);
	if (ae9_posted_flush)
		(void)readl(chip->ext_regs + 0x4);
	wmb(); /* docs/history/Creative.md §2.2: barrier after every write */
}

static inline u32 creative_ext_readl(struct creative_chip *chip,
				     unsigned int reg)
{
	u32 val = readl(chip->ext_regs + reg);
	rmb(); /* barrier after read for status polling */
	return val;
}

static inline void creative_ext_writeb(struct creative_chip *chip,
				       unsigned int reg, u8 val)
{
	writeb(val, chip->ext_regs + reg);
	if (ae9_posted_flush)
		(void)readl(chip->ext_regs + 0x4);
	wmb();
}

static inline u16 creative_ext_readw(struct creative_chip *chip,
				     unsigned int reg)
{
	u16 val = readw(chip->ext_regs + reg);
	rmb();
	return val;
}

static inline void creative_ext_writew(struct creative_chip *chip,
				       unsigned int reg, u16 val)
{
	writew(val, chip->ext_regs + reg);
	if (ae9_posted_flush)
		(void)readl(chip->ext_regs + 0x4);
	wmb();
}

static inline void creative_hda_writeb(struct creative_chip *chip,
				       unsigned int reg, u8 val)
{
	writeb(val, chip->hda_regs + reg);
	if (ae9_posted_flush)
		(void)readb(chip->hda_regs + reg);
	wmb();
}

static inline u8 creative_hda_readb(struct creative_chip *chip,
				    unsigned int reg)
{
	u8 val = readb(chip->hda_regs + reg);
	rmb();
	return val;
}

static inline void creative_hda_writew(struct creative_chip *chip,
				       unsigned int reg, u16 val)
{
	writew(val, chip->hda_regs + reg);
	if (ae9_posted_flush)
		(void)readw(chip->hda_regs + reg);
	wmb();
}

static inline u16 creative_hda_readw(struct creative_chip *chip,
				     unsigned int reg)
{
	u16 val = readw(chip->hda_regs + reg);
	rmb();
	return val;
}

/*
 * posted_flush for the driver's raw writel/writew/writeb calls (BAR0 stream
 * and ring registers, BAR2 0x304): the same register read back after the
 * write. Defined after the wrappers above, so they keep the plain writes.
 */
static inline void ae9_writel_flush(u32 v, void __iomem *a)
{
	writel(v, a);
	if (ae9_posted_flush)
		(void)readl(a);
}

static inline void ae9_writew_flush(u16 v, void __iomem *a)
{
	writew(v, a);
	if (ae9_posted_flush)
		(void)readw(a);
}

static inline void ae9_writeb_flush(u8 v, void __iomem *a)
{
	writeb(v, a);
	if (ae9_posted_flush)
		(void)readb(a);
}

#undef writel
#undef writew
#undef writeb
#define writel(v, a)	ae9_writel_flush(v, a)
#define writew(v, a)	ae9_writew_flush(v, a)
#define writeb(v, a)	ae9_writeb_flush(v, a)

#endif /* __CREATIVE_AE9_H */
