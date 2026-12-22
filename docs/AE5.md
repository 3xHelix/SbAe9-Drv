# Sound BlasterX AE-5 / AE-5 Plus (experimental, opt-in, since 0.15.0)

The driver also runs the **Creative Sound BlasterX AE-5** (PCI
`1102:0012`, subsystem `1102:0051`) and **AE-5 Plus** (subsystem
`1102:0191`), off until you turn it on. Back to the [README](../README.md).

**Experimental: tested on two cards, both AE-5 Plus** (the developer's,
and a second one for playback, Direct Mode and optical out). It is built
from Windows captures of two AE-5 Plus cards (2026-12-16 and 2026-12-17,
thanks to guberis; 2026-12-19, our own) and Creative's Windows driver, and
runs the AE-7's code with the AE-5's values. Start with the volume low.

| | On the developer's AE-5 Plus (2026-12-20/21), unless the row says otherwise |
|---|---|
| Playback, DSP mode, speakers and headphones, volume, Headphone Gain, the output switch | tested |
| Direct Mode at 44.1, 48, 88.2, 96, 192 and 384 kHz | tested |
| SBX and the EQ, What U Hear | tested |
| Optical out and its mirror | tested |
| The mic (Mic In / Line In jack as a microphone), Voice Clarity, Noise Reduction | tested |
| Mic Monitor | tested |
| Line Out Virtualization | the Front jack side tested; the headphone jack's muting not yet |
| PipeWire profile set | tested |
| Suspend / resume (the card starts up again in full; sound clean) | tested |
| Driver reload (`ae9-reload`) | tested |
| A second AE-5 Plus: playback in DSP mode, Direct Mode at all six rates, optical out | tested |
| The original AE-5 (subsystem `0x0051`) | **not tested** (its IDs assumed from the Plus's): owners, please send the start-up lines ([below](#an-original-ae-5-subsystem-0x0051)) |
| LEDs, the Line In mode, the front-panel header | **not done** |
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
  by Windows).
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
  volume: turn it down before switching it on. From Creative's Windows
  driver's code (its select with this option set); on the card the Front
  jack plays the virtualized mix (the headphone jack's muting not yet
  checked by ear).
- **Mic Monitor Playback Switch**: the card's DSP plays the Mic In jack on
  the output with no delay (the AE-9's monitor, the same DSP and message;
  Sound Blaster Command offers only Windows' "Listen to this device" on
  the AE-5). Heard on the card; Voice Clarity works right after it.
- **Headphone Profile**: the AE-9's profiles and upload, the same on the
  AE-5 (Windows' upload on the AE-5 is the AE-9's, byte for byte).
- SBX, the EQ and the speaker setup on the AE-9's controls ("Speaker
  Config" sends Windows' values: 2.0 is 1.0 with SBX on and 8.0 with SBX
  off, the other configs their own code, as Windows on the AE-5, AE-7 and
  AE-9; X-Bass is held off on the speakers
  when the speaker setup has a subwoofer, as Windows does); recording from
  the Mic In / Line In jack as a microphone ("Mic Gain" up to +20 dB, +30
  dB with the option `mic_boost_30=1`); What U Hear; CrystalVoice. These
  come from the AE-7's code.
- A clean stop at unload, reboot and power-off, as Windows' (the DAC muted,
  the switch chip and the GPIO pins off, the codec powered down; after 44.1
  / 88.2 kHz Direct Mode the S/PDIF transmitter back to its power-on
  state), and suspend / resume the AE-7's way (the whole start-up again on
  resume; tested).

## Not yet

- The LEDs (the RGB strip header and the on-card LEDs): they stay as the
  card left them. The kernel's own driver lights them.
- The front-panel header (front headphones and mic), the Line In mode of
  the Mic In / Line In jack.
- Plug detection beyond the read-only "Card ... Plugged" controls.

## PipeWire

The packages install the AE-5's own profile set
(`/usr/share/alsa-card-profile/mixer/profile-sets/creative-ae5.conf`) and
its udev rule (`89-ae5-pipewire.rules`), which acts only on an AE-5 this
driver runs. PipeWire then offers "Analog Stereo Duplex" (the default),
"Analog Surround 5.1 Output", the mic, What U Hear and Optical Out, with
the AE-7's and AE-9's names; without them only "stereo-fallback" (no
optical out, no What U Hear). From source: copy `config/creative-ae5.conf`
to that directory and `config/89-ae5-pipewire.rules` to
`/etc/udev/rules.d/`, then reboot. `ae9-ae5-enable --status` says whether
both are there.

A WirePlumber rule of your own that picks a profile set for the card (in
`~/.config/wireplumber/wireplumber.conf.d/`) wins over this one, and
PipeWire then offers stereo only. One such rule is ae5-surround, a 5.1
channel-order fix made for the kernel's own driver: this driver doesn't
need it, so take it out (`./ae5-surround.py --undo`) while this driver runs
the card. `ae9-ae5-enable --status` warns about such rules.

## Turning it on

```
sudo ae9-ae5-enable            # on, from the next boot
ae9-ae5-enable --status        # what is installed, which driver runs the card
sudo ae9-ae5-enable --disable  # off: the kernel's driver runs it again
```

Reboot after either. "On" installs `/etc/udev/rules.d/00-ae5-override.rules`
(it hands the AE-5 to this driver) and `/etc/modprobe.d/ae5-override.conf`
(the option `ae5=1`). The driver takes a card only by its AE-5 subsystem
IDs and then checks the card's own IDs again (its board ID and its codec's
subsystem ID) before it runs it: the Recon3D, Z and ZxR, which share the
AE-5's PCI device ID, are never taken for an AE-5.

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
(Restart, power supply left on) into Windows leaves Windows' DSP mode
sounding slow, gritty and off-pitch; Direct Mode is clean. This was seen
every time it was tried (two AE-5 Plus cards). Before starting Windows
after the kernel's driver, do one of these:

- shut down and switch the power supply off and on once (off for 30
  seconds), or
- boot Linux once with this driver running the card: it clears what the
  kernel's driver left (tested 2026-12-21). Then restart into Windows.

A plain Shut down with the power supply left on hasn't been tested.

## Reporting a problem

Please attach `ae9-full-dump` output and the kernel log
([issues](https://github.com/3xHelix/SbAe9-Drv/issues)).

### An original AE-5 (subsystem `0x0051`)

Every card tested so far is an AE-5 Plus. The original AE-5 should be the
same board (Creative's Windows driver treats both alike), but its own
board ID has never been seen: the driver assumes it from the Plus's. If
you have one (`lspci -nn -d 1102:0012 -v` shows subsystem `1102:0051`),
please send us its start-up lines, even when everything works:

```
sudo ae9-ae5-enable        # then shut down, power supply off 30 s, start
sudo dmesg | grep -iE "ae-5|bar2"
```

We need these values from them:

- **BAR2+0x4** and the **board revision**: the line starting
  `AE-5 (experimental): BAR2+0x4 0x0051....` (the board ID
  the driver checks; the Plus reads `0x01910002`);
- **BAR2+0x8**: on the same line;
- **codec 1's subsystem ID**: nothing is logged when it is the expected
  `0x11020051`; a line with "codec 1 subsystem" (a "run as an AE-5 (both
  are)" note, or a refusal) shows the value.

If the log instead says `AE-5: BAR2+0x4 reads 0x........, not an AE-5's
0x0051xxxx or 0x0191xxxx: leaving the card alone`, your card isn't broken:
the driver found a board ID it doesn't know yet and, to be safe, stopped
before writing anything to the card. Meanwhile `sudo ae9-ae5-enable
--disable` and a reboot give the card back to the kernel's own driver.
**That line is what we need: please send it to us** (an issue), and we'll
add your card's ID.
