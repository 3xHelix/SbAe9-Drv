# Sound Blaster AE-7 (experimental)

Since 0.13.0 the driver also runs the **Creative Sound Blaster AE-7** (PCI
`1102:0010`, subsystem `1102:0081`). Back to the [README](../README.md).

It's **experimental and opt-in**: the driver leaves an AE-7 alone until you
turn it on. So far it has been tested on **three cards**: one by
[s3boun3t](https://github.com/s3boun3t), through fifteen rounds of test kits
and Windows captures (ASMedia bridge), one by
[craciunoiuc](https://github.com/craciunoiuc) (ASMedia bridge) and one by Kyr
(Tsi381 bridge).
If you have an AE-7, reports are very welcome, good or bad
([issues](https://github.com/3xHelix/SbAe9-Drv/issues)).

The AE-7 has the same DSP chip as the AE-9 and uses the same firmware. Its
DAC and its Audio Control Module are different, so it has its own start-up,
output and volume code, written from what Creative's Windows driver does on
an AE-7.

- [What works](#what-works)
- [Not yet](#not-yet)
- [The ASMedia bridge and the kernel's driver](#the-asmedia-bridge-and-the-kernels-driver)
- [Before the first start](#before-the-first-start)
- [Turning it on](#turning-it-on)
- [Checking that it works](#checking-that-it-works)
- [Coming from a test kit](#coming-from-a-test-kit)
- [Coming from another AE-7 fix](#coming-from-another-ae-7-fix)
- [Going back](#going-back)
- [Reporting a problem](#reporting-a-problem)
- [Known limits](#known-limits)

## What works

On the testers' cards, up to 0.14.1 (what isn't tested on a card yet says
so):

- **Playback** on the headphones (the Audio Control Module) and the Front
  jack (line out). "Head Unit Output" picks one: Headphones or Speakers
  (the Front jack). Each output keeps its own volume.
- **DSP mode** (the start-up default, "Direct Mode Switch" off) at 44.1, 48,
  88.2 and 96 kHz, stereo or 6 channels (48 kHz only until 0.13.1).
- **Direct Mode** ("Direct Mode Switch" on): straight to the DAC at 44.1,
  48, 88.2, 96, 192 and 384 kHz, stereo. 176.4 kHz isn't offered (Windows
  refuses it on the AE-7 too).
- **Native DSD64** (0.14.2, opt-in): with Direct Mode on, `hw:AE7,0`
  takes `DSD_U32_BE`, 2 channels at "88200", as the AE-9 does
  ([USING.md](USING.md#native-dsd64)). Turn it on with SbAe9-SBC v0.30.0's
  switch (Settings > Device) or `ae7_dsd=1` (as well as `pcm_dsd`, on by
  default; see [OPTIONS.md](OPTIONS.md)). Tested on one Tsi381 AE-7, on
  the headphones (the Front jack takes the same path, not tested yet):
  silence with "Master Playback Switch" off, both sides, "Master Playback Volume" on DSD, a clean stop, Direct Mode off
  mid-stream, MPD with `dop "no"`. Not tested on an ASMedia AE-7 yet, so
  it stays opt-in. The DAC unmutes only once the stream runs and the DAC
  has locked to it. Start at a low volume.
- **A 6-channel (5.1) stream and "Speaker Config"** (2.0, 2.1, 4.0, 4.1,
  5.1), in DSP mode: front, rear, center and subwoofer each from the
  right jack, checked by ear on a 5.1 speaker set.
- **The speaker setup** (0.14.0), with the AE-9's controls: "Bass Redirect
  Switch", its crossover, "Bass Redirect Sub Boost Switch", and a level
  (-12 to 0 dB on the AE-7) and a distance per speaker (0 to 200 cm on the
  AE-7, Windows' range there; 0.14.1). With Bass Redirect on,
  the subwoofer plays quieter than with it off (heard on an AE-7, measured
  on an AE-9); whether Windows does the same is being checked.
- **Optical out** (0.14.0): its own output, PCM device 4 (`hw:AE7,4`, the
  "Optical Out" output in PipeWire), at 44.1, 48, 88.2 and 96 kHz, 16-bit or
  24-bit, with "Optical Out Playback Switch". It keeps playing while Direct
  Mode plays 44.1 or 88.2 kHz (0.15.2; before, it went silent then); it's
  silent only while native DSD plays.
  **"Optical Out Mirror Switch"** (0.14.1, off by default) puts the card's mix
  (after SBX and the EQ) on optical while nothing plays to device 4, as
  Creative's "Play stereo mix to digital output". In a test round it worked
  on s3boun3t's receiver in DSP mode and in Direct Mode (48 and 44.1 kHz),
  and device 4 took over and handed back. Once, after a suspend, the mirror
  was silent: 0.14.1 has a fix for that, in a test round now, not yet
  confirmed on a card. Dolby Digital / DTS through `ae-optical-passthrough`
  (0.14.1; with only an AE-7 in the PC it plays to `hw:AE7,4` by default) is
  not tested on a receiver yet.
- **Volume:** "Master Playback Volume", 0 to 180 = -90 to 0 dB in 0.5 dB
  steps, is the DAC's own volume, and the desktop slider drives it.
  "Headphone Gain" (Low, Normal, High) and "DAC Filter" (Fast Roll Off,
  Slow Roll Off, Minimum Phase).
- **A safety gate:** the DAC is unmuted only after the volume it was sent
  reads back on both channels.
- **Recording** from the Line-in / Mic-in jack (where the Audio Control
  Module's mic lead goes) at 44.1, 48 and 96 kHz, with "Capture Volume" and
  "Mic Gain Capture Volume" (0, +10, +20 dB).
- **Line-In mode:** "Multipurpose Input Select" (0.14.0) switches the
  Line-in / Mic-in jack between Microphone and Line-In, and is refused while
  something records, as on Windows. Its level is "Line-In Capture Volume"
  (0.14.1: -89 to +9 dB, default 0 dB, kept apart from the mic's "Capture
  Volume", as on Windows; set in Microphone mode, it applies at the next
  switch to Line-In). Card-tested 2026-12-29/30 on the developer's AE-7: a
  tone from a line source records at the same level as on Windows (within
  0.05 dB), at 48 and 96 kHz, and the +9 dB step is 9.0 dB.
- **Mic Monitor Playback Switch** (0.15): the DSP plays the Line-in / Mic-in
  jack (Microphone mode) on the output with no delay, the AE-9's monitor.
  Creative's AE-7 software has no such switch (its "Listen to this device"
  is Windows' own loop). In Line-In mode it is expected to carry nothing. Card-tested
  2026-12-29: heard, and Voice Clarity's level is unchanged after it.
- **Line Out Virtualization Switch** (0.15; Creative's "Apply Headphone
  Virtualization to Line Out"): with Headphones selected and Direct Mode
  off, the headphone mix plays on the Front jack and the headphone jack is
  muted, as Creative's guide says. Its level is the headphones': turn the
  volume down before switching it on. Card-tested 2026-12-29.
- **What U Hear** (what the card plays) at 44.1 and 48 kHz, and (new, not
  tested on a card yet) 6 channels at 48 kHz for an encoder:
  `arecord -D hw:AE7,2 -c 6 -r 48000 -f S32_LE out.wav`.
- **SBX** (Surround, Crystalizer, Bass, Dialog Plus, Smart Volume), the EQ,
  Scout Mode and headphone virtualization, with Direct Mode off, with the
  same controls as on the AE-9. **The EQ works with SBX off too** (0.14.0,
  as on Windows). **On the AE-7, "Headphone Virtualization
  Switch" stays on** (setting it off changes nothing; a mixer snaps back to
  on). To listen on headphones without virtualization, turn **SBX Surround**
  off, or use **Direct Mode**, which skips the DSP: the ways Creative's
  software offers on the AE-7. The separate switch put the card in a state
  no Windows capture showed.
- **Headphone profiles**, Creative's and your own made with
  `ae-hp-profile` (as on the AE-9; pick one with
  `amixer -c AE7 cset name='Headphone Profile' '...'` or in SbAe9-SBC).
  Tested on Kyr's card.
- **CrystalVoice:** Voice Clarity, echo cancellation, noise reduction, mic
  Smart Volume, Mic EQ and Voice Morphing, with the AE-9's controls, plus
  "Noise Reduction Capture Volume" (0 to 100, default 0): the strength
  slider under Noise Reduction in Creative's software ("Low" to "High"),
  acting while Noise Reduction is on. The top end is inferred, not yet
  checked against Windows.
- **Jack detection** for the Front, Rear, Headphone / Headset-out and
  Line-in / Mic-in jacks: read-only "Card ... Plugged" controls and one
  kernel log line per plug. A plug changes nothing else (no output switch,
  no volume change).
- **Reloads, warm reboots and suspend**, including Windows' recovery cycle
  when the card wakes up in a bad state.
- "Card Answering", "Driver Health" and "Card Model", as on the AE-9.

The AE-7's PipeWire profile (installed with the packages) gives the desktop
the stereo output, the 5.1 output (with Direct Mode off), the optical output,
the mic and What U Hear.

## Not yet

- **Native DSD64 on an ASMedia AE-7:** tested on a Tsi381 AE-7 only, so it
  stays opt-in (`ae7_dsd=1`).
- **6-channel What U Hear** (for an encoder): not tested on a card yet.
- **Line-In and Mic Monitor on an ASMedia AE-7:** tested on the developer's
  Tsi381 AE-7 (the same code runs on both bridges).

## The ASMedia bridge and the kernel's driver

**The kernel's own driver (`snd_hda_intel` with its ca0132 driver) has
hung the PC at boot on every AE-7 with an ASMedia PCIe bridge reported so
far** (ASM1083/1085, `1b21:1080`): most AE-7s from 2022 on. Not just the
sound: the whole PC freezes, and the log can show
`Watchdog detected hard LOCKUP` with `snd_hda_intel` in it. AE-7s with the
older IDT/Tundra Tsi381 bridge (`10e3:8111`) are reported to start with
that driver (not tried with this project). The script's messages call it
"the in-tree driver".

To see which bridge your AE-7 has:

- `ae-ae7-enable --status` names it, for example
  `bridge: 0000:06:00.0, 1b21:1080 (ASMedia)`.
- Or, without the driver, this prints the bridge right above each AE-7:
  `[1b21:1080]` is ASMedia, `[10e3:8111]` is Tsi381 (bash, sh or dash;
  no output means no AE-7 was found).
  ```sh
  for d in /sys/bus/pci/devices/*; do [ "$(cat $d/vendor):$(cat $d/device):$(cat $d/subsystem_device)" = 0x1102:0x0010:0x0081 ] && lspci -nn -s $(basename $(dirname $(readlink -f $d))); done
  ```
  By hand: `lspci -PP -nn -d 1102:0010` shows the path to the card (an
  AE-9 shows there too), for example `00:1c.0/06:00.0/07:00.0`. The address
  before the card's own is its bridge: `lspci -nn -s 06:00.0` shows its
  IDs.

So turning the AE-7 support off never hands an AE-7 with an ASMedia
bridge, or a bridge the script doesn't know, back to the kernel's driver:
it **parks** the card instead, and the card gets no driver at all
([Going back](#going-back)). Installing the driver alone changes nothing:
until you run `ae-ae7-enable`, the AE-7 stays with the kernel's driver.

**If the PC already hangs at boot:**

1. At the GRUB menu (if it doesn't show, hold Shift or press Esc while the
   PC starts), press `e`, add `module_blacklist=snd_hda_intel` at the end of
   the line that starts with `linux`, and boot with Ctrl+X or F10. With
   systemd-boot (Pop!_OS), press `e` on the entry, add the same word at the
   end, and press Enter.
2. That lasts for that one boot, and it also turns off every other HD-Audio
   device for it (the onboard sound, a graphics card's HDMI sound).
3. Then install the driver and turn the AE-7 on (`sudo ae-ae7-enable`,
   below), or park it (`sudo ae-ae7-enable --disable`), and reboot
   normally. Parking needs no driver: from a copy of the source,
   `sudo bash scripts/ae-ae7-enable --disable` writes the park files too.

To set up before fitting a new AE-7: install the driver and the firmware,
run `sudo ae-ae7-enable --force` (it installs the files without an AE-7 in
the PC), shut down, and fit the card. Otherwise `--disable` parks only a
card it can see, or one set up here with `--force`.

## Before the first start

The AE-7's outputs can drive headphones loudly. Until you've heard it play
once:

- headphones off your head, and the speakers or amp on the Front jack off
  or at their lowest;
- **nothing in the Rear or C/Sub jacks**, and never headphones or earbuds
  there.

With the packages, PipeWire starts the AE-7's outputs at -36 dB when it has
no saved volume for them. Turn up slowly from there.

## Turning it on

1. **Install the driver** as in the [README](../README.md#install) (a
   package, or [from source](INSTALL-FROM-SOURCE.md)).
2. **Install the firmware.** The AE-7 uses the AE-9's DSP firmware, so the
   steps are the same as in the [README](../README.md#firmware):
   ```sh
   sudo ae-get-firmware ~/Downloads/AECMDMasterInstaller_3.4.92.00.exe
   ```
   Creative's installer for the AE-9 is a free download from Creative's AE-9
   support page. If you have Windows with the AE-7's driver installed,
   `ae-get-firmware` also takes its `CtxHda.sys`
   (`C:\Windows\System32\drivers\CtxHda.sys`). Either way, the image is
   checked against the one this driver is tested with; if it says your
   `CtxHda.sys` is a different one, use the AE-9 installer instead.
   `ae-get-firmware --check` must say `ok` for both files. (Don't use the
   `ctefx-desktop.bin` from linux-firmware: it's a different image, for the
   kernel's own driver.)
3. **Turn the AE-7 on:**
   ```sh
   sudo ae-ae7-enable
   ```
   It copies two files into place, `/etc/udev/rules.d/00-ae7-override.rules`
   (hands the AE-7 to this driver) and `/etc/modprobe.d/ae7-override.conf`
   (sets the driver's `ae7=1` option, and hands the card over if
   `snd_hda_intel` loads first), removes the park files if the card was
   parked, and reloads udev. Running it again changes nothing. It refuses
   to run if there's no AE-7 in the PC (`--force` installs anyway). Without
   the firmware from step 2 (0.15.2) it stops for an AE-7 with a Tsi381
   bridge, which keeps the kernel's driver meanwhile; on any other AE-7 it
   goes ahead with a warning: the card then has no driver until the
   firmware is installed, rather than the kernel's driver that hangs an
   ASMedia AE-7. Firmware installed before 0.10.1 sits in the firmware
   folder itself rather than in `creative-ae9/`; "on" copies it into
   `creative-ae9/` first (the old copies stay), and so does every package
   upgrade (`ae-ae7-enable --migrate`): the hand-over files look in
   `creative-ae9/` only. "On" and every package upgrade also replace the
   AE-7's and the AE-5's opt-in files from earlier releases with this
   version's (only copies that are byte for byte a release's; one you
   changed is left alone): of all these files, modprobe runs one
   `install snd_hda_intel` line for every card, and the AE-5's sorts
   first. It also writes down the choice in
   `/etc/creative-ae9/ae7` (see [Going back](#going-back)). Since 0.15.4,
   "on" and "off" also bring each installed kernel's initramfs up to date
   where it has copies of these files that differ from `/etc` (dracut,
   on Fedora, openSUSE and RHEL, copies `/etc/udev/rules.d` and
   `/etc/modprobe.d` into it): see [Going back](#going-back).
4. **Reboot.** A full power-off (PSU off or unplugged for 15-30 s) is the
   safest first start, as for the AE-9.

Without `ae7=1` the driver refuses an AE-7 that's handed to it, with one line
in the kernel log (see
[TROUBLESHOOTING.md](TROUBLESHOOTING.md#quick-fixes)). Since 0.15.2 it also
refuses an AE-7 when the firmware isn't installed, with a line naming the
two files, and never starts the card without its DSP. The files from step 3
check for the firmware too: without it, an AE-7 behind a Tsi381 bridge
stays with the kernel's driver, and one behind an ASMedia (or unknown)
bridge is left with no driver, so the kernel's driver can't hang the PC.

## Checking that it works

- `aplay -l` lists a card `AE7` ("Sound Blaster AE-7").
- `sudo dmesg | grep AE-7` has, within a few seconds of the start, a line
  like
  ```
  AE-7: DAC unmuted (volume 0x48 read back on both channels)
  ```
  (the number is the volume: 0x48 is -36 dB).
- `ae-ae7-enable --status` shows what's installed, whether an AE-7 is in
  the PC, its bridge and whether this driver has it.
- `amixer -c AE7 cget iface=CARD,name='Card Model'` says
  `Sound Blaster AE-7`.
- `amixer -c AE7 cget name='Driver Health'`: the first five numbers and the
  ninth should be 0 (see [USING.md](USING.md#sleep-reboots-and-reloads)).
- Every control is in `alsamixer -c AE7`.

**SbAe9-SBC v0.24.0** shows the AE-7's controls in its window; older
versions are made for the AE-9.

## Coming from a test kit

If you ran one of the AE-7 test kits:

1. Install the driver and the firmware, as above (steps 1 and 2).
2. Remove the kit's files **before** turning the AE-7 on (`ae-ae7-enable`
   refuses while they're still there):
   ```sh
   sudo ae-ae7-enable --remove-kit-files
   ```
   It finds the kit's files (`/etc/modprobe.d/ae7-kit.conf`, the
   `ae7-kit` udev rules, the boot-load file and the kit's safe-volume files)
   and removes them. It also offers to remove the kit's hand-copied module
   in `/lib/modules/$(uname -r)/updates/` and runs `depmod`. Afterwards
   `modinfo -n snd-hda-codec-creative-ae9` should point at the package's or
   DKMS's copy (one install method per machine:
   [INSTALL-FROM-SOURCE.md](INSTALL-FROM-SOURCE.md#one-install-method-per-machine)).
3. Turn the AE-7 on: `sudo ae-ae7-enable` (step 3 above).
4. Reboot.

A kit's `ae7=2` to `ae7=5` left somewhere still works: 0.13.0 treats it as
`ae7=1`, with one line in the kernel log. Any other value (6 or more) counts
as `ae7=0` (since 0.15.3).

## Coming from another AE-7 fix

Other projects make the kernel's own driver work on an ASMedia AE-7, for
example [craciunoiuc/sound-blaster-ae7-linux](https://github.com/craciunoiuc/sound-blaster-ae7-linux)
(the `ae7-hda` DKMS package). What they install stays when you add this
driver. `ae-ae7-enable --status` lists what it finds and changes none of
it:

- **A WirePlumber rule with `api.alsa.disable-mixer-path`**
  (`51-ae7.conf`). It matches the AE-7 on this driver too, and may
  disconnect the desktop's volume from the card's own. **Check this first,
  headphones off your head and nothing playing:** run
  `amixer -c AE7 cget name='Master Playback Volume'` before and after moving
  the desktop slider. If the number doesn't follow, move the rule out of the
  folder, run `systemctl --user restart wireplumber` and check again. Keep
  the file: the other driver needs it if you go back.
- **`/etc/modprobe.d/ae7-vfio.conf`.** It can give the card to `vfio-pci`,
  and its `softdep snd_hda_intel` line switches off part of this driver's
  hand-over ([below](#known-limits)).
- **`ae7-hda`, the patched modules.** They don't disturb this driver, and
  they catch the card if this driver doesn't get it. So sound alone doesn't
  prove that this driver is running: `--status` names the driver.

**On an ASMedia card, don't remove `ae7-hda` or `ae7-vfio.conf` until
`--status` shows this driver on the AE-7**: they may be what keeps the
unpatched `snd_hda_intel`, and its boot hang, away. Remove them with their
own project's instructions, then run `--status` again **before** you reboot:
the hand-over fallback must read `works`.

## Going back

- **Turn the AE-7 support off:** `sudo ae-ae7-enable --disable`, then
  reboot. What happens next depends on the card's bridge
  ([above](#the-asmedia-bridge-and-the-kernels-driver)):
  - **ASMedia, or a bridge the script doesn't know:** the AE-7 is
    **parked**. No driver takes it, so it plays nothing, and the kernel's
    driver can't hang the PC. Two files keep it that way,
    `/etc/udev/rules.d/00-ae7-park.rules` and
    `/etc/modprobe.d/ae7-park.conf`: they hand the card to this driver,
    which leaves it alone without `ae7=1` (the "experimental support is
    off" line in the kernel log, if it shows up, is expected). With the
    driver removed, nothing takes the card at all.
  - **Tsi381:** the AE-7 goes back to `snd_hda_intel` with the kernel's
    ca0132 driver, which has AE-7 support of its own.
  - **No AE-7 to be seen, but the support is on** (set up with `--force`,
    or the card is out of the PC for now): parked too, to be safe.
- **To the kernel's own driver anyway:** `sudo ae-ae7-enable --disable
  --stock`, then reboot. Use it for a Tsi381 card the script didn't
  recognise, or a kernel known to run your card. On an AE-7 with an ASMedia
  bridge this hangs the PC at boot.
- **Remove the whole driver:** remove the package (see the
  [README](../README.md#install)). With the AE-7 support on, the removal
  turns it off first, as `--disable` does, so an ASMedia AE-7 is parked
  (the packages run `ae-ae7-enable --on-remove`, which does nothing when
  the support is off: a park, or the kernel's driver, stays as it is).
  From a source install, `sudo scripts/dkms-install.sh --remove` does the
  same for the AE-7, and `scripts/restore-stock-audio.sh` removes the
  driver and restores stock `snd_hda_intel`, and also removes the AE-7's
  opt-in files and any test kit leftovers; an ASMedia AE-7 is parked
  (`restore-stock-audio.sh --stock` hands it to the kernel's driver).
- **The initramfs** (0.15.4): an initramfs built before an "on" or "off"
  keeps the files as they were (dracut copies `/etc/udev/rules.d` and
  `/etc/modprobe.d` into it; `update-initramfs` and `mkinitcpio` copy
  `/etc/modprobe.d`). After "off" on an AE-5, the opt-in rule left in it
  kept the card from any driver. So `sudo ae-ae7-enable`, `--disable`
  (also with `--stock`), the package removal and `--remove-kit-files` look
  into each installed kernel's initramfs and rebuild, with your
  distribution's tool, the ones whose copies of the opt-in, park and test
  kit files differ from `/etc` (a minute or so each; nothing when they
  agree). `--no-initramfs` leaves them alone; `sudo ae-ae7-enable
  --initramfs` does only this step (for example after an "on" or "off"
  with 0.15.3 or older). If a rebuild fails, the change in `/etc` is made
  all the same, the command is printed and the exit status is 1: run it
  before rebooting.
- **Your choice is written down** (0.15.2): each `sudo ae-ae7-enable` and
  `--disable` also writes `/etc/creative-ae9/ae7`: `on`, `park` (off,
  parked) or `stock` (off, the kernel's driver), with the date. For a
  Tsi381 card, that's the only trace "off" leaves, so if you turned a
  Tsi381 AE-7 off before 0.15.2, run `sudo ae-ae7-enable --disable` once
  more to have it written down. Removing the package with the support on
  writes `removed-park` or `removed-stock` instead (not your choice). The
  file is yours, not the package's: it stays after removal. Nothing reads it
  to hand the card over yet (the files above do that); it keeps the choice
  for a later release that may turn the AE-7 on by default, and `--status`
  shows it.
- **Un-parking:** the park files are yours, not the package's, so they stay
  when the driver is removed (also with `apt purge`). `sudo ae-ae7-enable`
  replaces them (this driver runs the AE-7);
  `sudo ae-ae7-enable --disable --stock` removes them (the kernel's driver
  takes it). Without the driver installed, run
  `sudo bash scripts/ae-ae7-enable --disable --stock` from a copy of the
  source, or delete them by hand and reboot:
  ```sh
  sudo rm /etc/udev/rules.d/00-ae7-park.rules /etc/modprobe.d/ae7-park.conf
  ```
  Either way the kernel's own driver then takes the AE-7, so do this only
  with a Tsi381 bridge: on an ASMedia card it hangs the PC at boot.

## Reporting a problem

`ae-full-dump --report` works on the AE-7 too: it saves a read-only report
in `~/ae-dumps/ae7-report-<time>/` (until 0.15.2 `~/ae9-dumps/ae9-report-...`)
and one `ae7-report-<time>.tar.gz` of it to attach to an
[issue](https://github.com/3xHelix/SbAe9-Drv/issues). It reads everything
while audio plays too, so take it while the problem is audible if you can.
Put "AE-7" in the issue's title, and say what you did right before it went
wrong, and whether a reload (`ae-reload`) or a power-off fixed it. More in
[TROUBLESHOOTING.md](TROUBLESHOOTING.md#reporting-a-problem).

## Known limits

- **One Creative card per PC** is the supported setup. 0.14.1 has the
  groundwork for two (an AE-9 and an AE-7): each card gets its own debugfs
  directory and DSP reply count, and `posted_flush` is one setting for both.
  The two haven't been tested together yet.
- **A recording can freeze and loop the same short piece of sound** (one
  ASMedia AE-7 so far, after minutes to hours, with or without load).
  Closing and reopening the recording brings it back, for example
  `pactl suspend-source <source> 1`, then the same with `0`. Booting with
  `iommu=pt` seemed to make it rarer but didn't stop it, so it isn't a fix.
  The cause is under investigation. Reported by
  [craciunoiuc](https://github.com/craciunoiuc). If it happens to you,
  `ae-full-dump --report` while it's frozen helps. 0.15 cuts every DMA
  descriptor at 4 KiB, as Windows and the kernel's own driver do for this
  chip: a likely cause, not yet proven. If it still freezes on 0.15,
  please report it.
- **The volume jumps for a few seconds at login:** the login screen's own
  PipeWire sets the card's volume to its level, then your desktop restores
  yours. Harmless, and not AE-7 specific
  ([TROUBLESHOOTING.md](TROUBLESHOOTING.md#quick-fixes)).
- **"waiting for the DAC to lock"** in the kernel log at 44.1 or 88.2 kHz in
  Direct Mode is normal: at those rates the DAC takes a moment to lock
  before the driver unmutes it.
- **"Refused to change power state from D0 to D3hot"** at every suspend is
  harmless, as on the AE-9.
- **Tested on:** two AE-7s. s3boun3t's (board revision 0x09, ASMedia
  ASM1083/1085 PCIe bridge): Linux Mint 22 with a XanMod 7.3 kernel,
  WirePlumber 0.4.17, with the IOMMU on and off. Kyr's (board revision 0x06,
  IDT/Tundra Tsi381 bridge): Fedora 45 with a 7.4 kernel (the COPR akmod),
  WirePlumber 0.5.19; headphones, DSP mode with SBX, Direct Mode at 44.1
  and 48 kHz so far (its speakers, mic and What U Hear not tried yet).
- **Parking covers the start-up only.** A parked AE-7 that appears while
  the PC runs (plugged in or re-scanned, for example
  `echo 1 > /sys/bus/pci/rescan`, or in a Thunderbolt PCIe box) is taken by
  `snd_hda_intel` straight away if it's loaded for other sound, before the
  park rule can act. Don't hot-plug or re-scan an ASMedia AE-7;
  `module_blacklist=snd_hda_intel` is the only full guard.
- **Switching between the packages turns the AE-7 support off.** Replacing
  one package with another (for example `dnf swap creative-ae9
  creative-ae9-dkms`) removes the old one, which turns the support off and
  parks an ASMedia AE-7. Run `sudo ae-ae7-enable` again afterwards.
- **A softdep on `snd_hda_intel`** (a line like
  `softdep snd_hda_intel pre: vfio-pci` in `/etc/modprobe.d/`, common in
  GPU-passthrough setups) switches off the `install snd_hda_intel` line that
  the AE-7 support and the parking use as their fallback: modprobe ignores
  it. Only the udev rule is left to keep the AE-7 from `snd_hda_intel`, and
  it can lose that race at boot. `ae-ae7-enable` warns, and `--status`
  shows the line. If you don't need it, remove it and rebuild the initramfs.
  If you need `vfio-pci` loaded early, load it from the initramfs instead
  (your distribution's `vfio-pci` early-load setting), then check that
  `--status` says the fallback `works`. Until then, on an ASMedia card,
  `module_blacklist=snd_hda_intel` on the kernel's line is the full guard
  (it also turns off the onboard and HDMI sound).
- **Your own `install snd_hda_intel` line** in `/etc/modprobe.d/` runs only
  from a file whose name sorts before `ae7-park.conf` (for example
  `00-local.conf`); a later one is skipped while the AE-7 is parked. An
  earlier one replaces the park's own `install` line, which leaves only the
  udev rule to keep the AE-7 from `snd_hda_intel`.
