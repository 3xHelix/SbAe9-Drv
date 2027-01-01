# Creative Sound Blaster AE-9, AE-7 and AE-5 — Linux driver

An out-of-tree Linux kernel driver for Creative's CA0132-based PCIe cards:
the **Sound Blaster AE-9** (with its ACM head unit), the **Sound Blaster
AE-7** and the **Sound BlasterX AE-5 / AE-5 Plus**. The kernel's own driver
doesn't run the AE-9 at all; this one does, by sending the card what
Creative's Windows driver sends it, step by step.

**Latest: v0.15.4** (2027-01-01) · [Changelog](CHANGELOG.md) ·
[Releases](https://github.com/3xHelix/SbAe9-Drv/releases) · works with
[SbAe9-SBC](https://github.com/3xHelix/SbAe9-SBC) v0.33.0 and
[SbAe9-AudioMon](https://github.com/3xHelix/SbAe9-AudioMon) v0.5.9

New in v0.15.4: `ae-ae5-enable` and `ae-ae7-enable` bring the initramfs up
to date when they turn a card's support on or off (turning the AE-5 off
could leave it with no driver at all on Fedora, openSUSE or RHEL). The
driver itself is 0.15.3's. New in v0.15.3: effects and EQ settings come
back after a restart on every card; the AE-5's on-card LED controls are
there by default; small fixes for the AE-5's Mic Gain, the AE-7/AE-5
start-up, `ae-reload` and `ae-full-dump`.

## Supported cards

| Card | PCI ID (subsystem) | Status | Turn it on |
|---|---|---|---|
| **Sound Blaster AE-9** | `1102:0010` (`0071`) | Full support, the main card | Nothing to do |
| **Sound Blaster AE-7** | `1102:0010` (`0081`) | Experimental, opt-in | `sudo ae-ae7-enable`, then reboot |
| **Sound BlasterX AE-5 Plus** | `1102:0012` (`0191`) | Experimental, opt-in | `sudo ae-ae5-enable`, then reboot |
| Sound BlasterX AE-5 (original) | `1102:0012` (`0051`) | Should work, untested | `sudo ae-ae5-enable`, then reboot |

- Both versions of each card work: with a Tundra Tsi381 (`10e3:8111`) or an
  ASMedia (`1b21:1080`) PCIe-to-PCI bridge. The driver detects the ASMedia
  bridge and turns its workarounds on by itself.
- The Recon3D, Z and ZxR share the AE-5's PCI ID and are never touched.
- One Creative card per PC is the supported setup.
- Tested on Fedora (kernel 7.3) and, through the packages, on Ubuntu 24.04
  to 26.10, Debian 13, openSUSE and AlmaLinux 10 (kernels 6.8 to 7.4).

Which bridge does my card have?

```sh
lspci -nn -s $(basename $(dirname $(readlink -f /sys/bus/pci/devices/$(lspci -D -d 1102:0010 | cut -d' ' -f1))))
```

## What works

**On every card:** playback in DSP mode (stereo and 5.1) and Direct Mode
straight to the DAC (44.1 to 384 kHz), SBX (Surround, Dialog Plus, Smart
Volume, Crystalizer, Bass), the EQ with its presets, speaker setup, headphone profiles (Sound Blaster Command's 32 plus your own), the
mic with Voice Clarity and Noise Reduction, Mic Monitor, What U Hear,
optical out (with an optional mirror of the mix), jack detection, its own
PipeWire profile set, suspend/resume and driver reloads.

**AE-9 extras:** Scout Mode, the head unit (display, volume knob, mute, speakers ↔
headphones switch, SBX button, knob light, 48 V phantom power, plug
detection), the XLR/TRS and 3.5 mm mic input, the head unit's rear RCA
input, optical in, Voice Morphing, Dolby Digital / DTS passthrough, and
**native DSD64** on by default: `.dsf`/`.dff` files go bit for bit to the
DAC's DSD decoder through MPD (`hw:AE9,0`, `dop "no"`), with no conversion
([how-to](docs/USING.md#native-dsd64)).

**AE-7:** Scout Mode, Line-In mode, native DSD64 (opt-in: `ae7_dsd=1` or SbAe9-SBC's
switch). Details: **[docs/AE7.md](docs/AE7.md)**.

**AE-5 / AE-5 Plus:** Line-In and Front Microphone, the front-panel
header's headphones, and the on-card LEDs (controls by default since
0.15.3; the LEDs keep their colour until you set one). Not done:
the RGB strip header. Details: **[docs/AE5.md](docs/AE5.md)**.

## Install

Three steps: **1.** the package for your distribution, **2.** the
[firmware](#2-firmware), **3.** power the PC fully off and on (PSU switch or
unplug for 15-30 s; a reboot isn't enough for the first start). On an AE-7
or AE-5, also [turn its support on](#ae-7-and-ae-5-turning-them-on).

### 1. The package

**Fedora** (COPR, recommended):

```sh
sudo dnf copr enable 3xhelix/SbAe9-Drv
sudo dnf install creative-ae9
```

akmods builds the module for each new kernel (the first build takes about a
minute). Fedora Atomic (Silverblue, Kinoite, ...):

```sh
sudo curl -o /etc/yum.repos.d/SbAe9-Drv.repo https://copr.fedorainfracloud.org/coprs/3xhelix/SbAe9-Drv/repo/fedora-$(rpm -E %fedora)/3xhelix-SbAe9-Drv-fedora-$(rpm -E %fedora).repo
rpm-ostree install creative-ae9
```

Then reboot into the new deployment, install the firmware, and reboot once
more. With Secure Boot, enroll akmods' key once:
`sudo mokutil --import /etc/pki/akmods/certs/public_key.der`, reboot, and
confirm in the blue MOK screen.

**Ubuntu, Linux Mint, Pop!_OS** (PPA; Ubuntu 24.04, 26.04, 26.10 and
desktops built on them):

```sh
sudo add-apt-repository ppa:3xhelix/sbae9
sudo apt install creative-ae9-dkms innoextract
```

Ubuntu asks you to set up Secure Boot signing during the install.

**Debian:** download `creative-ae9-dkms_<version>-1_all.deb` from the
[latest release](https://github.com/3xHelix/SbAe9-Drv/releases), then:

```sh
sudo apt install ./creative-ae9-dkms_*_all.deb innoextract
```

With Secure Boot: `sudo mokutil --import /var/lib/dkms/mok.pub` once, then
reboot.

**openSUSE Tumbleweed** (for Leap 16, write `opensuse-leap-16.0` in both
places of the URL):

```sh
sudo zypper addrepo https://copr.fedorainfracloud.org/coprs/3xhelix/SbAe9-Drv/repo/opensuse-tumbleweed/3xhelix-SbAe9-Drv-opensuse-tumbleweed.repo
sudo zypper --gpg-auto-import-keys install kernel-default-devel innoextract creative-ae9-dkms
```

**RHEL / AlmaLinux / Rocky 10:**

```sh
sudo dnf install epel-release dnf-plugins-core
sudo dnf copr enable 3xhelix/SbAe9-Drv
sudo dnf install kernel-devel innoextract creative-ae9-dkms
```

**Arch and other distributions, or from source:** DKMS and a few config
files, see **[docs/INSTALL-FROM-SOURCE.md](docs/INSTALL-FROM-SOURCE.md)**.
Use one install method per machine.

To remove: `sudo dnf remove creative-ae9 akmod-creative-ae9` (Fedora),
`sudo apt remove creative-ae9-dkms` (Ubuntu, Debian), or your package
manager's equivalent.

### 2. Firmware

The DSP firmware is Creative's, so it isn't included. `ae-get-firmware`
takes it from Creative's own AE-9 installer, **Sound Blaster Command +
driver** (`AECMDMasterInstaller_3.4.92.00.exe`, from Creative's AE-9
support page). The installer is only unpacked, never run (it needs
`innoextract`). All three cards use the same files.

```sh
sudo ae-get-firmware ~/Downloads/AECMDMasterInstaller_3.4.92.00.exe
```

It checks the files (SHA-256 `90ba1de2…` and `ecc0740b…`) and installs the
32 headphone profiles too. `ae-get-firmware --check` shows what's
installed. It also takes an unpacked installer folder or `CtxHda.sys` from
a Windows install. (The `ctefx-desktop.bin` in linux-firmware is a
different image, for the kernel's own driver.)

### 3. Power off, power on

Shut down, switch the PSU off (or unplug) for 15-30 seconds, then start.
The card's first start after an install needs a cold start.

## AE-7 and AE-5: turning them on

The driver leaves an AE-7 or AE-5 alone until you turn its support on:

```sh
sudo ae-ae7-enable      # or: sudo ae-ae5-enable
                        # then reboot
```

- `--status` shows which driver runs the card and why; `--disable` turns
  it off again.
- Without the firmware, the support waits: the card stays with the kernel's
  own driver until you install it (an ASMedia AE-7 gets no driver, see the
  next point).
- **AE-7 with an ASMedia bridge:** the kernel's own driver has hung the PC
  at boot on every such card reported (most AE-7s from 2022 on). Turning the
  AE-7 support off therefore leaves such a card with no driver ("parked")
  instead of handing it back. How to check yours and boot a PC that hangs:
  [docs/AE7.md](docs/AE7.md#the-asmedia-bridge-and-the-kernels-driver).
- **AE-5 and Windows:** after the kernel's driver, a warm restart into
  Windows can leave its DSP mode gritty on some systems; shut down instead
  ([docs/AE5.md](docs/AE5.md#restarting-into-windows)).

AE-7 and AE-5 reports are very welcome.

## Using it

The card starts in **Direct Mode** on **speakers**, playing straight to the
DAC at your music's rate.

| To... | Do this |
|---|---|
| Change the volume, mute | The desktop volume (on the AE-9 also the head unit's knob) |
| Switch speakers ↔ headphones | The "Head Unit Output" control or SbAe9-SBC (AE-9: hold the knob 1.5-3 s) |
| Use SBX, the EQ, speaker setup, headphone profiles | Turn **Direct Mode** off (a 48 or 96 kHz stream), then SBX on (SbAe9-SBC, or the AE-9's SBX button) |
| Use 5.1 | "Analog Surround 5.1 Output" in the desktop's sound settings |
| Pick a sample rate | SbAe9-SBC's rate picker, or `pw-metadata -n settings 0 clock.force-rate 96000` |
| Record | The card's inputs in PipeWire (mic, What U Hear; AE-9: rear RCA, optical in) |

Every control is also in `alsamixer` (`-c AE9`, `-c AE7` or `-c AE5`). All
features in detail: **[docs/USING.md](docs/USING.md)**.

## Apps

- **[SbAe9-SBC](https://github.com/3xHelix/SbAe9-SBC)**: a Sound Blaster
  Command-style control panel (SBX, EQ, Scout Mode, Direct Mode, outputs,
  recording, mixer) for all three cards.
- **[SbAe9-AudioMon](https://github.com/3xHelix/SbAe9-AudioMon)**: level
  meters for every AE-9 input and output, with a debug log.

Driver v0.15.4 pairs with SbAe9-SBC v0.33.0 and SbAe9-AudioMon v0.5.9. Older
app versions still work, with fewer controls; the AE-5 needs SbAe9-SBC
v0.31.0 or later. Earlier pairings are in the [changelog](CHANGELOG.md).

## If something goes wrong

- **Reload the driver:** `ae-reload` stops what holds the card, reloads the
  driver and starts everything again.
- **The card is dark, or didn't start:** power off fully (PSU off for
  15-30 s). A warm reboot isn't enough.
- **Report it:** `ae-full-dump --report` saves a read-only report (in
  `~/ae-dumps/`, named by the card: `ae9-report-...`, `ae7-report-...`,
  `ae5-report-...`) and a `.tar.gz` to attach to an
  [issue](https://github.com/3xHelix/SbAe9-Drv/issues). It can run while
  audio plays.

Known issues and more help: **[docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md)**.

## More docs

- [docs/USING.md](docs/USING.md): every feature and control.
- [docs/AE7.md](docs/AE7.md): the Sound Blaster AE-7.
- [docs/AE5.md](docs/AE5.md): the Sound BlasterX AE-5 / AE-5 Plus.
- [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md): fixes, reporting, known issues.
- [docs/INSTALL-FROM-SOURCE.md](docs/INSTALL-FROM-SOURCE.md): DKMS/source install, manual firmware.
- [docs/OPTIONS.md](docs/OPTIONS.md): module options.
- [docs/DEVELOPING.md](docs/DEVELOPING.md): source layout and where the driver comes from.
- [CHANGELOG.md](CHANGELOG.md): every release.

## Credits

This driver stands on other people's work:

- **The Linux kernel's CA0132 driver** (`sound/pci/hda/patch_ca0132.c`,
  Copyright (c) 2011 Creative Technology Ltd., based on `patch_ca0110.c`,
  Copyright (c) 2008 Takashi Iwai): the DSP firmware download (ChipIO,
  DSPIO, SCP), the AE-5/AE-7 init tables, the audio router and the effect
  defaults are adapted from it.
- **[verzic/sb-ae9](https://github.com/verzic/sb-ae9)**: the first
  out-of-tree AE-9 driver, which showed the card could work on Linux.
- **[DarkNikGr/sb-ae9](https://github.com/DarkNikGr/sb-ae9)**: optical
  S/PDIF routing, the stream 0x05 setup, the notes on the head unit's serial
  link, the DAC filters, and the ASMedia bridge's register-write lockup (the
  key to the ASMedia fix).
- **[s3boun3t](https://github.com/s3boun3t)**
  ([linux-ae9](https://github.com/s3boun3t/linux-ae9), formerly
  [ae9_build](https://github.com/s3boun3t/ae9_build)): the AE-9 MMIO init
  sequence and the head unit (ACM) init, adapted here; fixes and suggestions
  adopted into this driver, the routing questions behind the +30 dB option,
  side-by-side comparisons and the PipeWire 1.6.8 find. And the AE-7
  support: his early AE-7 work in his fork, the Windows captures of his
  AE-7, and the testing of every AE-7 test kit on his card. Without him
  there'd be no AE-7 support.
- **Creative's own CA0132 Linux build** ("0.73_kernel18", GPL), shared with
  the project: the AE-9 output, mic and speaker setup sequences.
- **Kaiba**: tested the ASMedia-bridge AE-9, round after round, until it
  played.
- **arkhodakov**: the head unit's start-up race (PR #3) and the source
  install's early load.
- **[mstreurman](https://github.com/mstreurman)**: testing and reports on a
  Tsi381-bridge AE-7 (the first native DSD64 on an AE-7), a headphone
  profile measured with an ear cup against a microphone, and the finding
  that the DSP keeps 513 headphone-profile coefficients per ear (with the
  read-backs, the measurements and the 513 + 513 file format behind the
  1026-word upload).
- **HandsomeHans**: help decoding the boot tables, and the report behind the
  source install's command-line tools.
- **[craciunoiuc](https://github.com/craciunoiuc)**
  ([sound-blaster-ae7-linux](https://github.com/craciunoiuc/sound-blaster-ae7-linux)):
  the shutdown interrupt storm, found and diagnosed on his AE-7 with the fix
  this driver's is built on, the source install's firmware extractors, and
  the softdep that switches the hand-over's fallback off.
- **guberis**: the AE-5 Plus support: Windows captures of their card, the
  tests of this project's kernel fixes for the AE-5 (now in Linux 7.5), and
  the AE-5 test kits.

Everything Windows-side (timings, verb order, the head unit protocol) comes
from our own VFIO captures of Creative's Windows driver; none of its code is
included. Each source file names what it adapted, with the original
copyright notices. More in [docs/DEVELOPING.md](docs/DEVELOPING.md).

## License

GPL-2.0-or-later: the GNU GPL version 2, or (at your option) any later
version. Full text: [COPYING](COPYING). `ca0132_regs.h` comes from the
kernel's CA0132 driver unchanged; code adapted from it and from the projects
under Credits keeps their copyright notices. The DSP firmware is Creative's
and is not part of this repository: `ae-get-firmware` takes it from your own
copy of Creative's installer.

## Disclaimer

Experimental, built from Windows captures and card tests. Use at your own
risk. Not affiliated with Creative.
