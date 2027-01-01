# Sound BlasterX AE-5 / AE-5 Plus (experimental, opt-in, since 0.15.0)

The driver also runs the **Creative Sound BlasterX AE-5** (PCI
`1102:0012`, subsystem `1102:0051`) and **AE-5 Plus** (subsystem
`1102:0191`), off until you turn it on. Back to the [README](../README.md).

**Experimental: tested on two cards, both AE-5 Plus** (the developer's,
and a second one for playback, Direct Mode and optical out). It is built
from Windows captures of two AE-5 Plus cards (2026-12-16 and 2026-12-17,
thanks to guberis; 2026-12-19 and 2026-12-24, our own), and runs the
AE-7's code with the AE-5's values. Start with the volume low.

| | On the developer's AE-5 Plus (2026-12-20 to 12-26), unless the row says otherwise |
|---|---|
| Playback, DSP mode, speakers and headphones, volume, Headphone Gain, the output switch | tested |
| Direct Mode at 44.1, 48, 88.2, 96, 192 and 384 kHz; the start of a track after a change into 44.1 kHz plays in full (0.15.1) | tested |
| SBX and the EQ, What U Hear | tested |
| Optical out and its mirror | tested |
| The mic (Mic In / Line In jack as a microphone), Voice Clarity, Noise Reduction | tested |
| Mic Monitor | tested |
| Headphone profiles | tested (by ear, 2026-12-26) |
| Line Out Virtualization (the Front jack plays, the headphone jack is muted) | tested (by ear; again 2027-01-01) |
| Multipurpose Input Select: Microphone, Line-In (stereo, without the mic bias), Front Microphone (0.15.1) | tested |
| The front-panel header: front headphones and mic, the cable and plug reports (0.15.1) | tested |
| PipeWire profile set | tested |
| Suspend / resume (the card starts up again in full; sound clean) | tested |
| Driver reload (`ae-reload`) | tested |
| A second AE-5 Plus: playback in DSP mode, Direct Mode at all six rates, optical out | tested |
| The original AE-5 (subsystem `0x0051`) | **not tested** (its IDs assumed from the Plus's): owners, please send the start-up lines ([below](#an-original-ae-5-subsystem-0x0051)) |
| The on-card LEDs (controls on by default since 0.15.3, `ae5_led`, see [OPTIONS.md](OPTIONS.md)): colours, brightness, switch, suspend / resume, reload | tested |
| The LED strip header | **not done** |
| Restarting into Windows | clean after this driver; after the kernel's driver, see [below](#restarting-into-windows) |

The kernel's own driver (`snd_hda_intel` with `ca0132`) runs the AE-5 well,
including its LEDs. This driver takes the card only when you turn it on, and
gives it back when you turn it off.

## What it does

- The start-up as Creative's Windows driver does it on an AE-5 Plus: the
  same firmware and overlay as the AE-9 and AE-7, the same order, the
  AE-5's own switch-chip, DAC and port values.
- **Playback** in DSP mode, stereo or 6 channels, at 44.1, 48, 88.2 and 96
  kHz, on the speakers (Front, Rear and Center/Sub jacks) or the
  headphones. "Head Unit Output" picks one: Speakers (the start-up
  default, as Windows') or Headphones. Each output keeps its own volume.
- **Direct Mode** ("Direct Mode Switch"): stereo straight to the DAC at
  44.1, 48, 88.2, 96, 192 and 384 kHz, without SBX, on the speakers or the
  headphones; all six rates are as Windows sets them up on the AE-5 (its
  captures: 44.1 and 88.2 kHz go through the card's S/PDIF transmitter into
  the DAC, the others over I2S). 176.4 and 352.8 kHz aren't offered (nor
  by Windows). After a change into 44.1 or 88.2 kHz the DAC needs a
  moment to lock to that link (about 0.1 s on the developer's card); the
  driver waits for it before the stream starts, so the start of the track
  isn't lost (option `dac_lock_wait_ms`, [OPTIONS.md](OPTIONS.md); since
  0.15.1).
- **Master Playback Volume** and **Switch** (0 to -90 dB; -36 dB at load),
  **Headphone Gain** (Low, Normal, High: Sound Blaster Command's
  "headphone impedance" Low 16-31, Normal 32-149, High 150-600 ohm; the
  DAC's trim only, -8 / -4.5 / 0 dB) and **DAC Filter** (Fast, Slow,
  Minimum Phase). As Windows does it on the AE-5, the volume is set in the
  card's mixer and DSP in DSP mode (the DAC stays at 0 dB) and on the DAC
  in Direct Mode.
- **Optical out**: PCM device 4 ("Optical Out Playback Switch", "Optical
  Out Mirror Switch"), as on the AE-7.
- **Line Out Virtualization Switch** (Sound Blaster Command's "Apply
  Headphone Virtualization to Line Out"; off at load): with Headphones
  selected and Direct Mode off, the headphone mix (SBX's virtualizer, the
  headphone profile) plays on the Front jack and the headphone jack is
  muted, for headphones on an external amp. The level is the headphones'
  volume: turn it down before switching it on. Both heard on the card
  (checked by ear again on 2027-01-01): with it on, the Front jack plays
  the virtualized mix and the card's headphone jack is silent; off, the
  headphones play again. Headphones on the case's front panel keep
  playing; Windows does the same (seen in a capture). Switching it off can
  give one click.
- **Mic Monitor Playback Switch**: the card's DSP plays the Mic In jack on
  the output with no delay (the AE-9's monitor, the same DSP and message;
  Sound Blaster Command offers only Windows' "Listen to this device" on
  the AE-5). Heard on the card; Voice Clarity works right after it. It
  plays the mic only: with Line-In selected it is silent.
- **Headphone Profile**: the AE-9's profiles and upload, the same on the
  AE-5 (Windows' upload on the AE-5 is the AE-9's, byte for byte). Heard
  on the card.
- SBX, the EQ and the speaker setup on the AE-9's controls ("Speaker
  Config" sends Windows' values: 2.0 is 1.0 with SBX on and 8.0 with SBX
  off, the other configs their own code, as Windows on the AE-5, AE-7 and
  AE-9; X-Bass is held off on the speakers
  when the speaker setup has a subwoofer, as Windows does); recording from
  the Mic In / Line In jack as a microphone ("Mic Gain" up to +20 dB, +30
  dB with the option `mic_boost_30=1`); What U Hear; CrystalVoice. These
  come from the AE-7's code.
- **Multipurpose Input Select** (since 0.15.1; Microphone at load): what
  the card records.
  - **Microphone**: the card's Mic In / Line In jack as a mic (as before).
  - **Line-In**: the same jack at line level, in stereo, at 44.1, 48 and
    96 kHz. The jack's mic bias is off, as Windows does it, so a line
    source gets no DC from it, and the level is the one Windows records
    from the same source. Mic Gain is held at 0 dB, and Voice Clarity and
    Noise Reduction leave it alone (it stays clean stereo with them on).
    Its level is **Line-In Capture Volume** (0 dB at load). PipeWire's input
    slider moves "Capture Volume", which is the mic's level and does
    nothing in Line-In: set Line-In Capture Volume in `alsamixer`.
  - **Front Microphone**: the mic jack on the case's front panel (through
    the card's front-panel header). Mic Gain and Voice Clarity work on it
    as on the rear mic.

  It can't be changed while something records ("Multipurpose Input
  Select refused: a recording is open" in the kernel log): stop the
  recording, switch, start again. (Windows switches anyway and stops the
  recording.) The choice stays after suspend / resume and a driver
  reload.
- **The front-panel header** (Creative's "Front Audio" header, for the
  case's front headphone and mic jacks; since 0.15.1 its reports): the
  front headphones play whenever Head Unit Output is Headphones, together
  with the card's own headphone jack and at about the same level
  (Headphone Gain sets both); with Speakers they are silent, as in
  Windows (seen in a capture). A plug in the front jack only reports: the
  output doesn't switch, as in Windows, and the card's own headphone jack
  keeps playing. (After a front unplug in Headphones mode Windows also
  turns the headphones off, the card's own jack included; this driver
  doesn't.) The kernel log says at start-up whether a cable is on the
  header ("front-panel header: connected" or "not connected") and logs
  every front headphone plug ("front-panel headphone jack: plugged" /
  "unplugged"); the read-only control **Front Panel Headphone Plugged**
  shows it too. The front mic is the input select's Front Microphone
  (above).
- **Plug reports** (read-only controls, never an automatic output
  switch): **Card Front Plugged**, **Card Rear Plugged**, **Card
  Headphone Plugged** (the card's Headphone Jack, Creative's AE-5 name;
  since 0.15.1, before: "Card Headphone Headset-out Plugged"), **Card
  Line-in Mic-in Plugged** and Front Panel Headphone Plugged (above). The
  Center/Sub jack has no plug sense on the card.
- A clean stop at unload, reboot and power-off, as Windows' (the DAC muted,
  the switch chip and the GPIO pins off, the codec powered down; after 44.1
  / 88.2 kHz Direct Mode the S/PDIF transmitter back to its power-on
  state), and suspend / resume the AE-7's way (the whole start-up again on
  resume; tested).

## Not yet

- The RGB strip header. The on-card LEDs have their controls by default
  (since 0.15.3; `ae5_led=0` takes them away, see [OPTIONS.md](OPTIONS.md));
  until one of them is written the driver leaves the LEDs as the card left
  them.
- Plug detection beyond reports: the read-only "... Plugged" controls show
  the plugs, but the output never switches on its own.
- A headset mic on the card's Headphone Jack (Creative's AE-5 guide
  doesn't offer one either).

## PipeWire

The packages install the AE-5's own profile set
(`/usr/share/alsa-card-profile/mixer/profile-sets/creative-ae5.conf`) and
its udev rule (`89-ae5-pipewire.rules`), which acts only on an AE-5 this
driver runs. PipeWire then offers "Analog Stereo Duplex" (the default),
"Analog Surround 5.1 Output", the mic, What U Hear and Optical Out, with
the AE-7's and AE-9's names; without them only "stereo-fallback" (no
optical out, no What U Hear). From source: copy `config/creative-ae5.conf`
to that directory and `config/89-ae5-pipewire.rules` to
`/etc/udev/rules.d/`, then reboot. `ae-ae5-enable --status` says whether
both are there.

A WirePlumber rule of your own that picks a profile set for the card (in
`~/.config/wireplumber/wireplumber.conf.d/`) wins over this one, and
PipeWire then offers stereo only. One such rule is ae5-surround, a 5.1
channel-order fix made for the kernel's own driver: this driver doesn't
need it, so take it out (`./ae5-surround.py --undo`) while this driver runs
the card. `ae-ae5-enable --status` warns about such rules.

## Turning it on

```
sudo ae-ae5-enable            # on, from the next boot
ae-ae5-enable --status        # what is installed, which driver runs the card
sudo ae-ae5-enable --disable  # off: the kernel's driver runs it again
```

Reboot after either. "On" installs `/etc/udev/rules.d/00-ae5-override.rules`
(it hands the AE-5 to this driver) and `/etc/modprobe.d/ae5-override.conf`
(the option `ae5=1`). It needs the firmware first (`ae-get-firmware`, as
for the AE-9): since 0.15.2 "on" stops without it (`--force` installs
anyway), the driver refuses an AE-5 without it (one line in the kernel
log naming the two files), and the two files leave the AE-5 with the
kernel's driver until it's there. Firmware installed before 0.10.1 (in the
firmware folder itself, not in `creative-ae9/`) is copied into
`creative-ae9/` by "on" and by every package upgrade (`ae-ae5-enable
--migrate`); the old copies stay. "On" and every package upgrade also
replace the AE-5's and the AE-7's opt-in files from earlier releases with
this version's (only byte-for-byte copies of a release's; one you changed
is left alone): modprobe runs one `install snd_hda_intel` line, the
first of all these files, for every card. Each "on" and "off" is also written down
in `/etc/creative-ae9/ae5` (`on` or `stock`, with the date; `removed-stock`
when the package was removed with the support on); the file stays after
removal, and `--status` shows it. The driver takes a card only by its AE-5 subsystem
IDs and then checks the card's own IDs again (its board ID and its codec's
subsystem ID) before it runs it: the Recon3D, Z and ZxR, which share the
AE-5's PCI device ID, are never taken for an AE-5.

The initramfs (0.15.4): dracut (Fedora, openSUSE, RHEL) copies
`/etc/udev/rules.d` and `/etc/modprobe.d` into it, and an initramfs built
before "off" kept the opt-in rule: at the next boot it handed the AE-5 to
this driver, which (off by then) left it alone, so the card had no driver
at all. "On" and "off" now look into each installed kernel's initramfs and
rebuild, with your distribution's tool (`dracut`, `update-initramfs`,
`mkinitcpio`), the ones whose copies differ from `/etc` (it can take a
minute each; nothing is rebuilt when they agree). `--no-initramfs` leaves
them alone; `sudo ae-ae5-enable --initramfs` does only this step, for
example after an "off" with 0.15.3 or older (or run `sudo dracut -f` and
reboot). If a rebuild fails, the change in `/etc` is made all the same,
the command to run is printed and the exit status is 1: run it (or the
same `ae-ae5-enable` command again) before rebooting. `--status` (with
sudo, which can read the images) says whether they are up to date.

## Checking that it works

`dmesg | grep -i ae-5` should show the card found ("AE-5 Plus
(experimental)"), the
start-up's lines and "AE-5: output to speakers". `aplay -l` lists the
card as "Sound BlasterX AE-5 Plus" (an AE-5: "Sound BlasterX AE-5"); the
ALSA id is `AE5` for both.

## Restarting into Windows

With this driver, warm restarts both ways (Linux -> Windows, Windows ->
Linux) have been clean.

After the kernel's own driver (ca0132) has run the AE-5, a warm restart
(Restart, power supply left on) into Windows can leave Windows' DSP mode
sounding slow, gritty and off-pitch, or Windows can't start the card at
all (Device Manager: code 10); Direct Mode stays clean. This happens on
some systems and not on others. A boot menu entry that restarts into
Windows is a restart too. If it happens to you, before starting Windows
after the kernel's driver do one of these:

- **Shut down** instead of Restart, then switch the PC on and start
  Windows (the power supply can stay on; clean every time it was tried,
  on two AE-5 Plus cards), or
- boot Linux once with this driver running the card: it clears what the
  kernel's driver left. Then restart into Windows.

## Reporting a problem

Please attach `ae-full-dump --report`'s `.tar.gz` (it has the dump and the
kernel log; saved as `~/ae-dumps/ae5-report-<time>.tar.gz`)
([issues](https://github.com/3xHelix/SbAe9-Drv/issues)).

### An original AE-5 (subsystem `0x0051`)

Every card tested so far is an AE-5 Plus. The original AE-5 should be the
same board, but its own board ID has never been seen: the driver assumes
it from the Plus's. If
you have one (`lspci -nn -d 1102:0012 -v` shows subsystem `1102:0051`),
please send us its start-up lines, even when everything works:

```
sudo ae-ae5-enable        # then shut down, power supply off 30 s, start
sudo dmesg | grep -iE "ae-5|bar2|codec 1:"
```

We need these values from them:

- **BAR2+0x4** and the **board revision**: the line starting
  `AE-5 (experimental): BAR2+0x4 0x0051....` (the board ID
  the driver checks; the Plus reads `0x01910002`);
- **BAR2+0x8**: on the same line;
- **codec 1's IDs**: the lines `Codec 1: vendor/device ID = 0x........`
  and `Codec 1: subsystem ID = 0x........` (the Plus reads `0x11020011`
  and `0x11020191`; an AE-5 should read `0x11020051`). If the subsystem
  ID isn't the AE-5's, a line ending "run as an AE-5 (both are)" follows;
  that is fine, but please send it too.

If the log instead says `AE-5: BAR2+0x4 reads 0x........, not an AE-5's
0x0051xxxx or 0x0191xxxx: leaving the card alone`, your card isn't broken:
the driver found a board ID it doesn't know yet and, to be safe, stopped
before writing anything to the card. Meanwhile `sudo ae-ae5-enable
--disable` and a reboot give the card back to the kernel's own driver.
**That line is what we need: please send it to us** (an issue), and we'll
add your card's ID.
