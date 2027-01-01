/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 3xHelix */
/*
 * Creative Sound Blaster AE-9 driver: the board layer (since 0.13.0 in
 * every build). chip->board is the card's board: the AE-9, the AE-7
 * (experimental, only with the option ae7=1; creative_ae7_core.c), or the
 * AE-5 / AE-5 Plus (experimental, only with the option ae5=1: the AE-7's
 * code with the AE-5's constants, board->ae5; creative_ae7_core.c).
 *
 * The AE-7's sequences are in creative_ae7_*.c, #included at the end of
 * the AE-9 file whose senders they use (seq.c, seq_run.c, pcm.c, fx.c,
 * core.c), so no AE-9 function becomes non-static. The AE-9 board has no
 * ops and every capability: on an AE-9 every hook falls through to the
 * AE-9 code (docs/dev/AE7.md has the per-function compare with 0.12.17).
 */
#ifndef __CREATIVE_AE9_BOARD_H
#define __CREATIVE_AE9_BOARD_H

/* What a board has (ae9_has()): each gates AE-9 code an AE-7 must not reach */
#define AE9_CAP_HEAD_UNIT	BIT(0)	/* the head unit on BAR2's UART, its controls and polls */
#define AE9_CAP_CODEC2		BIT(1)	/* codec 2 (optical in/out, the head unit's rear RCA in) */
#define AE9_CAP_AE9_DIAG	BIT(2)	/* the AE-9's own start-up reads (0x800000, 0x801c) */
#define AE9_CAP_INPUTS		BIT(3)	/* recording: mic, What U Hear, their controls */
#define AE9_CAP_SBX		BIT(4)	/* SBX and its controls (CrystalVoice: AE9_CAP_CV) */
#define AE9_CAP_ES9038		BIT(5)	/* the ES9038Q2M's filters (DAC Filter, 7 items) */
/* stubs for the AE-7's later phases (docs/dev/AE7.md): nothing checks them yet */
#define AE9_CAP_DIRECT		BIT(6)	/* Direct Mode and its rates */
/* native DSD64 (pcm_dsd); the AE-7's open checks it, with ae7_dsd (creative_ae7_pcm.c) */
#define AE9_CAP_DSD		BIT(7)
#define AE9_CAP_OPTICAL		BIT(8)	/* optical out */
#define AE9_CAP_SURROUND	BIT(9)	/* 5.1: the Rear and C/Sub outputs */
/* kit 10: AE9_CAP_SBX alone no longer brings CrystalVoice */
#define AE9_CAP_CV		BIT(10)	/* CrystalVoice (Voice Clarity, Voice Morphing, Mic EQ), its controls */
#define AE9_CAP_SPK_SETUP	BIT(11)	/* Bass Redirect and the speakers' levels / distances */
/* the AE-9's mic amp (the AE-5's too: pin 0x12's input amp caps 0x00270300) */
#define AE9_CAP_AE9_MIC		BIT(12)	/* Mic Gain's +30 dB step (mic_boost_30) */
/* kit 11: CrystalVoice on the AE-7 without the AE-9's DSP mic monitor (0x80/0x0d, uncaptured there);
 * the AE-5's since 2026-12-20 (the same DSP image and mic ADC 0x07; creative_ae9_mic_monitor_apply()),
 * the AE-7's since 0.15 (card-tested on the AE-5 Plus, 2026-12-20) */
#define AE9_CAP_MIC_MON		BIT(13)	/* the mic monitor (DSP 0x80/0x0d), its controls */
/* 0.13.0: Headphone Virtualization off on the headphones (the AE-9's speaker
 * block there); without it the switch stays on (the AE-7: Windows' headphone
 * block only, fx.c hp_virt_put()) */
#define AE9_CAP_HP_VIRT_OFF	BIT(14)
/*
 * the EQ without SBX: in the path with Direct Mode off, SBX on or off (the
 * AE-9's DSP, measured 2026-11-30; the AE-7's 2026-12-02, s3boun3t, ASMedia)
 */
#define AE9_CAP_EQ_ALONE	BIT(15)
#define AE9_CAP_ALL		(AE9_CAP_HEAD_UNIT | AE9_CAP_CODEC2 | AE9_CAP_AE9_DIAG | \
				 AE9_CAP_INPUTS | AE9_CAP_SBX | AE9_CAP_ES9038 | \
				 AE9_CAP_DIRECT | AE9_CAP_DSD | AE9_CAP_OPTICAL | AE9_CAP_SURROUND | \
				 AE9_CAP_CV | AE9_CAP_SPK_SETUP | AE9_CAP_AE9_MIC | AE9_CAP_MIC_MON | \
				 AE9_CAP_HP_VIRT_OFF | AE9_CAP_EQ_ALONE)
/*
 * The AE-7 board's (ae9_board_ae7; tools/tablesc's glue the same): SBX and
 * recording / What U Hear (kit 10), CrystalVoice (kit 11), the speaker
 * setup and optical out (kit 12, W7: the AE-9's messages; optical on codec
 * 1), the EQ with SBX off (s3boun3t, 2026-12-02), native DSD64 in Direct
 * Mode (the AE-9's I2S-wrapper path with the AE-7's DAC and switch chip:
 * creative_ae7_dsd_start()); the DSP's mic monitor (AE9_CAP_MIC_MON, 0.15:
 * the AE-5's, the same DSP image and mic ADC 0x07; Windows' AE-7 start-up
 * sends 0x80/0x0d = 0 as the AE-9's and AE-5's, W3 seq 5094 / W5 seq 4914,
 * and Sound Blaster Command has no switch for it, W5 §3); not the rest
 */
#define AE7_BOARD_CAPS		(AE9_CAP_SBX | AE9_CAP_INPUTS | AE9_CAP_CV | AE9_CAP_SPK_SETUP | \
				 AE9_CAP_OPTICAL | AE9_CAP_EQ_ALONE | AE9_CAP_DSD | AE9_CAP_MIC_MON)
/*
 * The AE-5's (ae9_board_ae5, ae9_board_ae5_plus; the AE-5
 * Windows capture 2026-12-16): what the AE-7's code gives it as it is on
 * the output side (SBX and the DSP's output block, which DSP mode's gate
 * waits for; the speaker setup; the EQ with SBX off) and recording from
 * the rear Mic In / Line In jack (pin 0x12 -> ADC 0x07 with 30/28 = 0, the
 * AE-7's microphone path, captured the same), What U Hear and
 * CrystalVoice; optical out (the AE-7's device 4 and mirror on converter
 * 0x05 -> pin 0x0c, codec 1: Windows' AE-5 start-up sets it up the same,
 * the S/PDIF words and SPDIF1_SOURCE 0, and the in-tree driver played
 * Dolby Digital on it, 2026-12-13). Direct Mode is the board ops' (the
 * AE-7's six rates: 48-384 kHz on I2S, 44.1 / 88.2 kHz through the S/PDIF
 * transmitter, all captured on Windows' AE-5). Mic Gain's +30 dB step with mic_boost_30=1,
 * as the AE-9's (AE9_CAP_AE9_MIC: the AE-5 Plus's pin 0x12 reads the AE-9's
 * amp caps 0x00270300, 0-30 dB; the AE-7's stop at +20). The DSP's mic
 * monitor (AE9_CAP_MIC_MON: 0x80/0x0d, which Windows' AE-5 start-up sends
 * = 0 as the AE-9's; ADC 0x07 is the AE-5's mic too). The Multipurpose
 * Input Select (Microphone, Line-In, Front Microphone: all three on pin
 * 0x12 / ADC 0x07, the switch chip's 30/28 picking the card's jack or the
 * front-panel header's mic; creative_ae7_run.c's ae5_input()). The
 * front-panel header: its presence bit read at the start-up (30/f0 bit 2,
 * logged), its headphone jack's plug report (pin 0x10, the fifth jack:
 * creative_ae7_core.c's ae7_jacks[]); its headphones play from the
 * headphone path already (the output select's 30/32 = 0 and pin 0x10).
 * Not yet: native DSD64 (Windows offers none on the AE-5), the LEDs
 * (docs/dev/AE5.md)
 */
#define AE5_BOARD_CAPS		(AE9_CAP_SBX | AE9_CAP_INPUTS | AE9_CAP_CV | AE9_CAP_SPK_SETUP | \
				 AE9_CAP_EQ_ALONE | AE9_CAP_OPTICAL | AE9_CAP_AE9_MIC | AE9_CAP_MIC_MON)

struct creative_chip;
struct seq_file;
struct snd_kcontrol;

#define CREATIVE_SUBSYS_AE7	0x0081
/* the AE-5 and AE-5 Plus: PCI 1102:0012 (shared with the Recon3D, Z, ZxR),
 * these subsystems their own (no other card has them) */
#define CREATIVE_SUBSYS_AE5	0x0051
#define CREATIVE_SUBSYS_AE5_PLUS	0x0191
#define AE7_PLUGS		4	/* the AE-7's jacks that sense a plug (struct ae7_state) */
#define AE7_PLUGS_MAX		5	/* and the AE-5's front-panel headphone (ae7_plugs()) */

/*
 * A board's ops: NULL (the table or a member) = the AE-9 code. Each hook
 * site names the AE-9 function it stands in for.
 */
struct ae9_board_ops {
	/* hw_bringup(), first: the board's ID checks; < 0 stops the bring-up */
	int (*bringup_check)(struct creative_chip *chip, bool *bus_reset);
	/* hw_bringup(), after the codec detect: < 0 stops the bring-up */
	int (*codecs_check)(struct creative_chip *chip);
	void (*bar2_init)(struct creative_chip *chip);		/* creative_ae9_bar2_init_windows() */
	void (*predownload)(struct creative_chip *chip);	/* creative_ae9_predownload() */
	void (*post_fw)(struct creative_chip *chip);		/* creative_ae9_post_fw() */
	void (*power_down)(struct creative_chip *chip, bool cold); /* creative_ae9_power_down() */
	void (*streams_down)(struct creative_chip *chip);	/* creative_ae9_streams_down() */
	void (*quiesce)(struct creative_chip *chip);		/* suspend: before the rings go */
	void (*tick)(struct creative_chip *chip);		/* creative_ae9_hb_work() */
	void (*controls_add)(struct creative_chip *chip);	/* creative_ae9_hu_controls_add() */
	int (*pcm_init)(struct creative_chip *chip);		/* creative_ae9_pcm_init() */
	void (*resumed)(struct creative_chip *chip);		/* resume_work(), after the bring-up */
	void (*state_show)(struct seq_file *m, struct creative_chip *chip); /* debugfs state */
	/*
	 * Kit 10's output side (fx.c's SBX on a board; core.c's probe):
	 * fx_out_block: fx_apply_all_locked() after its opening mute, in place
	 * of the AE-9's speaker / headphone block (replay_mutex held), then the
	 * effects; fx_out_done: its end, after the closing unmute
	 * (fx_unmute_verify()); fx_lock: fx_apply_all() and fx_apply_spk()
	 * around their replay_mutex, kit 11 also creative_ae9_cv_apply()
	 * (true: take, false: release; a board lock ordered before
	 * replay_mutex); probe_done: creative_ae9_probe() before
	 * snd_card_register(), after fx_init() and the controls.
	 */
	void (*fx_out_block)(struct creative_chip *chip);
	void (*fx_out_done)(struct creative_chip *chip);
	void (*fx_lock)(struct creative_chip *chip, bool lock);
	void (*probe_done)(struct creative_chip *chip);
	/* kit 10, the input side */
	/* rirb_unsol() (corb.c), corb_mutex held: one unsolicited RIRB entry */
	void (*unsol)(struct creative_chip *chip, u32 res, u32 fl);
	/* the IRQ handler (hard IRQ): a RIRB response interrupt, after its status is cleared */
	void (*rirb_irq)(struct creative_chip *chip);
	/* ae9_cancel_timed_works(): the board's own works, after the AE-9's */
	void (*cancel_works)(struct creative_chip *chip);
	/*
	 * ae9_spdif_out_apply_locked() (pcm.c), spdif_mutex held: the board's
	 * own optical mirror, in place of the AE-9's (converter 0x05 joining
	 * the main stream's tag): on = the mirror wanted now; called before
	 * a binding of 0x05 when off, after it when on
	 */
	void (*spdif_source)(struct creative_chip *chip, bool on);
	/*
	 * native DSD64 (pcm.c, pcm_dsd): ae9_dsd_exit() in place of the AE-9's
	 * way out of DSD, under dsd_mutex, the stream stopped (its release, a
	 * PCM stream after it, creative_ae9_dsd_abort()'s callers)
	 */
	void (*dsd_exit)(struct creative_chip *chip, const char *why);
};

struct ae9_board {
	u16 subsys;
	const char *name;		/* card shortname; ALSA makes the id from its last word */
	u32 caps;			/* AE9_CAP_* */
	u16 bar2_id;			/* BAR2+0x4's high half (core.c ae9_bar2_alive(),
					 * the AE-7's bringup_check): 0x7172 AE-9, 0x0081 AE-7,
					 * 0x0191 AE-5 Plus (captured: 0x01910002), 0x0051
					 * AE-5 (ASSUMED from its PCI subsystem, as the Plus's
					 * matches its own; no original AE-5 seen yet: either
					 * AE-5 ID is taken on either AE-5 board) */
	const struct ae9_board_ops *ops;
	bool ae5;			/* the AE-5 / AE-5 Plus: the AE-7's ops and code with
					 * the AE-5's constants (ae9_is_ae5()) */
};

extern const struct ae9_board ae9_board_ae9, ae9_board_ae7, ae9_board_ae5, ae9_board_ae5_plus;
/*
 * creative_ae7_core.c: the option ae7= (0 leave an AE-7 alone, the
 * default; 1 run it; 2-5, the test kits' values, run it as 1) and the
 * AE-7's level it sets at the bring-up (AE7_MODE_*, creative_ae7.h)
 */
extern int ae9_ae7_opt;
extern int ae9_ae7_mode;
/* ae7=2-5 (the test kits' values) run as ae7=1; above it the option is
 * off, as 0: the probe guard (core.c) takes the card only with 1 to this,
 * and creative_ae7_bringup_check() checks the same */
#define AE7_OPT_MAX		5
/* creative_ae7_core.c: the option ae5= (0 leave an AE-5 alone, the
 * default; 1 run it) */
extern int ae9_ae5_opt;

/*
 * The AE-7's own state (creative_ae7_*.c). The volume and output live in
 * the AE-9's fields (hu_att, hu_mute, hu_output, hu_att_out[]); since kit 11
 * hu_att_out[] is each output's level and hu_att "Master Playback Volume"
 * (creative_ae7_want_att(), creative_ae7_core.c's ae7_vol_put()).
 */
struct ae7_state {
	u32 bar2_rev;		/* BAR2+0x8 (BAR2+0x4 is chip->bar2_id[2]) */
	u8 thd_row;		/* (BAR2+0x8 >> 2) & 7: Windows' DAC revision row */
	u8 gain;		/* "Headphone Gain": 0 Low, 1 Normal, 2 High */
	u8 filter;		/* "DAC Filter": 0 Fast, 1 Slow, 2 Minimum Phase */
	u8 out;			/* "Head Unit Output": 0 speakers, 1 headphones */
	bool inited;		/* defaults set (first bring-up) */
	bool levels_set;	/* the converters' first level since the bring-up was sent */
	u8 conv_amp, conv_fine;	/* the Rear/C-Sub converters' level (0x03/0x04, the last
				 * volume's; unmuted form) */
	bool conv_mute;		/* that level is muted (master switch, -90 dB) */
	s16 conv02_amp;		/* the AE-5 in DSP mode: converter 0x02's amp byte, the
				 * last volume's (the level; creative_ae7_unmute() reads
				 * it back); -1: that volume wasn't DSP mode's on an AE-5 */
	bool conv_on;		/* the converters unmuted now (the gate opened them, speakers) */
	bool unmuted;		/* the DAC unmuted after the gate (48/07 bits 1:0 clear) */
	bool amp_hold;		/* the headphone amp held off: the DAC's mute not confirmed
				 * (creative_ae7_amp_on()) */
	u8 ch;			/* playback channels: 2 (levels 2, 4) or 6 (level 3); level 4 also 6 in DSP mode */
	u8 dsp_ch;		/* the last DSP-mode stream's count since the DSP path was built
				 * (0: none; level 4 rebuilds it at a change: core.c) */
	u8 lane_port[12];	/* stream 0x0c's lanes c0..cb -> CA0132 DAC ports (the remap's;
				 * Windows' ae7_lane_win, or ae7_lanes=) */
	unsigned int lanes_gen;	/* the ae7_lanes= write lane_port holds */
	int pins_state;		/* pins 0x0b/0x0f/0x10 as Windows tracks them: 0 speaker set,
				 * 1 headphone set, -1 unknown (written at the next select) */
	int out_sent;		/* output last selected: 0 speakers, 1 headphones, -1 none */
	bool lov_sent;		/* those headphones play on the Front jack (Line Out
				 * Virtualization, chip->lo_virt; creative_ae7_lov_want()) */
	int gain_sent;		/* gain whose trim the DAC holds (headphones), -1 none */
	int filter_sent;	/* filter last written, -1 none */
	u8 input;		/* "Multipurpose Input Select": AE7_IN_MIC, AE7_IN_LINE (W5/W6);
				 * the AE-5's AE5_IN_MIC, AE5_IN_LINE, AE5_IN_FRONT_MIC */
	int input_sent;		/* the mode the card holds (the start-up's: Mic), -1 unknown */
	u8 line_level;		/* "Line-In Capture Volume" (ADC 0x08 + the DSP's mic 2, W6;
				 * the AE-5: ADC 0x07 + the DSP's mic 1, as the mic's):
				 * 0 mute, 1..99 = -89..+9 dB; the mic's is chip->mic_level */
	int att_sent;		/* attenuation last acknowledged, 0xff mute, -1 none */
	bool att_new;		/* "Master Playback Volume" written (hu_att), not yet taken into
				 * hu_att_out[] (chip->lock; creative_ae7_want_att()) */
	unsigned long att_at;	/* jiffies: that write */
	unsigned int gate_fails;	/* unmute gate refusals in a row */
	unsigned int vol_fails;		/* volume lists refused in a row */
	u8 remapped;		/* stream 0x0c's slots remapped at the last walk (of
				 * AE7_REMAP_SLOTS; the gate wants all of them) */
	u8 remap_head;		/* that walk's first slot (0xff: the list wasn't there) */
	u16 remap_ms;		/* how long the walk waited for the list after the start */
	unsigned int remap_walks;	/* walks since load (the start-ups' and the heartbeat's) */
	unsigned int selects, gate_blocks;	/* since load (debugfs state) */
	/*
	 * Phase 2: the playback path (level 4 switches it; DSP mode otherwise).
	 * The DAC is muted (checked) before every path or rate switch; the
	 * gate (creative_ae7_unmute()) wants path_ok, and in Direct Mode the
	 * DAC locked to its input. path_mutex: the heartbeat (its gate, its
	 * filter and output writes to 48/07) and a stream's start on its path
	 * one at a time, so no unmute or 48/07 write lands inside a switch.
	 */
	struct mutex path_mutex;
	bool direct_want;	/* "Direct Mode Switch" */
	bool direct;		/* the path in effect: stream 0x05 straight to the DAC (Direct) */
	bool start_direct;	/* the path the started stream asked for (the heartbeat's restart) */
	bool path_ok;		/* the last path set-up acknowledged and read back */
	bool bound;		/* converter 0x02 bound to the playback stream */
	bool s14;		/* stream 0x14 started (Windows' stage 3; its stage 0 stops it) */
	bool stay_logged;	/* "stays in Direct Mode" said for this stream */
	bool leaving;		/* the AE-5: Direct Mode off's first bracket (its Direct block
				 * sends 80/04 = 1.0, Windows' AE-5) */
	u8 asi_class;		/* ChipIO 0x725 as last written (0x81 from the start-up) */
	u8 walked, walk_want;	/* stream 0x05's slots set at the last Direct start, of walk_want */
	u32 path_rate;		/* the rate the card's clocks hold: 96000 (DSP path) or Direct's */
	bool spdif_reclock;	/* the S/PDIF transmitter didn't enable: the next 44.1 kHz-family
				 * set-up re-clocks the I2S to 48 kHz first (the AE-9's fix) */
	bool tx_used;		/* the S/PDIF transmitter's words (0x18a020/24/28) written since
				 * the bring-up: the AE-7 / AE-5 put the cold values back at power-down */
	bool spdif_hold;	/* native DSD (the AE-5 also Direct Mode at 44.1/88.2 kHz): the
				 * S/PDIF transmitter feeds the DAC, optical out's converter
				 * 0x05 stays unbound (pcm.c) */
	/* "Optical Out Mirror Switch" (W7): ChipIO SPDIF1_SOURCE, 1 = the DSP's
	 * mix on optical while converter 0x05 is idle (creative_ae7_spdif_source();
	 * spdif_mutex) */
	bool src_want;		/* the value pcm.c last asked for */
	s8 src_sent;		/* the value the card holds (-1: unknown, sent again) */
	bool src_primed;	/* converter 0x05 set up since the bring-up (creative_ae7_spdif_prime()) */
	u8 src_prime_tries;	/* set-ups since the bring-up that had a refused verb */
	bool src_recheck;	/* the first playback start after the bring-up sends 1 again */
	u32 src_was;		/* SPDIF1_SOURCE as read before the last send */
	unsigned int src_sends, src_fails;	/* since load */
	int dac01, dac0a, dac0b, dac40;	/* the last read-backs (-1: not read) */
	int pin43, i2s_clk, i2s_rate, tx_ctl;	/* the CA0132's: PLL/PMU 0x43, 0x189000,
						 * 0x189024, 0x18a020 (-1: not read) */
	unsigned int path_switches, path_fails;	/* since load */
	/* the DAC's lock in Direct Mode (creative_ae7_unmute()) */
	unsigned long lock_from;	/* jiffies: the last Direct start's path confirmed */
	bool lock_wait;		/* this start's lock bit read 0: polled alone until it is 1 */
	unsigned int lock_ms;	/* the last wait for the lock, from lock_from (0: none) */
	unsigned int lock_waits, lock_late;	/* since load: waits, waits past AE7_LOCK_WAIT_MS */
	/*
	 * Native DSD64 (pcm_dsd, Direct Mode; creative_ae7_dsd_start(), under
	 * path_mutex): dsd_path, the card's path is DSD's (the gate opens the
	 * DAC only while its stream runs, the lock counted from dsd_run_at, its
	 * last RUN); dsd_left, DSD's stop left the path unknown (the gate keeps
	 * the DAC muted, quietly, until the next start sets a path up);
	 * sw_dsd, the switch chip's 0x2b may hold 0x3f (the next PCM start
	 * writes 0 first, as Windows' SetFormat); mute_owed, a DAC mute at
	 * DSD's stop (or the heartbeat's at its STOP) wasn't confirmed: the
	 * heartbeat sends it again until creative_ae7_mute_checked() confirms
	 * one
	 */
	bool dsd_path, dsd_left, sw_dsd, mute_owed;
	unsigned long dsd_run_at;	/* jiffies: the DSD stream's last RUN (its trigger) */
	struct snd_kcontrol *gain_ctl, *out_ctl, *filter_ctl, *direct_ctl, *input_ctl;
	/* kit 10: SBX and the DSP's output block (creative_ae7_fx.c) */
	bool fx_armed;		/* the probe's fx state is in (probe_done): brackets may run */
	bool fx_pending;	/* the heartbeat sends a bracket (a bring-up, an output switch) */
	bool cal_pending;	/* the next speaker block sends the speakers' levels and delays */
	bool block_sent;	/* the output block sent since the last bring-up or output switch */
	bool sub_1a1d;		/* the block's config has a sub: 1a-1d after the bracket's unmute */
	const char *block_kind;	/* the last block's (debugfs) */
	unsigned int blocks;	/* output blocks since load */
	/*
	 * Kit 10: the card's jacks that sense a plug (creative_ae7_core.c,
	 * ae7_jacks[]): their pins read after a jack's unsolicited response,
	 * reported by read-only controls. plug_work scans the RIRB (after a
	 * response interrupt, the only news an idle card gives) and reads the
	 * pending pins; plug_armed from the start-up's end to the next cancel
	 * (cancel_works: suspend, shutdown, unload).
	 */
	struct delayed_work plug_work;
	atomic_t plug_pending;	/* jacks (bit i = ae7_jacks[i]) whose pin to read */
	bool plug_armed;
	u8 plugs;		/* plugged at the last read (bit per jack) */
	u8 plugs_read;		/* read at least once since load (bit per jack) */
	unsigned int plug_events, plug_reads;	/* since load: jack events, sense reads */
	u32 plug_last;		/* the last jack event's response word */
	struct snd_kcontrol *plug_ctl[AE7_PLUGS_MAX];
	/*
	 * The AE-5: the switch chip's 30/f0 as the last start-up read it (bit 2
	 * clear: the case's front-panel cable on the card's header, Windows'
	 * reading); < 0 not read (or not an AE-5)
	 */
	int sw_status;
	/*
	 * The AE-5's on-card LEDs (option ae5_led=1; creative_ae7_core.c
	 * "AE-5 on-card LEDs"): five APA102s on GPIO pins 2 (data) and 3
	 * (clock). The controls' state under led_mutex; led_work sends it.
	 * led_inited: the controls are in (an AE-5 with ae5_led=1), the mutex
	 * and the work set up. led_set: a control changed since load, so the
	 * driver owns the LEDs (until then it never writes pins 2/3: the card
	 * keeps its power-on colour or the one Windows left). led_owed: the
	 * state isn't on the LEDs yet (a put, or a bring-up after one: the
	 * card may have lost power).
	 */
	struct mutex led_mutex;
	struct delayed_work led_work;
	bool led_inited, led_set, led_owed, led_on, led_logged, led_oe_warned;
	u8 led_pct;		/* "LED Brightness", 0-100 % */
	u8 led_rgb[15];		/* "AE-5 On-Card LEDs": R, G, B per LED, LED 0 first */
	unsigned int led_frames, led_skips;	/* since load: frames sent, sends put off */
};

/* a chip without a board (tools/tablesc's AE-9 tests) is an AE-9 */
#define ae9_has_op(chip, op)	((chip)->board && (chip)->board->ops && (chip)->board->ops->op)
#define AE9_HOOK(chip, op, ...) do {						\
		if (unlikely(ae9_has_op(chip, op))) {				\
			(chip)->board->ops->op(__VA_ARGS__);			\
			return;							\
		}								\
	} while (0)
#define AE9_CALL(chip, op, ...) do {						\
		if (unlikely(ae9_has_op(chip, op)))				\
			(chip)->board->ops->op(__VA_ARGS__);			\
	} while (0)
#define ae9_has(chip, cap)	(!(chip)->board || ((chip)->board->caps & (cap)) != 0)
/* an AE-5 / AE-5 Plus (its board runs the AE-7's code with its own constants) */
#define ae9_is_ae5(chip)	((chip)->board && (chip)->board->ae5)
/* the jacks the AE-7 code reports (creative_ae7_core.c, ae7_jacks[]): the
 * AE-7's four; the AE-5 also its front-panel header's headphone jack */
#define ae7_plugs(chip)		(ae9_is_ae5(chip) ? AE7_PLUGS_MAX : AE7_PLUGS)
/*
 * The AE-5's "Multipurpose Input Select" items (the AE-7's two, AE7_IN_MIC
 * and AE7_IN_LINE in creative_ae7.h, have the same numbers). All three
 * record on pin 0x12 and ADC 0x07 (creative_ae7_run.c, ae5_input()).
 */
#define AE5_IN_MIC		0	/* Microphone: the card's Mic In / Line In jack */
#define AE5_IN_LINE		1	/* Line-In: the same jack, in line mode */
#define AE5_IN_FRONT_MIC	2	/* Front Microphone: the front-panel header's mic */
/*
 * The AE-5 with Line-In picked (the control's value: the card follows at the
 * heartbeat's switch, or at a recording's open). The mic's converter records
 * the line then: Mic Gain held at 0 dB (AE9_MIC_BOOST(): "Mic Gain Capture
 * Volume" keeps its value for the switch back), Line-In's own recording
 * level ("Line-In Capture Volume": AE9_CAP_LEVEL()), no voice processor and
 * the DSP's mic 1 in line mode (AE9_CV_WANT(), dsp.c's cv_conns()). Always
 * false on the AE-9 and the AE-7.
 */
#define ae9_ae5_line(chip)	(ae9_is_ae5(chip) && (chip)->ae7.input == AE5_IN_LINE)
#define AE9_MIC_BOOST(chip)	(ae9_ae5_line(chip) ? 0U : (chip)->mic_boost)
#define AE9_CAP_LEVEL(chip)	(ae9_ae5_line(chip) ? (chip)->ae7.line_level : (chip)->mic_level)
/*
 * A block / router-wait text the AE-7's code passes on ("AE-7: volume")
 * as two "%s%s" arguments: on an AE-5 (which runs that code) it prints
 * "AE-5: volume"; any other text, and every other board, unchanged.
 */
#define AE9_LBL(chip, s)						\
	(ae9_is_ae5(chip) && !strncmp((s), "AE-7: ", 6) ? "AE-5: " : ""),	\
	(ae9_is_ae5(chip) && !strncmp((s), "AE-7: ", 6) ? (s) + 6 : (s))
/*
 * The AE-7 code's log lines, each starting with the card it runs on
 * ("AE-7: ..." or "AE-5: ..."; ae7_short() in creative_ae7.h). Here, not
 * there: the desk tests build some of those functions without it.
 */
#define AE7_LBL(chip)	(ae9_is_ae5(chip) ? "AE-5" : "AE-7")
#define ae7_info(chip, fmt, ...) \
	dev_info((chip)->dev, "%s: " fmt, AE7_LBL(chip), ##__VA_ARGS__)
#define ae7_info_ratelimited(chip, fmt, ...) \
	dev_info_ratelimited((chip)->dev, "%s: " fmt, AE7_LBL(chip), ##__VA_ARGS__)
#define ae7_warn(chip, fmt, ...) \
	dev_warn((chip)->dev, "%s: " fmt, AE7_LBL(chip), ##__VA_ARGS__)
#define ae7_err(chip, fmt, ...) \
	dev_err((chip)->dev, "%s: " fmt, AE7_LBL(chip), ##__VA_ARGS__)
#define ae7_dbg(chip, fmt, ...) \
	dev_dbg((chip)->dev, "%s: " fmt, AE7_LBL(chip), ##__VA_ARGS__)
#define ae7_vdbg(chip, fmt, ...) \
	ae9_dbg(chip, "%s: " fmt, AE7_LBL(chip), ##__VA_ARGS__)
/*
 * the boards with the K2M DAC, the switch chip and codec 1 alone (the
 * AE-7 and the AE-5): fx.c's speaker setup, dsp.c's Noise Reduction
 * strength, pcm.c's optical codec
 */
#define ae9_k2m_board(chip)	((chip)->board && ((chip)->board->subsys == CREATIVE_SUBSYS_AE7 || \
						   (chip)->board->ae5))

#endif /* __CREATIVE_AE9_BOARD_H */
