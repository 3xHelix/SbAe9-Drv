#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 3xHelix
# Install the AE-9 driver as a DKMS module, so every new kernel gets it
# rebuilt automatically (Fedora's kernel-install hook runs dkms autoinstall;
# the matching kernel-devel package must be installed, as dnf does).
#
#   sudo scripts/dkms-install.sh            install this source tree's version
#                                            for every installed kernel with
#                                            headers (always incl. the running
#                                            one), or only the kernels given
#   sudo scripts/dkms-install.sh --remove   take the driver out of DKMS
#   scripts/dkms-install.sh --check         show how the driver is installed
#                                            and every copy of it (no changes)
#
# One install method per machine (by hand, DKMS, or a packaged akmod/kmod):
# each puts its own copy under /lib/modules and with two it's unclear which
# one loads. So older DKMS versions are removed, a hand-copied module in
# /lib/modules/<kernel>/extra/ is deleted first, the script refuses to run
# next to a packaged build, and it warns if any other copy is left.
set -euo pipefail

NAME=snd-hda-codec-creative-ae9
SRC=$(cd "$(dirname "$0")/.." && pwd)

# every copy of the module for a kernel, wherever it came from
copies() { find "/lib/modules/$1" -name "$NAME.ko*" 2>/dev/null | sort; }
# packaged builds, if any: the COPR akmod/kmod RPMs (akmod-creative-ae9,
# kmod-creative-ae9-<kernel>) and the DKMS packages (creative-ae9-dkms: RPM,
# .deb/PPA, AUR). Until 0.12.7 this asked rpm for "akmod-$NAME*", which no
# package is called, so it never refused.
packaged() {
	{
		command -v rpm >/dev/null &&
			rpm -qa 'akmod-creative-ae9*' 'kmod-creative-ae9*' 'creative-ae9-dkms*'
		command -v dpkg-query >/dev/null &&
			dpkg-query -W -f='${db:Status-Abbrev} ${Package}\n' creative-ae9-dkms 2>/dev/null |
			awk '$1 ~ /^ii/ {print $2}'
		command -v pacman >/dev/null && pacman -Q creative-ae9-dkms 2>/dev/null
	} 2>/dev/null | grep . || true
}

if [ "${1:-}" = "--check" ]; then
	k=$(uname -r)
	echo "kernel $k:"
	echo "  DKMS:     $( (command -v dkms >/dev/null && dkms status -m "$NAME" 2>/dev/null) | grep . || echo none)"
	echo "  packages: $(packaged | tr '\n' ' ' | grep . || echo none)"
	echo "  copies:"
	copies "$k" | sed 's/^/    /' | grep . || echo "    none (the driver isn't installed for this kernel)"
	echo "  modprobe loads: $(modinfo -k "$k" -n "$NAME" 2>/dev/null || echo nothing)"
	ml=$(ls /etc/modules-load.d/creative-ae9.conf /usr/lib/modules-load.d/creative-ae9.conf 2>/dev/null | tr '\n' ' ' || true)
	[ -n "$ml" ] || ml="none (udev only: the DSP's first start can fail on cold boots)"
	echo "  early load at boot: $ml"
	[ "$(copies "$k" | wc -l)" -le 1 ] || echo "  WARNING: more than one copy; keep one install method and remove the others" >&2
	exit 0
fi

[ "$(id -u)" = 0 ] || exec sudo "$0" "$@"
command -v dkms >/dev/null || { echo "dkms isn't installed (sudo dnf install dkms)" >&2; exit 1; }
if [ "${1:-}" != "--remove" ] && [ -n "$(packaged)" ]; then
	echo "ERROR: a packaged build of the driver is installed:" >&2
	packaged | sed 's/^/  /' >&2
	echo "Use one install method: remove the package first (sudo dnf remove ...), or keep it and skip DKMS." >&2
	exit 1
fi

# The command-line tools the packages put in /usr/bin (SbAe9-SBC looks for
# ae-hp-profile on the PATH); a source install puts them in /usr/local/bin.
TOOLS=(ae-get-firmware.sh ae-full-dump.sh ae9-dsp-snapshot.sh ae9-read-stress.sh
       ae-optical-passthrough ae-hp-profile ae-reload.sh ae-ae7-enable ae-ae5-enable)
BIN=/usr/local/bin
# their names before 0.15.1, kept as links to the new ones until 0.16.0 at the earliest
# (ae9-dsp-snapshot and ae9-read-stress are for the AE-9 alone and keep it)
OLDNAMES=(get-firmware full-dump optical-passthrough reload hp-profile ae7-enable ae5-enable)
# the Sound Blaster AE-7's opt-in pair (experimental), where ae-ae7-enable
# in /usr/local/bin finds it (the packages: /usr/share/creative-ae9/ae7)
AE7SHARE=/usr/local/share/creative-ae9/ae7
# and the AE-5's (experimental, 0.15), for ae-ae5-enable
AE5SHARE=/usr/local/share/creative-ae9/ae5
# the firmware extractors, where ae-get-firmware in /usr/local/bin finds them
EXTRACTORS=(extract_firmware.py extract_overlay.py extract_hpeq.py)
SHARE=/usr/local/share/creative-ae9
tools_install() {
	local t
	for t in "${TOOLS[@]}"; do install -Dm755 "$SRC/scripts/$t" "$BIN/${t%.sh}"; done
	for t in "${OLDNAMES[@]}"; do ln -sfn "ae-$t" "$BIN/ae9-$t"; done
	for t in "${EXTRACTORS[@]}"; do install -Dm644 "$SRC/$t" "$SHARE/$t"; done
	install -Dm644 "$SRC/config/ae7/00-ae7-override.rules" "$AE7SHARE/00-ae7-override.rules"
	install -Dm644 "$SRC/config/ae7/ae7-override.conf" "$AE7SHARE/ae7-override.conf"
	install -Dm644 "$SRC/config/ae5/00-ae5-override.rules" "$AE5SHARE/00-ae5-override.rules"
	install -Dm644 "$SRC/config/ae5/ae5-override.conf" "$AE5SHARE/ae5-override.conf"
}
tools_remove() {
	local t
	for t in "${TOOLS[@]}"; do rm -f "$BIN/${t%.sh}"; done
	for t in "${OLDNAMES[@]}"; do rm -f "$BIN/ae9-$t"; done
	for t in "${EXTRACTORS[@]}"; do rm -f "$SHARE/$t"; done
	rm -f /usr/local/share/creative-ae9/ae7/00-ae7-override.rules /usr/local/share/creative-ae9/ae7/ae7-override.conf
	rm -f /usr/local/share/creative-ae9/ae5/00-ae5-override.rules /usr/local/share/creative-ae9/ae5/ae5-override.conf
	rmdir /usr/local/share/creative-ae9/ae7 /usr/local/share/creative-ae9/ae5 /usr/local/share/creative-ae9 2>/dev/null || true
}

# Early load at boot (systemd-modules-load), as every package does from
# /usr/lib/modules-load.d: loaded by udev alone, the DSP's first start
# failed on 11 of 26 cold boots (0.10.1). A source install missed it until
# 0.12.10 (arkhodakov, PR #3). An existing file is left alone, also one
# toggle-ae9-mode.sh parked (.off-vfio) or masked (-> /dev/null); --remove
# deletes it only while it is still our copy.
ML=/etc/modules-load.d/creative-ae9.conf
MLSRC=$SRC/config/ae9-modules-load.conf
early_install() {
	if [ -e "$ML" ] || [ -L "$ML" ] || [ -e "$ML.off-vfio" ]; then
		echo "early load: $ML already there (left as it is)"
		return 0
	fi
	install -Dm644 "$MLSRC" "$ML" && echo "early load: $ML"
}
early_remove() {
	if [ -f "$ML" ] && [ ! -L "$ML" ] && cmp -s "$MLSRC" "$ML"; then
		rm -f "$ML" && echo "early load: $ML removed"
	fi
	return 0
}

registered() { dkms status -m "$NAME" 2>/dev/null | sed -n "s#^$NAME/\([^,: ]*\).*#\1#p" | sort -u; }

# Take a version out of DKMS and /usr/src. dkms remove can return non-zero
# even after removing it (2026-11-04: the module was gone but the script
# stopped there, leaving no driver), so don't let that stop the install.
drop() {
	dkms remove -m "$NAME" -v "$1" --all || echo "note: dkms remove $1 returned $?, carrying on" >&2
	rm -rf "/usr/src/$NAME-$1" "/var/lib/dkms/$NAME/$1"
}

if [ "${1:-}" = "--remove" ]; then
	for v in $(registered); do drop "$v"; done
	for d in /usr/src/"$NAME"-*; do if [ -d "$d" ]; then rm -rf "$d"; fi; done
	# the AE-7's and the AE-5's support on: turn it off, as the packages'
	# removal does (an AE-7 not behind a Tsi381 bridge, or not visible right
	# now, is parked; a Tsi381 one and an AE-5 go back to the in-tree
	# driver; recorded in /etc/creative-ae9/). This tree's copies of the
	# scripts. If the AE-7's fails, its opt-in files stay: they name a
	# driver that's gone, so the AE-7 is left with no driver rather than
	# handed to snd_hda_intel.
	bash "$SRC/scripts/ae-ae7-enable" --on-remove ||
		echo "warning: ae-ae7-enable --on-remove failed: the AE-7's files in /etc are left as they are (the card stays without a driver); see docs/AE7.md" >&2
	bash "$SRC/scripts/ae-ae5-enable" --on-remove ||
		echo "warning: ae-ae5-enable --on-remove failed: remove /etc/modprobe.d/ae5-override.conf and /etc/udev/rules.d/00-ae5-override.rules by hand" >&2
	tools_remove
	early_remove
	echo "removed from DKMS (and its tools from $BIN); build and copy the module by hand again if you still want it"
	left=$(copies "$(uname -r)")
	[ -z "$left" ] || { echo "still installed for $(uname -r) (not by DKMS):"; echo "$left" | sed 's/^/  /'; }
	exit 0
fi

VER=$(sed -n 's/^#define CREATIVE_AE9_DRV_VERSION[[:space:]]*"\(.*\)"/\1/p' "$SRC/creative_ae9.h")
[ -n "$VER" ] || { echo "no CREATIVE_AE9_DRV_VERSION in creative_ae9.h" >&2; exit 1; }

# Drop every registered version (including this one, so a re-run picks up
# changed source), then copy the source to /usr/src.
for v in $(registered); do drop "$v"; done
for d in /usr/src/"$NAME"-*; do if [ -d "$d" ]; then rm -rf "$d"; fi; done	# leftovers
DEST=/usr/src/$NAME-$VER
mkdir -p "$DEST"
# creative_ae7*: the AE-7 (experimental) is part of every build since 0.13.0
cp "$SRC"/Makefile "$SRC"/creative_ae[79]*.c "$SRC"/creative_ae[79]*.h "$SRC"/ca0132_regs.h "$DEST"/
sed "s/^PACKAGE_VERSION=.*/PACKAGE_VERSION=\"$VER\"/" "$SRC/dkms.conf" > "$DEST/dkms.conf"
dkms add -m "$NAME" -v "$VER"

# Every installed kernel with headers, not just the running one: the old
# version was just removed from all of them, and after a kernel update
# without a reboot (running kernel's headers gone) building only for
# `uname -r` left no driver for the next boot (Kaiba, 2026-11-08).
if [ $# -gt 0 ]; then
	kernels=("$@")
else
	kernels=("$(uname -r)")
	for d in /lib/modules/*/; do
		k=$(basename "$d")
		[ "$k" = "$(uname -r)" ] || [ ! -e "$d/build" ] || kernels+=("$k")
	done
fi
built=0
for k in "${kernels[@]}"; do
	if [ ! -d "/lib/modules/$k/build" ]; then
		echo "skipping $k: no kernel headers (install that kernel's headers / kernel-devel)" >&2
		continue
	fi
	rm -f "/lib/modules/$k/extra/$NAME.ko"	# the hand-copied one
	# one failed kernel doesn't stop the others
	if dkms build -m "$NAME" -v "$VER" -k "$k" && dkms install -m "$NAME" -v "$VER" -k "$k" --force; then
		built=$((built + 1))
	else
		echo "WARNING: the build for $k failed; the other kernels go on" >&2
	fi
done
dkms status -m "$NAME"
[ "$built" -gt 0 ] || { echo "ERROR: built for no kernel; don't reboot until this is fixed" >&2; exit 1; }
# the running kernel may have lost its headers to an update: then the
# kernel you boot next is what matters
if ! modinfo -k "$(uname -r)" -n "$NAME" >/dev/null 2>&1; then
	echo "note: not installed for the running kernel $(uname -r) (no headers?); built for: ${kernels[*]}" >&2
fi
tools_install
echo "tools: $(printf '%s ' "${TOOLS[@]%.sh}")in $BIN (opt-in files: AE-7 $AE7SHARE, AE-5 $AE5SHARE)"
# old-location firmware copied into creative-ae9/, earlier releases' opt-in
# files replaced, the choice records (0.15.2), as the packages' install and
# upgrade do
bash "$SRC/scripts/ae-ae7-enable" --migrate || true
bash "$SRC/scripts/ae-ae5-enable" --migrate || true
early_install
echo "done: $NAME $VER is in DKMS, built for $built kernel(s);"
echo "new kernels get it built automatically. Reboot to load it."
for k in "${kernels[@]}"; do
	if [ "$(copies "$k" | wc -l)" -gt 1 ]; then
		echo "WARNING: more than one copy of the module for $k:" >&2
		copies "$k" | sed 's/^/  /' >&2
		echo "Only the DKMS one (above) should stay; delete the others and run: sudo depmod -a $k" >&2
	fi
done
