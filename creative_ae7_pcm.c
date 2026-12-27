// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (c) 2026 3xHelix
//
// Sound Blaster AE-7 (experimental): playback on stream
// descriptor 4 (tag 1, converter 0x02), on creative_ae9_pcm.c's stream
// helpers and pointer; since kit 10 recording from the Line-in / Mic-in
// jack (input stream descriptor 0, tag 1, ADC 0x07: the AE-9's capture)
// and What U Hear (PCM device 2: the AE-9's). #included at the end of
// creative_ae9_pcm.c.
//
// The channels: stereo (format 0x31: 48 kHz, 24 bits in 32) at level 2;
// 6 channels (0x35, Windows' DSP-mode format) at level 3; at level 4
// stereo, or 6 channels in DSP mode (kit 10, for the Rear and C/Sub
// jacks). On the AE-9 a DSP-mode stream with another channel count than
// the one before played static on the front until the DSP path was
// rebuilt (2026-11-04), and the AE-7 shares that DSP and router chip: a
// count change rebuilds the AE-7's DSP path, muted (core.c,
// ae7_dsp_rebuild()). Kit 5 played both on the AE-7, each in its own load,
// equally loud. DSP mode is 44.1/48/88.2/96 kHz at level 4 (W6; 48 kHz at
// the test levels: creative_ae7_dsp_rate()); Direct Mode
// (level 4: 44.1/48/88.2/96/192/384 kHz) plays the stream's own
// rate, stereo (creative_ae7_play_start(), core.c). 176.4 and 352.8 kHz are
// never offered: ALSA's constraints refuse them (an app asking "near" gets
// 192 or 384 kHz), and hw_params checks the rate against the board's table
// again (creative_ae7_rate_row(): -EINVAL, logged). Native DSD64 (pcm_dsd
// and the AE-7's own opt-in ae7_dsd, below; as the AE-9's: DSD_U32_BE, 2
// channels at 88200, Direct Mode only): the AE-9's packing, rules and
// I2S-wrapper steps (creative_ae9_pcm.c), with the AE-7's path around them
// (creative_ae7_dsd_start(), core.c).
//

#include "creative_ae7.h"

/*
 * Native DSD64 on the AE-7: opt-in on top of pcm_dsd (the AE-9's, on by
 * default) until an AE-7 has played it on a card (built from the
 * decompile: the K2M's DSD pins behind the switch chip's 0x2b, and whether
 * its volume acts on DSD, are unseen). Read at stream open, as pcm_dsd.
 */
static bool ae7_dsd;
module_param(ae7_dsd, bool, 0644);
MODULE_PARM_DESC(ae7_dsd, "Sound Blaster AE-7, untested: native DSD64 on its playback device 0 in Direct Mode (DSD_U32_BE, 2 ch, rate 88200; needs pcm_dsd on too); 0 = off (default), 1 = on. Read at stream open. The AE-9 ignores it (pcm_dsd alone)");

/*
 * The rates an open offers: DSP mode's (creative_ae7_dsp_rate(): 44.1-96
 * kHz at level 4, 48 kHz at the test levels); with the Direct Mode switch
 * on at the open (level 4) the Direct Mode rates (the AE-5's too: all six
 * since its own-card capture of 2026-12-20). A stream opened in DSP mode
 * plays a DSP-mode rate on either path.
 */
static unsigned int ae7_pcm_rates(struct creative_chip *chip, unsigned int *min, unsigned int *max)
{
	static const struct { unsigned int rate, bit; } r[] = {
		{ 44100, SNDRV_PCM_RATE_44100 }, { 48000, SNDRV_PCM_RATE_48000 },
		{ 88200, SNDRV_PCM_RATE_88200 }, { 96000, SNDRV_PCM_RATE_96000 },
		{ 192000, SNDRV_PCM_RATE_192000 }, { 384000, SNDRV_PCM_RATE_384000 },
	};
	bool direct = ae9_ae7_mode >= AE7_MODE_DIRECT && READ_ONCE(chip->ae7.direct_want);
	unsigned int i, bits = 0;

	*min = 48000;
	*max = 48000;
	for (i = 0; i < ARRAY_SIZE(r); i++) {
		if (!direct && !creative_ae7_dsp_rate(r[i].rate, ae9_ae7_mode))
			continue;
		if (!creative_ae7_rate_row(r[i].rate, ae9_ae7_mode))
			continue;
		bits |= r[i].bit;
		*min = min(*min, r[i].rate);
		*max = max(*max, r[i].rate);
	}
	return bits;
}

/*
 * The channels a stream may play: the level's (2 at level 2, 6 at level
 * 3); at level 4 2, or 6 in DSP mode (kit 10, the Rear and C/Sub
 * jacks: a DSP-mode rate with the Direct Mode switch off at the open;
 * Direct Mode is stereo)
 */
static bool ae7_pcm_ch_ok(struct creative_chip *chip, unsigned int rate, unsigned int ch)
{
	if (ae9_ae7_mode < AE7_MODE_DIRECT)
		return ch == chip->ae7.ch;
	return ch == 2 || (ch == 6 && creative_ae7_dsp_rate(rate, ae9_ae7_mode));
}

/* the stream must be ready: the DSP up (not during a resume's bring-up), the card answering */
static int ae7_pcm_ready(struct creative_chip *chip)
{
	if (creative_ae9_dead(chip) || READ_ONCE(chip->unloading))
		return -ENODEV;
	if (READ_ONCE(chip->suspended) || !READ_ONCE(chip->dsp_done))
		return -EBUSY;
	return 0;
}

/*
 * DMA fencing (s3boun3t's AE-7 driver): a stream descriptor that doesn't
 * stop could still fetch from the buffer ALSA is about to free or reuse.
 * Then bus mastering goes off and the card counts as stopped answering,
 * before the pages go (a reload brings it back). The fence itself is
 * pcm.c's ae9_dma_fence() since 0.15.1 (the AE-9's failure paths use it
 * too): the card marked stopped under chip->lock first, so no stream can
 * report a start after bus mastering went off (review s3boun3t
 * 2026-12-01, #5).
 */
static int ae7_pcm_fence(struct creative_chip *chip, const char *why)
{
	if (chip->card_gone || ae9_sd_wait_stopped(chip, chip->playback_stream_base, why))
		return 0;
	ae9_dma_fence(chip);
	ae7_err(chip, "playback DMA didn't stop (%s): bus mastering off; reload the driver\n",
		why);
	return -EIO;
}

static const struct snd_pcm_ops creative_ae7_pcm_ops, creative_ae7_pcm_dsd_ops;

/*
 * The open: the rates and channels of the path the switch picks (above).
 * Native DSD64 (pcm_dsd and ae7_dsd, read here; the AE-9's rule: Direct
 * Mode, level 4, the board's AE9_CAP_DSD): DSD_U32_BE too, with the AE-9's
 * DSD rules and the ops with its copy and silence ops (DSD read/write
 * only; mmap stays offered for PCM).
 */
static int creative_ae7_pcm_open(struct snd_pcm_substream *substream)
{
	struct snd_pcm_runtime *runtime = substream->runtime;
	struct creative_chip *chip = snd_pcm_substream_chip(substream);
	bool dsd = pcm_dsd && ae7_dsd && ae9_has(chip, AE9_CAP_DSD) &&
		   ae9_ae7_mode >= AE7_MODE_DIRECT && READ_ONCE(chip->ae7.direct_want);
	int err = ae7_pcm_ready(chip);

	if (err < 0)
		return err;
	substream->ops = dsd ? &creative_ae7_pcm_dsd_ops : &creative_ae7_pcm_ops;
	runtime->hw.info = SNDRV_PCM_INFO_MMAP | SNDRV_PCM_INFO_MMAP_VALID |
			   SNDRV_PCM_INFO_INTERLEAVED;
	runtime->hw.formats = SNDRV_PCM_FMTBIT_S32_LE;
	runtime->hw.rates = ae7_pcm_rates(chip, &runtime->hw.rate_min, &runtime->hw.rate_max);
	runtime->hw.channels_min = chip->ae7.ch;
	runtime->hw.channels_max = chip->ae7.ch;
	/* level 4: 2 or 6 channels in DSP mode (the open offers its rates only then) */
	if (ae9_ae7_mode >= AE7_MODE_DIRECT && !READ_ONCE(chip->ae7.direct_want)) {
		static const unsigned int chs[] = { 2, 6 };
		static const struct snd_pcm_hw_constraint_list ch_list = {
			.count = ARRAY_SIZE(chs),
			.list = chs,
		};

		runtime->hw.channels_max = 6;
		err = snd_pcm_hw_constraint_list(runtime, 0, SNDRV_PCM_HW_PARAM_CHANNELS, &ch_list);
		if (err < 0)
			return err;
	}
	runtime->hw.buffer_bytes_max = CREATIVE_PCM_BUF_MAX;
	runtime->hw.period_bytes_min = 4096;
	runtime->hw.period_bytes_max = 128 * 1024;
	runtime->hw.periods_min = 2;
	runtime->hw.periods_max = clamp(pcm_periods, 2U, (unsigned int)CREATIVE_PCM_BDL_MAX);
	snd_pcm_hw_constraint_integer(runtime, SNDRV_PCM_HW_PARAM_PERIODS);
	snd_pcm_hw_constraint_step(runtime, 0, SNDRV_PCM_HW_PARAM_PERIOD_BYTES, 128);
	snd_pcm_hw_constraint_step(runtime, 0, SNDRV_PCM_HW_PARAM_BUFFER_BYTES, 128);
	err = ae9_whole_periods(runtime, 128, true);
	if (err < 0)
		return err;
	chip->pcm_bits = 24;
	snd_pcm_hw_constraint_msbits(runtime, 0, 32, 24);
	if (dsd) {
		runtime->hw.formats |= SNDRV_PCM_FMTBIT_DSD_U32_BE;
		err = ae9_dsd_rules(runtime);
		if (!err)
			err = snd_pcm_hw_rule_add(runtime, 0, -1, ae9_rule_dsd_msbits, NULL,
						  SNDRV_PCM_HW_PARAM_FORMAT,
						  SNDRV_PCM_HW_PARAM_SAMPLE_BITS, -1);
		if (err < 0)
			return err;
		ae7_vdbg(chip, "DSD64: playback open offers DSD_U32_BE (pcm_dsd and ae7_dsd on, Direct Mode)\n");
	}
	chip->pcm_start_sent = 0;
	chip->substream = substream;
	chip->playback_substream = substream;
	return 0;
}

static int creative_ae7_pcm_close(struct snd_pcm_substream *substream)
{
	struct creative_chip *chip = snd_pcm_substream_chip(substream);

	chip->substream = NULL;
	chip->playback_substream = NULL;
	return 0;
}

/*
 * hw_params: the rate and channels checked against the option once more
 * (ALSA's constraints from the open already refuse the others: this only
 * catches a stream whose open offered another set), then the DMA fence and
 * the AE-9's buffer set-up
 */
static int creative_ae7_pcm_hw_params(struct snd_pcm_substream *substream,
				      struct snd_pcm_hw_params *hw_params)
{
	struct creative_chip *chip = snd_pcm_substream_chip(substream);
	unsigned int rate = params_rate(hw_params), ch = params_channels(hw_params);
	int err;

	if (!creative_ae7_rate_row(rate, ae9_ae7_mode) || !ae7_pcm_ch_ok(chip, rate, ch)) {
		ae7_info_ratelimited(chip, "playback at %u Hz, %u channels refused (%s; rates: see the open's)\n",
				     rate, ch,
				     ae9_ae7_mode >= AE7_MODE_DIRECT ? "2 channels, or 6 at 44.1-96 kHz in DSP mode" :
				     chip->ae7.ch == 6 ? "6 channels" : "2 channels");
		return -EINVAL;
	}
	err = ae7_pcm_fence(chip, "AE-7 playback hw_params");
	return err < 0 ? err : creative_ae9_pcm_hw_params(substream, hw_params);
}

/*
 * The release: the start's stop (converter 0x02 unbound, Windows at a
 * stream's stop; in Direct Mode stream 0x14 stopped), the BDL and pages
 * freed
 */
static int creative_ae7_pcm_hw_free(struct snd_pcm_substream *substream)
{
	struct creative_chip *chip = snd_pcm_substream_chip(substream);
	int err = ae7_pcm_fence(chip, "AE-7 playback hw_free");

	chip->pb_format = 0;
	ae9_spdif_out_apply(chip);	/* optical again (the mirror is the DSP's: a failed send retried) */
	/* native DSD64: its own stop (as the AE-9's: always through dsd_mutex,
	 * also with DSD off: an abort in progress uses this stream's runtime) */
	ae9_dsd_leave(chip, "stream released");
	if (!err && !ae7_pcm_ready(chip))
		creative_ae7_play_stop(chip);
	chip->pcm_start_sent = 0;
	if (chip->playback_bdl_raw) {
		if (!err && ae9_bdl_may_free(chip, chip->playback_stream_base, chip->playback_bdl_dma,
					     "AE-7 playback hw_free"))
			dma_free_coherent(chip->dev, chip->playback_bdl_size,
					  chip->playback_bdl_raw, chip->playback_bdl_dma);
		chip->playback_bdl_raw = NULL;
		chip->playback_bdl = NULL;
	}
	snd_pcm_lib_free_pages(substream);
	return err;
}

/* ------------------------------------------------------------------ */
/* Native DSD64 (pcm_dsd; Direct Mode)					  */
/* ------------------------------------------------------------------ */
/*
 * The AE-9's DSD64 path (creative_ae9_pcm.c: the packing into 6 x 16 bit
 * at 88.2 kHz, the rules, the copy and silence ops, BAR2's I2S wrapper)
 * with the AE-7's card side (creative_ae7_dsd_start() and
 * creative_ae7_dsd_stop(), core.c: the K2M's DSD input 48/01 = 0x83 and the
 * switch chip's 0x2b = 0x3f where the AE-9 has the ES9038's 0xc3 and GPIO
 * pin 1; report P8). The I2S wrapper's steps, the AE-9's (CtxHdb's "HdIs"
 * and "HdGp", the same CA0113 on both boards):
 */

/* ours (the AE-9's ae9_dsd_enter()): BAR2 0x100/0x104 saved, the I2S output off until the stream runs */
void creative_ae7_dsd_i2s_save(struct creative_chip *chip)
{
	unsigned long flags;

	spin_lock_irqsave(&chip->lock, flags);
	chip->dsd_bar2_100 = creative_ext_readl(chip, AE9_I2S_CTL);
	chip->dsd_bar2_104 = creative_ext_readl(chip, AE9_I2S_MAP);
	spin_unlock_irqrestore(&chip->lock, flags);
	ae9_i2s_rmw(chip, AE9_I2S_CTL, AE9_I2S_CTL_OUT, 0);
}

/*
 * stage 3's (FUN_0003c8cc -> the wrapper's slots 0x38, 0x40: CtxHdb
 * FUN_0001506c, FUN_000150b8): 16-bit words, rate code 88.2 kHz
 */
void creative_ae7_dsd_i2s_words(struct creative_chip *chip)
{
	ae9_i2s_rmw(chip, AE9_I2S_CTL, AE9_I2S_CTL_24BIT, 0);
	ae9_i2s_rmw(chip, AE9_I2S_CTL, AE9_I2S_CTL_RATE,
		    FIELD_PREP(AE9_I2S_CTL_RATE, AE9_I2S_RATE_88K2));
}

/*
 * The I2S output (BAR2 0x100 bit 8; board slot 0xd8, FUN_00035680): on right
 * after the stream's RUN (FUN_0002d878), off before its DMA stops (Windows'
 * DSD STOP: first). From the trigger (atomic) and the stop.
 */
void creative_ae7_dsd_i2s_out(struct creative_chip *chip, bool on)
{
	ae9_i2s_rmw(chip, AE9_I2S_CTL, on ? 0 : AE9_I2S_CTL_OUT, on ? AE9_I2S_CTL_OUT : 0);
}

/*
 * on: "enter DSD routing"'s BAR2 part (FUN_0003c71c; its 48/01 = 0x83 is
 * the caller's): pins 6/7 to their I2S function (CtxHdb FUN_000138c0),
 * channels 2/3's FIFOs flushed, 0x104: channel 2 <- the stream's slots 0-1,
 * channel 3 <- 2-3, the channels on (0x100 bits 6/7, then 14/15). Off:
 * "leave DSD routing" (FUN_0003c62c: both FIFOs flushed, the channels off,
 * pins 6/7 back to GPIO and low, CtxHdb FUN_000138c0, FUN_00013d10), then
 * ours: BAR2's output bit, word size, rate and 0x104's channel 2/3 bytes
 * as they were before DSD (the AE-9's ae9_dsd_exit()). The AE-9's order,
 * which is these functions' on both boards.
 */
void creative_ae7_dsd_i2s_route(struct creative_chip *chip, bool on)
{
	const u32 keep = AE9_I2S_CTL_OUT | AE9_I2S_CTL_24BIT | AE9_I2S_CTL_RATE;
	u8 tag = chip->playback_stream_tag;

	if (on) {
		ae9_i2s_rmw(chip, AE9_I2S_CTL, 0, AE9_I2S_CTL_PINFN(AE9_DSD_PIN(AE9_DSD_CH_L)));
		ae9_i2s_rmw(chip, AE9_I2S_CTL, 0, AE9_I2S_CTL_PINFN(AE9_DSD_PIN(AE9_DSD_CH_R)));
		ae9_i2s_flush(chip, AE9_DSD_CH_L);
		ae9_i2s_flush(chip, AE9_DSD_CH_R);
		ae9_i2s_map(chip, AE9_DSD_CH_L, tag, 0);
		ae9_i2s_map(chip, AE9_DSD_CH_R, tag, 2);
		ae9_i2s_rmw(chip, AE9_I2S_CTL, 0, AE9_I2S_CTL_CH_A(AE9_DSD_CH_L));
		ae9_i2s_rmw(chip, AE9_I2S_CTL, 0, AE9_I2S_CTL_CH_A(AE9_DSD_CH_R));
		ae9_i2s_rmw(chip, AE9_I2S_CTL, 0, AE9_I2S_CTL_CH_B(AE9_DSD_CH_L));
		ae9_i2s_rmw(chip, AE9_I2S_CTL, 0, AE9_I2S_CTL_CH_B(AE9_DSD_CH_R));
		return;
	}
	ae9_i2s_flush(chip, AE9_DSD_CH_L);
	ae9_i2s_flush(chip, AE9_DSD_CH_R);
	ae9_i2s_rmw(chip, AE9_I2S_CTL, AE9_I2S_CTL_CH_A(AE9_DSD_CH_L), 0);
	ae9_i2s_rmw(chip, AE9_I2S_CTL, AE9_I2S_CTL_CH_A(AE9_DSD_CH_R), 0);
	ae9_i2s_rmw(chip, AE9_I2S_CTL, AE9_I2S_CTL_CH_B(AE9_DSD_CH_L), 0);
	ae9_i2s_rmw(chip, AE9_I2S_CTL, AE9_I2S_CTL_CH_B(AE9_DSD_CH_R), 0);
	ae9_i2s_rmw(chip, AE9_I2S_CTL, AE9_I2S_CTL_PINFN(AE9_DSD_PIN(AE9_DSD_CH_L)), 0);
	ae9_i2s_rmw(chip, AE9_I2S_CTL, AE9_I2S_CTL_PINFN(AE9_DSD_PIN(AE9_DSD_CH_R)), 0);
	creative_ae9_gpio_set(chip, AE9_DSD_PIN(AE9_DSD_CH_L), false);
	creative_ae9_gpio_set(chip, AE9_DSD_PIN(AE9_DSD_CH_R), false);
	ae9_i2s_rmw(chip, AE9_I2S_CTL, keep, chip->dsd_bar2_100 & keep);
	ae9_i2s_rmw(chip, AE9_I2S_MAP, 0xffff0000, chip->dsd_bar2_104 & 0xffff0000);
}

/*
 * The trigger's part (atomic): the I2S output with the stream, and the
 * heartbeat kicked: AE9_DSD_UNMUTE_MS after RUN its gate unmutes the DAC
 * (creative_ae7_unmute(): the DAC locked to the DSD clock, counted from
 * this RUN), at a stop it mutes it at once (creative_ae7_tick())
 */
static void ae7_dsd_run(struct creative_chip *chip, bool on)
{
	WRITE_ONCE(chip->dsd_running, on);
	if (on)
		WRITE_ONCE(chip->ae7.dsd_run_at, jiffies);
	creative_ae7_dsd_i2s_out(chip, on);
	if (!READ_ONCE(chip->unloading))
		mod_delayed_work(chip->wq, &chip->hb_work,
				 on ? msecs_to_jiffies(AE9_DSD_UNMUTE_MS) : 0);
}

/*
 * The dsd_exit op (pcm.c's ae9_dsd_exit(), under dsd_mutex; the stream
 * stopped): DSD off for the trigger and the prepare, then the card's side
 * (creative_ae7_dsd_stop(), core.c), unless the card can't be reached
 */
void creative_ae7_dsd_exit(struct creative_chip *chip, const char *why)
{
	bool reachable = !creative_ae9_dead(chip) && !chip->suspended && chip->corb_buf &&
			 chip->dsp_done;

	WRITE_ONCE(chip->dsd_active, false);
	WRITE_ONCE(chip->dsd_running, false);
	chip->pcm_start_sent = 0;
	chip->pcm_start_dsd = false;
	creative_ae7_dsd_stop(chip, reachable);
	if (!reachable) {
		ae7_info(chip, "DSD64: native DSD off (%s; card not reachable, nothing sent)\n", why);
		return;
	}
	ae7_info(chip, "DSD64: native DSD off (%s); BAR2 0x100=0x%08x 0x104=0x%08x\n",
		 why, creative_ext_readl(chip, AE9_I2S_CTL), creative_ext_readl(chip, AE9_I2S_MAP));
}

/*
 * DSD prepare, after the stream descriptor (the AE-9's ae9_dsd_prepare()
 * without its wait for an output switch: the AE-7's switch keeps DSD
 * playing, muted across as a PCM stream's, ae7_tick()): the buffer DSD
 * silence, Direct Mode checked under dsd_mutex (Direct Mode off sets its
 * switch, then aborts under it), DSD on once per open
 */
static int ae7_dsd_prepare(struct creative_chip *chip, struct snd_pcm_runtime *runtime)
{
	int err = 0;

	ae9_dsd_silence(runtime->dma_area, runtime->buffer_size);
	wmb();
	mutex_lock(&chip->dsd_mutex);
	if (!READ_ONCE(chip->ae7.direct_want) || READ_ONCE(chip->unloading)) {
		mutex_unlock(&chip->dsd_mutex);
		return -EBUSY;
	}
	/* on, but the start marked unsent since (a bring-up): off first, so
	 * the start saves the state from before DSD again */
	if (chip->dsd_active && !(chip->pcm_start_sent && chip->pcm_start_dsd))
		ae9_dsd_exit(chip, "start again");
	if (!chip->dsd_active) {
		chip->pcm_start_sent = 0;
		err = creative_ae7_dsd_start(chip);
		if (!err) {
			chip->pcm_start_sent = 1;
			chip->pcm_start_dsd = true;
			chip->pcm_start_rate = AE9_DSD_RATE;
			chip->pcm_start_fmt = AE9_DSD_FMT;
		}
	}
	mutex_unlock(&chip->dsd_mutex);
	if (err)
		return err;
	chip->pb_format = 0;		/* no optical mirror of DSD (as the AE-9's) */
	ae9_spdif_out_apply(chip);
	return 0;
}

/*
 * The stream descriptor programmed as the AE-9's prepare does (stream
 * reset, the BDL with an interrupt per period and no entry across 4 KiB:
 * ae9_bdl_build(), tag 1, length, last index, format, BDL address), then
 * once per open, rate and format the
 * stream's start on its path (creative_ae7_play_start(): DSP mode, or
 * Direct Mode at level 4; a path or rate switch mutes the DAC first, the
 * gate unmutes it: at the start's end when nothing else is pending and the
 * DAC has locked, before the trigger, else the heartbeat's). A start the card refused (the DAC's mute
 * not confirmed) fails the prepare: nothing was switched.
 *
 * The DMA FIFO readout (ae9_fifo_*() above, debugfs only): the format
 * noted here, SDnFIFOS read at the trigger's START, as the AE-9's main
 * playback, so debugfs state's "DMA FIFO" line and "readahead" show the
 * AE-7's playback too. The pointer is the AE-9's (creative_ae9_pcm_pointer():
 * LPIB). Native DSD64: the link carries 12-byte frames (6 x 16 bit, format
 * 0x4815), refused once Direct Mode went off since the open (-EBUSY, as the
 * AE-9's), its start ae7_dsd_prepare(); a PCM stream after DSD on the same
 * open takes DSD down first.
 */
static int creative_ae7_pcm_prepare(struct snd_pcm_substream *substream)
{
	struct creative_chip *chip = snd_pcm_substream_chip(substream);
	struct snd_pcm_runtime *runtime = substream->runtime;
	unsigned int base = chip->playback_stream_base;
	unsigned int buf_size = snd_pcm_lib_buffer_bytes(substream);
	unsigned int period_size = snd_pcm_lib_period_bytes(substream);
	bool dsd = ae9_pcm_is_dsd(runtime);
	u16 format = dsd ? AE9_DSD_FMT : creative_ae9_stream_format(runtime->channels, 24, runtime->rate);
	u32 ctl;
	int n, err;

	BUILD_BUG_ON(AE7_DSD_FMT != AE9_DSD_FMT || AE7_DSD_RATE != AE9_DSD_RATE);
	err = ae7_pcm_ready(chip);
	if (err < 0)
		return err;
	if (dsd && !READ_ONCE(chip->ae7.direct_want)) {
		ae7_info_ratelimited(chip, "DSD64: refused, Direct Mode is off (native DSD plays in Direct Mode only)\n");
		return -EBUSY;
	}
	err = ae7_pcm_fence(chip, "AE-7 playback prepare");
	if (err < 0)
		return err;
	err = creative_ae9_stream_reset(chip, base);
	if (err)
		return err;
	if (dsd) {
		buf_size = runtime->buffer_size * AE9_DSD_HW_FRAME;
		period_size = runtime->period_size * AE9_DSD_HW_FRAME;
	}

	n = ae9_bdl_build(chip->playback_bdl, runtime->dma_addr, period_size, runtime->periods,
			  !runtime->no_period_wakeup);
	if (n < 0)
		return n;
	wmb();

	ctl = readl(chip->hda_regs + base + AZX_REG_SD_CTL);
	ctl &= ~(0xf << 20);
	ctl |= (CREATIVE_PCM_STREAM_TAG & 0xf) << 20;
	writel(ctl & SD_CTL_WMASK, chip->hda_regs + base + AZX_REG_SD_CTL);
	wmb();
	creative_hda_writel(chip, base + AZX_REG_SD_CBL, buf_size);
	creative_hda_writew(chip, base + AZX_REG_SD_LVI, n - 1);
	creative_hda_writew(chip, base + AZX_REG_SD_FORMAT, format);
	ae9_fifo_prepare(&chip->pb_fifo, format,
			 dsd ? AE9_DSD_HW_FRAME : frames_to_bytes(runtime, 1), runtime->rate);
	creative_hda_writel(chip, base + AZX_REG_SD_BDLPL, lower_32_bits(chip->playback_bdl_dma));
	creative_hda_writel(chip, base + AZX_REG_SD_BDLPU, upper_32_bits(chip->playback_bdl_dma));
	ae9_dma_trace_prep(chip, "AE-7 playback", base, substream, chip->playback_bdl_dma, n);

	if (dsd)
		return ae7_dsd_prepare(chip, runtime);
	/* native DSD64 on from this open's last stream: off before any PCM start */
	if (chip->dsd_active)
		ae9_dsd_leave(chip, "PCM stream");
	if (!chip->pcm_start_sent || chip->pcm_start_fmt != format ||
	    chip->pcm_start_rate != runtime->rate) {
		err = creative_ae7_play_start(chip, runtime->rate, format);
		if (err < 0)
			return err;
		chip->pcm_start_sent = 1;
		chip->pcm_start_rate = runtime->rate;
		chip->pcm_start_fmt = format;
	}
	chip->pb_format = format;
	ae9_spdif_out_apply(chip);	/* optical again (the mirror is the DSP's: a failed send retried) */
	return 0;
}

/*
 * The trigger: the stream's RUN. Native DSD64 (as the AE-9's): the I2S
 * wrapper's output follows the stream (ae7_dsd_run()); a DSD stream whose
 * DSD went off after its prepare (an abort raced it) gets -EPIPE (an
 * xrun: the player prepares again) instead of silence.
 */
static int creative_ae7_pcm_trigger(struct snd_pcm_substream *substream, int cmd)
{
	struct creative_chip *chip = snd_pcm_substream_chip(substream);
	unsigned int base = chip->playback_stream_base;
	bool dsd = ae9_pcm_is_dsd(substream->runtime) && READ_ONCE(chip->dsd_active);

	if ((cmd == SNDRV_PCM_TRIGGER_START || cmd == SNDRV_PCM_TRIGGER_PAUSE_RELEASE ||
	     cmd == SNDRV_PCM_TRIGGER_RESUME) && ae9_pcm_is_dsd(substream->runtime) && !dsd)
		return -EPIPE;

	switch (cmd) {
	case SNDRV_PCM_TRIGGER_START:
	case SNDRV_PCM_TRIGGER_PAUSE_RELEASE:
	case SNDRV_PCM_TRIGGER_RESUME:
		if (creative_ae9_dead(chip) || (!READ_ONCE(chip->pb_format) && !dsd))
			return -ENODEV;
		if (creative_ae9_stream_start(chip, base))
			return -ENODEV;
		if (cmd == SNDRV_PCM_TRIGGER_START)
			ae9_fifo_start(chip, &chip->pb_fifo, base);
		if (dsd)
			ae7_dsd_run(chip, true);
		break;
	case SNDRV_PCM_TRIGGER_STOP:
	case SNDRV_PCM_TRIGGER_PAUSE_PUSH:
	case SNDRV_PCM_TRIGGER_SUSPEND:
		if (dsd)
			ae7_dsd_run(chip, false);
		creative_ae9_stream_stop(chip, base);
		break;
	default:
		return -EINVAL;
	}
	return 0;
}

static const struct snd_pcm_ops creative_ae7_pcm_ops = {
	.open		= creative_ae7_pcm_open,
	.close		= creative_ae7_pcm_close,
	.hw_params	= creative_ae7_pcm_hw_params,
	.hw_free	= creative_ae7_pcm_hw_free,
	.prepare	= creative_ae7_pcm_prepare,
	.trigger	= creative_ae7_pcm_trigger,
	.pointer	= creative_ae9_pcm_pointer,
};

/* the same with the AE-9's DSD copy and silence ops: streams opened with native DSD64 offered */
static const struct snd_pcm_ops creative_ae7_pcm_dsd_ops = {
	.open		= creative_ae7_pcm_open,
	.close		= creative_ae7_pcm_close,
	.hw_params	= creative_ae7_pcm_hw_params,
	.hw_free	= creative_ae7_pcm_hw_free,
	.prepare	= creative_ae7_pcm_prepare,
	.trigger	= creative_ae7_pcm_trigger,
	.pointer	= creative_ae9_pcm_pointer,
	.copy		= creative_ae9_pcm_copy,
	.fill_silence	= creative_ae9_pcm_fill_silence,
};

/*
 * Recording (kit 10): the Line-in / Mic-in jack (pin 0x12, its only
 * connection ADC 0x07; the Audio Control Module's mic lead plugs in there
 * too), Windows' AE-7 recording verb for verb (W3 part 1, 32 starts): the
 * AE-9's capture as it is (creative_ae9_cap_ops: input stream 0, tag 1;
 * creative_ae9_cap_start(): the level block once per DSP load, then the
 * user's level, the DSP's output unmuted, ADC 0x07's format, the VIP source
 * read, the bind; the stop: unmuted, unbound, read). Windows' AE-7 level
 * block has the AE-9's steps and ends at the user's level; the AE-9's ends
 * where Windows' AE-7 slider at 100 % sets it (left +9 dB, right +8.98 dB,
 * W3 part 2: "Capture Volume" 99, the default), and a lower level is sent
 * after it. The rate is ADC 0x07's format word only:
 * 44.1, 48 and 96 kHz as Windows recorded them; 16 and 88.2 kHz offered
 * untested (both in ADC 0x07's rate list, param 0x0a = 0x000a01e4).
 * Kit 11, CrystalVoice (the AE-9's code: Windows' AE-7 sends the AE-9's
 * messages, W3 part 2): an effect on at the open offers 48 kHz only, as
 * the AE-9 (Windows records 0x31 with it); the prepare routes the voice
 * processor in before the bind, the release out ~30 ms after the unbind
 * (creative_ae9_cap_start(), creative_ae9_cap_hw_free()), both under
 * path_mutex, as a control's change (creative_ae9_cv_apply(), the fx_lock
 * op). The AE-9's DSP mic monitor (AE9_CAP_MIC_MON: the AE-5's since
 * 2026-12-20, the AE-7's since 0.15); its re-apply at the close
 * (creative_ae9_cap_close()) runs under path_mutex here. The AE-7's
 * Line-In recording (ADC 0x08) takes ADC 0x07 from the monitor as a mic
 * recording does (pcm.c's prepare unbinds it) and the close gives it back.
 */
#define AE7_CAP_RATES	(SNDRV_PCM_RATE_16000 | SNDRV_PCM_RATE_44100 | SNDRV_PCM_RATE_48000 | \
			 SNDRV_PCM_RATE_88200 | SNDRV_PCM_RATE_96000)

/*
 * The input select's mode, applied first when the card doesn't hold it yet
 * (a change waiting for the heartbeat, or a bring-up's Mic since); under
 * path_mutex. -EIO: the switch wasn't acknowledged (the recording would hear
 * the other input).
 */
static int ae7_cap_input(struct creative_chip *chip)
{
	if (chip->ae7.input_sent != chip->ae7.input && creative_ae7_input(chip))
		return -EIO;
	return 0;
}

/*
 * The open (under path_mutex, as the input select's put: a switch never
 * lands between the mode read here and the recording): the mode applied,
 * then the converter it records from, for the whole open (kept in
 * chip->cap_adc: the start, the bind and the stop use it): Microphone ADC
 * 0x07 (the AE-9's capture, CrystalVoice's 48 kHz rule), Line-In ADC 0x08
 * (W6.4; Windows' Line-In formats: 16-96 kHz, W6 screenshot; no
 * CrystalVoice: it is the mic's voice processor). The AE-5: ADC 0x07 for
 * all three of its inputs (ae5_input(): Line-In is the mic's converter in
 * line mode, Front Microphone the mic's with the header's jack), cap_adc
 * left 0; Line-In's formats as the AE-7's (16-96 kHz), no CrystalVoice
 * (AE9_CV_WANT() is false with it picked).
 */
static int creative_ae7_cap_open(struct snd_pcm_substream *substream)
{
	struct snd_pcm_runtime *runtime = substream->runtime;
	struct creative_chip *chip = snd_pcm_substream_chip(substream);
	bool line;
	int err = ae7_pcm_ready(chip);

	if (err < 0)
		return err;
	mutex_lock(&chip->ae7.path_mutex);
	err = ae7_cap_input(chip);
	if (err < 0) {
		mutex_unlock(&chip->ae7.path_mutex);
		ae7_info_ratelimited(chip, "recording refused: the input select isn't acknowledged\n");
		return err;
	}
	line = chip->ae7.input == AE7_IN_LINE;
	err = creative_ae9_cap_open(substream);
	if (!err)
		chip->cap_adc = line && !ae9_is_ae5(chip) ? AE7_NID_LINE_ADC : 0;
	mutex_unlock(&chip->ae7.path_mutex);
	if (err < 0 || (!line && AE9_CV_WANT(chip)))
		return err;
	runtime->hw.rates = AE7_CAP_RATES;
	runtime->hw.rate_min = 16000;
	runtime->hw.rate_max = 96000;
	return 0;
}

/*
 * The AE-9's close; the converter back to the mic's first, under path_mutex
 * as the open: the AE-9's close re-binds a converter for the Mic Monitor
 * (creative_ae9_mic_monitor_apply() -> creative_ae9_capture_seq() ->
 * cap_nid()), and that must be the mic's ADC 0x07, never a closed Line-In
 * recording's ADC 0x08 (the hw_free before the close already unbound it)
 */
static int creative_ae7_cap_close(struct snd_pcm_substream *substream)
{
	struct creative_chip *chip = snd_pcm_substream_chip(substream);
	int err;

	mutex_lock(&chip->ae7.path_mutex);
	chip->cap_adc = 0;
	err = creative_ae9_cap_close(substream);
	mutex_unlock(&chip->ae7.path_mutex);
	return err;
}

/*
 * The record start and stop send the DSP's output unmute (0x96/0x3a = 0);
 * under ae7.path_mutex it never lands inside an output switch's own mute
 * (creative_ae7_select() from the heartbeat, which holds it). The prepare:
 * the AE-9's (its start block once per open), with the DSP up; a Line-In
 * recording first puts Line-In back on a card that came up since in Mic (a
 * resume: the heartbeat doesn't switch under an open recording). The AE-5
 * checks at every prepare (its Line-In and Front Microphone keep cap_adc
 * 0): nothing is sent when the card holds the mode.
 */
static int creative_ae7_cap_prepare(struct snd_pcm_substream *substream)
{
	struct creative_chip *chip = snd_pcm_substream_chip(substream);
	int err = ae7_pcm_ready(chip);

	if (err < 0)
		return err;
	mutex_lock(&chip->ae7.path_mutex);
	err = chip->cap_adc || ae9_is_ae5(chip) ? ae7_cap_input(chip) : 0;
	if (!err)
		err = creative_ae9_cap_prepare(substream);
	mutex_unlock(&chip->ae7.path_mutex);
	return err;
}

/* the release: the AE-9's (the stop block when a start was sent) */
static int creative_ae7_cap_hw_free(struct snd_pcm_substream *substream)
{
	struct creative_chip *chip = snd_pcm_substream_chip(substream);
	int err;

	mutex_lock(&chip->ae7.path_mutex);
	err = creative_ae9_cap_hw_free(substream);
	mutex_unlock(&chip->ae7.path_mutex);
	return err;
}

static const struct snd_pcm_ops creative_ae7_cap_ops = {
	.open		= creative_ae7_cap_open,
	.close		= creative_ae7_cap_close,
	.hw_params	= creative_ae9_cap_hw_params,
	.hw_free	= creative_ae7_cap_hw_free,
	.prepare	= creative_ae7_cap_prepare,
	.trigger	= creative_ae9_cap_trigger,
	.pointer	= creative_ae9_cap_pointer,
};

/*
 * What U Hear (kit 10): PCM device 2, as the AE-9's (hw:AE7,2), on the
 * AE-9's extra-capture code and row (ae9_xcaps[AE9_XCAP_WUH]: codec 1's
 * ADC 0x0a, input stream 2, tag 3). Windows' AE-7 What U Hear (W3 part 2,
 * seven streams, DSP and Direct Mode): the DSP's output unmuted (0x96/0x3a
 * = 0), ADC 0x0a's format, the bind; the stop: unmuted, unbound. No VIP
 * read, no router, ChipIO, connection-point or DSP set-up in either mode.
 * 44.1 and 48 kHz (both recorded on the AE-7), stereo. In DSP mode it is
 * the DSP's output after SBX (Windows' with Smart Volume on: +13.5 dB on a
 * -30 dBFS tone); in Direct Mode the stream as played, level-exact (W3.20:
 * -30.1 dBFS for -30).
 *
 * 6 channels (W7, s3boun3t): Windows' Dolby / DTS encoder loop records What
 * U Hear as 48 kHz / 24-bit / 6 ch, ADC 0x0a's format 0x35 and the bind,
 * nothing else (no DSP message, ChipIO or router: W7 seq 13926-13928,
 * 14050-14052), which is the shared code's 6-channel path. At 48 kHz only:
 * Windows recorded 6 channels at no other rate, and the AE-7's 44.1 kHz
 * What U Hear is proven in stereo only.
 */
#define AE7_WUH_6CH_RATE	48000

static bool ae7_wuh_ok(unsigned int rate, unsigned int ch)
{
	if (ch == 6)
		return rate == AE7_WUH_6CH_RATE;
	return ch == 2 && (rate == 44100 || rate == 48000);
}

/* 6 channels: 48 kHz only */
static int ae7_wuh_rule_rate(struct snd_pcm_hw_params *params, struct snd_pcm_hw_rule *rule)
{
	struct snd_interval *ch = hw_param_interval(params, SNDRV_PCM_HW_PARAM_CHANNELS);
	struct snd_interval *rate = hw_param_interval(params, SNDRV_PCM_HW_PARAM_RATE);
	struct snd_interval t;

	if (ch->min <= 2)
		return 0;
	snd_interval_any(&t);
	t.min = t.max = AE7_WUH_6CH_RATE;
	t.integer = 1;
	return snd_interval_refine(rate, &t);
}

/* a rate other than 48 kHz: stereo only */
static int ae7_wuh_rule_ch(struct snd_pcm_hw_params *params, struct snd_pcm_hw_rule *rule)
{
	struct snd_interval *ch = hw_param_interval(params, SNDRV_PCM_HW_PARAM_CHANNELS);
	struct snd_interval *rate = hw_param_interval(params, SNDRV_PCM_HW_PARAM_RATE);
	struct snd_interval t;

	if (snd_interval_test(rate, AE7_WUH_6CH_RATE))
		return 0;
	snd_interval_any(&t);
	t.max = 2;
	return snd_interval_refine(ch, &t);
}

static int creative_ae7_wuh_open(struct snd_pcm_substream *substream)
{
	struct snd_pcm_runtime *runtime = substream->runtime;
	int err = ae7_pcm_ready(snd_pcm_substream_chip(substream));

	if (err < 0)
		return err;
	err = creative_ae9_xcap_open(substream);	/* 2 or 6 channels */
	if (err < 0)
		return err;
	runtime->hw.rates = SNDRV_PCM_RATE_44100 | SNDRV_PCM_RATE_48000;
	runtime->hw.rate_min = 44100;
	runtime->hw.rate_max = 48000;
	err = snd_pcm_hw_rule_add(runtime, 0, SNDRV_PCM_HW_PARAM_RATE, ae7_wuh_rule_rate, NULL,
				  SNDRV_PCM_HW_PARAM_CHANNELS, -1);
	if (!err)
		err = snd_pcm_hw_rule_add(runtime, 0, SNDRV_PCM_HW_PARAM_CHANNELS, ae7_wuh_rule_ch,
					  NULL, SNDRV_PCM_HW_PARAM_RATE, -1);
	return err;
}

/* the DSP's output unmuted, as the recording's (under path_mutex: creative_ae7_cap_prepare()) */
static void ae7_wuh_unmute(struct creative_chip *chip)
{
	mutex_lock(&chip->ae7.path_mutex);
	creative_ae7_stream_unmute(chip);
	mutex_unlock(&chip->ae7.path_mutex);
}

/* Windows' start: the DSP's output unmuted, then the AE-9's (ADC 0x0a's format, the bind) */
static int creative_ae7_wuh_prepare(struct snd_pcm_substream *substream)
{
	struct creative_chip *chip = snd_pcm_substream_chip(substream);
	struct snd_pcm_runtime *runtime = substream->runtime;
	int err = ae7_pcm_ready(chip);

	if (err < 0)
		return err;
	if (!ae7_wuh_ok(runtime->rate, runtime->channels))	/* the open's rules */
		return -EINVAL;
	ae7_wuh_unmute(chip);
	return creative_ae9_xcap_prepare(substream);
}

/* Windows' stop: the DSP's output unmuted, then the AE-9's release (ADC 0x0a unbound) */
static int creative_ae7_wuh_hw_free(struct snd_pcm_substream *substream)
{
	struct creative_chip *chip = snd_pcm_substream_chip(substream);

	if (!ae7_pcm_ready(chip))
		ae7_wuh_unmute(chip);
	return creative_ae9_xcap_hw_free(substream);
}

static const struct snd_pcm_ops creative_ae7_wuh_ops = {
	.open		= creative_ae7_wuh_open,
	.close		= creative_ae9_xcap_close,
	.hw_params	= creative_ae9_xcap_hw_params,
	.hw_free	= creative_ae7_wuh_hw_free,
	.prepare	= creative_ae7_wuh_prepare,
	.trigger	= creative_ae9_xcap_trigger,
	.pointer	= creative_ae9_xcap_pointer,
};

/* PCM device 2, What U Hear (creative_ae9_xcap_new()'s, with the board's name and the AE-7's ops) */
static void creative_ae7_wuh_new(struct creative_chip *chip)
{
	const char *wname = ae9_is_ae5(chip) ? "AE-5 What U Hear" : "AE-7 What U Hear";
	struct snd_pcm *pcm;
	int ret;

	ret = snd_pcm_new(chip->card, wname, AE9_XCAP_WUH + 1, 0, 1, &pcm);
	if (ret < 0) {
		ae7_warn(chip, "What U Hear device not added (%d)\n", ret);
		return;
	}
	pcm->private_data = chip;
	ae9_pcm_track(chip, pcm);
	pcm->private_free = creative_ae9_xcap_pcm_free;
	chip->xcap[AE9_XCAP_WUH].chip = chip;
	strscpy(pcm->name, wname, sizeof(pcm->name));
	snd_pcm_set_ops(pcm, SNDRV_PCM_STREAM_CAPTURE, &creative_ae7_wuh_ops);
	snd_pcm_lib_preallocate_pages_for_all(pcm, SNDRV_DMA_TYPE_DEV, chip->dev,
					      ae9_dma_size(chip, CREATIVE_PCM_BUF_MAX),
					      ae9_dma_size(chip, CREATIVE_PCM_BUF_MAX));
	ae7_info(chip, "PCM device 2: What U Hear (ADC 0x0a): stereo at 44.1/48 kHz, 6 channels at 48 kHz\n");
}

/*
 * The AE-7's PCM devices (creative_ae9_pcm_init()'s, the board's pcm_init
 * op): device 0, playback and (kit 10) recording, with the AE-9's
 * "Capture Bit Depth", native DSD64 in Direct Mode (pcm_dsd and ae7_dsd); device 2,
 * What U Hear (kit 10); device 4, optical out (kit 12). 5.1 on the Rear
 * and Center / Subwoofer jacks is a later phase (docs/dev/AE7.md). The
 * AE-5: devices 0, 2 and 4, "AE-5 Analog", Direct Mode at 48-384 kHz,
 * optical out as the AE-7's (AE5_BOARD_CAPS).
 */
int creative_ae7_pcm_init(struct creative_chip *chip)
{
	const char *pname = ae9_is_ae5(chip) ? "AE-5 Analog" : "AE-7 Analog";
	struct snd_pcm *pcm;
	int ret;

	ret = snd_pcm_new(chip->card, pname, 0, 1, 1, &pcm);
	if (ret < 0) {
		dev_err(chip->dev, "snd_pcm_new failed: %d\n", ret);
		return ret;
	}
	pcm->private_data = chip;
	ae9_pcm_track(chip, pcm);
	strscpy(pcm->name, pname, sizeof(pcm->name));
	snd_pcm_set_ops(pcm, SNDRV_PCM_STREAM_PLAYBACK, &creative_ae7_pcm_ops);
	snd_pcm_set_ops(pcm, SNDRV_PCM_STREAM_CAPTURE, &creative_ae7_cap_ops);
	snd_pcm_lib_preallocate_pages_for_all(pcm, SNDRV_DMA_TYPE_DEV, chip->dev,
					      ae9_dma_size(chip, CREATIVE_PCM_BUF_MAX),
					      ae9_dma_size(chip, CREATIVE_PCM_BUF_MAX));
	chip->pcm = pcm;
	pcm->private_free = creative_ae9_pcm_free;
	ret = snd_pcm_add_chmap_ctls(pcm, SNDRV_PCM_STREAM_PLAYBACK, ae9_chmaps, 6, 0, NULL);
	if (ret < 0)
		dev_warn(chip->dev, "channel map control not added (%d)\n", ret);
	ret = snd_ctl_add(chip->card, snd_ctl_new1(&cap_bits_control, chip));
	if (ret < 0)
		dev_warn(chip->dev, "Capture Bit Depth control not added (%d)\n", ret);
	/* optical out (kit 12, W7): the AE-9's device 4 and its switches, on
	 * codec 1's converter 0x05 (ae9_spdif_cad()). The mirror is Windows'
	 * (W7, s3boun3t): ChipIO SPDIF1_SOURCE = 1, 0x05 left idle (the
	 * board's spdif_source op, creative_ae7_core.c), not the AE-9's 0x05
	 * on the main stream's tag, which played nothing on an AE-7 (kit 14,
	 * 2026-12-03). Off by default, as the AE-9's (optical_mirror) */
	if (ae9_has(chip, AE9_CAP_OPTICAL)) {
		chip->spdif_out = spdif_out;
		ret = snd_ctl_add(chip->card, snd_ctl_new1(&spdif_out_control, chip));
		if (ret < 0)
			dev_warn(chip->dev, "Optical Out control not added (%d)\n", ret);
		chip->spdif_mirror = optical_mirror;
		ret = snd_ctl_add(chip->card, snd_ctl_new1(&spdif_mirror_control, chip));
		if (ret < 0)
			dev_warn(chip->dev, "Optical Out Mirror control not added (%d)\n", ret);
		ae9_spdif_out_apply(chip);	/* optical_mirror=1: the mirror on now */
		creative_ae9_opt_new(chip);
	}
	if (ae9_is_ae5(chip)) {
		dev_info(chip->dev, "AE-5: PCM device 0: recording from Mic In / Line In (as a mic: ADC 0x07) at 44.1/48/96 kHz; playback, 2 or 6 channels, DSP mode at 44.1/48/88.2/96 kHz; Direct Mode (stereo) at 44.1/48/88.2/96/192/384 kHz\n");
		creative_ae7_wuh_new(chip);
		if (ae9_has(chip, AE9_CAP_OPTICAL))
			dev_info(chip->dev, "AE-5: PCM device 4: optical out (converter 0x05 -> pin 0x0c, codec 1) at 44.1-96 kHz, 16/24-bit, IEC958 non-audio; mirror of the DSP's mix (ChipIO SPDIF1_SOURCE) %s\n",
				 chip->spdif_mirror ? "on" : "off");
		return 0;
	}
	ae7_info(chip, "PCM device 0: recording from Line-in / Mic-in (Microphone: ADC 0x07, Line-In: ADC 0x08) at 44.1/48/96 kHz (16 and 88.2 kHz: test)\n");
	ae7_info(chip, "PCM device 0: playback, %s, DSP mode at %s%s%s\n",
		 ae9_ae7_mode >= AE7_MODE_DIRECT ? "2 or 6 channels (6: DSP mode)" :
		 chip->ae7.ch == 6 ? "6 channels" : "2 channels",
		 ae9_ae7_mode >= AE7_MODE_DIRECT ? "44.1/48/88.2/96 kHz" : "48 kHz",
		 ae9_ae7_mode >= AE7_MODE_DIRECT ?
		 "; Direct Mode at 44.1/48/88.2/96/192/384 kHz" : "",
		 ae9_ae7_mode >= AE7_MODE_DIRECT && ae9_has(chip, AE9_CAP_DSD) ?
		 "; native DSD64 in Direct Mode (untested: ae7_dsd=1 with pcm_dsd; DSD_U32_BE, 2 ch, rate 88200)" : "");
	creative_ae7_wuh_new(chip);
	ae7_info(chip, "PCM device 4: optical out (converter 0x05, codec 1) at 44.1-96 kHz, 16/24-bit, IEC958 non-audio; mirror of the DSP's mix (ChipIO SPDIF1_SOURCE) %s\n",
		 chip->spdif_mirror ? "on" : "off");
	return 0;
}
