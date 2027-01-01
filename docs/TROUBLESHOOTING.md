# Troubleshooting

What to try when the card misbehaves, how to report a problem, and the known
issues. Back to the [README](../README.md).

- [Quick fixes](#quick-fixes)
- [Reporting a problem](#reporting-a-problem)
- [Known issues](#known-issues)
- [Fixed in earlier versions](#fixed-in-earlier-versions)

## Quick fixes

1. **Reload the driver:** `ae-reload` (as yourself; it asks for sudo). It
   stops PipeWire, WirePlumber, the AE-9 helper services and alsa-state,
   reloads the driver, waits for the card and starts everything again. It
   lists anything else still holding the card (`ae-reload --check` only
   shows that), and it says when the card didn't start. Since 0.12.13 it
   also leaves a notice (`/run/user/<your uid>/ae9-reload`) so Sound Blaster
   Command (v0.21.4+) and AudioMon (v0.4.9+) let go of the card while it
   runs and come back by themselves. Since 0.12.14 it keeps a forced
   PipeWire rate or quantum (`clock.force-rate`, `clock.force-quantum` set
   with `pw-metadata`), which PipeWire's restart used to clear.
2. **Power off fully:** when a reload can't bring the card back ("the card
   didn't start"), or the card is dark (lights off, no head unit, no sound):
   shut down, switch the PSU off (or unplug) for 15-30 s, then boot. A warm
   reboot isn't enough: the card keeps its state while the PC has power.
3. **A short sleep** cuts the card's power too and is worth a try before a
   power-off: `sudo rtcwake -m mem -s 25` (suspend to RAM for 25 s). If it
   doesn't help, check that the sleep happened:
   `journalctl -b | grep -i "aborting suspend"`. Another driver can refuse it
   (seen with NVIDIA's while a model filled the VRAM), and then the card never
   loses power.

**"The card stopped answering":** the driver noticed the card stopped taking
commands (before 0.12.10: seen after toggling SBX, mostly while recording;
0.12.10 fixes the cause found). It stops sending and stops every audio stream; playback,
recording and control changes then fail with "No such device", and SbAe9-SBC
and SbAe9-AudioMon let go of the card and show a notice. Run `ae-reload`; if that says the card
didn't start, power off.

**No sound from one app while others play:** check whether it has a stream
at all with `pactl list sink-inputs | grep -E "Sink:|application.name"`. Seen
with Chrome Canary after output switches or a reboot (no stream; VLC played
fine); restarting the app fixes it.

**Speakers silent on the card's RCA out, or playing along with the
headphones,** while the head unit shows the right output: pick that output
again, e.g. `amixer -c AE9 cset name='Head Unit Output' Speakers`. Since
0.14.1 picking the output already playing sends the DAC's RCA out mute
(48/1d) for it once more, and nothing else. If that doesn't bring it back,
run `ae-reload`.

**The desktop volume slider doesn't move the head unit's volume** (the
slider changes the level, but the knob, the display and `amixer -c AE9 get
Master` stay put): look for an old WirePlumber rule that sets
`api.alsa.soft-mixer = true`, often left behind from a guide for another card:
`grep -rs soft-mixer ~/.config/wireplumber /etc/wireplumber`. It makes
PipeWire turn the volume down in software instead of using the card's
volume. Remove that rule (or limit it to the other card) and restart
WirePlumber: `systemctl --user restart wireplumber`. The "Pro Audio" profile
also uses software volume only; use "Stereo Output + Stereo Input" (see
[USING.md](USING.md#playback)).

**Listening to an input on the speakers tears all audio now and then**
(a console on optical in, a turntable on the rear RCA input, linked to the
output in Helvum, qpwgraph or `pw-link`): PipeWire made the input the clock
for the speakers, so every hiccup on the input tears everything that plays.
Make the inputs follow the output instead: put this in
`~/.config/wireplumber/wireplumber.conf.d/51-ae9-inputs.conf`

```
monitor.alsa.rules = [
  {
    matches = [
      { node.name = "~alsa_input.pci-.*optical_in" }
      { node.name = "~alsa_input.pci-.*rear_rca" }
      { node.name = "~alsa_input.pci-.*what_u_hear" }
    ]
    actions = { update-props = { priority.driver = 500 } }
  }
]
```

and `systemctl --user restart wireplumber`. Optical in only takes PCM: a
Dolby Digital or DTS bitstream (a console set to "Bitstream") comes in as
noise, so set the source to Linear PCM.

**"... Leaving it alone; if a driver_override or new_id sent it here, remove
that" in the kernel log** (0.12.16+): the driver was pointed at a card that
isn't an AE-9, an AE-7 or an AE-5, usually by a copy of `00-ae9-override.rules` or
`ae9-override.conf` edited for another card, or by hand through sysfs. The
line names the card. The driver refuses it before touching it (nothing
enabled, nothing written), but the override still keeps the card's own
driver away. The Z, ZxR and Recon3D belong to the kernel's
`snd_hda_intel` with its ca0132 codec driver (the AE-7 and the AE-5 have
their own lines, below; that driver hangs an AE-7 with an ASMedia bridge:
[AE7.md](AE7.md#the-asmedia-bridge-and-the-kernels-driver)). To give
the card back, remove the edited rule from
`/etc/udev/rules.d/` or `/etc/modprobe.d/`, then (the address is the one in
the log line):

```sh
echo | sudo tee /sys/bus/pci/devices/0000:05:00.0/driver_override
echo 0000:05:00.0 | sudo tee /sys/bus/pci/drivers_probe
```

A `new_id` entry goes away when the driver is unloaded
(`sudo modprobe -r snd-hda-codec-creative-ae9`). Before 0.12.16 the driver
didn't check and ran its AE-9 start-up on such a card, writing to the wrong
registers: if that happened, power off fully once (quick fix 2).

**"Sound Blaster AE-7 found: experimental support is off; see docs/AE7.md
(run ae-ae7-enable)" in the kernel log** (0.13.0+; until 0.15.1 it said
`ae9-ae7-enable`): an AE-7 was handed to
this driver, but its AE-7 support isn't turned on (the `ae7` option is 0, the
default). The driver leaves the card alone. On a **parked** AE-7 (support
turned off on a card with an ASMedia bridge, or a bridge the script doesn't
know: `ae-ae7-enable --status` says "parked") this line is expected: the
card is kept without a driver on purpose. To use the AE-7 with this driver,
run `sudo ae-ae7-enable` and reboot ([AE7.md](AE7.md)). To give it to the
kernel's own driver, `sudo ae-ae7-enable --disable --stock` and reboot, but
only with a Tsi381 bridge: that driver hangs the PC at boot on an AE-7 with
an ASMedia bridge (next entry). If you never ran the script, look for a
copied or edited override rule as in the entry above.

**"Sound BlasterX AE-5 found: experimental support is off; see docs/AE5.md
(run ae-ae5-enable)" in the kernel log** (0.15.0+; "AE-5 Plus" on a Plus;
until 0.15.1 it said `ae9-ae5-enable`):
an AE-5 was handed to this driver, but its AE-5 support isn't turned on
(the `ae5` option isn't 1; 0 is the default). The driver leaves the card
alone. Usually one of `ae-ae5-enable`'s two files is missing
(`ae-ae5-enable --status` shows them). To use the AE-5 with this driver,
run `sudo ae-ae5-enable` and reboot ([AE5.md](AE5.md)); to give it back
to the kernel's own driver, `sudo ae-ae5-enable --disable` and reboot.

**"Sound Blaster AE-7: the DSP firmware isn't installed
(creative-ae9/ctefx-desktop.bin and ctefx-ae9-overlay.bin), so the card is
left alone"** (0.15.2+; also for the AE-5 and AE-5 Plus): the card's support
is on, but the driver can't find the DSP firmware, so it doesn't start the
card. Install it as in the [README](../README.md#firmware)
(`sudo ae-get-firmware <Creative's AE-9 installer>`; `ae-get-firmware
--check` must say `ok` for both files) and reboot. Until then an AE-5, or an
AE-7 with a Tsi381 bridge, stays with the kernel's own driver from the next
boot (the hand-over files check for the firmware too); an AE-7 with any
other bridge has no driver at all (the kernel's driver hangs the PC on an
AE-7 with an ASMedia bridge). `ae-ae7-enable --status` /
`ae-ae5-enable --status` show the firmware too. If they say `only in the
old location (from before 0.10.1)`, the images are in the firmware folder
itself, where `ae9-get-firmware` put them before 0.10.1: the driver still
finds them there, the hand-over files don't; `sudo ae-ae7-enable --migrate`
(or `ae-ae5-enable --migrate`) copies them into `creative-ae9/` and leaves
the old copies alone. If they show `warning: /etc/modprobe.d/ae5-override.conf
(0.15.0-0.15.1 version) comes first` (or another such file), an earlier
release's copy of one card's file decides for both cards (modprobe runs one
`install snd_hda_intel` line, the first of all files by name), without the
firmware check: `sudo ae-ae7-enable --migrate` replaces it with this
version's (the package upgrade does this too; a copy you changed by hand
is left alone and named instead).

**The PC hangs at boot with an AE-7** (the start stops or freezes; the log,
if you get one, shows `Watchdog detected hard LOCKUP` with `snd_hda_intel`,
`azx_probe_work` or `snd_hdac_bus_init_cmd_io`). The kernel's own
`snd_hda_intel` took an AE-7 with an ASMedia PCIe bridge (most AE-7s from
2022 on). It has hung the whole PC, not just the sound, on every such card
reported so far. To boot:

1. At the GRUB menu (hold Shift or press Esc while the PC starts if it
   doesn't show), press `e`, add `module_blacklist=snd_hda_intel` at the end
   of the line that starts with `linux`, and boot with Ctrl+X or F10. With
   systemd-boot (Pop!_OS), press `e` on the entry, add the same word at the
   end, and press Enter.
2. That lasts for that one boot and also turns off every other HD-Audio
   device for it (the onboard sound, a graphics card's HDMI sound).
3. Then, with this driver installed, either turn the AE-7 on
   (`sudo ae-ae7-enable`) or park it with no driver
   (`sudo ae-ae7-enable --disable`), and reboot normally. Without the
   driver, `sudo bash scripts/ae-ae7-enable --disable` from a copy of its
   source parks it too
   ([AE7.md](AE7.md#the-asmedia-bridge-and-the-kernels-driver)).

**`irq N: nobody cared` at reboot or power-off** (any card, 0.13.0 and
older; `creative_ae9_irq_handler` under `handlers:`, then
`Disabling IRQ #N`). A kernel warning, not a panic: the driver stopped
answering the card's interrupts before switching them off. Fixed in 0.13.1
(confirmed on an AE-9 with a Tsi381 bridge by a recorded shutdown; reported
gone on an AE-7 with an ASMedia bridge; not yet checked on an ASMedia AE-9 or
a Tsi381 AE-7, so tell us if you still see it).
After an update, the first reboot can still show it (the old module is the
one shutting down).

**`snd_hda_intel` sometimes takes the card at boot, with a
`softdep snd_hda_intel` line in `/etc/modprobe.d/`.** That line switches off
this driver's modprobe fallback (AE-9 and AE-7). `ae-ae7-enable --status`
shows it, on an AE-9 too; what to do is in
[AE7.md](AE7.md#known-limits).

**The volume jumps for a few seconds at login** (any card): the login
screen (LightDM, GDM, ...) runs its own PipeWire and WirePlumber, which set
the card's hardware volume ("Master") to their own level; when your desktop
session starts, its WirePlumber restores yours. So for a few seconds at login
the card can play at the login screen's level (on the AE-7 test card: -36
dB). It's harmless: an ordinary volume change, and the driver checks each
level it sends to the DAC as it does for yours.

**DKMS fails on a clang-built kernel** (XanMod, CachyOS...; the build log
`/var/lib/dkms/snd-hda-codec-creative-ae9/<version>/build/make.log` says
`clang: not found` or `clang: command not found`): DKMS builds the driver for
such a kernel with `LLVM=1`, which runs a plain `clang`. Since 0.13.0, when
there is none, the build uses the clang version the kernel was built with:
`clang-21` and `ld.lld-21` on the PATH, or else `/usr/lib/llvm-21/bin/` (for a
kernel built with clang 21; the log's first line says which). If neither is
there, the build stops with "is a clang-built kernel, but no clang ... was
found" and the packages to install: on Debian, Ubuntu and Mint `sudo apt
install clang-21 lld-21` (the version from that message), elsewhere the
distribution's `clang` and `lld`. Then rebuild: `sudo dkms autoinstall -k
<kernel>` or `sudo scripts/dkms-install.sh` again. Before 0.13.0 the build
needed an unversioned `clang` (and `lld`) on the PATH.

**SBX/EQ do nothing:** they work with Direct Mode off, at 48 or 96 kHz (the
EQ with SBX on or off). A
44.1 kHz stream keeps playing direct; `pw-metadata -n settings 0
clock.force-rate 48000` and play again (see [USING.md](USING.md#playback)).

## Reporting a problem

`sudo ae-full-dump` (from a source checkout: `sudo scripts/ae-full-dump.sh`)
saves everything the driver can read about the card (streams, controls,
PipeWire and the card's profile, registers, the DSP's router, the
driver's recent log, a "Driver state" section, and the PCI path: link,
power-saving and error counters of the card's bridges) to `~/ae-dumps/ae9-dump-<time>.txt`, without changing
anything. The name starts with the card's model: `ae9-dump-...`,
`ae7-dump-...` (AE-7) or `ae5-dump-...` (AE-5 / AE-5 Plus). Until 0.15.2
every card's went to `~/ae9-dumps/ae9-dump-<time>.txt` (before 0.12.14:
the current directory); for one release `~/ae9-dumps` still finds the new
ones (a link to `~/ae-dumps`, made when nothing has that name; a folder you
already have keeps your older dumps and is left as it is, and the dump says
where the new file went). To save them elsewhere:
`AE9_DUMP_DIR=/some/folder ae-full-dump`.

For an issue, `ae-full-dump --report` (0.12.14+) does the same and adds
what we ask for every time: `system.txt` (kernel, distribution, driver
version, how it's installed, `ae-get-firmware --check`, PipeWire and
WirePlumber versions, Driver Health) and `kernel-log.txt` (the driver's
lines from this boot and the end of the last one, and IOMMU faults that
point at the card). You get the
files to read in `~/ae-dumps/ae9-report-<time>/` and one
`ae9-report-<time>.tar.gz` of them to attach (`ae7-report-...` on an
AE-7, `ae5-report-...` on an AE-5). Both work on an AE-7 too (0.13.0+)
and an AE-5 (0.15.0+).

- It reads everything while audio plays too (AE-9 and AE-7; 0.13.1+), so
  take it while the problem is audible if you can. Tested while playing on
  cards with a Tsi381 bridge, not yet with an ASMedia bridge;
  `ALLOW_PLAYING_CHIPIO=0 ae-full-dump` leaves those reads out while a
  stream runs.
- Two cards on the driver (an AE-9 and an AE-7): `--card AE7` (or `AE9`)
  picks one; without it, the dump takes the card the driver's debugfs
  reads (`creative_ae9/`, the first card bound). Since 0.14.1 each card has
  its own debugfs directory (another card's is
  `creative_ae9-<PCI address>/`), so the dump of either card has its
  debugfs sections.
- Take one while the problem is happening (and one when it's fine, if you
  can) and attach them to your
  [issue](https://github.com/3xHelix/SbAe9-Drv/issues).
- It shows the apps that are playing, your sound devices and audio config
  files with the lines in them that touch the card; home folders, Bluetooth
  addresses, USB device names and disk or machine ids are masked (0.13.1+).
  Look it over before posting.
- Say what you did right before it went wrong, and whether a reload or a
  power-off fixed it.
- Without `--report` (an older version), also include, if you can (each is
  one command):
  - `uname -r` and your distribution;
  - `modinfo -F version snd-hda-codec-creative-ae9` and `dkms status`
    (or which package you installed);
  - `ae-get-firmware --check`;
  - `journalctl -k -b | grep -iE "ae9|AMD-Vi|DMAR|IO_PAGE_FAULT"` (the
    driver's lines from this boot, and IOMMU faults that point at the
    card, if any).
- In "Driver state", "STALE" means a leftover route; the driver switches
  those off at the next Direct Mode start.
- Since 0.15 the dump ends its chip part with "Router dump by the driver":
  the router and its chip's tables, read by the driver itself (each value
  three times; "glitch" or "unstable" marks reads that disagreed). With
  music playing it leaves the router chip's larger tables out; for those,
  stop the playback (or PipeWire) first. "# refused" there gives the
  reason (a stream starting or stopping, the card coming back from a
  suspend or switching to DSP mode): dump again a few seconds later. It
  works on an AE-5 too (0.15).

A quick health check any user can run, any time (0.12.11+):
`amixer -c AE9 cget name='Driver Health'` (`-c AE7` on an AE-7, `-c AE5` on an AE-5). The first five of its nine
numbers (command timeouts, answers that never landed, answers from the wrong
codec, unreadable ring pointer, DMA buffers kept) should be 0, and so should
the ninth (late DAC I2C NACKs: DAC commands the DAC didn't acknowledge after
start-up, 0.12.17+); if one isn't, include that line in your report.

Two more tools for volunteers (read-only):

- `sudo ae9-dsp-snapshot > snap.txt` samples the DSP's control and DMA
  registers a few times and marks the ones that move: a working DSP's do, a
  stuck one's may not. Most useful with music playing in DSP mode (Direct
  Mode off): one on a good boot, one while the audio is broken, before you
  power off.
- `sudo ae9-read-stress > stress.txt` reads one chip register 300 times and
  counts the answers: one value means clean reads, several mean some came
  back wrong on your card.

Both refuse to run while audio plays unless you add `--playing`: reading the
card's chip in quick succession during playback froze the audio once until a
full power-off (PSU switch; a reboot isn't enough), on a driver older than
0.12.10. `ae-full-dump` has read it while playing without trouble since, on
two cards with a Tsi381 bridge (an AE-9 and an AE-7). Only add it if that's
OK.

For more detail in the kernel log:
`echo 1 | sudo tee /sys/module/snd_hda_codec_creative_ae9/parameters/debug`
(see [OPTIONS.md](OPTIONS.md)).

## Known issues

- **A warm reboot can leave the card dark** now and then (lights off, no
  head unit, no sound); Windows sees the same at times, so it's the card. The
  driver notices within a second (`codec 1 (DSP) not answering after the bus
  reset`), tries a few times, and if it says `never answered`, power off at
  the PSU for ~20 s; only that clears it (a warm reboot sometimes does, a
  reload doesn't).
- **Rapid switching:** before 0.12.10, lots of fast setting changes in a
  row could wear the card into a bad state. That was the early-read bug
  0.12.10 fixed: 640 random changes, many with no gap, now come back clean.
  If anything still goes odd after a burst of changes, `ae-reload`, and
  please send a full dump.
- **SBX: silence or echoey, crunched audio** with Direct Mode off that
  toggling doesn't fix means the card's audio router is in a bad state; only
  a PSU power-off clears it (a warm reboot doesn't). Seen often while SBX was
  being developed, rarely since; 0.12.11 routes DSP mode in the router
  chip's own slots, which removes the known causes. If you still see it,
  send `ae-full-dump` (its "router stream 0x18" line shows the routes).
- **Silent restart after a pause** (rare): playback restarting after a pause
  comes up silent even though the stream runs and the audio reaches the card.
  Closing and reopening the player, or `ae-reload`, brings it back. Cause
  inside the card not found yet; if it happens, run `ae-full-dump` while
  it's silent.
- **A click at the first sound after a login, `ae-reload` or a driver
  load, and in VLC sometimes silence until VLC is restarted** (the AE-7
  and AE-5; the AE-9 in DSP mode): when WirePlumber finds the card,
  PipeWire test-opens the playback device once for each profile in the
  card's profile set, at 2 and at 6 channels, then once more for its "Pro
  Audio" profile with as many channels as the device takes (6). Every
  change between 2 and 6 channels rebuilds the DSP path, muted, so the
  kernel log shows "stream now 6 channels (was 2): DSP path rebuilt" and
  "stream now 2 channels (was 6)" (the AE-9: "SBX: stream now 2 ch (was
  6)") a few times within about 2 seconds, twice over at a boot whose
  login screen runs its own PipeWire. That part is expected (it can click
  too) and nothing plays. The last test-open left the device at 6
  channels, so the first real stereo stream rebuilt the path once more: the
  DAC's unmute after it is the click, and that start takes about 0.7 s
  longer than usual, which VLC 3 can answer with silence (the kernel
  stream runs and other players are heard; restarting VLC brings it back;
  see the next entry). PipeWire's stereo output itself is never at 6
  channels. The profile sets now test-open 5.1 first and stereo last, and
  `config/52-ae9-acp-probe.conf` (installed by the packages) makes the Pro
  Audio test-open stereo, so the device is left in stereo and the first
  sound starts without a rebuild. By hand: copy that file to
  `~/.config/wireplumber/wireplumber.conf.d/` and run `ae-reload` (or
  `systemctl --user restart wireplumber`). "Pro Audio" then offers stereo
  only; use the 5.1 profiles for 6 channels.
- **A brief gap about half a second into the first track after a
  sample-rate change, in VLC:** VLC drops part of the track when a stream
  takes long to start. Since 0.15.1 a Direct Mode start after a rate
  change takes about 0.1-0.17 s (it was about 0.35 s), which avoids it
  at most rates; at 384 kHz opening the device still takes long enough
  for VLC to do it. Other players (PipeWire's own, mpd, aplay) play through. In
  Direct Mode the start of a 44.1, 88.2 or 176.4 kHz track was also cut
  off before 0.15.1 (the DAC re-locking; on the AE-7 and AE-5 at 44.1
  and 88.2 kHz); 0.15.1 waits for the lock instead, so after a change
  into those rates the track starts up to about half a second later but
  plays in full (`dac_lock_wait_ms`).
- **One channel silent after changing the bit depth or a forced rate
  during playback** (PipeWire older than 1.6.8, e.g. Ubuntu 24.04's 1.0.5):
  PipeWire can leave a playing stream's port silent when the output is
  suspended and reopened under it (PipeWire issue #3547, fixed in 1.6.7 and
  1.6.8). The right channel stays silent until the next track or the next
  reopen; the driver gets the silence already mixed in (`pipewire
  --version` shows yours). Update PipeWire, or change PCM Bit Depth and the
  rate while nothing plays.
- **"AE-9: the DSP's speaker volume of RR -200 dB after the start-up (the
  card lost the unmute of its own converter mute): set back to 0 dB (0),
  now 0 dB"** in the kernel log (0.15.1+, AE-9): nothing to do. At every
  start-up (boot, resume from suspend, reload) the card's own controller
  passes each output's first volume to the DSP as a mute and then an
  unmute, and now and then it drops the unmute; before 0.15.1 that output
  (the rear right, almost always) then stayed silent in DSP mode until a
  reload (issue #5). The driver checks the DSP's six speaker volumes after
  each start-up and sets a stuck one back; "now 0 dB" means it worked. It
  also waits for the card to pass on each first volume before it sends
  the next, so the warning should be rare; a line like "fw_split: the
  tail's 8 first levels: 3 waited for the DSP to take the router chip's
  messages ..." is that wait at work and is normal too.
  - If it ends in "STILL OFF: reload the driver (ae-reload)", run
    `ae-reload` and please report it with `ae-full-dump --report`.
  - "DSP speaker volumes: not read (...)" (info) means the check couldn't
    read the volumes; it set all six to 0 dB anyway. If DSP mode then
    plays every speaker, nothing is wrong.
  - debugfs `state` (`sudo cat /sys/kernel/debug/creative_ae9/state`; it
    is in `ae-full-dump` too) counts them since the driver loaded: "DSP
    speaker volumes after start-ups: found off 0 dB and set back N times
    (last: RR), not read M". Any N is fine as long as the speakers play.
- **"Refused to change power state from D0 to D3hot"** in the kernel log at
  every suspend: the PCI core asking the card (behind its bridge) to sleep,
  which it declines; harmless, a suspend cuts the card's power anyway and the
  driver brings it back up at resume. The AE-7 logs it too.
- **AE-7: a recording freezes and loops the same short piece of sound** (one
  card so far): close and reopen it; see [AE7.md](AE7.md#known-limits).
- **AE-7: "waiting for the DAC to lock to its S/PDIF input"** at the start
  of a 44.1 or 88.2 kHz stream in Direct Mode is normal: at those rates the
  DAC takes a moment to lock before the driver unmutes it (within about
  1.5 s). The rest of the AE-7's known limits: [AE7.md](AE7.md#known-limits).
- **Suspend blocked** by other programs stuck on network file I/O (seen with
  Plex reading from a CIFS share); not driver-related.

## Fixed in earlier versions

- 0.15.4: after `sudo ae-ae5-enable --disable` the AE-5 could have no
  driver at all (no sound card) on Fedora, openSUSE or RHEL: the initramfs
  still had the opt-in rule (dracut copies `/etc/udev/rules.d` and
  `/etc/modprobe.d` into it), which handed the card to this driver, and
  the driver, with the support off, left it alone. The same could happen
  with `ae-ae7-enable`'s "off". From 0.15.4 both scripts rebuild the
  initramfs images whose copies differ from `/etc`. If you turned a card
  off with 0.15.3 or older and it has no driver: `sudo ae-ae5-enable
  --initramfs` (or `sudo ae-ae7-enable --initramfs`, or `sudo dracut -f`),
  then reboot.
- 0.15.3: effects and EQ settings (SBX, Speaker Config, the effects, the
  EQ) came back at their defaults after a restart or `ae-reload` when they
  were saved in Direct Mode (the AE-9's default; on the AE-7 / AE-5 after
  something played in Direct Mode), and the effect levels whenever SBX was
  off: the driver greyed those controls out, and `alsactl` doesn't put
  back greyed-out controls. Settings lost that way have to be set once
  more; from 0.15.3 they stay.
- 0.12.15: MPD (or another player) straight on `hw:AE9,0` crackled at
  44.1 kHz with its default buffer (500 ms): it got only 2 periods
  (2 x 11024 frames), and the card's DMA reads about 0.7 ms ahead of the
  position the driver reports, so a refill that came a little late played
  old audio, with no xrun logged; now 4 (4 x 5520). A player asking for a
  buffer time or size of its own (MPD's `buffer_time`, `aplay
  --buffer-time`, `speaker-test -b`) could be refused with "Invalid
  argument" (0.12.14 refused about 1 request in 6 in our tests; 0.12.15
  none). On 0.12.14, `buffer_time "481760"` in the AE-9's `audio_output`
  in `mpd.conf` works around both (4 or more periods at every rate). A
  native DSD stream that was set up but not yet playing when Direct Mode
  went off (or an output switch began) could then start silent, with no
  error (now the player gets an error and sets it up again). The
  head-unit volume could cross outputs after a reload or `alsactl
  restore` (the speakers got the headphones' level).
- 0.12.11: DSP mode (Direct Mode off) played 6 dB quieter than Direct Mode
  and only half of the audio; the mic could sound like a chipmunk, or DSP
  mode go silent, after playing something at 96/192 kHz and switching
  Direct Mode off; unloading the driver could crash the kernel if the card
  stopped answering during the unload; at the first load after a power-on
  the card's router chip could be left half set up (a DAC allocation stuck
  until the next power-off).
- 0.12.10: the card could stop answering after effect changes in DSP mode
  (SBX on/off and the like), mostly while recording; the occasional lost
  DSP reply behind it is gone too.
- 0.12.9: the head unit showed no "AE-9" at start-up in 0.12.8.
- 0.12.7: after the card's mic monitor had been on, Voice Clarity
  recordings made with it off were wrong (left quiet, right empty) until a
  power-off.
- 0.12.6: switching Direct Mode on or off while the optical out played
  could leave What U Hear recordings stopping about a second after the next
  playback started.
- 0.12.4 / 0.12.5: reloading the driver (or a warm reboot) used to get
  riskier with each restart until the DSP stalled ("tail replay done: ... N
  failed", recording dead), and a clean reload could leave recording silent
  (all-zero samples). Since 0.12.4 the driver restarts the card the way
  Windows does (light sleep at unload, wake + 2 s, Windows' recovery cycle
  when needed); 0.12.5 fixed DSP mode and What U Hear staying silent after a
  restart, and ASMedia-bridge cards being silent after a reload.

Every change, release by release: [CHANGELOG.md](../CHANGELOG.md).
