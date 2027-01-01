# Changelog

Driver for the Creative Sound Blaster AE-9 (out of tree). Pre-releases,
tested on two cards (IDT bridge `10e3:8111`; ASMedia bridge `1b21:1080` since 0.9.8).
Since 0.13.0 also the Sound Blaster AE-7, experimental and opt-in (tested on
three cards: two with an ASMedia bridge, one with a Tsi381).
Since 0.15.0 also the Sound BlasterX AE-5 and AE-5 Plus, experimental and
opt-in (tested on two AE-5 Plus cards).

## 0.15.4 (2027-01-01)

A small tools and docs release: the AE-5's and AE-7's on/off commands now
bring the initramfs up to date, so turning the AE-5 off no longer leaves it
with no driver at all on Fedora, openSUSE or RHEL, and the DKMS package
installs on openSUSE again. The driver itself is
0.15.3's (only its version number changed). Tested with the real
`dracut`, `update-initramfs` and `mkinitcpio` (Fedora, Debian, Ubuntu,
Arch, in containers); the round trip on a card follows.

Works with **SbAe9-SBC v0.33.0** and **SbAe9-AudioMon v0.5.9**.

### AE-5 and AE-7 (experimental)
- **`ae-ae5-enable` and `ae-ae7-enable` update the initramfs.** The
  initramfs is a copy of part of your system that starts before it, and
  dracut (Fedora, openSUSE, RHEL) puts `/etc/udev/rules.d` and
  `/etc/modprobe.d` into it. `sudo ae-ae5-enable --disable` removed the
  AE-5's opt-in files from `/etc`, but the initramfs still had them: at
  the next boot it handed the card to this driver, which (with the support
  off) left it alone, so there was no sound card at all until the
  initramfs was rebuilt (`sudo dracut -f`). Found on the developer's AE-5
  Plus. Now "on" and "off" (and the AE-7's park, `--stock` and
  `--remove-kit-files`) look into every installed kernel's initramfs and
  rebuild, with your distribution's tool (`dracut`, `update-initramfs`,
  `mkinitcpio`), only the ones whose copies differ from `/etc`; each
  rebuild can take a minute. Removing the package with the support on does
  the same. If a rebuild fails, the command to run is printed and the
  command exits with 1 (the change in `/etc` is made; run it again, or the
  printed command, before rebooting). New: `--initramfs` does only this
  step, `--no-initramfs` skips it, and `--status` (with sudo) says whether
  the initramfs is up to date. **If you turned an AE-5 or AE-7 off with
  0.15.3 or older and it has no driver now:** `sudo ae-ae5-enable
  --initramfs` (or `sudo ae-ae7-enable --initramfs`, or `sudo dracut -f`),
  then reboot.
- `scripts/restore-stock-audio.sh` (source installs) also checks the other
  installed kernels' initramfs images, not only the running kernel's.

### Packaging
- **openSUSE: the DKMS package installs again.** openSUSE's package build
  added a requirement for a kernel package providing the module
  (`kmod(snd_hda_codec_creative_ae9.ko) if kernel`), which nothing
  provides (DKMS builds the module after the install), so `zypper`
  refused the 0.15.3 `.rpm` (and COPR's Tumbleweed and Leap 16 builds) on
  any system with a kernel and offered to remove the kernel instead. The
  requirement is gone; nothing else in the package changed.

### Docs
- The AE-5's Line Out Virtualization (the Front jack plays, the card's
  headphone jack is silent) checked by ear once more.

## 0.15.3 (2026-12-31)

Effects and EQ settings now come back after a restart on every card (they
were lost when saved in Direct Mode or with SBX off), the AE-5's on-card
LED controls are there by default, and small fixes: an AE-5 Mic Gain
change no longer gets lost, the AE-7 and AE-5 read their codec ID again
before refusing the card, `ae-reload` says "back" only once the card's
controls answer, and `ae-full-dump` names its files by the card.
Card-tested on the developer's AE-9, AE-7 (both Tsi381 bridge) and AE-5
Plus.

Works with **SbAe9-SBC v0.33.0** and **SbAe9-AudioMon v0.5.9**.

### All cards
- **Effects and EQ settings come back after a restart.** The driver greyed
  out the effects controls that don't act at the moment: all of them with
  Direct Mode on, and the effects with SBX off. `alsactl`, which saves the
  mixer at shutdown and puts it back at boot, saves a greyed-out control
  as inactive and never puts it back. So whatever was greyed out when the
  settings were saved came back at its default after the next restart (or
  `ae-reload`), and the next save kept the default: on the AE-9 a shutdown
  in Direct Mode (its default) lost SBX, Speaker Config, the effects and
  the EQ; on the AE-7 and AE-5 a shutdown after something played in Direct
  Mode lost the same; on every card the effect levels were lost when SBX
  was off. This has been so since the effects controls came in (November
  2026). No control is greyed out any more: a control that doesn't act
  keeps what it's given, and the DSP gets it once it acts, as before. On
  the AE-9, "SBX Switch" set with Direct Mode on is now kept for DSP mode
  instead of refused (nothing is sent to the card then, and the SBX light
  stays dark until Direct Mode goes off); the AE-7 and AE-5 still lock it
  while Direct Mode plays, and the head unit's SBX button still does
  nothing in Direct Mode. Settings already lost have to be set once more.
  Card-tested on the developer's AE-5 Plus (the EQ back after a reload and
  after a cold boot with the power off) and AE-9 (SBX kept in Direct Mode
  through a reload).
- **`ae-reload` says "back" only once the card's controls answer.** It
  printed "done: ..., card ... back" as soon as the card registered, a
  moment before its mixer controls could be opened (a script that read a
  control right after needed `sleep 3`). It now waits, up to 30 s, until
  `amixer` reads the card's "Card Answering" control, and only then starts
  PipeWire and alsa-state again and says "back"; if the controls don't
  answer in time it says so, with the command to try, and exits with 1.
- **`ae-full-dump` saves to `~/ae-dumps/`, the files named by the card:**
  `ae9-dump-<time>.txt`, `ae7-dump-<time>.txt` or `ae5-dump-<time>.txt`,
  and `--report` likewise (`ae7-report-<time>/` and
  `ae7-report-<time>.tar.gz` on an AE-7). Until now every card's went to
  `~/ae9-dumps/ae9-...`. For one release `~/ae9-dumps` still finds the new
  files: when nothing has that name it's made a link to `~/ae-dumps`; a
  `~/ae9-dumps` folder you already have keeps your older dumps, is left as
  it is, and the dump says where the new file went. `AE9_DUMP_DIR` and the
  `ae9-full-dump` name work as before.
- The kernel log now shows a failed codec subsystem read at load, and one
  that answers the vendor ID again ("perhaps a stale answer"); both were
  silent before.

### Sound BlasterX AE-5 / AE-5 Plus
- **The on-card LED controls are there by default.** `ae5_led` now
  defaults to 1, so "AE-5 On-Card LEDs", "LED Switch" and "LED
  Brightness" exist without setting the option. The driver still writes
  nothing to the LEDs until one of the controls is written: they keep
  their power-on colour (or the one Windows left) as before. `ae5_led=0`
  takes the controls away and leaves the LEDs alone, as the old default
  did. Card-tested on the developer's AE-5 Plus (colours, brightness, the
  switch, a reload; and the controls there with no option set, a saved
  colour put back at load).
- **Mic Gain changed while the driver switches the input keeps its
  value.** When "Multipurpose Input Select" changes (Microphone, Line-In,
  Front Microphone), the driver switches the input and sends the Mic Gain
  again at the end. A Mic Gain change in the middle of that switch (tens
  of milliseconds) was sent, then overwritten with the old value: the
  control showed the new gain while the card kept the old one (up to 20 dB
  apart) until the next change. Now the last value set is the one the card
  keeps. Card-tested on the developer's AE-5 Plus (three runs of 50 input
  switches, each with a gain change inside it: the card always ended at
  the control's value).
- The kernel log line for an optical out started while Direct Mode at
  44.1/88.2 kHz holds the S/PDIF transmitter names that cause; it named
  native DSD first, which the AE-5 doesn't have. The wording only.

### Sound Blaster AE-7 and AE-5
- **A codec ID read that fails at load is read again before the card is
  refused.** An AE-7 loaded in the same second it was unloaded once got
  the codec's vendor ID back for its subsystem ID, then no answer, and
  the driver refused the card ("codec 1 subsystem 0x00000000 ... stopping")
  until the next reload. When codec 1's subsystem read fails or isn't the
  card's, the driver now waits 100 ms, sets the codec command interface up
  again as at the start of the load, and reads it once more; it refuses the
  card only if that read fails or is wrong too, so another card is still
  refused. Both reads are logged. Card-tested with 20 reloads each on the
  developer's AE-7 and AE-5 Plus (all came back; the stale answer showed up
  once on the AE-7, the card came up).
- **Reading the driver's debug status while the card comes back from a
  suspend no longer gets in the way of its start-up.** `ae-full-dump` (or
  reading the debugfs `state` file) during a resume read the card's pins
  and router slots while the start-up was still sending its own commands,
  so a read could land in the middle of one of them and the start-up could
  fail or come up wrong. Those lines now say "not read now" until the card
  is up, as the rest of the file already did. Card-tested on the developer's AE-7 (3 suspends
  with the status read in a loop: each start-up clean).

### Sound Blaster AE-7
- **`ae7=` takes only the values it knows.** With `ae7=6` or more the
  driver took the card, set it up halfway and then refused it, touching
  the card's controller on the way out. Anything but 1-5 now counts as 0
  (the support off, with the usual line in the kernel log), as the AE-5's
  `ae5=` has since 0.15.0.

## 0.15.2 (2026-12-30)

The AE-7's optical out keeps playing alongside Direct Mode at 44.1 and
88.2 kHz, no click at the first sound after a load on any card, headphone
profiles sent whole (1026 words), and a safer AE-7 / AE-5 opt-in: never
without the DSP firmware, with the card handed to the kernel's driver
where it can run it, and one fallback line for every card. Card-tested on
the developer's AE-9, AE-7 (both Tsi381 bridge) and AE-5 Plus.

Works with **SbAe9-SBC v0.32.1** and **SbAe9-AudioMon v0.5.9**. Both know
the AE-7's optical out keeps playing in Direct Mode at 44.1 and 88.2 kHz
(SbAe9-SBC v0.32.0 and AudioMon v0.5.8 work too, but still call it silent
there), and AudioMon v0.5.9 says when an opted-in AE-7 or AE-5 waits for
the DSP firmware.

### Sound Blaster AE-7
- **Optical out keeps playing while Direct Mode plays 44.1 or 88.2 kHz.**
  Until now the driver silenced the optical out (device 4) whenever
  Direct Mode played at these rates, without an error, and it stayed
  silent until a stream at another rate or in DSP mode. That rule rested
  on the guess that both share one S/PDIF transmitter; a card test showed
  they don't: the optical out kept its own 48 kHz stream, bit for bit,
  while Direct Mode played 44.1 and 88.2 kHz, in either start order, and
  the analog output stayed clean. Native DSD64 still silences the optical
  out while it plays (not tested yet), and so does the AE-5's Direct Mode
  at 44.1/88.2 kHz until it's tested on an AE-5. The driver now also
  reads the optical converter back where it does silence it, and the
  kernel log and debugfs say when it's silenced. Card-tested on the
  developer's AE-7 (Tsi381 bridge).

### All cards
- **Headphone profiles: the right ear's last two coefficients are now
  sent too.** The card's DSP keeps 513 coefficients per ear. 0.15.1
  lined both ears up but still sent 1024 words, so the right ear's
  coefficients 512 and 513 kept whatever the DSP had there (0 when read
  on an AE-7 after a start-up: one tail coefficient of the filter
  missing, at most about 0.13 dB of response change). The driver now sends both ears whole,
  1026 words, with every profile on every card: the 513th coefficient
  that Creative's 512-per-ear files leave out is the first one again
  (all of them are symmetric around the middle), for the left ear as
  since 0.15.1 and now for the right ear too. The upload checks the
  right ear's last coefficients after it (13 words read back, was 11).
  Found by Kyrandar, with 1026-word uploads read back in full and a
  measurement after the DSP's filter on his AE-7 that fits 513
  coefficients per ear and misses with 512 or 511 (about 1.4 dB RMS,
  up to 4.5 dB, with full 513-coefficient profiles).
- **Custom headphone profiles of 513 + 513 coefficients** (1026 words,
  left then right) are taken as they are: such a file fills both of the
  DSP's banks exactly and needn't be symmetric. Told apart from the
  512 + 512 files by its size in the file's header, not by its name.
  `ae-hp-profile show` and `install` take them (`make` still writes
  512 + 512, which works with every driver); older drivers refuse them
  (the profile stays off). Kyrandar's format and his patch.
  Checked on the developer's AE-7 (all 1026 words read back), AE-9 (the
  upload's read-back, and by ear) and AE-5 Plus (the upload's read-back).
- **No click (and no silent first track in VLC) at the first sound after
  the driver loads.** When a card appeared, PipeWire test-opened every
  profile, and Pro Audio opened the card with 6 channels, so the first
  real stream rebuilt the DSP path and the card clicked. A WirePlumber
  rule (`52-ae9-acp-probe.conf`) now has Pro Audio test-open in stereo,
  and the card profile sets test-open 5.1 first and stereo last.
  Card-tested on the developer's AE-9, AE-7 and AE-5 Plus. TROUBLESHOOTING
  has the details.
- The old command names (`ae9-reload`, `ae9-ae7-enable`, ...) stay as links
  to the `ae-` ones until 0.16.0 at the earliest (0.15.1 said "0.15.1
  only"), so scripts and the apps that still use them keep working.
- Packaging: the DKMS, AUR and Debian packages copy only the driver's own
  sources, not a generated Kbuild file from an already built tree (the
  published packages were not affected). Reported by s3boun3t.

### Checked on an AE-7 since 0.15.1
- 0.15.1's AE-7 changes, tested then on the AE-5 (the same code), ran on
  the developer's AE-7: Direct Mode's lock wait at 44.1 kHz (the start of
  a track plays in full: 6 of 6 beeps, the DAC locked after 331 ms), the
  headphone profile's left-ear tap, suspend and resume (3 times), and two
  cold and two warm boots.

### AE-7 and AE-5 opt-in (hand-over to the in-tree driver)
- **Without the DSP firmware the opt-in no longer leaves a card with no
  driver.** The driver never starts an AE-7 or AE-5 without the firmware,
  and the opt-in files now check for it first: until it's installed, an
  AE-5 and an AE-7 behind a Tsi381 bridge stay with the in-tree driver
  (an AE-7 behind any other bridge, which the in-tree driver can't run,
  still gets none). Before, an opted-in card on a system without the
  firmware ended up with no driver at all.
- **One fallback line for every card.** With more than one card opted in,
  only the first card's modprobe fallback was used, so an AE-5 opt-in
  from 0.15.0-0.15.1 could leave an AE-7 without a driver.
  Both cards now install the same fallback.
- **Upgrades replace the opt-in files from earlier releases** (when they
  are unchanged), and record whether each card was on, so a later
  removal of the package puts things back as they were.
- **Firmware installed before 0.10.1** (directly in /lib/firmware) is
  copied into creative-ae9/ by `ae-ae7-enable` / `ae-ae5-enable` (and
  `--migrate`); the old copies stay.
- **`--status` says who has the card and why**: the firmware first, a
  card waiting for it, a card with no driver, and a warning when another
  card's fallback comes first.
- The AE-7 opt-in matches the card's PCI subsystem vendor too, and the
  driver's notices name `ae-ae7-enable` / `ae-ae5-enable`.

## 0.15.1 (2026-12-26)

Direct Mode keeps the start of a track on all three cards, faster Direct
Mode starts on the AE-9, a fix for issue #5 (the rear right speaker silent
in DSP mode after a start-up), and on the AE-5 Line-In, Front Microphone,
the front-panel header's reports and the on-card LEDs (opt-in). Card-tested
on the developer's AE-9 and AE-5 Plus. The changes for the AE-7 in this
release are the same code as the AE-5's and were tested on the AE-5; an
AE-7 card session follows.

Works with **SbAe9-SBC v0.32.0** and **SbAe9-AudioMon v0.5.8**.

### Sound Blaster AE-9
- **Direct Mode no longer cuts off the start of a track at 44.1, 88.2
  and 176.4 kHz.** These rates reach the card's DAC over an internal
  S/PDIF link, and the driver rebuilt that link at every stream start, so
  the DAC lost its input and stayed silent until it locked again: up to
  0.8 s of the track was lost after a rate change, and some of it even
  when the rate stayed the same. The driver now keeps the link between
  streams at the same rate, as Windows does, and after a rate change it
  waits for the DAC to lock before the stream starts (one more read when
  it already is). The start now plays in full; after a change into the
  44.1 kHz family it begins about half a second later instead. New
  option `dac_lock_wait_ms` (default 1000, at most 2000; 0 = don't wait).
  Checked on an AE-9 with a cable loop and by ear (six beeps at the start
  of a 44.1 kHz file: 3 heard before, 6 after).
- **Faster stream starts in Direct Mode after a rate or output change.**
  The driver sent the DAC's full list of 12 settings (13 at 44.1 kHz) at
  every such start, about a quarter of a second of commands. It now
  sends them the way Windows does: the output settings only when the
  output changed, and at a rate change only the DAC's input and sync
  settings (2 or 3 commands), after the new clock. A start after a rate
  change now takes about 0.1 s at 96 kHz and 0.17 s at 48 kHz, instead
  of about 0.35 s (measured on an AE-9: 93 vs 336 ms, 166 vs 371 ms);
  after a change into 44.1 kHz about 0.6 s instead of 1.1 s, most of it
  the DAC's own lock (above). This also helps players that react badly
  to a slow start (VLC could drop half a second near the start of the
  first track after a rate change); VLC can still do it at 384 kHz,
  where opening the device takes longer by itself. New option
  `dac_start_win` (default 1; 0 = the old way).

- **Rear Right could go silent in DSP mode after a start-up, a resume
  from suspend or a reload** (issue #5, reported by AODSK451). With Direct
  Mode off one speaker (the rear right every time) stayed silent, through
  Direct Mode round trips, Speaker Config changes and its own level, until
  the driver was reloaded; Direct Mode still played it. At every start-up
  the card's own controller passes each output's first volume to the DSP
  as a mute and then an unmute, and when the DSP is busy it can drop the
  unmute without telling anyone, so that output stayed muted inside the
  DSP. The driver now checks the DSP's six speaker volumes after each
  start-up and sets a stuck one back to 0 dB, with a kernel warning
  ("AE-9: the DSP's speaker volume of RR -200 dB after the start-up ...
  now 0 dB"; see [Troubleshooting](docs/TROUBLESHOOTING.md#known-issues)),
  and it now waits for the card to pass on each of those first volumes
  before it sends the next one. Checked on an AE-9: 31 start-ups (20
  reloads, 10 suspend/resume cycles and the install reload) hit it 7
  times, always the rear right, and the check set it back each time; the
  rear right played after every start-up.

- The kernel log no longer says "SBX: the DSP's input path is not active
  in the router: no audio in DSP mode" when a playing stream switches to
  DSP mode and plays fine. It was a false alarm (the check read the router
  before the router chip had finished; noted as known since 0.12.12). The
  warning still shows when DSP mode is up and the path really is missing.

### Sound Blaster AE-9 and AE-7
- Headphone profiles: the right ear played one sample (21 µs at 48 kHz)
  ahead of the left, with every profile, Creative's and custom ones. The
  card's DSP keeps 513 coefficients per ear, and the profile files (512
  per ear) were sent as they are, as Windows does: the left ear took the
  right ear's first coefficient as its last one, and the right ear started
  one coefficient in. The driver now lays them out the way the DSP reads
  them, in the same upload. Found by Kyrandar in the DSP firmware; checked
  on an AE-9 with impulse profiles and a cable loop (right ear 1.0 sample
  early before, 0.0 after).

### Sound Blaster AE-7 and AE-5
- **Direct Mode no longer cuts off the start of a track after a change
  into 44.1 or 88.2 kHz.** As on the AE-9, these rates reach the DAC
  over an internal S/PDIF link, and after a rate change the DAC needs a
  moment to lock to it. The AE-5 played the first part of the track into
  a DAC that hadn't locked yet (one of six beeps at the start of a
  44.1 kHz file was missing), and the AE-7 kept its DAC muted until the
  lock while the track already played. The driver now waits for the lock
  before the stream starts, with the AE-9's option `dac_lock_wait_ms`
  (default 1000, at most 2000; 0 = don't wait), so the track plays in full
  and starts a little later instead. Both cards already kept the link
  between streams at the same rate and sent only the DAC's input settings
  at a rate change, as Windows does, so nothing else changes there.
  Checked on the developer's AE-5 Plus by ear: six beeps at the start of
  a 44.1 kHz file after a change from 48 kHz, 5 heard before, 6 after; the
  DAC locked about 0.1 s after the link was set up. Not yet checked on an
  AE-7.
- **Plug reports after a rare start-up repair.** When the start-up has to
  run its repair step (the recovery cycle; on the AE-5 seen twice in about
  35 start-ups), plug reports from the card's Front and Rear jacks, and on
  the AE-5 from the front-panel headphone jack, could stop until the next
  start-up (resume or driver reload). Fixed: the start-up sets those jacks
  up again after the repair. Found in a code review; the repair didn't
  run during the card tests since, so the fix itself hasn't been seen on
  a card yet.

### Sound BlasterX AE-5 / AE-5 Plus
- **Line-In and Front Microphone** ("Multipurpose Input Select":
  Microphone, Line-In, Front Microphone, as in Creative's AE-5 guide).
  Line-In records the card's Mic In / Line In jack at line level in
  stereo, at 44.1, 48 and 96 kHz, with Mic Gain held at 0 dB and without
  Voice Clarity or Noise Reduction (it stays clean stereo with them on);
  its level is "Line-In Capture Volume". The jack's mic bias is off in
  Line-In, as Windows does it (seen in a capture), so a line source gets
  no DC from it; the level then matches what Windows records from the
  same source (-44.3 dBFS against -44.7 with the bias on). Front
  Microphone records the mic jack on the case's front panel, through the
  card's front-panel header; Mic Gain and Voice Clarity work on it. The
  choice can't be changed while something records (Windows switches
  anyway and stops the recording), and it stays after suspend / resume
  and a driver reload, the mic bias setting too. Mic Monitor plays the
  mic only: with Line-In selected it is silent.
- **The front-panel header:** the kernel log says at start-up whether a
  cable is on the header ("front-panel header: connected" or "not
  connected", both checked), and logs every plug in the front headphone
  jack; the new read-only control "Front Panel Headphone Plugged" shows
  it. The front headphones already played with Headphones selected,
  together with the card's own headphone jack, and are silent with
  Speakers, as in Windows (seen in a capture). A front plug changes
  nothing else: the output doesn't switch (as in Windows) and the card's
  own headphone jack keeps playing. The Center/Sub jack has no plug sense
  on the card.
- **The card's headphone jack has its AE-5 name:** Creative's AE-5 guide
  calls it the "Headphone Jack" (the AE-7's is "Headphone / Headset-out").
  Its read-only control is now **"Card Headphone Plugged"** (was "Card
  Headphone Headset-out Plugged" in 0.15.0) and the kernel log says "AE-5:
  card Headphone jack: plugged". The AE-7 keeps its names.
- Line Out Virtualization: the headphone jack's muting is now checked on
  the card (it goes silent while the Front jack plays the virtualized
  mix). Headphones on the case's front panel keep playing then, as in
  Windows (seen in a capture).
- Headphone profiles checked on the card by ear (2026-12-26).
- The start-up line lists all six Direct Mode rates (it named four).
- **Restarting into Windows after the kernel's driver:** on some
  systems a Restart from Linux into Windows, after the kernel's own
  driver (ca0132) ran the AE-5, leaves Windows' DSP mode gritty or the
  card not starting. A plain Shut down (the power supply can stay on)
  clears it, and so does one boot with this driver
  ([docs/AE5.md](docs/AE5.md#restarting-into-windows)). After this
  driver, Restart into Windows is clean.
- **The on-card LEDs, opt-in.** With the new option `ae5_led=1` the AE-5
  gets three controls for the five LEDs behind its logo: `AE-5 On-Card
  LEDs` (red, green, blue for each LED, the same name and layout as the
  kernel's driver; LED 0 is the one farthest from the bracket), `LED
  Switch` and `LED Brightness` (0-100 %). Example (all five blue):
  `amixer -c AE5 cset iface=CARD,name='AE-5 On-Card LEDs' 0,0,255,0,0,255,0,0,255,0,0,255,0,0,255`.
  The driver doesn't touch the LEDs until one of the controls changes, so
  they keep their power-on red, or the colour Windows left, until then.
  A colour you set is saved with the other mixer settings (alsactl), so it
  comes back at every boot, and the driver sends it again after a resume;
  a warm reboot keeps it. Without the option (the default) nothing
  changes: no controls, the LEDs are never written. A second option,
  `ae5_led_global` (debug), sets the LEDs' own brightness field (0-31;
  Windows always uses 31). Tested on an AE-5 Plus: colours, brightness
  and the switch, music playing clean while the brightness moved,
  suspend/resume and a driver reload. The LED strip header is still not
  supported.
- All of the above tested on the developer's AE-5 Plus (2026-12-24 to
  12-26).

### All cards
- **Mic and What U Hear recordings: the start blank now covers its full
  5 ms with any recording buffer of 5 ms or more.** With a buffer only a
  little longer than 5 ms (for example 96 kHz with four 128-frame
  periods), read only at period ends, the blank stopped early when the
  buffer wrapped, and part of the DSP's start-up residue came through (a
  quiet, fading tail, -77 dBFS at most; not the previous recording).
  Found by the 0.15.1 test builds' card tests. Normal PipeWire use
  wasn't affected. A buffer shorter than 5 ms (What U Hear at 96 kHz with
  the smallest periods) still has only its first lap silenced.
- **What U Hear recordings no longer start with ~1.5 ms of the previous
  What U Hear recording.** The 0.15.0 notes said What U Hear never had
  this; it did. The card's DSP holds the last ~1.5 ms of a What U Hear
  recording and plays it at the start of the next one, as it does for
  the mic, so a recording made right after one that ended on sound began
  with a short piece of that sound. The driver now silences the first
  5 ms of each What U Hear recording too, as it does for the mic (below).
  The rear RCA input and optical in don't go through the DSP, never had
  it and are unchanged.
- **The mic's start blank is 5 ms now (3 ms in 0.15.0).** In 11 of
  about 34 test recordings from before 0.15.0's final test build, the
  leftover piece of the previous recording came 1.3 ms later than usual
  and ran to 3.6 ms, so 3 ms would have let the last ~0.6 ms of it
  through. The cause is unknown and none of the 12 recordings on 0.15.0's
  final test build showed it; 5 ms covers it either way. The cost is up to 2 ms more silence at the very start of a
  recording. The AE-7's Line-In goes through the same path and gets the
  same blank.
- debugfs `readahead` (a test tool that turns the card's DMA position
  buffer on for a moment) is now in test builds only (`make AE9_TEST=1`).
  The card makes one more position write just after the buffer is turned
  off: on an AE-9 behind a Tsi381 bridge that write went to address 0,
  which the IOMMU blocked (`AMD-Vi: IO_PAGE_FAULT ... address=0x0`, about
  one read in two). Neither Windows nor the kernel's own driver ever turns
  this buffer on for these cards, so a release build doesn't either. In a
  test build it no longer writes to address 0 and marks a read whose
  numbers can't be trusted (a stream restarting during it) as NOT VALID.
  Playback was never affected.
- **New command names for all three cards:** the commands that work on the
  AE-9, AE-7 and AE-5 now start with `ae-` instead of `ae9-`:
  `ae-full-dump`, `ae-reload`, `ae-get-firmware`, `ae-hp-profile`,
  `ae-optical-passthrough`, `ae-ae7-enable` and `ae-ae5-enable` (in a
  source checkout: `scripts/ae-full-dump.sh`, `scripts/ae-reload.sh`, ...).
  They work as before. The old `ae9-` names still work in 0.15.1 (they run
  the new commands) and will be removed in a later release, so please
  switch scripts and shortcuts to the new names. `ae9-dsp-snapshot` and
  `ae9-read-stress` keep their names: they are for the AE-9 only.
- Safer handling of a card that stops responding (from s3boun3t's review
  of the error paths). If a playback or recording stream won't stop when
  it is closed, at the driver's unload, or after the card stops answering,
  the driver now turns the card's memory access off before it frees the
  stream's audio buffer, so a stuck card can't keep writing into memory
  the system has given to something else. Until now only the AE-7/AE-5
  playback did this. The card then counts as not answering until the
  driver is reloaded (`ae-reload`), as on the AE-7 before. A failed
  driver load now also turns the card's memory access off before its
  buffers are freed, and a rare race between closing a stream and the
  Speaker Config follow (surround=1) is gone. None of this changes
  anything on a card that works normally: no stuck stream has ever been
  seen.

## 0.15.0 (2026-12-22)
The Sound BlasterX AE-5 and AE-5 Plus (experimental, opt-in), Mic Monitor
and Line Out Virtualization on the AE-7, and fixes for every card: no DMA
descriptor across a 4 KiB boundary, no clicks in 96/192 kHz recordings, no
tail of the last recording at the start of a mic recording, and a router
dump in debugfs.

Works with **SbAe9-SBC v0.31.0** and **SbAe9-AudioMon v0.5.5** (the AE-5
needs SbAe9-SBC v0.31.0 or later).

### Sound BlasterX AE-5 / AE-5 Plus (new, experimental, opt-in)
- **The AE-5 and AE-5 Plus run on this driver** (PCI `1102:0012`,
  subsystem `0x0051` / `0x0191`), off by default: `sudo ae9-ae5-enable`
  turns it on from the next boot (option `ae5=1`), `--disable` gives the
  card back to the kernel's driver, `--status` says what runs it. The
  Recon3D, Z and ZxR, which share the PCI ID, are never taken: the driver
  checks the AE-5's subsystem, its board ID and its codec's ID first.
  See [docs/AE5.md](docs/AE5.md).
- Tested on one AE-5 Plus: playback in DSP mode (stereo, 5.1) and Direct
  Mode at all six rates (44.1, 48, 88.2, 96, 192, 384 kHz), volume,
  Headphone Gain, the speakers/headphones switch, SBX and the EQ, What U
  Hear, optical out and its mirror, the mic with Voice Clarity and Noise
  Reduction, Mic Monitor, Line Out Virtualization (the Front jack side),
  its own PipeWire profile set, suspend/resume and a driver reload
  (ae9-reload). A second AE-5 Plus passed playback in DSP mode, Direct
  Mode at all six rates and optical out.
- The kernel log names the card on every line: the lines the AE-5 shares
  with the AE-7's code now say "AE-5:" there too (the first test builds
  said "AE-7:"); an AE-7's log is unchanged.
- **Not tested yet:** the original AE-5 (`0x0051`), the
  headphone jack's muting under Line Out Virtualization. **Not done:**
  the LEDs, the Line In mode and the front-panel header (the kernel's
  driver keeps doing those).
- **Restarting into Windows:** after the kernel's driver (ca0132), a
  warm restart into Windows leaves Windows' DSP mode slow and gritty
  until the power supply is switched off (Direct Mode is clean). After
  this driver the same restart was clean on the developer's AE-5 Plus,
  both ways. After the kernel's driver, switch the power supply off and
  on once, or boot once on this driver (it clears what the kernel's
  driver left), before starting Windows (docs/AE5.md).
- PipeWire: its own profile set (`creative-ae5.conf`) and udev rule
  (`89-ae5-pipewire.rules`), and AE-5 names in the shared WirePlumber
  files ("AE-5 Analog Out", "AE-5 Mic In", ...).

### AE-7 (from the AE-5 work; not yet tested on an AE-7)
- **Mic Monitor Playback Switch** on the AE-7: the DSP plays the Line-in /
  Mic-in jack on the output with no delay, the AE-9's and AE-5's monitor
  (Windows' AE-7 software has only a host loop for it).
- **Line Out Virtualization Switch** on the AE-7 (Sound Blaster Command's
  "Apply Headphone Virtualization to Line Out"): with Headphones selected
  and Direct Mode off, the headphone mix plays on the Front jack and the
  headphone jack is muted. Turn the volume down before switching it on.
- Speaker Config 2.0 with SBX on now sends what Windows sends there
  (1.0; 8.0 with SBX off, unchanged), from the AE-7's Windows captures.
- After 44.1 / 88.2 kHz Direct Mode, the card's S/PDIF transmitter is
  put back to its power-on state at shutdown, so the next driver (or
  Windows after a restart) doesn't find it left at that rate.
- Direct Mode switched on from the headphones now sends the speakers'
  levels and delays (0, and 0 / 100 µs) to the DSP before its output
  block, as Windows does on the AE-7 (its captures) and the AE-5; the
  next DSP-mode speaker block sends your speaker setup again. Parity only:
  the DSP isn't in Direct Mode's path, so nothing changes audibly.

### AE-9
- **Speaker Config 2.0 with SBX off now sends what Windows sends there**
  (8.0; it sent 1.0, Windows' value with SBX on, which stays), from the
  AE-9's own Windows captures (SBX on / off / on with Stereo: 1.0 / 8.0 /
  1.0). 2.1, 4.0, 4.1 and 5.1 keep their codes either way. The AE-9, AE-7
  and AE-5 now share this one rule. Card-checked on the AE-9: 8.0 with
  SBX off, 1.0 with SBX on, left and right the right way round by ear.
- After a 44.1, 88.2 or 176.4 kHz stream (or native DSD) the card's S/PDIF
  transmitter is put back to its power-on state at shutdown, as on the
  AE-7 and AE-5 since 0.15 (Windows leaves it at the last such rate until
  a power-off).

### All cards
- **No DMA descriptor crosses a 4 KiB boundary any more**, on every card
  and every stream (playback, native DSD, optical out, the mic, What U
  Hear, optical in, the rear RCA input). Creative's sound chip can't
  fetch a descriptor across one: the kernel's own driver and Windows both
  cut there, and the AE-5 stalled on it (short tones, then silence). The
  AE-9 and AE-7 played fine without the cut, but the AE-7's recording
  freeze on an ASMedia bridge (see AE-7 known limits) may be this. (The
  AE-5, new in 0.15, has had the cut from the start.) Card-tested on the
  AE-9: every rate in DSP mode and Direct Mode, native DSD64, optical out,
  a 2-minute mic recording, What U Hear, optical in and the rear RCA input.
  Not tested on an AE-7 yet, so whether it ends the ASMedia AE-7's
  recording freeze is still open.
- **No more single-sample clicks in 96 and 192 kHz recordings** (the mic
  on the AE-9, AE-7 and AE-5, the AE-9's rear RCA input and optical
  in). The card's position counter for a recording can run a frame
  ahead of what has reached memory, so a program reading right up to it
  now and then got one frame from one buffer lap earlier: about 3 clicks
  a second on the AE-5's mic at 96 kHz, under one a second on the AE-9's,
  never seen at 44.1/48 kHz. There since 96 kHz recording came in
  (0.9.1). The driver now reports the position a few frames behind the
  counter (4 at 96 kHz, 8 at 192 kHz, 2 at 48 kHz; at most 42 µs, given
  to programs as delay), never behind the last period, and never moving
  back. Card-tested on the AE-9: 30 s recordings of the mic at 48 and
  96 kHz and of the rear RCA input at 48, 96 and 192 kHz had no stale
  frame, where 0.14.2 had 32 (mic, 96 kHz), 13 (RCA, 96 kHz) and 3 (RCA,
  192 kHz). This fix was not tested on its own on an AE-5 or an AE-7.
- **Mic recordings no longer start with a fraction of a second of the
  previous recording** (the mic on the AE-9, AE-7 and AE-5). The card's
  DSP sends the last ~1.5 ms of the previous recording again at the start
  of every new one: a click when that one ended loud, and a bit of
  whatever was recorded last. The driver now silences the first 3 ms of
  each mic recording (the live sound only starts at 2.9 ms). Older
  versions had it too. The rear RCA input, What U Hear and optical in
  never had it and are unchanged. Card-tested on the AE-9 (96 kHz twice,
  48 kHz) and an AE-5 Plus (96 and 48 kHz, twice each): the first 3 ms
  are exact zeros, and nothing of the previous recording comes through.
- The mic's period sizes are whole 16-frame (128-byte) steps, as every
  other stream's already were: a program asking for another size gets
  the nearest one (PipeWire's 1024 frames are unchanged).
- The IEC958 (S/PDIF) controls' reads fill the whole value (no stale
  bytes from an earlier read).
- **A router dump by the driver itself** (debugfs `router`, read-only, on
  every card): the router table, the router chip's stream lists and a list
  of chip registers, each read three times and flagged when the reads
  disagree; with no stream open also the router chip's tables. It refuses
  while a stream starts or stops, the card comes back from a suspend or
  switches to DSP mode, the router chip is busy, or music plays on a DSP
  that refused a command, and only reads (no setting is written); while
  music plays it reads at a gentle pace (~1 s). `ae9-full-dump` includes it. For
  debugging (the warm-restart problems) and bug reports; before, this
  needed the kernel's own driver and a separate tool.
- `ae9-full-dump` on an AE-5: it no longer sends its codec queries to a
  second codec the AE-5 doesn't have (unanswered, they could stop the
  driver: "card stopped answering"). On an AE-7 it lists and reads the
  optical out too (there since 0.14).
- `restore-stock-audio.sh` also removes the native DSD option files,
  `/etc/modprobe.d/ae9-dsd.conf` (`pcm_dsd`) and `/etc/modprobe.d/ae9-ae7-dsd.conf`
  (`ae7_dsd`, written by SbAe9-SBC v0.30.0's AE-7 switch), so going back
  to the stock driver leaves no option for a module that is gone.
- debugfs `cmd`'s commands that talk to the card (verb, scp, scpprobe,
  dacr, dacw, chipior, chipiow, xram, corbs, rawverb, icwverb, hutx) and
  `state`'s card reads are refused while the card comes back from a
  suspend (the write to `cmd` fails with "Device or resource busy" and
  `cat cmd` says why; try again in a few seconds; `state` shows "codec
  reads: not now"): before, a command sent then could split one of the
  start-up's own chip writes (an old gap, found in the 0.15 review). The
  register tools (r0, w0, r2, w2) and the commands that only set
  something (vlogreset, dacabrt, huframe, hutext, hupause) still run.
- The AE-9 sends exactly the same commands as 0.14.2 (desk-checked, and
  compared on the card: see Tested) but for Speaker Config 2.0 with SBX
  off and the S/PDIF transmitter's words at shutdown after a 44.1
  kHz-family stream (above); its DMA descriptor lists differ too (above), and a recording's
  interrupt reads the position counter once more (the click fix above).

### Tested
On the AE-9 (Tsi381 bridge), with the second release candidate (the same
machine code as 0.15.0 but for the version string): compared against
0.14.2 command for command on the card, with and without `ae5=1 ae7=1`
(the same commands and register writes in every step); then by ear every
rate in DSP mode (44.1-96 kHz) and Direct Mode (44.1-384 kHz), native
DSD64, optical out, a 2-minute mic recording, What U Hear, optical in, the
rear RCA input at 48 and 96 kHz, small PipeWire quanta, Speaker Config 2.0
with SBX on and off, the headphones, the S/PDIF transmitter's power-on
values after an unload, and the blank start of a mic recording: all
passed. On the AE-5 Plus: the developer's card ran the full test kit (first
candidate) and a check of the second (the blank mic start, DSP mode at 48
and 96 kHz and Direct Mode at 192 kHz by ear), all passed; guberis's AE-5
Plus (Ubuntu 26.04) passed the first candidate's kit, which also found a
clash with a user's own PipeWire rule (`ae9-ae5-enable` now warns about
it). The AE-7's new features haven't run on an AE-7 yet. Every change also
passed the desk tests: every command the card gets is compared against the
last release, and every deliberately broken version of the code was
caught.

Thanks to guberis for the AE-5 Plus tests, and to everyone who ran a kit.

## 0.14.2 (2026-12-21)
Native DSD64 on the AE-7 (opt-in), and small fixes for both cards found by
a desk audit.

Works with **SbAe9-SBC v0.30.0** and **SbAe9-AudioMon v0.5.4**. The AE-7's
native DSD has a switch in SbAe9-SBC v0.30.0 and later (Settings > Device),
or use the module option `ae7_dsd=1`. For native DSD on the AE-7, keep
AudioMon's "Let the AE-7 idle" on (the default) so the player can open
`hw:AE7,0`; AudioMon doesn't meter DSD streams.

### AE-7 (experimental)
- **Native DSD64 on the AE-7, opt-in.** Like the AE-9: with Direct Mode on,
  playback device 0 (`hw:AE7,0`) also offers `DSD_U32_BE`, 2 channels at
  "88200" (DSD64, 2.8224 MHz), on the headphones (tested) and the Front jack
  (same path, not tested yet). It follows what Creative's Windows driver
  does on the AE-7: the AE-9's DSD path, with the AE-7's DAC set to its DSD
  input and its switch chip's DSD route on. DSD64 only (DSD128 plays as
  PCM, as on the AE-9).
  - Turn it on with SbAe9-SBC v0.30.0's switch (Settings > Device) or the
    new option `ae7_dsd=1` (off by default; writable at runtime, read at the
    next stream open). To keep the option across boots (the file SBC
    writes):
    `echo "options snd-hda-codec-creative-ae9 ae7_dsd=1" | sudo tee /etc/modprobe.d/ae9-ae7-dsd.conf`.
    `pcm_dsd=0` still turns DSD off on both cards. With MPD: point it at `hw:AE7,0` with `dop "no"`.
  - The DAC stays muted until the DSD stream runs and the DAC has locked to
    it, and mutes again when the stream stops. Turning Direct Mode off stops
    a DSD stream; suspend and unload take DSD down too. After DSD, the next
    stream sets its path up from scratch, PCM included.
  - Tested on one AE-7 (Tsi381 bridge) by
    [mstreurman](https://github.com/mstreurman): silence with "Master
    Playback Switch" off, left and right the right way round, "Master
    Playback Volume" works on DSD, a clean stop, Direct Mode off in the
    middle of a DSD stream, and PCM afterwards. An output switch during
    DSD wasn't part of the test. MPD played `.dsf` files natively, and
    with `ae7_dsd` off it converted them to PCM cleanly. **Not yet tested
    on an ASMedia AE-7**, so it stays opt-in for now: reports welcome.
    Start at a low volume the first time.

  The AE-9 gets exactly the same commands as before.

### Both cards
- **One rare way for the card to lock up a CPU core is closed.** The driver
  had the command ring's memory-error interrupt on, as Windows does, but
  never cleared it. If it had ever fired, the card's interrupt line would
  have stayed on. It is off now, as in Linux's own HD-Audio driver. Never
  seen on a card.
- **A "DAC Filter" change during a DSD start can't leave the DAC muted (or
  unmuted) any more.** The filter and the DSD mute share one DAC register;
  both now change it under the same lock. Very narrow before. On the AE-7,
  every write to that register goes through the same path.
- **During a reboot or power-off, recordings and stream starts are
  refused** once the driver has started shutting the card down, as
  playback already was. Before, a recording opened at that moment could
  send its start-up commands into the power-down.
- An out-of-range item for "FX Smart Volume Mode", "EQ Preset", "Speaker
  Config" or "Headphone Profile" is refused with an error, as every other
  list control already did. Valid items behave as before.
- The driver refuses a card whose memory windows are smaller than 16 KB
  (every AE-9 and AE-7 seen has 16 KB), and the debugfs register tools
  stay inside them.
- A ChipIO setting the chip wasn't ready for (for example Voice Clarity's
  rate change) is still dropped after 1 s, but now with a warning in the
  kernel log that names it.
- debugfs `state` has a new line, `DSP replies nobody waited for: N`
  (normally 0). Nothing else changes for it.

### Upstream Linux
- Fixes from this project are now in mainline Linux. Linux 7.5 (from
  7.5-rc1) has three for the kernel's own ca0132/HD-Audio driver: the
  AE-5's front headphone jack is reported after a plug, the DSP's buffer
  list is set up again after a resume (no more silence after suspend while
  playing), and a race in the jack table is fixed. Linux 7.4 (from 7.4-rc7)
  has the Sound Blaster AE-X mixer fix (USB audio: controls of mixer units
  with a short bitmap are skipped).

### Tested
On the AE-9 (Tsi381 bridge): each change compared against 0.14.1 command
for command on the card (the same commands, except the command ring's
control value), then a smoke test of the merged build with a real suspend
and resume, Driver Health clean, no refused DAC commands. On the AE-7: kit
18.1 on mstreurman's Tsi381 card (start-up, suspend, PCM, native DSD64 and
MPD) all passed. Every change also passed the desk tests: every command
the card gets is compared against the last release, and every
deliberately broken version of the code was caught.

Thanks to mstreurman for running the AE-7 DSD tests the same day, and to
s3boun3t and everyone who ran a kit.

## 0.14.1 (2026-12-09)
Fixes for the AE-9's RCA out and Direct Mode, a sturdier driver when the card
doesn't answer, and new AE-7 features. Items marked **(untested, feedback
wanted)** are built and desk-checked but haven't run on a card yet: please
report how they work for you.

Works with **SbAe9-SBC v0.26.0** and **SbAe9-AudioMon v0.5.1**.

### AE-9
- **The RCA out no longer stays muted on speakers after an output switch**
  (or keeps playing along with the headphones) while "Head Unit Output" shows
  the right output. Two ways this could happen were found and closed:
  - A Direct Mode playback start made during a switch could send the old
    output's DAC setting after the switch had sent the new one. Now the start
    always sends the setting for the output being switched to.
  - A DAC write the card refused twice was simply lost. Now the heartbeat
    sends it again, up to three times, then logs one warning. debugfs `state`
    shows the current value and the refused and resent counts.

  Prompted by [DarkNikGr](https://github.com/DarkNikGr)'s report.
- **Picking the output that's already playing repairs it by hand:**
  `amixer -c AE9 cset name='Head Unit Output' Speakers` sends that output's
  RCA mute once more and nothing else: no switch and no change event
  ([TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md)).
- **Direct Mode switched off during a 192 or 384 kHz stream stays direct
  until the next stream**, as the driver's log line says. Before, a restart of
  the same stream (an xrun, a pause, a resume) switched it to DSP mode 3 s
  later anyway, and at 384 kHz left a bad router layout the driver had to
  repair. Native DSD and 44.1/88.2 kHz direct streams took the same path.

### Both cards
- **Sturdier when the card doesn't answer.** From
  [s3boun3t](https://github.com/s3boun3t)'s review of 0.13.1 and his fork:
  - Each step of the command ring's reset, and of its start's DMA wait, is
    checked.
  - Every stream reset is read back, as Windows does. When a reset isn't
    confirmed, no DMA starts: the stream's prepare fails with an I/O error,
    or a firmware or profile transfer fails.
  - Failed or all-ones reads of the DSP DMA status no longer count as "idle"
    or "running" during the firmware download.
  - A DSP message word whose status can't be read is counted as "unknown",
    not "taken".
  - A stream can no longer start just after the driver has marked the card
    as stopped answering.
  - A failed read of the router chip's queue depth is counted and logged; an
    all-ones read of its memory no longer counts as a real value.

  When the card answers, it gets exactly the same commands as before, plus
  one register read-back per stream-reset step. The new counts are in debugfs
  `state` under "not confirmed".
- **The desktop names the card "Sound Blaster AE-9" or "Sound Blaster
  AE-7"** instead of "CA0132 Sound Core3D [Sound Blaster AE-7/AE-9] (...)"
  (udev rules `89-ae9-pipewire.rules` and `89-ae7-pipewire.rules`). Only the
  description changes; node names, which SbAe9-SBC and WirePlumber's saved
  state use, stay the same. The AE-9 rule now acts only on an AE-9 this
  driver runs. Installs from source need the rules reinstalled; the packages
  update them.
- **Two cards in one PC (an AE-9 and an AE-7): groundwork (untested,
  feedback wanted).** Found by s3boun3t in his fork:
  - `posted_flush` is one setting for every card, on as soon as any card
    behind an ASMedia bridge is bound. Before, the card bound last decided for
    both.
  - Each card keeps its own DSP reply count.
  - Each card has its own debugfs directory: the first card bound keeps
    `creative_ae9/`, another gets `creative_ae9-<PCI address>/`. Before, `cmd`
    and `state` drove the card bound last, and one card's unbind broke the
    other card's files. `ae9-full-dump --card` and the other dump scripts use
    each card's own directory.
  - The verb log (`verb_log`) belongs to the first card bound.

  With one card, the driver sends exactly what it sent before. **Until a
  two-card test reports back, one Creative card per PC stays the supported
  setup.**
- **`ae9-optical-passthrough`:**
  - Takes an AE-7 too: with only an AE-7 in the PC it uses `hw:AE7,4`
    **(untested on an AE-7, feedback wanted)**.
  - Takes a card number as well as an id (`hw:2,4`, `hw:CARD=AE7,DEV=4`) and
    refuses any device but 4. Before, `hw:2,4` silently never set the
    non-audio bit.
  - Pauses only the target card's optical output, one run per card.
  - Ctrl-C ends it cleanly. If the non-audio bit can't be cleared at the end,
    the output stays paused and the script prints the two commands that put
    it back.
  - It's a bash script now and checks its tools first: `aplay`, `iecset` (now
    required) and `flock`.

### AE-7 (experimental)
- **"Optical Out Mirror Switch" is back** (off by default), done Windows'
  way, as Creative's "Play stereo mix to digital output": optical carries the
  card's mix whenever nothing plays to `hw:AE7,4` ("Optical Out Playback
  Switch" must be on too). Checked on s3boun3t's receiver in DSP mode and in
  Direct Mode (48 and 44.1 kHz), and device 4 takes over and hands back.
  Once, after a suspend, the mirror stayed silent; this release fixes that,
  and the mirror switched on during Direct Mode at 44.1 kHz **(both fixes
  untested, feedback wanted)**.
- **Dolby Digital / DTS on optical** gets the S/PDIF non-audio bits as
  Windows' encoder sends them on an AE-7 **(untested with a receiver,
  feedback wanted)**.
- **What U Hear in 6 channels at 48 kHz**, for an encoder
  (`arecord -D hw:AE7,2 -c 6 -r 48000 -f S32_LE`). Other rates stay stereo
  **(untested, feedback wanted)**.
- **"Noise Reduction Capture Volume"** (0 to 100, default 0): the strength
  slider under Noise Reduction in Creative's software. It acts while Voice
  Clarity and Noise Reduction are on. Checked by s3boun3t at 0 and 100 (clean
  voice at both, quieter gaps at 100); the top end of the range is inferred.
- **"Line-In Capture Volume"** (-89 to +9 dB): Line-In's own level, kept
  apart from the mic's as on Windows. "Capture Volume" is the mic's level
  again; both are kept across a reboot **(untested, feedback wanted)**.
  **Line-In mode itself is still experimental:** in its only test with a real
  source it recorded near-silence, and the cause is still open (the driver's
  commands match Windows'). Use Microphone mode.
- "Speaker Distance" is capped at 200 cm, Windows' range on the AE-7 (checked
  by s3boun3t). The AE-9 keeps 500 cm.

### Not a bug: a quieter subwoofer with Bass Redirect on
With Bass Redirect on, the subwoofer plays quieter than with it off (on an
AE-9, the LFE about 13 dB lower at an 80 Hz crossover, 9 dB at 120 Hz).
**Windows does exactly the same:** a recording of Creative's driver and
Sound Blaster Command on the same card matched ours within 0.2 dB at every
setting. The levels come from the card's DSP. Turn **Sub Boost** on for a
louder sub (about +17 dB LFE, +15 dB redirected bass).

### Tested
On the AE-9 (the developer's card): a full card session (load, playback, the mic, the
RCA mute repair, a playback start during an output switch 32 of 32 clean,
Dolby/DTS passthrough including Ctrl-C, suspend and reload), the Direct Mode
fix at 192/384 kHz, the desktop name, and the Bass Redirect comparison with
Windows. On the AE-7: the optical mirror on s3boun3t's receiver, Noise
Reduction strength and the distance cap. Every change also passed the desk
tests: every command the card gets is compared against the last release, and
every deliberately broken version of the code was caught.

Thanks to s3boun3t for the review of 0.13.1, the ideas from his fork and the
AE-7 test rounds; to DarkNikGr for the RCA-out report; and to everyone who
ran a kit.

## 0.14.0 (2026-12-04)
The EQ without SBX, a sturdier start-up, and the AE-7's speaker setup and
optical out.

Works with **SbAe9-SBC v0.25.0** and **SbAe9-AudioMon v0.5.1**.

- **The EQ works with SBX off** (AE-9 and AE-7), as on Windows. Until now the
  driver switched the EQ off with SBX. Measured on both cards: the EQ acts the
  same with SBX on or off. **On upgrade, a saved setting with the EQ on and
  SBX off becomes audible** (Sound Blaster Command's Gaming and Movie
  profiles save the EQ on). Checked on an AE-7 by
  [s3boun3t](https://github.com/s3boun3t).
- **A headphone profile and the EQ never pass through at full level** when a
  preset changes: the EQ goes off before the profile comes on, and a new
  preset's pre-gain comes down first.
- **The card's interrupts are switched on only once the driver can answer
  them** (they came on a few seconds early at start-up). Confirmed on ASMedia
  cards: an AE-9 by Kaiba and an AE-7 by s3boun3t.
- **The start-up wakes any of the codec's parts it finds asleep**, where
  Windows reads them; one line in the log when it does. (The same gap
  s3boun3t found while getting a mic to work after a warm reboot on another
  Creative card.)
- Sturdier shutdown and unload: a shutdown waits for a resume that is still
  running and for the interrupt handler; the optical input's watch stops at a
  shutdown and an unload.
- **AE-7 (experimental), new:**
  - **DSP mode at 44.1, 48, 88.2 and 96 kHz** (48 kHz only until now), stereo
    and 5.1. Tested by mstreurman (Tsi381) and s3boun3t (ASMedia).
  - **The speaker setup**, with the AE-9's controls: Bass Redirect, its
    crossover, Sub Boost, and a level (-12 to 0 dB) and a distance per
    speaker. A level or distance changed in Direct Mode is sent once DSP mode
    is back.
  - **Optical out**: its own output, `hw:AE7,4`, at 44.1-96 kHz, in the
    PipeWire profile set. No mirror of the main output yet (the AE-9's way
    played nothing on an AE-7; Windows' way comes in 0.14.1).
  - **"Multipurpose Input Select"** (Microphone / Line-In), refused while
    something records, as on Windows. **Line-In is experimental:** in the only
    test with a real source it recorded near-silence; use Microphone mode.
  - 5.1 checked by ear on all six channels (s3boun3t).
- `ae9-full-dump`: no value from a failed or stale read; it follows kernel
  lockdown; a dump folder given in `AE9_DUMP_DIR` gets the right owner.
  Reported by s3boun3t.
- `ae9-hp-profile`: its hint names every card the driver runs.

**Known issue: with Bass Redirect on, the subwoofer plays quieter** than with
it off (heard on an AE-7, measured on an AE-9). The driver sends what Windows
sends; whether Windows plays it the same way is being checked. Sub Boost makes
up most of it.

Thanks to s3boun3t for the Windows captures and test rounds behind most of
the AE-7 work, to Kaiba, mstreurman and craciunoiuc for testing, and to
everyone who ran a kit.

## 0.13.1 (2026-11-30)
Fixes: the interrupt storm at shutdown, and tools that tell the truth.

Works with **SbAe9-SBC v0.24.0** and **SbAe9-AudioMon v0.5.0**.

- **No more interrupt storm at reboot and power-off** ("irq N: nobody
  cared", then "Disabling IRQ #N"; AE-7 and AE-9). The driver told its
  interrupt handler to stand down before it switched the card's interrupts
  off. They now go off first, also before a suspend and between two resume
  attempts. Found, diagnosed and first fixed by
  [craciunoiuc](https://github.com/craciunoiuc) on his AE-7. Confirmed on an
  AE-9 (Tsi381 bridge) by a recorded shutdown; craciunoiuc reports the warning
  gone on his AE-7 (ASMedia bridge). Not yet checked on an ASMedia AE-9 or a
  Tsi381 AE-7. After the update the first reboot can still show
  the warning (the old module is the one shutting down).
- **A reboot stops every stream that still runs** (optical out, optical in,
  What U Hear, the rear RCA input), not only the main playback and the mic.
- **Source installs: `ae9-get-firmware` finds its extractors**
  (`dkms-install.sh` installs them; by craciunoiuc).
- **`ae9-ae7-enable` warns when a `softdep snd_hda_intel` line switches the
  hand-over's fallback off**, when it turns the AE-7 on or parks it;
  `--status` shows it, for an AE-9 too, also after a kernel update that
  hasn't been rebooted yet. Reported by craciunoiuc.
- **`ae9-ae7-enable --status` lists what other AE-7 fixes left behind**, and
  [docs/AE7.md](docs/AE7.md#coming-from-another-ae-7-fix) says what to do
  with it.
- **`ae9-full-dump` with two cards**: an AE-7 is known by its PCI subsystem
  (one with the ALSA id `AE7_1` was read as an AE-9), the driver log holds
  only that card's lines, and the registers are skipped unless it's certain
  which card they'd be read from. Reported by
  [s3boun3t](https://github.com/s3boun3t).
- **Custom headphone profiles (`ae9-hp-profile`) on a PC with only an AE-7.**
  0.13.0 refused them there. Tested by
  [mstreurman](https://github.com/mstreurman).
- **`ae9-full-dump` reads everything while audio plays** (0.13.0 skipped the
  chip's registers then). Tested on an AE-9 and an AE-7 with a Tsi381 bridge;
  `ALLOW_PLAYING_CHIPIO=0` skips them as before. `--card` picks a card when
  the driver runs two. The PipeWire section also has the config lines that
  touch the card.
- **`ae9-full-dump` masks what identifies you**: home folders (the login
  name), Bluetooth addresses, USB device names, disk and machine ids. 0.13.0's
  reports hold the login name, and can hold device addresses: look an old one
  over before you post it.
- `ae9-full-dump`: the codec section works with mawk (Debian, Ubuntu) and
  shows only this dump's replies.
- `ae9-full-dump`: a router read that fails no longer counts as a 0 or ends
  the dump. `ae9-ae7-enable --status` finds the AE-7's sound card whatever
  its ALSA id, one line per card.

**Known issue (not new): on one ASMedia AE-7 a recording can freeze** and
loop the same short piece of sound; reopening it brings it back.
[docs/AE7.md](docs/AE7.md#known-limits) has the details. The cause is under
investigation.

## 0.13.0 (2026-11-25)
AE-7 experimental: the Sound Blaster AE-7 runs on this driver, opt-in. 🧪

Works with **SbAe9-SBC v0.24.0** and **SbAe9-AudioMon v0.5.0**.

**Big kudos to [s3boun3t](https://github.com/s3boun3t)**: the AE-7 support
exists because of him. His early AE-7 work in his fork, the Windows
captures of his card, eleven rounds of test kits and three release
candidates, each with thorough logs and reports (he also pinned down the
DKMS bug on clang-built kernels). Thank you! 🙌

- **Sound Blaster AE-7, experimental and opt-in.** The AE-7 (PCI
  `1102:0010`, subsystem `0x0081`) has the AE-9's DSP chip and uses the
  same firmware, with its own DAC and Audio Control Module; the driver now
  has its start-up, outputs and volume as Windows does them on an AE-7.
  Tested on one card, by [s3boun3t](https://github.com/s3boun3t), through
  eleven rounds of test kits. On that card:
  - playback on the headphones (the Audio Control Module) and the Front
    jack, picked with "Head Unit Output", each keeping its own volume;
  - DSP mode at 48 kHz; Direct Mode ("Direct Mode Switch") at 44.1, 48,
    88.2, 96, 192 and 384 kHz, stereo;
  - a 6-channel stream and "Speaker Config" (2.0 to 5.1) in DSP mode: the
    front pair is proven, the subwoofer (LFE) channel was felt through
    the C/Sub jack, **the Rear jack and the C/Sub jack's center channel
    haven't been confirmed by ear yet**;
  - "Master Playback Volume" (0-180, -90 to 0 dB in 0.5 dB steps, the
    DAC's own), "Headphone Gain", "DAC Filter";
  - a safety gate: the DAC unmutes only after the volume it was sent reads
    back on both channels;
  - the mic (the Line-in / Mic-in jack) at 44.1/48/96 kHz with "Capture
    Volume" and "Mic Gain Capture Volume"; What U Hear at 44.1/48 kHz;
  - SBX (Surround, Crystalizer, Bass, Dialog Plus, Smart Volume), the EQ,
    Scout Mode, headphone virtualization; CrystalVoice (Voice Clarity, echo
    cancellation, noise reduction, mic Smart Volume, Mic EQ, Voice
    Morphing). On the AE-7 "Headphone Virtualization Switch" stays on
    (setting it off changes nothing; a mixer snaps back): turn SBX Surround
    off, or use Direct Mode, for headphones without virtualization, as in
    Creative's software;
  - jack detection on the Front, Rear, Headphone / Headset-out and Line-in
    / Mic-in jacks ("Card ... Plugged", read-only);
  - reloads, warm reboots and suspend, Windows' recovery cycle included.

  Not yet: Line-In mode, mic monitor, optical out, the LED, DSD64, DSP mode
  at other rates than 48 kHz, Bass Redirect and the speakers' levels. All
  of it: [docs/AE7.md](docs/AE7.md).
- **`ae9-ae7-enable` turns it on.** The packages ship the AE-7's two
  hand-over files inactive (in `/usr/share/creative-ae9/ae7/`);
  `sudo ae9-ae7-enable` copies them into `/etc/udev/rules.d/` and
  `/etc/modprobe.d/`, then you reboot. `--status` shows what's installed and
  whether an AE-7 is there and bound, `--disable` takes them out again (what
  the AE-7 gets then: next point), and `--remove-kit-files` clears a test
  kit's leftovers.
- **Turning the AE-7 support off doesn't hand an AE-7 with an ASMedia
  bridge back to the kernel's own driver**, which has hung the PC at boot
  on every such card reported (most AE-7s from 2022 on). Turning it off
  (`ae9-ae7-enable --disable`, removing the package with it on,
  `dkms-install.sh --remove`, `restore-stock-audio.sh`) *parks* such a card,
  or one behind a bridge the script doesn't recognise: no driver, kept so by
  `/etc/udev/rules.d/00-ae7-park.rules` and `/etc/modprobe.d/ae7-park.conf`,
  which stay after the driver is removed. An AE-7 with the older Tsi381
  bridge goes back to the kernel's driver; `--disable --stock` (and
  `restore-stock-audio.sh --stock`) hands any AE-7 there on purpose, and
  `--status` shows each AE-7's bridge ([docs/AE7.md](docs/AE7.md#going-back)).
- **New module option `ae7`** (0 by default): 0 = an AE-7 handed to the
  driver is refused, with one line in the kernel log ("Sound Blaster AE-7
  found: experimental support is off; see docs/AE7.md (run
  ae9-ae7-enable)"); 1 = the driver runs it. The test kits' 2 to 5 are
  treated as 1 in this release, with one line in the log.
- **The AE-7's PipeWire profile** (stereo, 5.1 with Direct Mode off, the
  mic, What U Hear) and its udev rule are installed for everyone, and act
  only on an AE-7 this driver runs. The -36 dB safe start volume covers the
  AE-7 too, and the optional desktop names don't call AE-7 devices "AE-9".
- **"Card Model" on every card:** a read-only card control with the card's
  name ("Sound Blaster AE-9" or "Sound Blaster AE-7"), for apps that show a
  card's own controls (`amixer -c AE9 cget iface=CARD,name='Card Model'`).
- **The scripts know both cards.** `ae9-reload` and `ae9-full-dump` find
  the card by its driver (`AE9` or `AE7`); the AE-9-only extras leave an
  AE-7 alone; `restore-stock-audio.sh` also removes the AE-7 files and any
  test-kit leftovers, and clears an AE-7's driver override (not a parked
  one's); it rebuilds the initramfs with the distribution's own tool
  (update-initramfs or mkinitcpio where there is one; before, dracut only).
- **For AE-9 owners:** nothing to do. The AE-7 code is now part of every
  build; on an AE-9 it isn't used, and the AE-9 gets the same commands as
  with 0.12.17 (checked on an AE-9: every step of a full card session sent
  the same commands). Card id `AE9`, the same defaults and controls plus
  "Card Model"; 22 module options (the new `ae7`).
- **One Creative card per PC** is the supported setup: an AE-9 and an AE-7
  in one PC haven't been tested together, and some debug and global state
  is shared between cards (for a later release).
- **DKMS on a clang-built kernel** (XanMod, CachyOS...) with no plain
  `clang` installed (Mint with only `clang-21`: "clang: not found"): the
  build now uses the kernel's own clang version, `clang-21` and `ld.lld-21`
  on the PATH or `/usr/lib/llvm-21/bin/`, and otherwise stops with the
  packages to install ([TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md#quick-fixes)).
  GCC-built kernels build as before.
- **The firmware is unchanged:** `ae9-get-firmware` takes it from
  Creative's AE-9 installer or from a `CtxHda.sys`, for either card.
- Tested: on the AE-7, the test kits behind this release on s3boun3t's card
  (board revision 0x09, ASMedia bridge, Linux Mint 22, XanMod 7.3,
  WirePlumber 0.4.17, IOMMU on and off): every rate above played clean,
  0 DAC NACKs and 0 command timeouts in the saved states, What U Hear
  within 0.1 dB of the source at 48 kHz (0.3 dB low at 44.1 kHz), three
  suspends back clean, CrystalVoice back after a wake; on the release
  candidate: DKMS built on five kernels (three of Mint's, and XanMod 7.2
  and 7.3, which are clang-built) with no local workaround, the subwoofer
  channel felt through the C/Sub jack, and turning the support off parked
  the card, live and through a reboot, then gave it back after turning it
  on again. On the AE-9: the full card session (the same commands as
  0.12.17) and the release build's checks.

## 0.12.17 (2026-11-21)
Under the hood again: sturdier card resets, and a few new readouts. 🔧

Works with SbAe9-SBC v0.23.0 and SbAe9-AudioMon v0.4.11.

- **DAC register reads are single.** Each read used to go out three times,
  to get past a lag where a read returned the one before. 0.12.16's status
  checks made that lag go away, so one read is enough now, as Windows does
  it. debugfs `dacr` prints that one read.
- **Driver Health has a 9th value: late DAC I2C NACKs,** the DAC commands
  a DAC didn't acknowledge after start-up. 0 on a healthy card.
  SbAe9-AudioMon v0.4.11 shows it (older versions show n/a).
- **Nothing in flight during a bus reset.** When the driver resets the
  card's bus on a retry or after resume, it first stops any stream and
  command-ring DMA still running, as the bridge's manual asks. A normal
  load has nothing running and does nothing new.
- **A clearer bridge log.** The bridge lines in the kernel log now show the
  bridge's discard-timer status and its AER secondary error status,
  decoded into words, once and then only when it changes (no more of the
  same line at every start-up step).
- **"Card alive" check.** After the bus reset the driver reads the
  controller's ID registers before it trusts the card. A card that didn't
  come back is refused cleanly with a log line, instead of being driven
  blind.
- **New debugfs readouts:** `state` has a "DMA FIFO" line (the DMA FIFO
  size of main playback and optical out, for the format playing), and
  `readahead` (read while playing) measures how far the card's DMA reads
  ahead of the playback position.
- **Tried and dropped: a read-ahead pointer.** The test builds let the
  playback pointer count audio the DMA had already fetched, so an app that
  refills late would get an xrun instead of a crackle. On the card it
  still let stale audio through, even when counting only a quarter of the
  FIFO. Our best explanation: behind the card's PCI bridge, the DMA
  position moves when a read is asked for, before the data arrives, so
  there's no safe count. The pointer stays as it was; the 4-period buffer
  rule (0.12.15) and the PipeWire headroom rule stay the protection.
- **Nothing else changes:** 21 module options, the same defaults and
  controls, card id `AE9`.
- Tested: every command compared with 0.12.16 (the same); the only
  register difference is the start-up DAC chip-ID read, 3 reads down to 1;
  the card-alive check read 0x44570140 / 0x44570110 / 0x7172000a; Driver
  Health gave 9 values with the new one 0; single `dacr` reads correct; the
  DMA FIFO size read at all 31 playback formats, matching the sizes Windows
  reads; the AER status logged once.

## 0.12.16 (2026-11-21)
Under the hood: the driver now hears when a DAC misses a command, and
leaves other cards alone. 🔧

Works with SbAe9-SBC v0.23.0 and SbAe9-AudioMon v0.4.11.

- **Other cards are refused, even when forced.** A driver_override or new_id
  could bind the driver to another card (an AE-7 or AE-5 owner editing our
  udev rule, say), and it then ran the AE-9 start-up on the wrong registers.
  The driver now checks the card's IDs before it touches anything and leaves
  every card but the AE-9 alone (AE-7, AE-5, AE-5 Plus, AE-9 PE, AE-3, Z,
  ZxR, Recon3D or anything else), with one log line that names it and says
  how to undo the override
  ([TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md)). Nothing changes for the
  AE-9.
- **The DACs' start-up mute is no longer lost.** The first command after
  the DACs leave reset came 9 µs after it, too soon: the DACs didn't take
  it, on every load. The driver now waits 1-2 ms first, as Windows does.
  It was harmless (nothing plays yet, and the mute is sent again later), but
  now every start-up command gets through.
- **Every DAC command is checked.** The card tells the driver when a DAC
  didn't acknowledge a command (an I2C NACK); the driver read that answer
  and threw it away. Now it counts it and acts on it:
  - a refused command is sent once more, 2 ms later, with a warning that
    says whether the second try got through;
  - a refused head-unit volume write is sent again (up to 3 times), so the
    level can't silently stay behind;
  - a playback start whose DAC setup was refused is set up again at the
    next start;
  - native DSD stays muted, with a warning, if the DAC's switch to DSD was
    refused (the DAC would play the DSD stream as noise).

  On our cards none of this fires in normal use: 0 refused commands. It's
  there for the day one happens.
- **DAC register reads are checked too,** and the "first read is junk /
  one behind" lag is gone. The board start-up's chip-ID check now tells
  "no acknowledge", "wrong chip ID" and "card off the bus" apart (it said
  "does not answer" for all three).
- **Quiet shutdown.** At unload the driver mutes both DACs once more after
  putting them in reset; they refuse that by design (in Windows too). It's
  counted, not retried or warned about.
- **debugfs:** `state` has a "DAC I2C" line (commands not acknowledged per
  DAC, retries and whether they got through, reads not acknowledged).
  `dacr` prints its three reads or "not acknowledged (I2C NACK)". For
  debugging, `dacabrt 1` (off by default) also reads why a command was
  refused. Driver Health still has 8 values.
- **Nothing else changes:** 21 module options, the same defaults and
  controls, card id `AE9`. In normal use the card gets the same commands and
  register writes as with 0.12.15.
- Tested: every command and register write compared with 0.12.15 (the
  same; the only new reads are the DAC checks); 6 reloads and a cold boot with 0 refused DAC
  commands; about 1,100 DAC commands of exercise (knob, output switches,
  the 7 DAC filters, 4 rates, DSP mode, DSD) with 0 refused; the read lag
  gone; an absent DAC address caught, with nothing blamed on the real
  DACs; another PCI device pointed at the driver was refused and left
  untouched.

## 0.12.15 (2026-11-20)
Native DSD64, on by default. And MPD stops crackling. 🎧✨

Works with SbAe9-SBC v0.22.1 (its DSD switch now writes `pcm_dsd=1` or
`pcm_dsd=0`) and SbAe9-AudioMon v0.4.9.

- **Native DSD64 is on by default.** No option, no switch: a player that
  sends DSD to ALSA (MPD with `dop "no"`) on `hw:AE9,0` gets it straight to
  the DAC's DSD decoder. PCM plays as before. `pcm_dsd=0` turns it off
  (`/etc/modprobe.d/ae9-dsd.conf`); a file with `pcm_dsd=1` keeps it on.
  How to: [USING.md](docs/USING.md#native-dsd64).
- **Upgrading? If you turned DSD off with SbAe9-SBC v0.22.0,** turn it off
  once more: that version deleted `/etc/modprobe.d/ae9-dsd.conf` to turn it
  off, and with no file 0.12.15 has it on. Switch it off in SBC v0.22.1, or
  write `options snd-hda-codec-creative-ae9 pcm_dsd=0` to that file. Never
  touched it? Nothing to do, you get DSD.
- **MPD on `hw:AE9,0` no longer crackles at 44.1 kHz.** With its default
  buffer (500 ms) a 44.1 kHz file got only 2 periods (2 x 11024 frames),
  and a refill that came a little late played old audio (the card's DMA
  reads about 0.7 ms ahead), with no xrun logged. The buffer's ends now
  sit on sizes 4 periods make: 4 x 5520 at 44.1 kHz, and 5.1 got the same
  fix. The `buffer_time "481760"` workaround is only needed on 0.12.14.
  PipeWire was never affected; its default buffers are unchanged.
- **Players asking for their own buffer size work.** A player that opens
  the card directly and asks for a buffer time or size (MPD's
  `buffer_time`, `aplay --buffer-time`, `speaker-test -b`) could get
  "Invalid argument": the card's buffer is a whole number of periods, and
  some sizes ALSA offered no split of periods could make. 0.12.14 refused
  about 1 such request in 6 in our tests (on the card at 88.2 kHz, 108 of
  471 buffer times); now none.
- **Volume safety: the head-unit volume no longer crosses outputs.** After
  every reload (`alsactl restore` sets the output first, then the volume),
  the speakers could get the headphones' level and the headphones the boot
  default. A volume set while an output switch is still pending now goes
  to the output you picked.
- **Native DSD64, sturdier.** An output switch while DSD plays: the
  player's restart now waits for the switch to finish (interruptibly, 3 s
  at most) instead of running in the middle of it. A DSD stream that was
  set up but not yet playing when Direct Mode went off (or a switch began)
  could then start silent, with no error; now the player gets an error and
  sets it up again. Draining and paused DSD streams are stopped too, and
  Direct Mode off can no longer deadlock against an unload. DSD streams
  report 32 significant bits (`aplay -v`, MPD), not the PCM 24. With DSD
  on, a PCM stream's buffer is cleared in full at setup, as ALSA does it
  (for players that use mmap).
- **Direct Mode on** stops a DSP-mode stream from a work item now, so a
  player closing at that moment can't free the stream under the stop.
- **Kernel log:** the "unlocked secondary bus reset" warning at every load
  is gone (the driver holds the PCI config locks the kernel expects during
  the card's bus reset), and so is `alsactl restore`'s "Head Unit Phantom
  Power: Resource temporarily unavailable" at every boot and reload.
- **debugfs `state`:** the playback line says DSD64 while native DSD
  plays, and "DAC port feeds: none" says why when that's right (native
  DSD, or the 44.1 kHz family through the S/PDIF transmitter).
- **`ae9-full-dump`:** every stream labelled by where its jack lives
  (head-unit rear RCA in and optical out added), every capture device, a
  driver log that keeps its timestamps, and whether the PCI error (AER)
  counters can move on your machine.
- **WirePlumber:** the 0.4 `.lua` is installed only where WirePlumber is
  0.4 (Fedora's 0.5 logged "Old configuration file detected"); the safe
  start volume is unchanged everywhere.
- **Module options: 30 -> 21.** Removed, each fixed at its default:
  `hu_master` (the head-unit volume and mute are always "Master"),
  `eq_headroom` (always on), `fx_spk_cfg` ("Speaker Config" starts at 2.1;
  the control still changes it) and `dma_trace` (its lines now come with
  `debug=1`). The five fault-injection hooks (`dsp_fail_inject`,
  `hung_inject`, `scp_full_inject`, `rirb_inject`, `rirb_inject_us`) are
  only in a test build now (`make AE9_TEST=1`). An old line in
  `/etc/modprobe.d` naming one is ignored, with an "unknown parameter" line
  in the kernel log; the driver still loads. Details:
  [OPTIONS.md](docs/OPTIONS.md#removed-in-01215).
- Tested: every command and register write compared with 0.12.14 (the
  same); the card's buffer negotiation matched the desk model on about
  450,000 requests; MPD at 44.1 kHz with its default buffer, DSD output
  switches, knob switches, end-of-track switches, Direct Mode off mid-DSD
  and a driver reload with Direct Mode off; before that, about 21 hours of
  DSD/PCM playback on 0.12.14 with DSD on (130+ DSD switches, four
  suspend/resume cycles): Driver Health 0 throughout.

## 0.12.14 (2026-11-20)
Native DSD64. On Linux. On a PCIe card. 💣🎧

Works with SbAe9-SBC v0.22.0 (shows a native DSD stream, and a switch for
it) and SbAe9-AudioMon v0.4.9.

- **Native DSD64 (experimental, opt-in).** `.dsf`/`.dff` files go to the
  DAC's own DSD decoder as a 1-bit stream at 2.8224 MHz: no conversion to
  PCM anywhere. It's the path Creative's Windows DSD driver uses, decoded
  by watching it drive the card: the card's second chip (CA0113) clocks the bits straight to the
  ES9038, past the DSP and the router. Turn it on with `pcm_dsd=1` (or SBC's
  switch), then play with a player that sends DSD to ALSA, like MPD with
  `dop "no"`. DSD64 only, Direct Mode only, on the card's RCA out and the
  head unit's headphones. How to: [USING.md](docs/USING.md#native-dsd64-experimental-01214).
  Checked on the card: the DAC reports its DSD decoder running and locked
  at 2.8224 MHz, with the same register values Windows uses; clean with
  aplay and MPD (whole albums), on both outputs, through output switches,
  stops and restarts, and Direct Mode off mid-play (stopped cleanly). Off
  by default this release while it gets more use; PCM is unchanged with it
  off.
- **No DSD128, and why:** the card can't clock it. Its I2S block has no
  rate above 88.2 kHz in the 44.1 kHz family (we tried every code: the DAC
  measured 192 kHz-family clocks). That's why Creative stops at DSD64 too.
  DSD128/256 files still play, as PCM.
- **Optical in: no more false restarts.** A once-a-second check could land
  on the same buffer position a whole number of laps later and restart a
  recording that was fine (a click). It now also checks that the card's
  interrupts stopped. Optical-in events are counted in the debugfs `state`.
- **Head unit:** while it's dark (unplugged, powered off), the log says
  "not answering" once and "answering again" once, instead of a line every
  half second; no status reads while it's quiet; every frame counted, with
  why one went unanswered (debugfs).
- **`ae9-reload` keeps your forced PipeWire rate and quantum** (PipeWire's
  restart used to drop them).
- **`ae9-full-dump --report`:** one `.tar.gz` to attach to an issue, plus
  the files to read: the dump, `system.txt` (kernel, distribution, driver,
  install, firmware, PipeWire/WirePlumber versions) and `kernel-log.txt`.
  Every dump now also shows every PipeWire node with its xruns, each
  stream's volume and channel map and what feeds the AE-9's outputs, the
  card's PipeWire profile, the names of your PipeWire/WirePlumber config
  files, and the PCI path: the card's bridges, link speed and width, ASPM,
  power state, error counters, the card's interrupt and IOMMU group.
  Dumps go to `~/ae9-dumps`.
- **Names:** the 44.1 kHz family plays over the card's internal S/PDIF
  line to the DAC (the log said "sample-rate converter"; the DAC measures
  exactly 176.4 kHz on its S/PDIF input); the bridge is named by its chip
  (Tundra Tsi381 or ASMedia).
- **8 options removed:** the six Sound Blaster Command feature flags,
  `router_poll`, `rt_dsp_walk` and `wuh_96k`, all always on.
- **Firmware checked by SHA-256** and size instead of MD5.
- **Docs:** an input linked to the speakers (a console on optical in) can
  tear all audio, and the WirePlumber fix; optical in takes PCM only (no
  Dolby/DTS); PipeWire older than 1.6.8 can leave one channel silent after
  a bit-depth or rate change during playback (fixed in PipeWire); quantum
  1024-2048 at 384 kHz; the harmless "Refused to change power state" line at
  suspend.
- Tested: every command and register write compared with 0.12.13 (the same,
  DSD off), optical replugs, head-unit power cycles, CPU stress, three
  suspend/resume cycles and a warm reboot: Driver Health 0 throughout.
- Thanks s3boun3t, for the PipeWire 1.6.8 find and the dumps that shaped
  the new report.

## 0.12.13 (2026-11-18)
Same sound, tougher driver. 🛡️

Works with SbAe9-SBC v0.21.4 and SbAe9-AudioMon v0.4.9. Both now let go of
the card while `ae9-reload` runs and come back by themselves.

Nothing changes in how the card sounds. This release adds checks Windows
makes that we didn't, a safety net for the head unit's amp, and a reload that
no longer trips over the apps.

- **Head unit: checks before every byte, as Windows.** Before each byte to
  the head unit, the driver now checks that the UART has room to take it
  (normally from a status read it already made, so it costs nothing). If the
  UART stays full for 2 ms, that frame is dropped as unanswered with a
  warning; the next poll sends it again. Before changing the UART's line
  settings at head-unit set-up, the driver waits for the UART to go idle,
  reading out any bytes still arriving (as Linux's own UART driver does),
  and stops at once if the card is gone. On our card neither check has ever
  had to wait.
- **Headphone amp safety net.** If the head unit's amp disagrees with the
  output you chose (headphones or speakers) for over a second, the driver
  sends the jack frame again. Only while the head unit is attached and two
  full polls agree it is; at most 3 tries, then one warning and nothing more
  until it agrees again. Switching outputs, Line Out Virtualization, a
  re-attach or a frame sent by hand through debugfs restart or pause it.
- **Direct Mode slot walk waits for the router chip** to finish its own
  work first, one less way for the two to cross.
- **`ae9-reload` leaves a notice** (`/run/user/<your uid>/ae9-reload`, gone
  when it finishes) so Sound Blaster Command and AudioMon let go of the card
  instead of holding the reload up, then reopen it. Tested with both open.
- **32-bit DMA.** The card can now use memory anywhere below 4 GB instead of
  below 1 GB, as Creative's Windows driver does. The log says whether the
  card's DMA goes through the IOMMU or passthrough. Tested after a reboot
  (the card's rings and buffers just under 4 GB) and with `iommu=pt`.
- Tested: every command and register write on the card compared with
  0.12.12 (only the planned status reads added), output switches, the amp
  net forced, suspend/resume, a power-off cold start, and a 21-hour soak with
  Direct and DSP mode, SBX, Voice Clarity and Voice Morphing, 48 and 96 kHz,
  recording and voice calls: Driver Health 0 throughout.
- Known, harmless: under heavy load the log can say "head unit: 1/15 poll
  frames unanswered" now and then (three times in that soak). The next poll
  half a second later repeats every frame. 0.12.12 does the same; a later
  release counts these to pin down why.
- `wuh_96k` and the six options Sound Blaster Command reads are still here;
  they go in a later release (SBC v0.21.4 no longer needs them).

## 0.12.12 (2026-11-17)
Same card, same commands, readable driver. 🧹

Works with SbAe9-SBC v0.21.3 and SbAe9-AudioMon v0.4.8. SBC now goes by
the driver version instead of reading feature options; AudioMon gets a
"Driver health" line.

Nothing changes in how the card sounds or behaves. This release is two
small fixes, a big clean-up inside the driver, and 42 fewer module options.

- **Fixed: a card answer that arrived late could still cost a stall.** When
  an answer took longer than 200 µs to reach memory, the driver gave up on
  it; if a command was waiting for that answer, the command timed out (a
  100 ms pause, a command-ring reset, a timeout in the log) although the
  answer turned up a moment later. The driver now keeps watching and takes
  the answer when it lands. On our card answers arrive within 5 µs, so this
  didn't happen in normal use; in a forced test, 609 answers held back:
  609 caught, 0 timeouts. The debug state shows it (`RIRB given-up slots`).
- **Router chip safeguard:** a router-chip setting's value is now sent only
  by the task that selected that setting, under one lock, so it can never
  land on a setting another task just selected. Every setting the driver
  sends already came from one task; a crossed one would be refused and
  counted (`router chip values refused` in the debug state, 0 on our card).
- **Inside: every command list in the driver is now readable C.** Up to
  0.12.11, much of what the driver sends the card was tables captured from
  Creative's Windows driver, replayed by an engine: the start-up before the
  firmware download, the set-up after the DSP starts and the start-up tail,
  playback and recording start and stop, the speakers/headphones switch,
  the power-down, the warm restart, DSP mode on and off, the stream drain,
  the format check, the BAR2 init, the head unit's poll and re-attach. Each
  is now C that says what it does, step by step. The replay engine and the
  fallback tables that never ran are gone; `creative_ae9_seq.c` is split
  into `creative_ae9_seq.c` and `creative_ae9_seq_run.c` (with
  `creative_ae9_seq.h`).
- **The card gets exactly the same commands as 0.12.11.** Proven offline
  (a test harness runs the new code and the old tables side by side and
  compares every command, wait and log line in thousands of situations; it
  caught all 363 errors planted on purpose) and on the card (every command
  and every register write recorded through load, playback at each rate,
  DSP mode, the output switch, the mic and What U Hear: 0.12.11 and 0.12.12
  identical), then a power-off cold start, two suspend/resumes and
  listening. What you may notice: some block lines in the kernel log show
  smaller counts (e.g. "32 verbs" where 0.12.11 said 104): they now count
  the commands sent, not the table entries.
- Known, harmless, also in older versions: right after a power-on, the log
  may say "SBX: the DSP's input path is not active in the router: no audio
  in DSP mode" once. It's a false alarm (the check reads the router before
  the router chip has finished; DSP mode plays). A later release checks
  again before warning.
- Removed module options (bring-up diagnostics, no longer needed):
  `stream_rings_off`, `fw_rings_off`, `fw_posbuf`, `fw_verify`,
  `corb_rings`, `ring_irq`, `enable_pcm`, `load_fw`, `bit9_test`,
  `debug_block_log`, `pcm_posbuf`, `pcm_nowakeup`, `hu_debug` (`debug=2`
  still logs the raw head-unit button state), `vc_quiet_ms`, `bridge_log`
  (the bridge status lines are always logged, as by default before); an
  old line in /etc/modprobe.d naming one only logs 'unknown parameter'
  and is ignored.
- Removed 'as before' fallback switches, now always on (each was the
  default, so nothing changes): `win_reset2`, `warm_reset`, `board_d0`,
  `codec1_failfast`, `pcicfg40_fix`, `overlay`, `scp_event`,
  `scp_full_resend`, `unmute_check`, `pcm_unmute`, `pcm_stop_block`,
  `rt_chain_walk`, `rt_dac_clean`, `stream_drain`, `fmt_check`,
  `src_reclock`, `hu_sbx_mode`, `hu_reattach`; also `dsp_soft_tries`
  (always 3, as Windows), `sentinel_clear` (the DSP's SCP queue area is
  never zeroed, as by default before) and `in05_host` (stream 0x05 is
  never switched on from the host, as by default before). An old
  modprobe.d line naming one is ignored, as above.
- Timing tunables are now fixed at their defaults (constants in the
  driver): `hu_fast_ms` (40 ms knob poll), `hu_cmd_settle_us` (4 ms),
  `codec_probe_delay_ms` (200 ms), `resume_tries` (3), `resume_delay_ms`
  (2 s), `dsp_switch_ms` (3 s). An old modprobe.d line naming one is
  ignored, as above.
- 38 options are left. The six Sound Blaster Command reads (`surround_96k`,
  `surround_192k`, `dsp_96k`, `pcm_176k4`, `dac_441`, `hp_live_upload`)
  stay in 0.12.12; SBC v0.21.3 checks the driver version instead, so they
  go in a later release. docs/OPTIONS.md is reorganised: settings you may
  want, the ones Sound Blaster Command reads, the fallbacks kept for one
  more release, and debugging, with the full list of removed options.

## 0.12.11 (2026-11-15)
Full volume in DSP mode, and switch freely. 🎚️

Works with SbAe9-SBC v0.21.1 and SbAe9-AudioMon v0.4.7. Their next
versions follow it: SBC's pause between setting changes drops to 2 s and its
"DSP mode is quieter" notes go; AudioMon gets a "Driver Health" row.

- **Fixed: DSP mode (Direct Mode off) played 6 dB quieter than Direct
  Mode, and only half of the audio.** The DSP runs at 96 kHz and sends
  each channel to the DACs on two lanes, every other sample on each; the
  driver connected only the first lane, so the DACs got half the samples
  (6 dB down, plus an inaudible ultrasonic mirror image). The card's
  router chip normally sets these lanes up itself, but on our card its
  own setup fails and leaves them unconnected. The driver now connects
  every lane in the router chip's own slots for them, the way Creative's
  Windows driver routes its Direct Mode. On the card: DSP mode now plays
  at Direct Mode's level (0.0 dB, was −6.1 dB), Bass Redirect reaches the
  sub every time, and 5.1 gets each channel's full signal. **⚠️ DSP mode
  is now 6 dB louder at the same volume, on the headphones too: turn it
  down before you switch.** `rt_dsp_walk=0` brings back the old routing,
  `1` connects the front lanes only.
- **Fixed: the card's router chip could be left half set up after a
  power-on**, so DSP mode depended on the driver patching its routes. At
  the first load after a power-on the driver sent the router chip setup
  commands faster than it takes them; it refuses one while it's still busy
  with the last, and a refused "select" sends the next value to the wrong
  setting. One of them left a DAC allocation stuck until the next
  power-off, and from then on the router chip's own DSP-mode routing failed.
  The driver now waits until the router chip is ready before each of its
  commands and checks the answer, as Windows does; it also releases the DSP
  route at start-up as Windows does, and frees a stuck allocation if it
  finds one (no power-off needed). On the card, after a power-off: the
  router chip sets up DSP mode completely by itself. A new start-up line in
  the kernel log shows it every load.
- **Fixed: the mic could sound like a chipmunk after a rate change.**
  With a recording running (Discord, OBS), playing something at 96 or
  192 kHz and then switching Direct Mode off could leave the mic at about
  twice the pitch, slightly metallic, until the app reopened it. The
  card's router chip sometimes hands the running mic the same router
  slots DSP mode always used for the speakers, and DSP mode wrote over the
  mic's feed. The driver now leaves any slot that's in use alone and puts
  its own route elsewhere. On the card: the trigger (192 kHz, then DSP
  mode) broke the mic in 2 of 3 tries before; 0 of 40 checks after.
- **Fixed: DSP mode could go silent.** Two more ways into the same router
  slots (the new lane routing above avoids them entirely; this remains
  the fallback): at 96 kHz in DSP mode the router chip wires the audio straight
  into the DSP from those slots, and the driver wrote over the DSP's input
  (silent until Direct Mode or 48 kHz); and after a few switches the
  driver could run out of free slots, because a route it moved never gave
  its slot back (silent in DSP mode until a power-off). Both fixed; on the
  card, 60 checks across mic trips and 48 ↔ 96 kHz switches in DSP mode,
  0 silent, the free-slot count steady. The free count is in the debug
  state (`router free slots`).
- **Fixed: unloading the driver could crash the kernel** if the card
  stopped answering during the unload (the usual moment for
  `sudo modprobe -r`): the "card stopped answering" clean-up was started
  after the sound devices it touches were already freed. Proven on the
  card with a forced hang during unload: no crash, card back without a
  power-off. Found by an outside code review, as were the next two.
- **Safer DMA when a stream won't stop:** its buffer list is now kept
  instead of freed (so a stuck engine can't write into reused memory),
  and a card that dropped off the bus no longer logs false "still
  running" errors.
- **Command ring hardening:** an unreadable answer pointer (a card off
  the bus, or a glitch behind a PCIe bridge) is never used as a position
  any more, and an answer from the wrong codec is never taken as ours.
  New counters for that: `never landed`, `other codec`, `unreadable write
  pointer`, `BDLs kept`, all 0 on a healthy card.
- **New: "Driver Health"**, a read-only control any user can read
  (`amixer -c AE9 cget name='Driver Health'`; no root needed, unlike the
  debug state): those counters plus command timeouts, late ring answers and
  the router's free slots. SbAe9-AudioMon can show them. The router's
  free-slot count is now right too (the old one missed slots the router chip
  had freed itself and drifted down without a real leak), and when the
  driver has to place a route itself it takes a slot the router chip won't
  hand out next.
- Rapid switching no longer wears the card down: 640 random setting
  changes, some with no gap at all, came back clean every time (the old
  "card wear" was the early-read bug 0.12.10 fixed). SbAe9-SBC's pause
  between changes drops to 2 s.
- Docs: Linux's workaround for this Creative controller quirk dates from
  2010, not 2009 (0.12.10's entry said 2009).

## 0.12.10 (2026-11-15)
No more hangs, and profiles on the fly. 🍁

Pairs with [SbAe9-SBC v0.21.1](https://github.com/3xHelix/SbAe9-SBC) (the Headphone Profile tip and the encoder notes say a new profile loads while audio plays, when the driver does) and [SbAe9-AudioMon v0.4.7](https://github.com/3xHelix/SbAe9-AudioMon) (unchanged).

Thanks to arkhodakov (the report behind the source-install fix), and to
DarkNikGr and arkhodakov, now listed as contributors with their original
PR #2 and PR #3 commits.

- **Fixed: the card could stop answering after effect changes in DSP mode**
  (SBX on/off and the like), most often while recording. The card's
  controller sometimes reports a new answer a few microseconds before the
  answer is actually in memory, and the driver read it too early: it got
  an old entry instead, waited 100 ms for an answer that had already
  arrived, then reset its command ring, which sometimes left the card dead
  until `ae9-reload`. The same early reads lost the occasional DSP reply
  (harmless, it was asked again). The driver now waits for the answer to
  land (a few microseconds), as Linux has done for Creative's sound
  chips since 2010. On the card, 150 SBX toggles while recording all four
  inputs: 1282 answers caught landing late, 0 errors, 0 lost replies,
  where before every run had lost replies and the old code hung the card
  in 1 of 3 runs like it. Found with a full command trace of a hang.
- **Headphone profiles now load while audio plays**, as on Windows. Before,
  a newly picked profile waited until every playback and recording had
  stopped, because uploading during playback used to break the DSP; that
  turned out to be the same early-read problem fixed above. On the card,
  160 profile changes with music playing, with all four inputs recording
  and with EQ toggled after each: every one loaded and checked out, no
  errors. Expect a small click as the profile switches (Windows does the
  same). `hp_live_upload=0` brings back the wait.
- **The card stopping answering now also stops its audio streams.** A
  crashed card's recording engines kept writing to memory addresses it
  made up (the IOMMU blocked them, so no harm done, but the log filled
  with `IO_PAGE_FAULT`s). Now every running stream's DMA is stopped at
  once, and every open stream ends with "No such device", so players,
  PipeWire and AudioMon stop cleanly instead of waiting on a frozen
  stream; `ae9-reload` brings it all back. Every stream stop also waits
  until the card confirms its DMA has stopped, as the HD-Audio spec asks.
  New diagnostic option `dma_trace` logs each stream's buffer addresses.
- **Fixed: a source/DKMS install didn't load the driver early at boot.**
  `scripts/dkms-install.sh` (and the README's file list) left out
  `ae9-modules-load.conf`, which every package installs, so the driver
  loaded through udev alone, where the DSP's first start failed on about
  half of cold boots. The script now installs
  `/etc/modules-load.d/creative-ae9.conf` (an existing one is left alone;
  `--remove` takes it out while it's still ours), and `--check` shows it.
- Docs: measured on the card (uv53) and corrected in the decoded tables
  and the in-tree notes: the second DAC's volume registers 2/3 drive the
  Rear jack and 4/5 the Center/Sub jack (the labels had them swapped; the
  driver sets all four alike, so nothing changes in use); its registers
  0/1/6/7 reach neither jack; the head unit's status bits read the
  Headphone Impedance Selector switch (IEM / N / High), now in USING.md.
  From a PSU-cold read (uv68): the 8051 code patch Windows writes at
  start-up is already in the card's program memory at power-up (a no-op
  on the AE-9), and GPIO pin 0 low cuts both DACs off the I2C bus.
- Docs: the README is now a short front page (what works, install,
  firmware, using it, help); the details moved to `docs/`: USING.md (every
  feature), TROUBLESHOOTING.md (quick fixes, reports, known issues),
  INSTALL-FROM-SOURCE.md, OPTIONS.md (module options) and DEVELOPING.md.
  The packages install them with the README.

## 0.12.9 (2026-11-14)
One command to bring it back. 🔁

Pairs with [SbAe9-SBC v0.21.0](https://github.com/3xHelix/SbAe9-SBC) (follows "Card Answering": shows its "stopped answering" screen by itself, lets go of the card, names `ae9-reload` with a Copy button) and [SbAe9-AudioMon v0.4.7](https://github.com/3xHelix/SbAe9-AudioMon) (lets go of the card when it stops answering, names `ae9-reload`, comes back by itself after the reload).

- **Fixed: the head unit showed no "AE-9" at start-up in 0.12.8** (blank,
  then "-SP-"/"-HP-", then the volume). The new display on/off setting was
  switched on only after the start-up had already sent its text, so the
  start-up blanked the display instead. Now "AE-9" shows again for about
  4.6 s at every boot and driver reload, as on Windows.
- **New: "Card Answering"**, a read-only control: it turns off, with a
  change event, the moment the card stops answering or drops off the bus.
  Apps that only listen can then let go of the card, so the driver can be
  reloaded while they're open (SbAe9-SBC and SbAe9-AudioMon use it). A
  reload brings it back on.
- **Fixed: unloading the driver right after it marked the card as stopped
  could leave the card wedged** until a power-off. The unload skipped its
  power-down for a card that had stopped answering, even when the card had
  come back (or, in testing, was never really stuck), and the next load
  found the DSP busy. The unload now asks the card once and runs the full
  power-down when it answers.
- **New: `ae9-reload`**: reloads the driver in one command. It stops what
  holds the card (PipeWire, WirePlumber, the AE-9 helper services,
  alsa-state), unloads and loads the driver, waits for the card and starts
  everything again. It lists anything else still holding the card, and says
  when only a power-off will help. `ae9-reload --check` only shows who
  holds the card.
- The bring-up log shows the card register `0x1c` (before, after the bus
  reset, after Windows' start-up writes), and `ae9-full-dump` reads it: bit 9
  of it switches the second codec off (tested on the card; the AE-9 must
  keep it clear). `bit9_test=1` repeats that test at load.

## 0.12.8 (2026-11-14)
The head unit says hello again. 👋

Pairs with [SbAe9-SBC v0.20.0](https://github.com/3xHelix/SbAe9-SBC) (a "stopped answering" screen with the reload command when the card stops answering; a note, with a "Use 48 kHz" button, when DSP mode waits for a 48 kHz stream) and [SbAe9-AudioMon v0.4.6](https://github.com/3xHelix/SbAe9-AudioMon) (no changes needed).

Thanks to arkhodakov (PR #3: the cause, the fix and the tests) and
s3boun3t (a side-by-side with another AE-9 driver that pointed at the
head unit's attach marker and a misleading register label).

- **Fixed: the head unit could miss its start-up handshake**, leaving the
  headphones and the mic silent until a reload. The driver powered the
  head unit (GPIO pin 5) only just before its first start-up frame. On one
  ASMedia card it started answering about 200 ms in and missed 9 or 10 of
  the 246 frames; with the handshake among them, nothing worked. The
  driver now runs Windows' board start-up step first: head unit powered
  seconds earlier, DAC reset pin 0 pulsed with both DACs muted. Tested on
  both board versions, after reloads and a cold boot: the head unit answers
  its first frame at the first try, 0 of 246 lost (without the step, the
  IDT card needed 3 tries). If it still doesn't answer, the driver retries
  its first frame for up to ~1 s. `board_d0=0` is the old behaviour.
- **Fixed: a 3.5 mm headphone unplug could go unnoticed.** A head-unit
  reply ends at its length byte, but the driver stopped reading at the
  first 0xf7 byte. The status byte is exactly 0xf7 in headphones mode with
  nothing plugged, the SBX light on and phantom power off, so that reply was
  cut short and shifted the next one: the unplug was never seen (3 of 3
  tries; now 0.01 s), and a false "knob press bit stuck" could appear. All
  478018 replies in 28 Windows traces end at their length byte.
- **Fixed: the head unit's rear RCA input was dead after a driver
  reload** (unload + load without a power-off): recording failed at once
  with "Input/output error" until the next cold boot. The unload leaves
  both codecs asleep, and start-up only ever woke the first. The driver
  now wakes the second codec (rear RCA input, optical in and out) when it
  finds it asleep. Tested over 3 reloads; optical in and out checked
  working after a reload too.
- **New: the driver stops when the card stops answering.** Toggling SBX on
  and off very fast once left the card on the bus but no longer answering
  commands; the driver kept sending for 4 minutes (1420 timeouts, up to 2 s
  per effect setting) until a reload. Now 8 timeouts in a row on a running
  card log one line, "card stopped answering", with the reload command,
  and every later command fails at once. A reload (or sleep/wake) clears
  it. A healthy card's rare timeouts come one at a time and the next
  command answers, so they don't count. Control writes (alsamixer, SbAe9-SBC)
  then fail with "No such device" instead of quietly doing nothing. The debugfs `state` file shows it;
  `hung_inject` (with `debug=1`) tests it without a real hang.
- **New: the head unit shows "AE-9" at start-up, as on Windows**: "AE-9"
  for ~4.6 s, then "-SP-"/"-HP-" for ~5 s, then the volume. The driver sent
  "AE-9" before, but replaced it with "-SP-" within a fraction of a second.
  A knob turn shows the volume at once. Tested on a cold boot.
- **New: the head unit is set up again when it loses its setup** while
  running (a power dip on its cable, or the stop frame). It kept answering
  but showed nothing new, and its headphone amp stayed off. The driver now
  reads the head unit's "set up" marker on every poll, as Windows does, and
  sends its setup again from the current state: output, knob light,
  volume, mute, with "AE-9" first. Phantom power goes off, as at start-up.
  Tested on headphones and speakers. `hu_reattach=0` switches it off.
- **New: hold the SBX button 5 s to switch the head unit's display off or
  on**, as on Windows (the knob light stays). The SBX button now acts when
  released, as on Windows; a short press still switches SBX. New control
  "Head Unit Display" does the same, for apps.
- Docs: `docs/DECODED-SEQUENCES.md` checked step by step against ca0132,
  the datasheets, Windows captures and card reads. Every
  step the driver sends (1681 with default settings) is named; the few
  details still unproven are listed under "Open items".

## 0.12.7 (2026-11-12)
Monitor yourself, keep your Voice Clarity. 🎙️

Pairs with [SbAe9-SBC v0.19.0](https://github.com/3xHelix/SbAe9-SBC) (the card's own mic monitor, with no delay, together with Voice Clarity; a monitor warm-up that works after a Direct Mode switch or driver reload; a +30 dB Mic Gain button when `mic_boost_30` is on) and [SbAe9-AudioMon v0.4.6](https://github.com/3xHelix/SbAe9-AudioMon) (no changes needed).

Thanks to HandsomeHans (the report behind the source-install tools fix) and
s3boun3t (the questions behind the +30 dB option, and a round of output
routing measurements).

- **Fixed: the card's mic monitor broke Voice Clarity until a power-off.**
  Once "Mic Monitor" had been on, Voice Clarity recordings made with it off
  came out wrong (left quiet, right empty). Turning the monitor off left
  the DSP's mic tap with nothing reading it. The driver now puts that route
  back when the monitor goes off, so the monitor and Voice Clarity can be
  used together. "Mic Monitor Used Since Power-up" stays for older
  SbAe9-SBC versions but always reads off.
- New, optional: **Mic Gain up to +30 dB** with `mic_boost_30=1`. The mic
  preamp has a +30 dB step that Windows doesn't use. It's clean, but
  normal speech into a typical mic clips there: it's for quiet mics.
- New, optional: **a "clean mic" example**, `config/ae9-clean-mic.conf`
  (packages: `/usr/share/creative-ae9/examples/`). It adds an input "AE-9
  Mic (clean)": the mic through PipeWire's built-in WebRTC noise
  suppression, like the software clean-up Windows applies. On the card:
  room hiss and hum 20-30 dB lower, speech level unchanged, about 35 ms
  extra delay. See "Clean mic" in the README.
- Source install (`scripts/dkms-install.sh`): it now also installs the
  command-line tools (`ae9-hp-profile`, `ae9-get-firmware`,
  `ae9-full-dump`, ...) in `/usr/local/bin`, so SbAe9-SBC's custom
  headphone profiles work without a package. And it really refuses to run
  next to a packaged build (COPR, .deb/PPA, AUR): the check looked for the
  wrong package names, so a source install could leave two copies.
- Debugging: debugfs `dacr` / `dacw` read or write one DAC register (root).

## 0.12.6 (2026-11-11)
Clean routes, clean sound. 🔀

Pairs with [SbAe9-SBC v0.18.0](https://github.com/3xHelix/SbAe9-SBC) and [SbAe9-AudioMon v0.4.6](https://github.com/3xHelix/SbAe9-AudioMon) (no changes needed on their side).

- **Fixed: What U Hear could stall after a Direct Mode switch while the
  optical out played** (the known issue in 0.12.5). Direct Mode playback
  wrote into fixed router slots that the card's router chip may have given
  to What U Hear. It now uses the slots the chip hands out, as Windows does.
  `rt_chain_walk=0` is the old behaviour.
- **Fixed: a router stream count went one too high** after switching Direct
  Mode on while playing (until the next reload). The driver no longer
  switches the DSP's host stream on itself (the router chip does it, as on
  Windows), and it hands every leftover count back at shutdown and
  start-up. `stream_drain`, `in05_host`.
- **Found and fixed in testing (never in a release): leftover router routes
  could make the analog out sound gated and metallic** (48/192 kHz), or 96
  kHz very quiet, until a power-off. A DSP-mode route the What U Hear fix
  moved, plus an input route the driver adds in DSP mode, were never
  switched off. The driver now switches such routes off when Direct Mode
  starts and at shutdown, and keeps one feed per output in DSP mode.
  `rt_dac_clean`.
- DSP mode: the output unmute is read back and resent until it takes, and
  sent at every playback start and stop, as Windows does (`unmute_check`,
  `pcm_unmute`).
- `ae9-full-dump` has a read-only "Driver state" section (debugfs
  `state`): mode, counters, router stream counts, GPIO pin levels, the
  head unit's unanswered start-up frames, the routes feeding the DACs.
  It lists one line per control.
- Every step the driver replays from Windows now has a known meaning (1633
  of 1633): the last one, 0x100e34, is a fixed setting in the DSP's debug
  block (read on the card). The decoder also names the card's clock
  registers.

## 0.12.5 (2026-11-10)
Restarts, for real this time. 🔁

Pairs with [SbAe9-SBC v0.18.0](https://github.com/3xHelix/SbAe9-SBC) (a hint when headphones are plugged in but the card plays on speakers; fixes for PipeWire 1.0 / WirePlumber 0.4 on Ubuntu 24.04 and Mint 22) and [SbAe9-AudioMon v0.4.6](https://github.com/3xHelix/SbAe9-AudioMon) (meters work on PipeWire 1.0.x).

Thanks to Kaiba (round after round of ASMedia restart tests: the logs that
found both restart bugs below), DarkNikGr (Dolby Digital and DTS confirmed on
a real receiver through the optical out, plus his reports) and s3boun3t (for
hanging out and cheering us on, plus the PipeWire 1.0 reports from
Linux Mint).

- **Fixed: 0.12.4's restart fix was incomplete. After a warm reboot or a
  driver reload, DSP mode and What U Hear could stay silent**, and after a
  reload even Direct Mode. The card's router chip counts how often each
  stream was switched on and keeps that count until the power goes off; the
  driver switched the DSP stream on at every DSP-mode switch but off only
  once, so the leftovers kept the next start from connecting it. The driver
  now keeps the count the way Windows does: it switches the stream on only
  when it's off, and hands every leftover back at shutdown, at start-up and
  when you leave DSP mode.
- **Fixed: ASMedia-bridge cards were silent after a driver reload.** The
  driver skipped the card reset at start-up behind that bridge (since 0.9.8,
  when the reset seemed to take the bridge down; the real cause was fixed
  later), so a reload started on the card's leftover state. The reset now
  runs on every card. Tested by Kaiba: hot reloads, a cold and a warm boot,
  and Voice Clarity now works after a warm reboot too. `bus_reset=0` turns
  it off.
- **Fixed: a DSP message could lose a word when the DSP's command queue was
  busy** (seen a few times per boot on some cards with Voice Clarity on).
  The card's router chip refuses a word while the DSP's queue is full and
  keeps saying "full" until the next word. The driver used to wait 2 s and
  then send the next word, losing the refused one. Now it waits out "busy",
  sends a refused word again after a short pause (up to 2 s) until it goes
  in, and logs how many tries it took. `scp_full_resend=0` is the old
  behaviour, for diagnosis only. Tested by Kaiba on an ASMedia card: the
  word that used to jam goes in after one resend (4 ms).
- **Fixed: on Ubuntu 24.04 / Mint 22, Debian 12 and openSUSE Leap the AE-9
  started 12 dB louder than intended** (-24 dB instead of -36 dB). Their
  WirePlumber 0.4 ignores the packages' safe-volume rule, which is written
  for WirePlumber 0.5. The packages now also install a WirePlumber 0.4
  version (`51-ae9-safe-volume.lua`). 0.4 can only set the start volume for
  every output at once, so there any output without a saved volume starts
  at -36 dB. Volumes you set are still kept.
- Optical out and optical in no longer offer 176.4 kHz (their converters
  don't support it), and a 176.4 kHz main stream isn't mirrored to optical.
- The DSP's start-up reset is repeated while the DSP answers busy, as
  Windows does.
- `dsp_fail_inject` (a test option) only acts with `debug=1`.
- Confirmed by DarkNikGr: Dolby Digital and DTS through the optical out to a
  receiver, both with `ae9-optical-passthrough` and SbAe9-SBC's encoder.
- Known issue, not new: switching Direct Mode while the optical out plays
  can leave What U Hear recordings stalling until the driver reloads (see
  README, Known issues).

## 0.12.4 (2026-11-09)
Restarts and Voice Clarity, the Windows way. 🔁
Pairs with [SbAe9-SBC v0.17.2](https://github.com/3xHelix/SbAe9-SBC) (adds the rtcwake tip) and [SbAe9-AudioMon v0.4.5](https://github.com/3xHelix/SbAe9-AudioMon) (warns when a Voice Clarity recording is hit by the mic monitor quirk). Thanks to Kaiba for the Voice Clarity report that found two of these.

- **Fixed: restarting the driver without a power cut could break the
  card.** Reloading the driver (or a warm reboot) got riskier each time:
  the 5th or 6th restart since the last power-off could leave the DSP
  stalled or the card dark until a PSU power-off. Our unload left the
  card's DSP codec in a deep sleep and the next start reset it without
  waking it. Now the driver restarts the card the way Windows does:
  light sleep at unload, wake + 2 s before the reset, Windows' recovery
  cycle when the analog outputs report a failed ramp, a 1.5 s settle, and
  the DSP firmware always downloaded. 6 restarts in a row on one power-up
  came up clean.
- **Fixed: Voice Morphing and Noise Reduction recordings stalled the DSP
  at their start** (every Voice Morphing start, about a third with Noise
  Reduction), and a DSP message could get lost there: once a loud
  distorted take (Kaiba). Recordings now start in Windows' order, and the
  mic level settings go to the DSP once per start-up instead of at every
  recording.
- **Fixed: switching Voice Clarity off during a recording** left it
  limited to 8 kHz until the recording was reopened (Kaiba). It now goes
  back to the full-band path at once, as Windows does.
- **Fixed: a short crunch when the card's mic monitor switches on.** The
  mic is now bound before the DSP mixes it in.
- **New: a failed DSP start retries the way Windows does** (reset the DSP,
  0.5 s, download again, up to 3 times) before the heavier full restart;
  tested with a forced download failure and a forced handshake failure,
  both recovered on the second download.
- **New: a DSP that halts itself is never set running again.** The driver
  stops talking to it and logs what to do (a short sleep or a power-off),
  instead of nudging a wiped DSP back into a state that left the card
  dark at the next start.
- **New: a short sleep resets a stuck card.** `sudo rtcwake -m mem -s 25`
  (suspend to RAM for 25 s) cuts the card's power like a PSU power-off
  does; try it before reaching for the PSU switch.
- Fixed: the head unit's rear RCA input offered 176.4 kHz, which its
  converter doesn't support; it now offers 44.1, 48, 88.2, 96 and 192 kHz.
- The log now says when a DSP message had to be written into a busy
  queue (it used to happen silently).

## 0.12.3 (2026-11-09)
Fixes from a full code review of 0.12.1 and 0.12.2, all tested on a card. 🔧
Pairs with [SbAe9-SBC v0.17.1](https://github.com/3xHelix/SbAe9-SBC) (Voice Clarity never uses the card's mic monitor) and [SbAe9-AudioMon v0.4.4](https://github.com/3xHelix/SbAe9-AudioMon).

- **Fixed: a bad custom headphone profile name could stop the driver
  loading.** `ae9-hp-profile` now checks names the way the driver does (up
  to 40 bytes, so fewer letters with accents), sets the running driver
  first and saves the setting only if the driver took it. The driver skips
  a bad entry with a warning instead of refusing to load.
- **Fixed: a re-installed or removed custom profile kept playing the old
  filter.** The new file now loads by itself once nothing plays (a removed
  one switches off); "pick Off, then it again" is no longer needed.
- **Fixed: on headphones, speaker settings reached the headphones.** Speaker
  levels, distances, bass redirection, crossover and sub gain changed while
  on headphones (Virtual 7.1) are now stored and sent when you switch back
  to speakers. Speaker Config follows the stream on headphones again, so a
  5.1 stream plays discrete 5.1 when you switch to speakers mid-stream.
- **Fixed: the mic monitor played at Windows' default gain** (+9 dB) after
  turning it on or after a recording, instead of your Capture Volume.
- **Fixed: starting a recording while the mic monitor is on** moved the mic
  route under a bound input (scrambled or wrong-rate recordings possible).
- **Fixed: sleep, reboot and unload** now release the monitor's hold on the
  mic and take Voice Clarity out of the mic path; after a wake, Voice
  Clarity and the monitor come back by themselves (they stayed off).
- **Fixed: the hardware mic monitor sounded crunchy after Voice Clarity had
  been used** (the DSP's mic mode stayed on the voice processor's).
- **Fixed: `ae9-hp-profile` on Fedora Atomic** (installs under
  `/etc/firmware`, no Python crash), and the per-rate headroom script and
  `60-ae9-headroom.conf` now only touch the analog output (they could pick
  the optical output and cut a passthrough stream).
- **New: "Mic Monitor Used Since Power-up"** (read-only). Known issue,
  found in this review: once the card's hardware mic monitor has been on
  since the PC started, Voice Clarity recordings made with it off come out
  wrong (left channel quiet, right channel empty) until the PC is powered
  off. It's in the card's DSP firmware; Windows never turns this monitor on,
  so Creative never met it. SbAe9-SBC v0.17.1 uses its software Listen
  while Voice Clarity is on and warns before mixing the two; the driver
  logs a warning when it happens. Plain recordings are not affected.
- README: the What U Hear 5.1 profile wording is clearer.

## 0.12.2 (2026-11-09)
Everything on Sound Blaster Command's list. 🎙️🎧
Pairs with [SbAe9-SBC v0.17.0](https://github.com/3xHelix/SbAe9-SBC) (Voice Clarity, Voice Morphing, mic monitor and virtualization pages, the optical out selector) and [SbAe9-AudioMon v0.4.4](https://github.com/3xHelix/SbAe9-AudioMon).

- **New: Voice Clarity on the card's DSP**, as Windows does it:
  "Acoustic Echo Cancellation" (takes the speakers' sound out of the mic,
  about 43 dB on our card), "Noise Reduction", "Mic Smart Volume" and
  "Mic EQ" with Creative's 11 presets (Preset 1-10, Preset DM-1). It sounds
  like Windows: a clean wideband voice with an 8 kHz top (the voice
  processor runs at 16 kHz). Controls: "Voice Clarity Capture Switch" and
  one switch per effect; recordings run at 48 kHz while an effect is on.
  The DSP route had been parked since 0.9 because it sounded metallic; the
  cause was found (our recording stop left the voice processor half
  routed) and Voice Clarity now matches Windows step for step.
- **New: Voice Morphing**, all 18 of Creative's voices ("Voice Morphing
  Capture Enum": Male, Female, Kid, Elderly, Deep Voice, From Up North,
  Unstable, Emo, Elf, Dwarf, Demon, Infiltrator, Brute, Orc, Marine,
  Chipmunk, Robot; Neutral = off).
- **New: mic monitoring with no delay** ("Mic Monitor Playback Switch"):
  the card's DSP mixes the mic into what you hear, as Windows' mic monitor
  does. Direct Mode off; it plays once anything has played in DSP mode
  since boot. Use headphones.
- **New: headphone virtualization** ("Virtual 7.1" in Creative's guide):
  on headphones with Direct Mode off the DSP now runs in its headphone
  mode, as Windows does, and SBX Surround places 5.1 sources around you.
  We used to send the speaker layout on headphones. "Headphone
  Virtualization Switch", on by default.
- **New: "Apply Headphones Virtualization to Line Out"** ("Line Out
  Virtualization Switch", off by default): with Headphones selected, the
  virtualized headphone mix plays on the card's RCA out and the headphone
  jack is silent. Turn the knob down first: it uses the headphone volume.
- **New: your own headphone profiles** (DarkNikGr's idea). The new
  `ae9-hp-profile` command makes one from a published measurement: it
  takes AutoEQ's correction for your model (thousands of headphones,
  measured by oratory1990, crinacle, Rtings and others) and turns it into
  the same kind of filter as Creative's profiles (two 512-tap
  linear-phase FIRs at 48 kHz). `sudo ae9-hp-profile add "Beyerdynamic DT
  990 Pro" DT990` saves it as `DT990.bin` and lists it in "Headphone
  Profile" (and SbAe9-SBC) as "Beyerdynamic DT 990 Pro"; up to four,
  `list` and `remove` manage them. Like Creative's, they work on
  headphones with Direct Mode off; they never boost, so they play a few
  dB quieter.
- **Checked: the speaker setup** with a measurement on the card's C/Sub
  jack: the crossover lands on its setting (50-200 Hz), bass redirection
  off leaves the sub silent, Sub Boost adds about 15 dB.
- **Fix: live mic monitoring ("Listen") sounded chopped up** with the
  optional fixed 256-frame PipeWire headroom: PipeWire resynced the output
  dozens of times a second while the mic drove the clock. The README now
  points to the per-rate headroom service (64 at 48 kHz) instead.
- Driver v0.12.1 now pairs with SbAe9-SBC v0.16.1 (its encoder fix).

**Thanks** 🙏 to **DarkNikGr** (custom headphone profiles, the reason the
optical out has two lives) and to everyone sending dumps. The Voice
Clarity, Virtual 7.1 and Line Out work came from Windows captures.

## 0.12.1 (2026-11-08)
Two outputs, two streams. 🔀
Pairs with [SbAe9-SBC v0.16.0](https://github.com/3xHelix/SbAe9-SBC) (Optical Out mirror toggle on Playback > Digital, Encoder page: AC-3, or experimental DTS, to optical) and [SbAe9-AudioMon v0.4.3](https://github.com/3xHelix/SbAe9-AudioMon) (Optical Out meter, bits/kHz per stream; thanks DarkNikGr).

- **Changed: optical out no longer mirrors the main output by default**
  (thanks DarkNikGr). The analog outputs and optical out are now two
  separate outputs: optical plays only what's sent to it ("Optical Out" in
  PipeWire, `hw:AE9,4`). **Upgrading:** if you used the optical jack as a
  copy of the main output, switch "Optical Out Mirror Switch" on
  (SbAe9-SBC: Playback > Digital, or
  `amixer -c AE9 cset name='Optical Out Mirror Switch' on`; module
  option `optical_mirror=1`). A stream sent to optical out always takes
  priority over the mirror.
- **New: What U Hear in 5.1.** With the 5.1 output profile ("Analog
  Surround 5.1 Output + Analog Stereo Input") the What U Hear source
  records all six channels (FL FR FC LFE RL RR, each level-exact), e.g. for
  a software AC-3 encoder; `arecord -D hw:AE9,2 -c 6` works in any
  profile. The stereo profiles keep the stereo source.
- **Clearer headphone-profile log**: the upload result line says what
  happened (done, read-back differs, still running, end not confirmed,
  never started), with the stream position, run time and any verb
  timeouts. Profiles load once playback and recording have been stopped
  for a moment (about 10 s of real silence); a profile picked during
  playback waits for that.

**Thanks** 🙏 to **Kaiba** (the dump generator) and **DarkNikGr** (Mr. Needs
Optical), whose reports, dumps, tests and code shaped this release and the
ones before it, and a hat tip 🎩 to **HandsomeHans** for helping decode our
boot tables a bit further.

## 0.12.0 (2026-11-08)
A second output: optical gets its own stream. 💿
Pairs with [SbAe9-SBC v0.15.0](https://github.com/3xHelix/SbAe9-SBC) (Optical Out on Playback > Digital, passthrough status) and [SbAe9-AudioMon v0.4.2](https://github.com/3xHelix/SbAe9-AudioMon) (kit 0.3.8).

- **New: separate optical output** (thanks DarkNikGr!). PCM device 4,
  `hw:AE9,4`, "Optical Out" in PipeWire: its own stream at 44.1-192 kHz,
  16-bit or 24-bit. While nothing plays to it, the optical jack mirrors the
  main output as before, so nothing changes for you unless you use it.
  Dolby Digital / DTS passthrough to a receiver with
  `ae9-optical-passthrough movie.mkv` (sets the S/PDIF "non-audio" bit
  while it plays; `iecset` controls it by hand).
- **Fix: headphone-profile uploads could be cut short**. A glitched status
  read ended the transfer after ~4 ms of the ~11 it needs, leaving part of
  the old profile in place. 0.11 caught it (the profile stayed off and
  further uploads were blocked; thanks Kaiba for the report), and now it
  doesn't happen: the transfer has to really finish. The read-back now
  checks 9 words.
- **A profile picked during playback no longer switches the current one
  off** while it waits for a pause.
- **Quieter login**: Speaker Config doesn't flip between 5.1 and 2.1 while
  PipeWire probes the card any more.
- **`scripts/dkms-install.sh` builds for every installed kernel with
  headers**, not only the running one (a kernel update without a reboot
  could leave no driver for the next boot).

## 0.11.3 (2026-11-08)
One less way for the DSP to stop. 🛡️
Pairs with [SbAe9-SBC v0.14.0](https://github.com/3xHelix/SbAe9-SBC) and [SbAe9-AudioMon v0.4.1](https://github.com/3xHelix/SbAe9-AudioMon), as 0.11.0.

- **Fix: a bad chip read could be written into the DSP's control
  register**. When the DSP's command queue is full (and once at every
  start), the driver reads the DSP's control register and, if the DSP
  looks halted, writes it back to restart it. Reads of the card's chip
  come back wrong now and then while audio plays (0.3-2.7% on two cards,
  thanks DarkNik for the data), and one bad read was enough to write
  garbage into the DSP's control: a likely cause of a DSP that stops until
  a power-off. Now three reads must agree before anything is written; if
  they don't, the register is left alone and the log says so.
- `ae9-dsp-snapshot` marks registers that change only because of a bad
  read as "one-off (likely a bad read)" instead of "moving".

## 0.11.2 (2026-11-08)
More tools for your reports. 🧰
Pairs with [SbAe9-SBC v0.14.0](https://github.com/3xHelix/SbAe9-SBC) and [SbAe9-AudioMon v0.4.1](https://github.com/3xHelix/SbAe9-AudioMon), as 0.11.0.

- **New commands: `ae9-dsp-snapshot` and `ae9-read-stress`**, installed by
  every package next to `ae9-full-dump`. The snapshot shows which of the
  DSP's registers move (a working DSP's do, a stuck one's may not); the
  stress test reads one chip register 300 times and counts wrong answers.
  Both only read, and both refuse to run while audio plays unless you add
  `--playing`: reading the chip during playback can freeze the audio until
  a full power-off. With `--playing` the snapshot also skips the router
  table. See "Reporting a problem" in the README.
- `ae9-full-dump` is the command to use for dumps (the README said
  `scripts/ae9-full-dump.sh`); stop audio first for the full picture.
- No driver changes since 0.11.1.

## 0.11.1 (2026-11-08)
Builds everywhere again. 🔧
Pairs with [SbAe9-SBC v0.14.0](https://github.com/3xHelix/SbAe9-SBC) and [SbAe9-AudioMon v0.4.1](https://github.com/3xHelix/SbAe9-AudioMon), as 0.11.0.

- **Fix: 0.11.0 didn't build on kernels before 6.13** (Ubuntu 24.04's 6.8;
  DKMS installs failed): optical in's timer used a kernel call that's new
  in 6.13. The build now checks the kernel's own headers and uses the call
  it has (RHEL 10's 6.12 has the new one backported). Tested against 6.8,
  6.12 and 7.2. No other changes; Fedora and Arch users on 0.11.0 don't
  need it.

## 0.11.0 (2026-11-08)
Safer headphone profiles, a DSP that stays in step, seven DAC filters and
inputs that just show up. 🎛️
Pairs with [SbAe9-SBC v0.14.0](https://github.com/3xHelix/SbAe9-SBC) and [SbAe9-AudioMon v0.4.1](https://github.com/3xHelix/SbAe9-AudioMon).

- **Fix: picking a headphone profile could still break DSP mode** until a
  power-off (chopped "8-bit" sound or silence; Kaiba's report and ours).
  Most bad uploads happened while audio played, so a profile now loads only
  when nothing is playing or recording: picked during a song, it loads a
  few seconds after you pause. Every upload is also checked from end to
  end: the DSP's DMA port must be a proper pair, 8 words are read back from
  DSP memory and must match the profile (a mismatch keeps the profile off),
  a half-armed transfer is stopped before its channel is freed, and a
  failure after the DSP was set up stops further uploads until the next
  start, instead of retrying blindly. `hp_live_upload=1` brings back
  uploads during playback.
- **Fix: the "metallic" sound with a headphone profile and the EQ both
  on**. On a hot signal the two boosts overload the DSP (Windows does the
  same); while both are on, the DSP now gets the EQ pre-gain 12 dB lower,
  but not below -12 dB. The slider keeps your value. `eq_headroom=0` turns
  this off.
- **Fix: half-speed, buzzing audio after a speakers/headphones switch in
  DSP mode**. Windows' switch sequence left the DSP in its own state; the
  driver now sends the whole effects setup again after every switch.
- **New: seven DAC filters** (thanks DarkNikGr!), with the Creative app's
  names: Apodizing Fast Roll Off (Windows' startup filter, the default),
  Fast Roll Off, Slow Roll Off, Fast Roll Off - Minimum Phase, Slow Roll
  Off - Minimum Phase, Hybrid Fast Roll Off, Brick Wall. Set the way the
  Creative app sets them, second DAC included. A saved old
  Default/Fast/Slow comes back as the default once.
- **Fix: the DAC got stray writes of 0 at every boot, every shutdown and
  every 44.1/88.2 kHz start**: Windows' register *reads* had been taken
  for writes of 0 when its startup was decoded. They're gone (25 Windows
  captures agree), and the filter you picked now survives every DAC setup
  the driver sends (an output switch used to put it on Fast Roll Off).
- **New: optical in records without a signal**. With nothing plugged in it
  records silence instead of failing; plugging the cable in or pulling it
  while recording restarts the recording once, on the signal or on
  silence.
- **New: Rear RCA In, What U Hear and Optical In are sources out of the
  box**: the card profile opens them, nothing to copy. Upgrading: delete
  `ae9-what-u-hear.conf`, `ae9-rear-rca-in.conf` and `ae9-optical-in.conf`
  from `~/.config/pipewire/pipewire.conf.d/` if you copied them, or each
  source shows up twice. `config/61-ae9-names.conf` (optional) names them.
- **New: a safe start volume**. PipeWire's output volume is the head
  unit's volume (100% = 0.0 dB); the packages now make WirePlumber start
  the AE-9 at -36 dB, the driver's boot volume, whenever it has no saved
  volume for the output.
- More in the log for bug reports: the first failed DSP message after each
  start in full, DSP queue-full recoveries, and Windows' two startup checks
  (codec power state, router recovery bytes).

## 0.10.1 (2026-11-07)
Boots right every time, headphone profiles that hold up, and the head unit's rear RCA input. 🔌
Pairs with [SbAe9-SBC v0.13.0](https://github.com/3xHelix/SbAe9-SBC) and [SbAe9-AudioMon v0.4.0](https://github.com/3xHelix/SbAe9-AudioMon).

- **Fix: the DSP failed its first start on about half of cold boots**
  (packaged installs). Loaded only by udev, the driver's firmware download
  overlapped the rest of startup (network, VMs) and the DSP never answered;
  the retry usually recovered, sometimes with no audio. Every package now
  also installs `/usr/lib/modules-load.d/creative-ae9.conf`, so the driver
  loads early again: 0 failures in 150 boots that way, against 11 in 26
  without it. The DSP also gets 250 ms after it starts before the first
  message, as Windows.
- **New: "AE-9 Rear RCA In"** (`hw:AE9,3`): the head unit's rear RCA L/R
  input as its own recording device, 24-bit, 44.1-192 kHz, recording
  alongside the XLR mic. `config/ae9-rear-rca-in.conf` adds it as a
  PipeWire source. No level control yet.
- **Fix: headphone profiles could kill DSP mode** (silence, one dead
  channel or static until a PSU power-off; Kaiba's report). The DSP's
  replies are now read exactly as Windows reads them, and every upload is
  checked before its EQ goes on: the address is asked twice, the DMA
  channel must be free and armed, the transfer must really finish, and a
  stalled command anywhere in it keeps the EQ off. A failed upload costs
  that pick, never the audio. Picks are debounced: scrolling the list
  uploads only the one you stop on.
- **Fix: right-channel static after a bit-depth change in DSP mode**: the
  router chip sometimes kept the old stream format; it's now checked and
  repaired at every stream start.
- **"Bass Redirect Sub Boost Switch"** replaces "Bass Redirect Sub Gain
  Volume": the DSP setting is an on/off subwoofer boost (Creative's
  SubwooferBoost), not a gain.
- **DAC Filter "Default"** now also puts the Center/Sub and Rear DAC back
  to fast rolloff (it stayed on slow after picking Slow).
- **Firmware moves to `/lib/firmware/creative-ae9/`** (`/etc/firmware/...`
  on Fedora Atomic): `ctefx-desktop.bin` in the firmware root is also the
  AE-5/AE-7 file from linux-firmware (clashed on Arch). Run `sudo
  ae9-get-firmware ...` again to install there; until then the old location
  still works, and a root file that isn't the AE-9 image is refused with a
  clear message instead of loaded.

## 0.10.0 (2026-11-07)
Sound Blaster Command's speaker setup and headphone profiles. 🎧
Pairs with [SbAe9-SBC v0.12.0](https://github.com/3xHelix/SbAe9-SBC) (Speaker Setup tab, Headphone Profile picker).

- **Speaker setup** (Direct Mode off, SBX on or off), decoded from a new
  Windows capture: "Bass Redirect Switch", "Bass Redirect Crossover"
  (50-200 Hz; Windows sets it from the speaker type: Tower 80, Desktop 120),
  "Bass Redirect Sub Gain Volume" (dB), and per speaker (Front L/R, Center,
  Sub, Rear L/R) "Speaker Level ... Volume" (dB) and "Speaker Distance ..."
  (cm, sent as a delay like Windows' calibration). Levels and distance
  checked by ear; crossover and sub gain want a subwoofer to hear.
- **Headphone profiles**: "Headphone Profile" picks one of Sound Blaster
  Command's 32 headphone curves (Audio-Technica ATH-M50, Sennheiser HD 280
  Pro, Sony MDR-1R, Creative's own ...). The curve is uploaded into the DSP
  as Windows does and is active with Direct Mode off, on headphones, for
  48 kHz streams; off on speakers, back on when you switch to headphones.
  Tested with real ATH-M50s.
- **`ae9-get-firmware` reads Creative's installer**: `sudo ae9-get-firmware
  AECMDMasterInstaller_3.4.92.00.exe` installs the DSP firmware and the 32
  headphone curves in one go (needs `innoextract`, in Fedora's, Arch's and
  Debian's repos; the installer is only unpacked, never run). No Windows
  install needed. `CtxHda.sys` still works for the firmware alone;
  `--check` also counts the headphone curves.
- **Fix:** turning Direct Mode back on while a stream was still waiting to
  move into the DSP (e.g. 44.1 kHz, which stays direct) silenced it until
  the player reopened. It keeps playing now.
- Decoder (`docs/DECODED-SEQUENCES.md`): speaker levels, delays,
  crossover, sub gain and the headphone EQ named with their units.

## 0.9.9 (2026-11-06)
Fedora packages: install with dnf, updates with your kernel. 📦
Pairs with [SbAe9-SBC v0.11.2](https://github.com/3xHelix/SbAe9-SBC), as 0.9.8.

- **Packages for Fedora and Fedora Atomic** in the COPR repository
  `3xhelix/SbAe9-Drv`: `sudo dnf copr enable 3xhelix/SbAe9-Drv && sudo dnf
  install creative-ae9`. akmods rebuilds the module for every new kernel, so
  nothing to redo after a kernel update. On Silverblue, Kinoite and the other
  rpm-ostree desktops: `rpm-ostree install creative-ae9` (README). The
  package also sets up the boot binding and the PipeWire profiles.
- **`ae9-get-firmware`**: one command extracts the DSP firmware from your
  copy of Creative's driver, checks it and installs it
  (`sudo ae9-get-firmware /path/to/CtxHda.sys`; `--check` shows what's
  there). On Fedora Atomic it uses `/etc/firmware` and sets the kernel
  option that points there.
- **The boot binding finds the card by its IDs**: `config/ae9-override.conf`
  no longer has the PCI address written in, so it works in any slot with
  nothing to edit. Hand installs: copy the new file over the old one.
- No driver code changes: the module is the same as 0.9.8.

-- 3xHelix

## 0.9.8 (2026-11-06)
AE-9s behind an ASMedia bridge work. 🎉
Pairs with [SbAe9-SBC v0.11.2](https://github.com/3xHelix/SbAe9-SBC).

- **ASMedia-bridge cards play.** AE-9s come with one of two PCIe-to-PCI
  bridges: IDT Tsi381 (`10e3:8111`) or ASMedia ASM1083/1085 (`1b21:1080`).
  The ASMedia version used to drop off the bus during start-up. The bridge
  locks up after a burst of register writes with no read in between, and
  the driver wrote in such bursts. Behind an ASMedia bridge it now reads
  every register back right after writing it, as Windows' driver does
  (`posted_flush`, -1 = auto, the default). Also automatic behind ASMedia:
  the command rings start in Windows' order (`ring_order`), every DMA
  buffer gets 64 KB of spare room for the bridge's read-ahead (`dma_pad`),
  and the bus reset at start-up is skipped (`bus_reset`). Tested on an
  ASM1083 rev 03 card from a cold boot: start-up, playback, recording,
  5.1 and optical. Thanks to Kaiba for testing round after round, and to
  DarkNikGr for finding the write-burst lock-up.
- If the card drops off the bus anyway, the driver now stops cleanly and
  logs where, instead of hanging the machine.
- IDT-bridge cards are unchanged: everything above stays off there.
- Debug options for bridge trouble reports: `bridge_log=1` (bridge status
  at each start-up step), `corb_rings`, `fw_rings_off`, `stream_rings_off`,
  `ring_irq`, `fw_posbuf`. Not needed on any card tested so far.

-- 3xHelix

## 0.9.7 (2026-11-06)

Every rate Windows plays, and a lighter driver. 🧹
Pairs with [SbAe9-SBC v0.11.0](https://github.com/3xHelix/SbAe9-SBC), as 0.9.5.

- **176.4 kHz playback** (stereo, Direct Mode), through the card's
  sample-rate converter like 44.1/88.2 kHz, with the values from Windows'
  own driver. The AE-9 now plays 44.1, 48, 88.2, 96, 176.4, 192 and
  384 kHz. Add 176400 to PipeWire's `clock.allowed-rates` to use it;
  `pcm_176k4=0` leaves it out.
- **Cleanup:** 23 old module options are gone. Each only switched back to
  an earlier, replaced start-up path (`bar2_first`, `cold_prefw`,
  `codec2_first`, `prep_windows`, `full_init`, `init_mask`, `vfio_mask`,
  `fw_split`, `dl_windows`, `dl_reset_chunks`, `dl_bdl64`, `hs_immediate`,
  `tail_drop_rejected`, `scp_win_read`, `chipio_nocache`,
  `ca0113_windows`, `pll_windows`, `hu_dsp_keepalive`,
  `acm_first_delay_ms`, `acm_pass_gap_ms`, `acm_passes`,
  `acm_tx_settle_us`, `acm_i2c_debug`). Nothing changes with the defaults;
  a leftover one in modprobe.d only logs "unknown parameter".

-- 3xHelix

## 0.9.6 (2026-11-06)

A fix for 44.1/88.2 kHz, found with the dump script's new check. 🩹
Pairs with [SbAe9-SBC v0.11.0](https://github.com/3xHelix/SbAe9-SBC), as 0.9.5.

- **Fixed: 44.1 and 88.2 kHz went silent after a 384 kHz stream**, and stayed
  silent (also after idle) until something played at 48, 96 or 192 kHz. The
  384 kHz stream left the card's I2S on its 384 kHz clocks, where the
  sample-rate converter these rates use won't start. A 44.1/88.2 kHz start
  now sets the I2S to its 48 kHz clocks first, as Windows' driver does.
  `src_reclock=0` goes back to the old behaviour.
- `scripts/ae9-full-dump.sh` reads a few more card registers (the I2S check
  registers Windows' driver uses, and some power registers), to compare
  against the AE-9's usual values when something goes quiet.

-- 3xHelix

## 0.9.5 (2026-11-06)

Phantom power from the desktop, What U Hear at 96 kHz, and a big tidy-up. 🎙️
Pairs with [SbAe9-SBC v0.11.0](https://github.com/3xHelix/SbAe9-SBC), released
alongside: its phantom power button (red when on, with a warning first) and
a What U Hear rate picker (48/96 kHz).

- **Phantom power can be switched from the PC.** "Head Unit Phantom Power"
  shows and switches the head unit's 48 V phantom power for its XLR/TRS
  jack; the head unit's own button works too. Windows' software can only
  read it; the switch command was found on the card. It always starts off,
  after boot and after waking, and "on" is refused for the first 30 s so a
  restored mixer state can't turn 48 V on by itself. 48 V can damage some
  gear (ribbon mics, some line-level sources): only turn it on for mics
  that need it.
- **What U Hear records at 48 or 96 kHz** (`hw:AE9,2`, `wuh_96k`, default
  on), level-exact with the card playing at 48 or 96 kHz.
- **Cleanup:** the old pre-Windows start-up path is gone (about 5,700
  lines), with the module options only it used: `post_windows`,
  `enable_audio_path`, `hu_boot_ms`, `loop_start`, `lineout_prerun`. A
  leftover one in modprobe.d only logs "unknown parameter". Nothing changes
  with the defaults.
- Debug: `huframe <hex bytes>` in the debugfs `cmd` file sends one raw
  head-unit frame and shows the reply.

-- 3xHelix

## 0.9.4 (2026-11-06)

More rates, more surround, and Direct Mode that switches cleanly. 🎚️
All found by reading a fresh Windows capture overnight, then tested on the
card. Pairs with [SbAe9-SBC v0.10.0](https://github.com/3xHelix/SbAe9-SBC),
released alongside: its rate picker offers each mode's rates.

- **44.1 and 88.2 kHz playback works, on by default** (stereo). The DAC
  needed three commands Windows sends only for that family; without them
  these rates played garbled or silent. `pcm_rates=2` is the new default
  (1 = without 44.1/88.2, 0 = 48 kHz only); `dac_441` (1) sends the
  commands. Add 44100 and 88200 to PipeWire's `clock.allowed-rates` and
  44.1 kHz music plays at its own rate.
- **5.1 at 192 kHz** in Direct Mode, all six jacks right. The router
  layout is Windows' own (our 96 kHz one, extended). `surround_192k` (1);
  384 kHz stays stereo, as on Windows. 5.1 opens at 48, 96 or 192 kHz.
- **96 kHz through the DSP** (Direct Mode off), stereo and 5.1, with SBX.
  `dsp_96k` (1; 0 = 48 kHz only, as before).
- **Direct Mode on while playing:** the stream now restarts by itself and
  plays on, direct. Before, it went silent until you paused and played.
- **Fixed: a left/right echo in DSP mode** after a 5.1 (or 96 kHz+) stream
  in Direct Mode. Leftover direct routes played one channel twice; DSP mode
  now switches them off. The same leftovers caused the old 96 kHz echo.
- `scripts/ae9-surround-test.sh` takes `RATE=96000` or `RATE=192000` with
  `--direct`.

-- 3xHelix

## 0.9.3 (2026-11-06)

The head unit learns what's plugged into it. 🎧

- Plug controls: "Head Unit 3.5mm Phones Plugged" (the head unit's 3.5 mm
  headphone jack) and "Head Unit 3.5mm Mic Plugged" (its 3.5 mm mic jack),
  read-only, with change events so apps can follow them live. The 1/4"
  headphone jack and the XLR/TRS jack don't report plugs.
- Auto headphone switch, opt-in: "Head Unit Auto Switch" (off by default,
  `hu_auto_switch=1` to start on). Plug into the head unit's 3.5 mm
  headphone jack = headphones, unplug = speakers, once the plug has held
  still about 1.5 s, so a wiggly plug can't flap. It acts once per plug
  change: a knob switch afterwards stays. Off, plugs only log, as before.
- **Renamed: "XLR Gain" is now "Mic Gain"** (`Mic Gain Capture Volume`). It
  boosts both head unit jacks, XLR/TRS and 3.5 mm mic (checked: +20 dB on
  each). Scripts using `sset 'XLR Gain'` need the new name; a saved setting
  starts back at the default +10 dB.
- Names say where each jack lives (head unit vs card): the optional desktop
  name in `config/61-ae9-names.conf` is now "AE-9 Head Unit Mic / Aux",
  the log says "3.5 mm mic plug", and the docs name the card's RCA, Rear and
  C/Sub jacks and the head unit's 3.5 mm and 1/4" headphone jacks.
- `scripts/ae9-full-dump.sh` leaves an "ae9-full-dump: saved <file>" line
  in the kernel log, so a later log shows a dump was taken and where it went.

## 0.9.2 (2026-11-06)

Tidy-ups, and a tool for anyone who hits a problem. 🧰

- `scripts/ae9-full-dump.sh` ships with the driver: one command that saves
  everything we can read about the card, for bug reports. It now also covers
  the optical, What U Hear and extra capture streams.
- Debug interface tidy-ups: `chipiow` is serialised like `chipior`, the
  4-argument immediate-command `verb` is now `icwverb` (it could never run),
  and `w0`/`w2` print the value written.
- Waking from sleep with the knob light off: the light is now switched off
  again by the head unit's regular poll, instead of a separate write that
  could collide with it.

## 0.9.1 (2026-11-06)

The mic gets the same treatment as the speakers. 🎙️

- Recording at 96 kHz too (head unit's XLR and 3.5 mm input; Creative's
  limit). The trick was the order: the codec takes its rate when it's
  bound to the stream, so the recording's format now goes in before the
  bind, as Windows does. Before that a 96 kHz recording got 48 kHz-rate
  data and played back twice as fast.
- 24- or 32-bit recording, as Windows offers ("Capture Bit Depth"). At
  32-bit the card sends full 32-bit samples (the mic path runs through the
  DSP); it sounds the same, the extra bits sit below the mic's noise floor.
- "Aux" solved: Windows' Aux device is the head unit's 3.5 mm line-in,
  which shares the XLR/TRS input, so it already worked.
  `config/61-ae9-names.conf` names that input "AE-9 Mic / Line In" in the
  desktop.

## 0.9.0 (2026-11-06)

Now it can hear itself. 👂

- What U Hear: a new recording device, `hw:AE9,2`, that records what the
  card plays, in Direct Mode and through the DSP. A test tone comes back
  level-exact, both channels identical. `config/ae9-what-u-hear.conf`
  adds it to PipeWire as "AE-9 What U Hear". 48 kHz for now. Another
  pointer from DarkNikGr's notes: it's the loopback input the kernel's
  ca0132 driver already knows, on a node Windows switches on at boot.
- Under the hood: optical in and What U Hear share one capture setup.

## 0.8.0 (2026-11-05)

The optical jacks wake up. 🔦

- Optical S/PDIF, both ways. Turns out the optical port was already lit
  and locked the whole time, just sending silence: it lives on the card's
  second codec, the boot sequence switches it on, and nothing ever gave
  it any audio. Now:
  - Optical out plays what the main output plays (stereo, 24-bit, up to
    192 kHz; silent at 32-bit, 384 kHz and in 5.1). "Optical Out Playback
    Switch" turns it off. No SBX on it, and the knob doesn't change its
    level: your receiver does.
  - Optical in is a new recording device, `hw:AE9,1`, 44.1 to 192 kHz,
    next to the XLR mic. `config/ae9-optical-in.conf` adds it to
    PipeWire as "AE-9 Optical In". Record at the sender's rate.
  Tested with a USB codec looped both ways, thanks to a tip from
  DarkNikGr's notes on where the optical port sits.
- License made plain: a COPYING file with the GPL-2.0 text, a license tag
  on every file, and a License section in the README. Nothing changed in
  the driver itself.

## 0.7.0 (2026-11-05)

Spent a day chasing crackles at tiny quantums and came out the other side
with a card that runs 384 kHz at well under a millisecond, 5.1 at 96 kHz,
and starts every song clean. Turns out most of it was the driver getting
in its own way.

### Fixed

- **Stutter at 384 kHz with PipeWire on auto.** The playback buffer was
  stuck at 64 KB, which at 384 kHz is one PipeWire quantum. One cycle
  filled the whole thing: stutter at the start, odd clicks after. It's
  256 KB now, so 384 kHz on auto just plays. You no longer need a big
  quantum to keep 192/384 kHz clean.
- **5.1 at 96 kHz, the "here be dragons" one.** The driver was giving a
  96 kHz 5.1 stream the stereo setup: fronts mapped, the rest of the
  channels landing wherever the card's router pointed last. Tinny, then
  stuttering more and more. All six speakers now come out right at 96 kHz,
  clean for minutes on end, and it's **on by default** (Direct Mode; DSP
  mode stays 48 kHz). `surround_96k=0` puts 5.1 back to 48 kHz only.
- **The little hiccup half a second into every song.** Every start
  reprogrammed the DAC (Windows does it too), and the DAC re-locks: a
  quick glitch. Now it only gets those commands when the rate or output
  actually changed. You'll still hear it once after a rate change; every
  other start is clean. `dac_start_skip=0` goes back to Windows' way.
- **Apps asking for a big quantum** (pw-play wants 4096 at 96 kHz) could
  get one as big as the whole buffer and throw errors. The buffer now
  holds 8 periods by default (`pcm_periods`, 2-32): more room, same
  interrupt rate, same latency.

### Added

- **Low latency, if you want it.** The card's DMA reads about half a
  millisecond ahead of where the driver says it is. At tiny quantums
  PipeWire writes into audio the card already grabbed, and you get a
  tinny, metallic static with no error anywhere. A bit of PipeWire
  headroom fixes it: the README has a "Low latency" section with the
  numbers per rate, and `config/60-ae9-headroom.conf` (256, covers every
  rate) if you want it. Nothing changes PipeWire's defaults. Here it runs
  384 kHz clean down to quantum 64, about 0.8 ms.
- New module options: `pcm_periods` (8), `pcm_nowakeup` (0, lets PipeWire
  turn period interrupts off), `pcm_posbuf` (0; 1 logs the DMA read-ahead
  every 2 s while playing), `dac_start_skip` (1).
- **`hutext` debug command:** `echo "hutext ABCD" >
  /sys/kernel/debug/creative_ae9/cmd` puts your own text on the head
  unit's display (4 characters; a `.` lights the dot of the one before).
  Bare `hutext` gives the volume back.

### Heads up

- **Reloading the driver is for quick checks.** Even a clean reload can
  leave recording silent (all zeros). Reboot for good measure.
- 44.1/88.2 kHz still go through PipeWire's resampler.

Tested on kernel 7.2.15, freshly power-cycled: stereo at 48/96/192/384 kHz
on auto and small quantums (native-rate tones, no resampling), 5.1 at 48
and 96 kHz including a rate change mid-song, suspend/resume, speakers <->
headphones from the knob and the app, Direct Mode off/on with SBX, and a
day of Spotify, Discord and YouTube.

Upgrading from 0.6.8: rebuild, replace the module (`sudo depmod -a`),
reboot (PSU off is the safest start). Drop `surround_96k=1` from your
options file if you added it; it's the default now.

-- 3xHelix

## 0.6.8 (2026-11-04)

Turned this thing up to 384 kHz and lived to tell the tale. Also learned
the hard way that this card is not a sports car: it does not do a 180 on
a dime. Give it a second and it's solid as hell.

### Added

- **All the rates, out of the box:** 48, 96, 192 and 384 kHz in Direct
  Mode, no module option needed anymore. Pick one in SbAe9-SBC, or with
  `pw-metadata -n settings 0 clock.force-rate 192000` (0 = automatic).
  At 192/384 kHz PipeWire wants a bigger quantum or it crackles (2048 at
  384); the app sets that for you.
- **"PCM Bit Depth" control, 24-bit or 32-bit.** 24 is the default like
  Windows. Takes effect on the next stream; the app reopens it for you.
- **EQ presets A to Z**, with the game presets (Project CARS, Racing,
  Rocket League, RPG) at the bottom like the Windows app. Your saved
  preset stays the same preset, it's stored by name.
- [Helvum](https://gitlab.freedesktop.org/pipewire/helvum) gets a shout
  in the README. Beautiful tool for watching the six 5.1 ports light up.

### Fixed

- **The echo.** 96 kHz with Direct Mode off played the song twice: once
  straight through and once through the DSP a hair later. DSP mode now
  runs at 48 kHz and PipeWire resamples into it. Direct Mode keeps every
  rate.
- **5.1 at 96 kHz stutters** more and more as it plays. Caught it four
  times, the last on a fresh card with nothing else going on. 5.1 now plays
  at 48 kHz, where it's rock solid at 24 and 32-bit. If you want to wrestle
  it anyway: `surround_96k=1`. Here be dragons. Needs a Windows capture to
  sort out.

### Heads up

- **Don't speedrun the settings.** Dozens of rate/mode/5.1/bit-depth
  flips in a row can wear the card into a stuttering or silent state that
  only a PSU power-off clears. Normal use never gets there. SbAe9-SBC now
  shows an "Applying changes" notice and paces itself, just like Creative's
  own app does on Windows.
- 44.1/88.2 kHz still go through PipeWire's resampler.

Tested on kernel 7.2.15, freshly power-cycled: stereo at 48/96/192/384 at
24 and 32-bit, rate switching back and forth, 5.1 at 48 kHz at both
depths, DSP mode, and the new SbAe9-SBC picker and speedbump end to end.

Upgrading from 0.6.7: rebuild, replace the module (`sudo depmod -a`),
reboot (PSU off is the safest start). You can drop `pcm_rates=1` and
`pcm_bits=32` from your options file; use the control instead.

-- 3xHelix

## 0.6.7 (2026-11-04)

**5.1 works.** Front, rear, center and sub, every one coming out of the
right jack. In Direct Mode and through the DSP. On a card that was a
stereo-only science project this morning. I moved one pair of speakers
from jack to jack about forty times today and I'd do it again.

### Added

- **5.1 surround.** Pick "Analog Surround 5.1 Output" for the AE-9 in your
  sound settings and you get FL/FR on the RCA jacks, center + LFE on the
  Center/Sub jack, rear L/R on the Rear jack. Works with Direct Mode on
  (straight to the DACs, like Windows) and off (through the DSP, effects
  and all). Played a real 5.1 FLAC in VLC: all six where they belong.
- **PipeWire profiles for the card** (`config/creative-ae9.conf` +
  `config/89-ae9-pipewire.rules`, setup step 4). Before this PipeWire only
  ever gave the AE-9 its "fallback" stereo profile, so 5.1 couldn't even
  show up. Stereo is still the default.
- **Speaker Config 4.0 / 4.1 / 5.1**, and it follows you: switch the
  desktop to 5.1 and a 2.0/2.1 setting jumps to 5.1 by itself; go back to
  stereo and it drops to 2.1. 4.0/4.1 stay put. Set 2.0 on a 5.1 stream and
  the DSP folds everything down to your two speakers, same as Windows.
- [SbAe9-SBC](https://github.com/3xHelix/SbAe9-SBC) now switches the
  desktop profile from its Speaker Config (and has a speaker test that
  says "Front Left", "Rear Right"... on the right speaker). Sync goes both
  ways and neither one fights the other. Tested every layout.
- **A stuck-DSP warning.** If the DSP isn't running when DSP mode turns on,
  the log says so plainly: DSP mode will be silent, Direct Mode works,
  power off at the PSU. That's the sign I was hunting all week.
- `scripts/ae9-surround-test.sh [--direct]`: speaks each channel's name
  so you can check your jacks.

### Fixed

- **The things the chip leaves lying around in 5.1.** Old stereo feeds
  that dragged the front into the rear (quiet, tinny, wrong voices), and
  an extra set of outputs that put the front on the sub. Both get switched
  off now. Switching between a stereo and a 5.1 stream rebuilds the DSP
  path properly instead of giving you static.
- **DKMS updates can't leave you with no driver** anymore: if
  `dkms remove` grumbles, the install carries on, and the script refuses
  to say "done" unless the module is really there.
- **One install method per machine:** the DKMS script won't run next to a
  packaged build and warns about leftover copies; `--check` shows what's
  installed and which copy loads.

### Correction to 0.6.5

The dark card after a warm reboot does **not** come back with the
driver's retry, I was wrong. Caught one live and threw everything at it:
bus resets, reloads 16 minutes later, the whole old slow bring-up. Dead
every time. A PSU power-off fixed it in one go. The fast fail stays (8
seconds and "power off at the PSU" beats a 3-minute boot stall), and
`codec1_failfast=0` is there if you ever want to experiment.

### Heads up

- After a long session of flipping Direct Mode and switching streams,
  the DSP can get stuck (silent or front-only DSP mode). Warm reboots
  don't clear it, a PSU power-off does. Normal use doesn't get there.
- 6 channels go up to 96 kHz; above that it's stereo.

Tested on kernel 7.2.15: the spoken channel test in both modes, a 5.1
FLAC, all five speaker configs on a 5.1 stream, Direct Mode on/off with
5.1 playing, stereo/5.1 profile switching from KDE and from SbAe9-SBC.

Upgrading from 0.6.6: rebuild, replace the module (`sudo depmod -a`),
install the two PipeWire files (setup step 4), reboot. First boot: a PSU
power-off is the safest start.

-- 3xHelix

## 0.6.6 (2026-11-04)

Remember this morning? New kernel lands, I reboot, and before I can hear
a thing I'm rebuilding the driver by hand. Never again.

### Added

- **DKMS.** `sudo scripts/dkms-install.sh` hands the driver to DKMS, and
  from then on every new kernel gets it rebuilt automatically when dnf
  installs it. Update the kernel, reboot, music. Run the script again
  when you update the driver; `--remove` takes it back out. It cleans up
  a hand-copied module so you never end up with two, and the driver stays
  out of the initramfs like before (checked).

Tested on kernel 7.2.15: install, reboot, the DKMS-built module loaded
(same srcversion as the source). The real test is the next kernel update,
and I'm kind of looking forward to it.

Upgrading from 0.6.5: `sudo dnf install dkms kernel-devel` if you don't
have them, then `sudo scripts/dkms-install.sh` and reboot. That's the last
time you copy a .ko by hand.

-- 3xHelix

## 0.6.5 (2026-11-04)

Spent the evening throwing music on and rebooting for fun, and the card
finally showed its hand. Two fixes that only matter on a bad day, which
is exactly when you want them, plus a log you can actually read again.

### Fixed

- **The dark card.** Every so often a warm reboot comes up with the card
  dead: lights off, no head unit, no sound. Happens in Windows too, so
  it's the card being moody, not us. Pulled the logs: the card's main
  chip just doesn't answer after the reboot. The old driver didn't take
  the hint and kept talking to it for 2-3 minutes straight (that's the
  "systemd-modules-load ... 2min 58s" crawl on boot), and THEN retried,
  and the retry brought it right back. Now the driver notices in the
  first second, skips the pointless part, and retries right away. A bad
  reboot should cost you seconds now, not minutes and a PSU flip. If it
  really won't come back, the log tells you plainly to power off at the
  PSU.
- **The overlay retry from 0.6.3 got its first real test**: a reboot at
  17:32 hit the exact failure, the first transfer fell over, the second
  one landed, boot carried on like nothing happened. Love to see it.
- **"SBX Switch" is locked with Direct Mode on**, same as the SBX button
  on the head unit. Mixers and the control panel snap back if you try.
- Zero compiler warnings. Thirteen little leftovers from old experiments,
  gone.

### Changed

- **The log is quiet now.** By default you get startup, the stuff you do
  (Direct Mode, SBX, output switches, mutes) and anything that goes
  wrong. All the per-stream chatter, router details and every single
  volume step went behind a switch:
  `echo 1 | sudo tee /sys/module/snd_hda_codec_creative_ae9/parameters/debug`
  brings it all back (2 adds the raw knob/button state), `echo 0` puts it
  away. No reboot needed.

### Learned (for the 5.1 crowd)

Went back through the Windows capture where I stepped through every
speaker layout: Windows always feeds the DSP 6 channels in DSP mode, even
on 2.0, and the layout is one DSP setting. A lot of the 5.1 plumbing is
already in place on the card's side. 5.1 is next on the list.

Tested on kernel 7.2.15: a pile of reboots with music going, the overlay
retry live, quiet logs with debug on and off, the SBX lock with the
control panel.

Upgrading from 0.6.4: rebuild, replace the module, `sudo depmod -a`,
reboot.

-- 3xHelix

## 0.6.4 (2026-11-04)

Quality-of-life round, weeeee. The SBX button got its light, and the
knob immediately got jealous. Turns out the head unit has a little quirk,
and we caught it in the act.

### Fixed

- **The knob froze on headphones with SBX on.** Turning still worked, but
  mute, output switching and the knob light just... stopped, until you
  poked something in the control panel. Turned on the new debug log and
  there it was: on headphones with the SBX light on, the head unit leaves
  its "knob is being held" flag stuck on after the first press. Forever.
  The driver sat there waiting for you to let go of a knob you'd let go
  of ages ago. It still sends a separate "this press lasted X ms" report
  for every press, so now the driver notices the flag is lying and uses
  those reports instead, until the flag comes back to its senses (it
  does once you're on speakers or the light goes off). Even the first
  press counts. No more freezing, no more surprise knob-light toggles.
- **SBX light went dark after a speaker/headphone switch** while SBX was
  still running. Windows' switch sequence flashes that same light and
  leaves it off. Now the driver puts it right back.

### Changed

- **Knob light is now a 3 second hold** (was 3.5 s). Speakers/headphones
  is 1.5 to 3 s, mute is still a quick press. Why: that "press lasted"
  report from the head unit stops counting at 3 seconds, so 3 s is where
  the knob light has to live for it to work in every mode. On headphones
  with SBX on it toggles right at the 3 second mark, while you're still
  holding. Feels kind of nice actually.

### Added

- `hu_debug=1` (can be flipped while running, under
  `/sys/module/snd_hda_codec_creative_ae9/parameters/`): logs the head
  unit's raw button state. It's how this one got caught.
- The driver now sends the same "output mode" frame Windows sends right
  before each SBX light change (`hu_sbx_mode`, on by default).

Tested on kernel 7.2.15: mutes, output switches and the knob light on
speakers and headphones, with SBX on and off, SBX button mashing in
between. 99% on the money, and now that last 1% too.

Upgrading from 0.6.3: rebuild, replace the module, `sudo depmod -a`,
reboot. Muscle memory heads up: knob light is 3 s now.

-- 3xHelix

## 0.6.3 (2026-11-04)

This one was hellish fun. New kernel drops (7.2.15), I reboot, and DSP
mode is dead silent. Cue an afternoon of dumps, scripts and "wait, that
can't be right." It wasn't the kernel. It was the card being the card.
But we came out the other side with a pile of fixes and the SBX button
on the head unit finally doing its job. Awesome quality of life.

### Added

- **The SBX button on the ACM works.** Press it and SBX flips on or off,
  same as the "SBX Switch" control, and your mixer or control panel
  follows along. Only with Direct Mode off; with Direct Mode on it does
  nothing, on purpose. Found it live: the button sits on bit 3 of the
  head unit's status byte.
- **The SBX light works too.** Pulled it out of the Windows capture
  (Windows flips it right as SBX toggles). It's lit while the effects
  are actually running: Direct Mode off and SBX on. The head unit even
  reports the light back to us. Polite little thing.
- "DSP alive" lines in the log at boot and when DSP mode turns on, so
  the next time the card gets stuck it tells on itself.
- Two helper scripts for chasing card weirdness:
  `scripts/ae9-dsp-snapshot.sh` and `scripts/ae9-read-stress.sh`.

### Fixed

- **The DSP firmware overlay was missing on two of three boots.** One
  setup read came back as 0 (not just the 0xff we already caught), so the
  overlay got sent to the wrong place and never landed; another boot hit
  an I/O error halfway. The driver now treats 0 as a bad answer too,
  checks that the overlay actually arrived, and sends it again if it
  didn't. Recording depends on it.
- **The card lies a little while audio plays.** Read the same router entry
  300 times with music stopped: 300 right. With music playing: 6 wrong.
  The card moves its own address pointer under us mid-read, and no lock
  on our side can stop that. Router reads now have to agree twice in a
  row, and router writes get read back and resent if they didn't stick.
  (So far every write has stuck. Good card.)
- The router's "outputs to 0xff" line no longer jumps the gun before the
  DSP path is built, and it stopped pretending to know what it means. It
  doesn't mean a stuck card; we checked, twice.

### A word on SbAe9-SBC

If you haven't tried [SbAe9-SBC](https://github.com/3xHelix/SbAe9-SBC)
yet, do. It's the desktop control panel for this driver (SBX, EQ and
presets, Scout Mode, Direct Mode, outputs, recording, mixer), and I've
been using it for a while now. It's a solid step in for the Windows
software that ships with the card, and it follows the knob and now the
SBX button live.

Tested on kernel 7.2.15: SBX button and light, Direct Mode off/on, a
handful of reboots (overlay landing every time), the read checks.

Upgrading from 0.6.2: rebuild for your kernel, replace the module,
`sudo depmod -a`, reboot. New kernel? Rebuild first, every time. And if
DSP mode ever comes up silent after a reboot, power off at the PSU for
20 seconds. A warm reboot keeps the card's bad mood.

-- 3xHelix

## 0.6.2 (2026-11-04)

Quality-of-life round, plus one mystery solved and one ghost hunted.

### Added

- **Speaker Config** control (2.0 / 2.1), same idea as the speaker
  setting in the Creative app. Works with Direct Mode off; defaults to
  2.1, which is what Windows uses. Checked it in the log: the DSP gets
  exactly the values Windows sends. 4.0, 4.1 and 5.1 show up when 5.1
  does; until then they'd just throw half your mix at jacks we don't
  drive yet.

### Fixed

- **The "27 + 24 firmware mismatches" are gone.** These sat in the
  "known issues" list since the start, bugging me. Turns out the
  firmware was fine the whole time: we were reading the DSP's spare RAM
  back from the wrong address. Read it where it actually lives and it's
  a perfect match. 0 mismatches. Case closed.
- **Ghost boots.** Every so often a boot came up where DSP mode was
  silent or did something weird (every output run through a stack of
  sample-rate converters, like the card was having a moment). Both of
  those boots had one thing in common: a setup read during startup came
  back empty and the driver just guessed. Now it waits a beat and asks
  again. If you ever see "after a retry" in the log, that's it doing its
  job.

Tested on kernel 7.2.14: Speaker Config both ways, the firmware
read-back, Direct Mode off/on, SBX on speakers.

Upgrading from 0.6.1: replace the module, `sudo depmod -a`, reboot. If
DSP mode ever sounds wrong after an update, power off at the PSU once;
a warm reboot keeps the card's old state.

-- 3xHelix

## 0.6.1 (2026-11-04)

- **All 20 of Windows' EQ presets**, straight from the capture, in the
  Creative app's order: Flat, Rock, Concert, Night, Acoustic, Classical,
  Country, Dance, Hip Hop, Jazz, Pop, R&B, Vocal, Gaming, Cinema, Project
  CARS, Racing, Rocket League, RPG, Stadium. Fractional values come
  through (0.1 dB); the band sliders still show whole dB. Heads up: on
  this card Night is the same as Concert, and the four game presets are
  flat. That's what Windows sends too.
- Tested by ear on kernel 7.2.14: Stadium, Concert, Hip Hop and Flat,
  clearly different. Bang on.

Upgrading from 0.6.0: replace the module, `sudo depmod -a`, reboot. A
saved "EQ Preset" setting keeps its name (Rock stays Rock).

## 0.6.0 (2026-11-04)

**SBX works on Linux.** Surround, Crystalizer, Dialog Plus, Smart Volume,
Bass, the EQ: through the card's own DSP, toggled from alsamixer, and you
can *hear* it.

I'm not going to pretend this one was clean. It took one long night of
"turn Direct Mode off... silence. Turn it back on... sound. Off again...
crunchy garbage that sounds like a USB card dying under load." The logs
said everything was fine. Every command: 0 errors. The card was lying to
us, politely.

So we stopped trusting the logs and started dumping the card's audio
router, all 64 entries of it, after every single click. Something like
thirty dumps later, it confessed:

- We were turning on the DSP's input stream and **never turning it off**.
  The card's little 8051 brain kept that path reserved forever, and the
  next time we asked for DSP mode it built a second path on spare
  hardware that never started. Silence. Toggle more, it gets worse.
  Reboot? Still broken, because the card doesn't forget on a warm reboot.
  Only pulling power fixed it. (I got very good at flipping the PSU
  switch.)
- Windows **waits** after it stops a stream: 48 ms here, 144 ms there.
  We didn't. Sometimes the chip kept up, sometimes it didn't, which is why
  the exact same steps worked on one boot and not the next.

Both fixed. Then we broke it again on purpose: round trips, sleep and wake,
headphones, booting straight into DSP mode, a warm reboot in the middle of
a Discord call with the mic open. It held.

### What you get

- **Direct Mode** ("Direct Mode Switch", on by default): same as before,
  straight to the DAC at the stream's rate, up to 384 kHz, DSP bypassed.
  Nothing changes unless you turn it off.
- Turn it **off** and the audio goes through the DSP at 96 kHz (stereo
  for now). Then the **SBX** button ("SBX Switch") turns the effects on
  and off.
- With both: Surround, Dialog Plus, Smart Volume (and its mode),
  Crystalizer, Bass (switch + level 0-100 each), EQ on/off with Flat,
  Rock and Gaming presets, pre-gain and ten bands, and Scout Mode.
  Otherwise those are greyed out and keep their values. Two-stage, like
  Windows.
- Switch Direct Mode with music playing, both ways. After boot, wake, or a
  switch made while nothing plays, the first stream plays direct for 3 s
  and then moves to the DSP (`dsp_switch_ms`). Turning Direct Mode back on
  goes quiet until you pause/play, same as Windows does.
- Speakers and headphones, sleep and wake, reboots. Before a reboot,
  power-off or sleep the driver now stops the DSP streams and any
  recording it started, so the card comes back clean.
- The six startup messages the DSP always rejected aren't sent any more
  (`tail_drop_rejected`), so those error lines are gone from the log.

### Known limits

- DSP mode is stereo only; 5.1 isn't wired up yet.
- Direct Mode on is silent until the stream restarts (pause/play).
- Three EQ presets so far; Scout Mode and 96 kHz streams in DSP mode
  haven't had a proper listen yet.
- If DSP mode ever goes silent or crunchy and toggling doesn't fix it,
  power off at the PSU. Haven't seen it since these fixes, but now you
  know.

Tested on kernel 7.2.14, Fedora 44 KDE, one card: everything above, plus
Direct Mode as in 0.5.0 (48/96/192 kHz, recording, sleep).

Upgrading from 0.5.0: replace the module, `sudo depmod -a`, reboot.

If you've got an AE-9 and Linux, try it and tell me what breaks. -- 3xHelix

## 0.5.0 (2026-11-03)

Two new controls, both done the way the Windows driver does them.

- **Mic level** ("Capture" in alsamixer): -89 to +9 dB in 1 dB steps, mute
  at the bottom; default +9 dB, the level the mic had before. PipeWire uses
  it as the mic's hardware volume, so the desktop microphone slider now
  moves the card's own level. "XLR Gain" (0/+10/+20 dB preamp) stays a
  separate control.
- **DAC filter** ("DAC Filter"): Default, Fast or Slow roll-off for the
  headphone/line-out DAC, as in the Creative app. Default leaves the
  startup filter. Kept across sleep and wake.
- Tested on kernel 7.2.14: recording at different mic levels, filter
  switching during playback, sleep and wake.

Upgrading from 0.4.0: replace the module, `sudo depmod -a`, reboot. Note
that your desktop mic slider now sets the card's hardware level (100% =
+9 dB, as before).

## 0.4.0 (2026-11-03)

Higher rates and 32-bit, set up exactly as the Windows driver does it.

- **384 kHz playback** (with `pcm_rates=1`). Windows sends it over the card's
  link as 192 kHz with two samples per frame; the driver does the same.
- **True 32-bit playback** with `pcm_bits=32` (default stays 24-bit, as
  Windows). All 32 sample bits reach the card.
- **Fixed: 192 kHz was slightly quieter** than 96 kHz. The card needs more
  internal routing set up at higher rates (4 routes at 96, 8 at 192, 16 at
  384); 0.3.0 only set the 48 kHz pair.
- Rate changes now follow a new Windows capture step for step; steps that
  came from guesswork (an extra clock register, a DSP rate and a PLL
  reprogram) are gone.
- 44.1 and 88.2 kHz are still not offered: Windows routes them through a
  sample-rate converter in the card, which doesn't play right on Linux yet
  (`pcm_rates=2` turns them on for testing only). PipeWire resamples those
  files, so they play fine.
- In PipeWire: `pw-metadata -n settings 0 clock.allowed-rates '[ 48000 96000 192000 384000 ]'`.
- Tested on kernel 7.2.14: same pitch and level at 48/96/192/384 kHz in 24-
  and 32-bit, PipeWire following file rates, playback through VLC.

Upgrading from 0.3.0: replace the module, `sudo depmod -a`, reboot. Your
`pcm_rates=1` keeps working and now includes 384 kHz.

## 0.3.0 (2026-11-03)

High-resolution playback: 96 and 192 kHz.

- **New, opt-in:** playback at 96 kHz and 192 kHz (24-bit), alongside 48 kHz.
  Turn it on with `pcm_rates=1` (in `config/ae9-options.conf`, or at
  runtime through `/sys/module/snd_hda_codec_creative_ae9/parameters/pcm_rates`),
  then let PipeWire use the rates, e.g.
  `pw-metadata -n settings 0 clock.allowed-rates '[ 48000 96000 192000 ]'`
  or `clock.force-rate 96000`. See README -> Using it.
- The card is re-clocked for each stream the way Windows does it (rate
  codes, I2S clock settings, full PLL program); going back to 48 kHz
  restores the startup clock setup.
- 44.1 and 88.2 kHz are not offered yet: they play sharp on this card, so
  Windows does something more for that clock family. Leave them out of
  PipeWire's allowed rates and it resamples those files (they play fine).
- Recording stays at 48 kHz; it works at the same time as 96 kHz playback.
- With the option off (the default) nothing changes from 0.2.1.
- Tested on kernel 7.2.14: pitch at 48/96/192 kHz, PipeWire at 96 kHz,
  mic during 96 kHz playback, output switching, sleep and wake.

Upgrading from 0.2.x: replace the module, `sudo depmod -a`, reboot, then
turn on `pcm_rates` if you want the higher rates.

## 0.2.1 (2026-11-03)

Small update: better logging, and fewer slow starts.

- Fixed: a needless firmware retry on about half of startups and resumes.
  The DSP briefly reports a firmware chunk as finished while it is still
  loading; the driver now double-checks before moving on, so startup no
  longer stalls 2-4 s for a retry.
- New log line after every startup: `DSP health: ok`, or a warning when the
  DSP did not come up right (with a hint to power off at the PSU if
  recording is dead).
- New log lines when a plug goes in or out of the head unit's 3.5 mm
  headphone or 3.5 mm mic jack. Logging only: the driver never switches
  between speakers and headphones by itself. (The 6.3 mm headphone jack and
  the XLR/TRS combo jack are not reported by the head unit.)
- Groundwork for sample rates other than 48 kHz (the stream format is now
  built for 8-192 kHz). Playback and recording still run at 48 kHz only.
- README: `iommu=pt` is not needed (tested on AMD with the IOMMU on).
- Tested on kernel 7.2.14 (Fedora 44): boot, sleep and wake on speakers and
  headphones, playback, recording, output switching.

Upgrading from 0.2.0: replace the module, `sudo depmod -a`, reboot.

## 0.2.0 (2026-11-03)

Stability release: every item from a full code review, plus fixes found
while testing them.

- Fixed: noisy, clipped recording after resume. A firmware chunk that never
  finished loading went unnoticed and left the DSP half-loaded; the load now
  fails and is retried.
- Fixed: CA0113 (head-unit DAC) command race.
- CORB timeout recovery follows the HD-Audio spec; CORB sends refuse while
  the rings are parked.
- The driver claims only the AE-9 and guards the bus reset.
- Firmware images are validated before use; extraction is MD5-checked.
- Probe/remove clean up on errors and never register a card with a dead DSP.
- Stream control writes no longer clear status bits by accident; the
  interrupt-enable update is locked.
- Head-unit polling sleeps instead of spinning, on the driver's own work queue
  (also silences a kernel 7.x warning).
- Fixed: the codec count grew on every resume.
- **XLR Gain** (was "Mic Boost"): the 0/+10/+20 dB mic preamp is separate from
  the desktop microphone slider, which is now software gain only. Set it with
  `alsamixer -c AE9` (F4) or `amixer -c AE9 sset 'XLR Gain' 0|1|2`.
- `restore-stock-audio.sh` removes everything the README installs.
- Tested on kernels 7.2.13 and 7.2.14 (Fedora 44).

Upgrading from 0.1.0: replace the module, `sudo depmod -a`, reboot. If you
used the desktop mic slider for boost, set it back to 100% and pick a gain
with `XLR Gain`.

## 0.1.0 (2026-11-02)

First pre-release.

- Stereo playback on the RCA outputs (speakers) and the head unit's headphone
  jack; 2 ch, 48 kHz, 24-bit (S32_LE), through ALSA and PipeWire.
- Recording from the head unit's XLR mic input, with 0/+10/+20 dB boost.
- Head unit: display, volume knob, mute, speaker/headphone switch, knob light.
- Suspend/resume, reboot and power-off follow Windows' sequences.
