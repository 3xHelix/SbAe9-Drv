#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 3xHelix
# Build creative-ae9-dkms_<version>_all.deb (Debian, Ubuntu, Mint, Pop!_OS ...):
# the driver source for DKMS plus the boot setup, PipeWire profiles and tools,
# laid out like the Fedora and Arch packages. No firmware: ae-get-firmware
# installs it from Creative's installer after the package.
#
#   packaging/deb/build-deb.sh [source dir or SbAe9-Drv-<ver>.tar.gz] [out dir]
#
# Needs dpkg-deb (Debian/Ubuntu, or a debian container). Default source: this
# repo; default out dir: the current directory.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
SRC=${1:-$HERE/../..}
OUT=$(mkdir -p "${2:-.}" && cd "${2:-.}" && pwd)
command -v dpkg-deb >/dev/null || { echo "needs dpkg-deb" >&2; exit 1; }

T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
if [ -f "$SRC" ]; then
	tar xzf "$SRC" -C "$T"
	SRC=$(echo "$T"/SbAe9-Drv-*)
fi
SRC=$(cd "$SRC" && pwd)
VER=$(sed -n 's/^#define CREATIVE_AE9_DRV_VERSION[[:space:]]*"\(.*\)"/\1/p' "$SRC/creative_ae9.h")
[ -n "$VER" ] || { echo "no version in $SRC/creative_ae9.h" >&2; exit 1; }
# the package's version: a development build's "0.15.0-dev" as "0.15.0~dev"
# (dpkg sorts it before the release's 0.15.0; a "-" would be a revision
# and sort after it); DKMS keeps the module's own string
DEBVER=${VER//-/\~}
MOD=snd-hda-codec-creative-ae9
PKG=creative-ae9-dkms
R=$T/root

# module source for DKMS, its version filled in
D=$R/usr/src/$MOD-$VER
install -d "$D"
install -m 644 "$SRC"/Makefile "$SRC"/creative_ae[79]*.c "$SRC"/creative_ae[79]*.h "$SRC"/ca0132_regs.h "$D/"
sed "s/^PACKAGE_VERSION=.*/PACKAGE_VERSION=\"$VER\"/" "$SRC/dkms.conf" > "$D/dkms.conf"

# boot setup: hand the card to this driver instead of snd_hda_intel; keep it
# out of a dracut initramfs (initramfs-tools adds no sound modules anyway)
install -Dm644 "$SRC/config/00-ae9-override.rules" "$R/usr/lib/udev/rules.d/00-ae9-override.rules"
install -Dm644 "$SRC/config/ae9-override.conf" "$R/usr/lib/modprobe.d/ae9-override.conf"
install -Dm644 "$SRC/config/ae9-omit.conf" "$R/usr/lib/dracut/dracut.conf.d/ae9-omit.conf"
install -Dm644 "$SRC/config/ae9-modules-load.conf" "$R/usr/lib/modules-load.d/creative-ae9.conf"
# PipeWire profile set (stereo duplex + 5.1)
install -Dm644 "$SRC/config/89-ae9-pipewire.rules" "$R/usr/lib/udev/rules.d/89-ae9-pipewire.rules"
install -Dm644 "$SRC/config/creative-ae9.conf" "$R/usr/share/alsa-card-profile/mixer/profile-sets/creative-ae9.conf"
# the Sound Blaster AE-7 (experimental): its profile set, active for an AE-7
# this driver runs; the opt-in pair inactive until ae-ae7-enable
install -Dm644 "$SRC/config/89-ae7-pipewire.rules" "$R/usr/lib/udev/rules.d/89-ae7-pipewire.rules"
install -Dm644 "$SRC/config/creative-ae7.conf" "$R/usr/share/alsa-card-profile/mixer/profile-sets/creative-ae7.conf"
# the Sound BlasterX AE-5 / AE-5 Plus (experimental, 0.15): its profile set,
# active for an AE-5 this driver runs
install -Dm644 "$SRC/config/89-ae5-pipewire.rules" "$R/usr/lib/udev/rules.d/89-ae5-pipewire.rules"
install -Dm644 "$SRC/config/creative-ae5.conf" "$R/usr/share/alsa-card-profile/mixer/profile-sets/creative-ae5.conf"
install -Dm644 "$SRC/config/ae7/00-ae7-override.rules" "$R/usr/share/creative-ae9/ae7/00-ae7-override.rules"
install -Dm644 "$SRC/config/ae7/ae7-override.conf" "$R/usr/share/creative-ae9/ae7/ae7-override.conf"
# the AE-5's opt-in pair (experimental, 0.15), inactive until ae-ae5-enable
install -Dm644 "$SRC/config/ae5/00-ae5-override.rules" "$R/usr/share/creative-ae9/ae5/00-ae5-override.rules"
install -Dm644 "$SRC/config/ae5/ae5-override.conf" "$R/usr/share/creative-ae9/ae5/ae5-override.conf"
install -Dm644 "$SRC/config/50-ae9-safe-volume.conf" "$R/usr/share/wireplumber/wireplumber.conf.d/50-ae9-safe-volume.conf"
install -Dm644 "$SRC/config/52-ae9-acp-probe.conf" "$R/usr/share/wireplumber/wireplumber.conf.d/52-ae9-acp-probe.conf"
# WirePlumber 0.4 (Ubuntu 24.04, Debian 12) reads Lua, not the .conf; 0.5
# warns about a .lua: the postinst links it into main.lua.d for 0.4 only
install -Dm644 "$SRC/config/51-ae9-safe-volume.lua" "$R/usr/share/creative-ae9/wireplumber-0.4/51-ae9-safe-volume.lua"
# tools
install -Dm755 "$SRC/scripts/ae-get-firmware.sh" "$R/usr/bin/ae-get-firmware"
install -Dm755 "$SRC/scripts/ae-full-dump.sh" "$R/usr/bin/ae-full-dump"
install -Dm755 "$SRC/scripts/ae9-dsp-snapshot.sh" "$R/usr/bin/ae9-dsp-snapshot"
install -Dm755 "$SRC/scripts/ae9-read-stress.sh" "$R/usr/bin/ae9-read-stress"
install -Dm755 "$SRC/scripts/ae-optical-passthrough" "$R/usr/bin/ae-optical-passthrough"
install -Dm755 "$SRC/scripts/ae-reload.sh" "$R/usr/bin/ae-reload"
install -Dm755 "$SRC/scripts/ae-hp-profile" "$R/usr/bin/ae-hp-profile"
install -Dm755 "$SRC/scripts/ae-ae7-enable" "$R/usr/bin/ae-ae7-enable"
install -Dm755 "$SRC/scripts/ae-ae5-enable" "$R/usr/bin/ae-ae5-enable"
# the old ae9-* names (before 0.15.1) as links, until 0.16.0 at the earliest
for n in get-firmware full-dump optical-passthrough reload hp-profile ae7-enable ae5-enable; do
	ln -s "ae-$n" "$R/usr/bin/ae9-$n"
done
install -d "$R/usr/share/creative-ae9/examples"
install -m 644 "$SRC"/extract_firmware.py "$SRC"/extract_overlay.py "$SRC"/extract_hpeq.py "$R/usr/share/creative-ae9/"
for f in ae9-options.conf 60-ae9-headroom.conf 61-ae9-names.conf ae9-optical-in.conf ae9-what-u-hear.conf ae9-rear-rca-in.conf ae9-clean-mic.conf; do
	install -m 644 "$SRC/config/$f" "$R/usr/share/creative-ae9/examples/"
done
install -d "$R/usr/share/doc/$PKG"
install -m 644 "$SRC/README.md" "$R/usr/share/doc/$PKG/"
cp -r "$SRC/docs" "$R/usr/share/doc/$PKG/"
install -m 644 "$SRC/CHANGELOG.md" "$R/usr/share/doc/$PKG/changelog"
gzip -9n "$R/usr/share/doc/$PKG/changelog"
# Debian's own changelog for the package (one entry per build)
{
	echo "$PKG ($DEBVER-1) unstable; urgency=medium"
	echo
	echo "  * Driver $VER; upstream changes in changelog.gz."
	case $VER in
	0.13.0) echo "  * Sound Blaster AE-7 support (experimental, opt-in: ae9-ae7-enable)." ;;
	0.15.0) echo "  * Sound BlasterX AE-5 / AE-5 Plus support (experimental, opt-in: ae9-ae5-enable)." ;;
	esac
	echo
	echo " -- 3xHelix <86426476+3xHelix@users.noreply.github.com>  $(LC_ALL=C date -R)"
} | gzip -9n > "$R/usr/share/doc/$PKG/changelog.Debian.gz"
cat > "$R/usr/share/doc/$PKG/copyright" <<EOF
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: SbAe9-Drv
Source: https://github.com/3xHelix/SbAe9-Drv

Files: *
Copyright: 2026 3xHelix
 Parts adapted from the Linux kernel's sound/pci/hda/patch_ca0132.c,
 Copyright (c) 2011 Creative Technology Ltd.
License: GPL-2.0-or-later
 On Debian systems the full text is in /usr/share/common-licenses/GPL-2.

Comment: The DSP firmware and the headphone profiles are Creative's and are
 not part of this package; ae-get-firmware extracts them from Creative's
 installer on the user's machine.
EOF

# control and maintainer scripts
install -d "$R/DEBIAN"
SIZE=$(du -sk --exclude=DEBIAN "$R" | cut -f1)
cat > "$R/DEBIAN/control" <<EOF
Package: $PKG
Version: $DEBVER-1
Architecture: all
Maintainer: 3xHelix <86426476+3xHelix@users.noreply.github.com>
Installed-Size: $SIZE
Depends: dkms, python3, udev
Recommends: innoextract, linux-headers-amd64 | linux-headers-generic | linux-headers
Section: kernel
Priority: optional
Homepage: https://github.com/3xHelix/SbAe9-Drv
Description: Creative Sound Blaster AE-9 driver (DKMS)
 Out-of-tree Linux driver for the Creative Sound Blaster AE-9: playback up
 to 384 kHz, 5.1, SBX/DSP effects and EQ, speaker setup, headphone profiles,
 recording, optical in and out, What U Hear and the ACM head unit. Both card
 versions (IDT and ASMedia bridge). Sound Blaster AE-7 support
 (experimental, opt-in: ae-ae7-enable) and Sound BlasterX AE-5 / AE-5 Plus
 support (experimental, opt-in: ae-ae5-enable).
 .
 DKMS builds the module for every installed kernel with headers. The DSP
 firmware is Creative's and not included: run ae-get-firmware with
 Creative's AE-9 installer after installing, then power the PC fully off.
EOF
cat > "$R/DEBIAN/postinst" <<EOF
#!/bin/sh
set -e
wp04_link() {
	# WirePlumber 0.4 (Ubuntu 24.04, Mint 22, Debian 12) reads Lua, not the
	# .conf; 0.5 reads the .conf and warns "Old configuration file
	# detected" for a .lua in main.lua.d: link the .lua there only for 0.4
	# (again at every WirePlumber upgrade: the trigger)
	L=/usr/share/wireplumber/main.lua.d/51-ae9-safe-volume.lua
	S=/usr/share/creative-ae9/wireplumber-0.4/51-ae9-safe-volume.lua
	v=\$(dpkg-query -W -f='\${Version}' wireplumber 2>/dev/null || true)
	if [ -n "\$v" ] && dpkg --compare-versions "\$v" lt 0.5~; then
		[ -e "\$L" ] || { mkdir -p /usr/share/wireplumber/main.lua.d; ln -s "\$S" "\$L"; }
	elif [ -L "\$L" ] && [ "\$(readlink "\$L")" = "\$S" ]; then
		rm -f "\$L"
	fi
}
if [ "\$1" = triggered ]; then
	wp04_link
	exit 0
fi
if [ "\$1" = configure ]; then
	wp04_link
	dkms add -m $MOD -v $VER >/dev/null 2>&1 || true
	# build for every installed kernel that has headers
	for k in /lib/modules/*; do
		k=\${k##*/}
		[ -e /lib/modules/\$k/build ] || continue
		dkms install -m $MOD -v $VER -k "\$k" || echo "$PKG: DKMS build for \$k failed (see above)" >&2
	done
	udevadm control --reload >/dev/null 2>&1 || true
	# 0.15.2: DSP firmware left in its old location (before 0.10.1) copied
	# into creative-ae9/, where the hand-over files look; both cards' opt-in
	# files in /etc that are byte for byte an earlier release's replaced by
	# this version's (one install line runs for every card); the choice records:
	# the AE-7's and AE-5's state from before, as the files in /etc show it,
	# when nothing is recorded yet
	/usr/bin/ae-ae7-enable --migrate || true
	/usr/bin/ae-ae5-enable --migrate || true
	if ! ae-get-firmware --check >/dev/null 2>&1; then
		cat <<'MSG'
creative-ae9: the DSP firmware isn't included (it's Creative's). Install it, and
the headphone profiles, from Creative's AE-9 installer (needs innoextract):
  sudo ae-get-firmware AECMDMasterInstaller_3.4.92.00.exe
(or point it at CtxHda.sys), then power the PC fully off (PSU off) and on.
MSG
	fi
fi
exit 0
EOF
cat > "$R/DEBIAN/prerm" <<EOF
#!/bin/sh
set -e
case "\$1" in
remove|upgrade|deconfigure)
	dkms remove -m $MOD -v $VER --all >/dev/null 2>&1 || true ;;
esac
# removal (also "remove in-favour", a switch to another package), not
# upgrade: the AE-7's and the AE-5's support turned off if it is on (the
# scripts decide, 0.15.2): an AE-7 not behind a Tsi381 bridge (ASMedia: the
# in-tree driver hangs it), or one not visible right now, is parked; a
# Tsi381 one and an AE-5 go back to the in-tree driver; recorded in
# /etc/creative-ae9/ as done by the removal. The /etc files are the
# scripts', not the package's: the park files and the records stay after
# removal and purge.
if [ "\$1" = remove ]; then
	/usr/bin/ae-ae7-enable --on-remove || true
	/usr/bin/ae-ae5-enable --on-remove || true
fi
exit 0
EOF
cat > "$R/DEBIAN/postrm" <<'EOF'
#!/bin/sh
set -e
case "$1" in
remove|purge)
	L=/usr/share/wireplumber/main.lua.d/51-ae9-safe-volume.lua
	if [ -L "$L" ] && [ "$(readlink "$L")" = /usr/share/creative-ae9/wireplumber-0.4/51-ae9-safe-volume.lua ]; then
		rm -f "$L"
		rmdir /usr/share/wireplumber/main.lua.d 2>/dev/null || true
	fi ;;
esac
udevadm control --reload >/dev/null 2>&1 || true
exit 0
EOF
# WirePlumber upgraded (0.4 -> 0.5): the postinst drops the .lua link
echo "interest-noawait /usr/share/wireplumber" > "$R/DEBIAN/triggers"
chmod 755 "$R/DEBIAN/postinst" "$R/DEBIAN/prerm" "$R/DEBIAN/postrm"

dpkg-deb --root-owner-group -Zxz --build "$R" "$OUT/${PKG}_${DEBVER}-1_all.deb" >/dev/null
echo "$OUT/${PKG}_${DEBVER}-1_all.deb"
