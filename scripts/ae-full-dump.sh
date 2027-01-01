#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 3xHelix
# Everything we can read about the AE-9's state without changing anything
# (a Sound Blaster AE-7 or AE-5 on this driver too: the card is found by its
# driver): ALSA stream and controls, PipeWire, driver parameters, HDA stream
# registers, card (BAR2) registers, codec converter state, ChipIO (router,
# I2S clocks, DSP DMA, DBGCNTL), the driver's own router dump (0.15+) and
# the driver's recent log.
#
#   ae-full-dump              -> ~/ae-dumps/ae9-dump-<time>.txt (asks for sudo)
#   AE9_DUMP_DIR=dir ae-full-dump   -> dir/ae9-dump-<time>.txt
#   ae-full-dump --report     -> ~/ae-dumps/ae9-report-<time>/ (the dump,
#       system.txt: versions and install, kernel-log.txt: the driver's lines
#       from this boot) and ae9-report-<time>.tar.gz of it, to attach to an
#       issue
# The names start with the card's model: ae9-, ae7- (Sound Blaster AE-7) or
# ae5- (AE-5 / AE-5 Plus), e.g. ~/ae-dumps/ae7-dump-<time>.txt (0.15.3; until
# then ~/ae9-dumps/ae9-... for every card). For one release ~/ae9-dumps still
# finds them: when nothing by that name exists, it's made a link to
# ae-dumps; a real ~/ae9-dumps folder (older dumps) is left as it is, and
# the run says where the new files went.
#   ALLOW_PLAYING_CHIPIO=0 ae-full-dump -> skips the ChipIO sections while
#       a stream runs (they're read while playing by default)
#   ae-full-dump --card AE7   -> that card (an ALSA id or number) when the
#       driver runs two; the default is the one its debugfs reads
# The options combine (--report --card AE7).
# From a development checkout (scripts/ae-full-dump.sh with a .tmp folder
# next to it) the default is .tmp/logs instead. ~ is the home of the user who
# ran sudo, and the folder and file belong to that user.
#
# Only reads (the same registers the driver itself reads, plus sysfs, lspci,
# pactl and udevadm for the system and PCI part). Take one in a bad
# state and one in a good state, then compare. For a bug report, attach the
# file. It shows which apps are playing (PipeWire stream and device names),
# your kernel, sound hardware, the names of your audio config files and the
# lines in them that touch the card. Home folders, Bluetooth addresses, the
# names of USB devices and disk or machine ids are masked (redact() below).
# Look it over before posting all the same.
# Needs the driver loaded (debugfs mounted, as on most distributions).
# Each run also leaves an "ae9-full-dump: saved <file>" line in the kernel log.
set -u
REPORT=0 WANTCARD=""
usage() { echo "usage: ae-full-dump [--report] [--card ID]" >&2; exit 2; }
args=("$@")
while [ $# -gt 0 ]; do
	case $1 in
	--report) REPORT=1 ;;
	--card) [ $# -ge 2 ] || usage; WANTCARD=$2; shift ;;
	--card=*) WANTCARD=${1#--card=} ;;
	*) usage ;;
	esac
	shift
done
set -- "${args[@]}"
[ "$(id -u)" = 0 ] || exec sudo ${AE9_DUMP_DIR:+AE9_DUMP_DIR="$AE9_DUMP_DIR"} \
	${ALLOW_PLAYING_CHIPIO:+ALLOW_PLAYING_CHIPIO="$ALLOW_PLAYING_CHIPIO"} "$0" "$@"
# who to give the files to: the sudo caller; run as root directly, root
# (USER can be unset there: a root service, env -i)
U=${SUDO_USER:-${USER:-$(id -un)}}
H=$(getent passwd "$U" | cut -d: -f6)
REPO=$(cd "$(dirname "$0")/.." && pwd)
if [ -n "${AE9_DUMP_DIR:-}" ]; then LOGS=$AE9_DUMP_DIR
elif [ -d "$REPO/.tmp" ]; then LOGS=$REPO/.tmp/logs	# a development checkout
else LOGS=$H/ae-dumps; fi
CMD=/sys/kernel/debug/creative_ae9/cmd
P=/sys/module/snd_hda_codec_creative_ae9/parameters
# 0.14.1+: creative_ae9/ goes with the first card bound; another card still
# bound has only its own creative_ae9-<PCI address>/: start from the first
# of those (the card picked below takes its own, as ever)
[ -e "$CMD" ] || for c in /sys/kernel/debug/creative_ae9-*/cmd; do [ -e "$c" ] && { CMD=$c; break; }; done
[ -e "$CMD" ] || { echo "driver not loaded or no debugfs ($CMD)" >&2; exit 1; }
# debugfs there but not usable: kernel lockdown (Secure Boot) refuses every
# open, root's too. The rest of the dump (ALSA, PipeWire, the log) still runs.
DBGLOCK=""
cat "$CMD" > /dev/null 2>&1 ||
	DBGLOCK="the kernel refuses the driver's debugfs files (kernel lockdown, with Secure Boot)"

# one debugfs command: its reply, or nothing (a refused write leaves the
# previous command's reply in the file: never print that)
dbg() { [ -z "$DBGLOCK" ] && echo "$1" > $CMD 2>/dev/null && cat $CMD; }
# a register read (r0/r2 OFF): "= 0x...", only from a reply naming that
# offset (the driver prints it as 0x%x: 0x08 comes back as 0x8)
reg() { dbg "$1 $2" | grep -oE "^$1 $(printf 0x%x $(($2))) = 0x[0-9a-f]+\$" | grep -oE '= 0x[0-9a-f]+$' || echo "read failed"; }
# a ChipIO read: "=0x...", only from a reply naming that address with ret=0
# (a failed one says "=0x0 ret=-19": no value, not a 0)
cio() { dbg "chipior $1" | grep -oE "^chipio\[$(printf 0x%x $(($1)))\]=0x[0-9a-f]+ ret=0\$" | grep -oE '=0x[0-9a-f]+' || echo "read failed"; }
asuser() { sudo -u "$U" XDG_RUNTIME_DIR=/run/user/$(id -u "$U") "$@"; }
exec 3>&2	# the terminal, while the dump's own output goes to the file
sec() { printf '\n===== %s =====\n' "$1"; }
# what people post shouldn't name them: home folders (the login name), the
# folder of an earlier dump, Bluetooth addresses, USB device names (they end
# in the serial number), disk and machine ids. The tr keeps a sed that stops
# at an invalid byte from ending the dump.
HRE=$(printf '%s' "$H" | sed 's/[][\\.*^$+?(){}|#/]/\\&/g')
redact() {
	LC_ALL=C sed -E \
		-e 's#(ae9-full-dump: saved )/.*/([^/]+ \(driver )#\1\2#' \
		-e 's#(/var)?/home/[^/[:space:]"'\'':,;)]+#~#g' \
		-e 's#(/run/media|/media|/var/lib/AccountsService/users)/[^/[:space:]"'\'':,;)]+#\1/(user)#g' \
		${HRE:+-e "s#$HRE(/|[^A-Za-z0-9._-]|\$)#~\1#g"} \
		-e 's/(^|[^0-9A-Fa-f])[0-9A-Fa-f]{2}([:_-])([0-9A-Fa-f]{2}\2){4}[0-9A-Fa-f]{2}([^0-9A-Fa-f]|$)/\1(address)\4/g' \
		-e 's/((alsa_(input|output|card)|v4l2_[a-z]+)\.usb-)[^[:space:]",]+/\1(device)/g' \
		-e 's/[0-9A-Fa-f]{8}-([0-9A-Fa-f]{4}-){3}[0-9A-Fa-f]{12}/(uuid)/g'
}
# the card's sysfs: sound card (cardN, the one our driver registered), its
# ALSA id (AE9, or AE7 for a Sound Blaster AE-7), its PCI device, and the
# PCI name PipeWire uses (alsa_output.pci-0000_06_00.0.*)
SCARD="" ID=AE9 CARDS=()
for c in /sys/class/sound/card[0-9]*; do
	[ "$(basename "$(readlink -f "$c/device/driver" 2>/dev/null)")" = snd-hda-codec-creative-ae9 ] || continue
	CARDS+=("${c##*/}")
done
# every card the driver runs, also one that failed to register with ALSA
FUNCS=()
for c in /sys/bus/pci/drivers/snd-hda-codec-creative-ae9/*:*:*.*; do
	[ -e "$c" ] && FUNCS+=("${c##*/}")
done
# the card creative_ae9/'s debugfs files (state, cmd) act on: the first card
# bound (0.14.1+; until then the card set up last), so with two cards ask
# it. A codec read (GET vendor ID, no effect) whose log line carries that
# card's PCI address. Only a line after our own mark counts: an earlier
# dump's could name another card.
DBGPCI=""
pci_of() { basename "$(readlink -f "/sys/class/sound/$1/device")"; }
# The driver's replies to the debugfs reads land in the kernel log. Read the
# kernel's own buffer (dmesg; we're root), not the journal: a journald that
# stopped taking kernel lines (seen 2026-11-25) left those sections empty.
if [ ${#FUNCS[@]} -gt 1 ]; then
	mark="ae9-full-dump: which card is it ($$, $(date +%s%N))"
	echo "<6>$mark" > /dev/kmsg 2>/dev/null
	echo "verb 0x100f0000" > $CMD 2>/dev/null
	sleep 0.3
	DBGPCI=$(dmesg 2>/dev/null | awk -v m="$mark" 'p {print} index($0, m) {p = 1}' |
		grep -oE 'creative-ae9 [0-9a-f]{4}:[0-9a-f]{2}:[0-9a-f]{2}\.[0-9]: dbg verb 0x100f0000' |
		tail -1 | cut -d' ' -f2 | sed 's/:$//')
fi
for c in "${CARDS[@]}"; do
	if [ -n "$WANTCARD" ]; then
		[ "$WANTCARD" = "$(cat /sys/class/sound/$c/id)" ] || [ "$WANTCARD" = "${c#card}" ] || continue
	elif [ -n "$DBGPCI" ]; then
		[ "$(pci_of $c)" = "$DBGPCI" ] || continue
	fi
	SCARD=$c; ID=$(cat "/sys/class/sound/$c/id"); break
done
if [ -n "$WANTCARD" ] && [ -z "$SCARD" ]; then
	echo "no card \"$WANTCARD\" on this driver; it runs: $(for c in "${CARDS[@]}"; do printf '%s (%s) ' "$(cat /sys/class/sound/$c/id)" "${c#card}"; done)" >&2
	exit 1
fi
[ -z "$SCARD" ] && [ ${#CARDS[@]} -gt 0 ] && { SCARD=${CARDS[0]}; ID=$(cat "/sys/class/sound/$SCARD/id"); }
[ -n "$SCARD" ] || echo "note: no card registered by the driver; the ALSA sections stay empty" >&2
# the card's PCI device; none registered: the driver's only one, or the one
# debugfs reads
PCI=""
if [ -n "$SCARD" ]; then PCI=$(pci_of "$SCARD")
elif [ ${#FUNCS[@]} = 1 ]; then PCI=${FUNCS[0]}
else PCI=$DBGPCI; fi
# 0.14.1+: another card than the first has its own debugfs directory,
# creative_ae9-<PCI address>/: the debugfs sections read that one
if [ -n "$PCI" ] && [ -e "/sys/kernel/debug/creative_ae9-$PCI/cmd" ]; then
	CMD=/sys/kernel/debug/creative_ae9-$PCI/cmd
	DBGPCI=$PCI
fi
DEV=""
[ -n "$PCI" ] && DEV=$(readlink -f "/sys/bus/pci/devices/$PCI" 2>/dev/null)
# the model, from the PCI subsystem: an ALSA id is only a name (a second
# AE-7 is AE7_1, and a user can set any). The AE-5 / AE-5 Plus (0.15,
# 1102:0012 with these subsystems only): codec 1 alone, as the AE-7: a
# command to a codec 2 it doesn't have goes unanswered, and eight of them
# in a row stop the driver ("card stopped answering")
case $(cat "/sys/bus/pci/devices/$PCI/subsystem_device" 2>/dev/null) in
0x0081) BOARD=AE-7 ;;
0x0051|0x0191) BOARD=AE-5 ;;
*) BOARD=AE-9 ;;
esac
[ -z "$SCARD" ] && [ $BOARD = AE-7 ] && ID=AE7
[ -z "$SCARD" ] && [ $BOARD = AE-5 ] && ID=AE5
# ---- the folder and the file names (tools/handover's dump section runs this block)
# a folder we make is the user's; one that exists (AE9_DUMP_DIR=/tmp, a shared
# mount) keeps its owner
[ -d "$LOGS" ] || { mkdir -p "$LOGS" && chown "$U": "$LOGS"; } || exit 1
# the old folder's name (until 0.15.2), for one release: a link to the new
# folder when nothing has that name; a real folder of older dumps is left
# alone, and the run says where the new files went (OLDNOTE)
OLDNOTE=""
if [ -n "$H" ] && [ "$LOGS" = "$H/ae-dumps" ]; then
	if [ ! -e "$H/ae9-dumps" ] && [ ! -L "$H/ae9-dumps" ]; then
		ln -s ae-dumps "$H/ae9-dumps" && chown -h "$U": "$H/ae9-dumps"
	elif [ -d "$H/ae9-dumps" ] && [ ! -L "$H/ae9-dumps" ]; then
		OLDNOTE="note: dumps go to $H/ae-dumps since 0.15.3; your older ones stay in $H/ae9-dumps"
	fi
fi
# named by the model (0.15.3): ae9-, ae7- or ae5-
case $BOARD in AE-7) PFX=ae7 ;; AE-5) PFX=ae5 ;; *) PFX=ae9 ;; esac
STAMP=$(date +%Y%m%d-%H%M%S)
if [ $REPORT = 1 ]; then
	RDIR=$LOGS/$PFX-report-$STAMP
	mkdir -p "$RDIR" || exit 1
	OUT=$RDIR/$PFX-dump-$STAMP.txt
else
	OUT=$LOGS/$PFX-dump-$STAMP.txt
fi
# ---- end of the folder and the file names
# NODBG: with two cards, the debugfs sections would read the other one, or
# nobody knows which: skip them. DBGWHY says it.
NODBG=0 DBGWHY=""
if [ -n "$DBGLOCK" ]; then
	NODBG=1 DBGWHY=$DBGLOCK
elif [ ${#FUNCS[@]} -gt 1 ] && [ "$PCI" != "$DBGPCI" -o -z "$DBGPCI" ]; then
	NODBG=1
	if [ -n "$DBGPCI" ]; then DBGWHY="the driver's debugfs reads the card at $DBGPCI, not this one (dump that one with --card)"
	else DBGWHY="which of the ${#FUNCS[@]} cards the driver's debugfs reads is unknown (no log line)"; fi
fi
ae9pci=$(basename "$DEV" | tr : _)

{
echo "# $BOARD full dump $(date -Is), kernel $(uname -r), card $ID ${SCARD:-(not registered)}"
echo "# driver $(cat /sys/module/snd_hda_codec_creative_ae9/version) $(cat /sys/module/snd_hda_codec_creative_ae9/srcversion)"
if [ ${#FUNCS[@]} -gt 1 ]; then
	printf '# the driver runs %d cards (%d registered):' ${#FUNCS[@]} ${#CARDS[@]}
	for c in "${CARDS[@]}"; do printf ' %s (%s, %s)' "$(cat /sys/class/sound/$c/id)" "$c" "$(pci_of $c)"; done
	echo "; this dump: $ID (another: --card ID)"
	if [ $NODBG = 1 ]; then echo "# the debugfs sections (driver state, registers, ChipIO, codec) are skipped: $DBGWHY"
	else echo "# the debugfs sections read this card ($DBGPCI)"; fi
fi

# who holds a stream open: "2082 (pipewire)"
owner() { local p; p=$(sed -n 's/^owner_pid *: *//p' "$1" 2>/dev/null); [ -n "$p" ] && echo "$p ($(cat /proc/$p/comm 2>/dev/null || echo gone))"; }
# how long ago a stream started: tstamp - trigger_time (both CLOCK_MONOTONIC)
started() { awk '/^trigger_time:/ {t = $2} /^tstamp/ {n = $3} END {if (t != "" && n != "") printf "%.1f s ago", n - t}' "$1" 2>/dev/null; }

sec "ALSA playback stream"
for f in hw_params sw_params status; do echo "--- $f"; cat "/proc/asound/$ID/pcm0p/sub0/$f"; done
st=/proc/asound/$ID/pcm0p/sub0/status
grep -qE "^state: (RUNNING|DRAINING|PREPARED|PAUSED)" $st 2>/dev/null &&
	echo "--- held by $(owner $st); started $(started $st) (a start, or a Direct Mode switch restarting it, can add a few to pw-top's ERR below)"
sec "ALSA capture streams and optical out"
# every recording device and the optical out (the driver's device numbers),
# "closed" when nothing has it open
if [ $BOARD = AE-7 ]; then
	DEVS=("0c card Line-in / Mic-in jack" "2c What U Hear" "4p optical out")
elif [ $BOARD = AE-5 ]; then
	DEVS=("0c card Mic In / Line In jack" "2c What U Hear" "4p optical out")
else
	DEVS=("0c head unit mic (XLR/TRS jack + 3.5 mm mic jack)" "1c optical in" "2c What U Hear"
	      "3c head unit rear RCA in" "4p optical out")
fi
for d in "${DEVS[@]}"; do
	n=${d%% *}
	f=/proc/asound/$ID/pcm$n/sub0
	echo "--- hw:$ID,${n%?} ${d#* }"
	if [ "$(cat $f/status 2>/dev/null)" = closed ] || [ ! -r $f/status ]; then echo closed
	else cat $f/hw_params $f/status 2>/dev/null; echo "held by $(owner $f/status)"; fi
done

sec "ALSA controls"
# one line per control: name + values (enum item lists dropped; pairing lines two at a time broke on them)
amixer -c "$ID" contents 2>/dev/null | awk '/^numid=/{if(l)print l; sub(/numid=[0-9]+,iface=MIXER,/,""); l=$0; next}
	/: values=/{sub(/^ *: /,""); l=l"  "$0} END{if(l)print l}'

sec "Driver parameters"
for f in $P/*; do printf '%-22s %s\n' "$(basename $f)" "$(cat $f 2>/dev/null)"; done

sec "Driver state (debugfs state: modes, counters, router streams, chip flags)"
if [ $NODBG = 1 ]; then echo "skipped: $DBGWHY"
else cat "${CMD%/cmd}/state" 2>/dev/null || echo "(no state file: driver older than 0.12.6)"; fi

sec "PipeWire"
asuser pactl list sinks short
# LC_ALL=C: pactl translates its labels ("Volume :" in French), which the
# grep would miss. Volume and Channel Map show a stream with one channel
# turned down or mapped away.
asuser LC_ALL=C pactl list sink-inputs 2>/dev/null |
	grep -E "Sink Input|Sink:|Corked|application.name|format\.|Volume:|Channel Map:"
# what feeds each of the card's output ports: a channel with no link plays nothing
echo "--- links into the $BOARD outputs (pw-link)"
[ -n "$ae9pci" ] && asuser pw-link -l 2>/dev/null |
	awk -v t="alsa_output.pci-$ae9pci." 'index($0, t) == 1 && /:playback_/ {p = 1; print; next}
		/^ / && p {print; next} {p = 0}'
echo "--- PipeWire clock settings (pw-metadata settings: rate, quantum)"
asuser pw-metadata -n settings 0 2>/dev/null | grep -E "rate|quantum"
# every running node from pw-top's second sample: a driver (a clock) first,
# its followers under it ("+", "="); ERR = that node's xruns since it started
echo "--- pw-top (running nodes; ERR = PipeWire xruns per node)"
timeout 4 sudo -u "$U" XDG_RUNTIME_DIR=/run/user/$(id -u "$U") pw-top -b -n 2 2>/dev/null |
	awk '/^S +ID +QUANT/ {n++; if (n == 2) print; next} n == 2 && $1 == "R"'
# without our profile set (89-ae9-pipewire.rules / 89-ae7-pipewire.rules ->
# ACP_PROFILE_SET) PipeWire offers only "stereo-fallback": no optical in,
# What U Hear, rear RCA
echo "--- card profile"
udevadm info "/sys/class/sound/$SCARD" 2>/dev/null | grep -E "ACP_|PULSE_" | sed 's/^E: //'
asuser LC_ALL=C pactl list cards 2>/dev/null |
	awk -v t="alsa_card.pci-$ae9pci" '/^Card #/ {p = 0} $1 == "Name:" {p = ($2 == t)} p && /Active Profile:/ {sub(/^\t/, ""); print}'
echo "--- PipeWire / WirePlumber config files (names only)"
CONFS=$(find "$H/.config/pipewire" "$H/.config/wireplumber" /etc/pipewire /etc/wireplumber -type f 2>/dev/null)
echo "$CONFS" | sed "s|^$H|~|"
# the lines in them that change how the card is driven: suspend (off keeps
# the card's stream running with nothing playing), ALSA buffer settings,
# rates and quantum, and what a filter (an EQ) plays into. Only the active
# files (.conf, .lua); no comments.
echo "--- the settings in them that touch the card (file:line)"
echo "$CONFS" | grep -E '\.(conf|lua)$' | while IFS= read -r f; do
	[ -n "$f" ] || continue
	rel=$f; [ "${f#"$H"/}" != "$f" ] && rel="~/${f#"$H"/}"
	grep -nE 'suspend|api\.alsa\.|audio\.(rate|format|channels|position|allowed-rates)|clock\.|quantum|target\.object|node\.target|period|headroom|priority\.(driver|session)|filter-graph|filter\.' "$f" 2>/dev/null |
		grep -vE '^[0-9]+: *(#|--|//)' | head -40 |
		awk -v p="$rel" '{gsub(/[[:space:]]+/, " "); print p ":" $0}'
done

sec "System and PCI (read only; the card isn't touched)"
echo "up $(cut -d. -f1 /proc/uptime) s, load $(cut -d' ' -f1-3 /proc/loadavg), suspends since boot $(cat /sys/power/suspend_stats/success 2>/dev/null)"
# without root=, resume= and the like (disk ids)
echo "cmdline: $(tr ' ' '\n' < /proc/cmdline | grep -vE '^(BOOT_IMAGE|root|resume|cryptdevice|initrd)=|^((rd\.)?luks|rd\.lvm|systemd\.(machine_id|hostname|set_credential))' |
	grep -vi uuid | tr '\n' ' ')"
echo "--- driver options set in modprobe.d"
grep -rsH -iE "ae9|ae7|creative" /etc/modprobe.d /usr/lib/modprobe.d /run/modprobe.d | grep -v ':#' | cut -c1-200 ||
	echo "(none)"
echo "--- sound cards"
cat /proc/asound/cards
echo "--- card interrupt (count per CPU, type)"
grep -E "creative-ae9" /proc/interrupts | tr -s ' '
g=$(readlink "$DEV/iommu_group" 2>/dev/null)
if [ -n "$g" ]; then echo "--- IOMMU: on, card in group ${g##*/}"
else echo "--- IOMMU: off (no group for the card)"; fi
# the card and every bridge up to the root port: the PCIe link (speed,
# width, ASPM) lives on the bridges; AER counts link errors
echo "--- PCI path (card first, then each bridge up to the root port)"
for d in $(echo "$DEV" | tr / '\n' | grep -E '^[0-9a-f]{4}:[0-9a-f]{2}:' | tac); do
	s=/sys/bus/pci/devices/$d
	lspci -vvv -s "$d" 2>/dev/null | grep -E "^[0-9a-f]|LnkCap:|LnkCtl:|LnkSta:|DevSta:|UESta:|CESta:|MSI: Enable|Status: D[0-3]|Kernel driver"
	echo "	power: runtime $(cat $s/power/runtime_status 2>/dev/null), control $(cat $s/power/control 2>/dev/null)"
	for a in correctable nonfatal fatal; do
		[ -r "$s/aer_dev_$a" ] && printf '\tAER %s: %s\n' $a "$(grep -E '^TOTAL' "$s/aer_dev_$a" | cut -d' ' -f2)"
	done
	# the port services the kernel bound (pcieNNN: ...01 PME, ...02 AER,
	# ...04 hotplug, ...08 DPC, ...10 link bandwidth); only a root port's
	# own AER service counts errors, for every device below it
	svc=$(ls -d /sys/bus/pci_express/devices/"$d":pcie* 2>/dev/null | sed 's/.*:pcie//' | tr '\n' ' ')
	[ -n "$svc" ] && printf '\tport services: %s\n' "$svc"
done
# the AER counts above only move when the root port has the AER service
root=$(echo "$DEV" | tr / '\n' | grep -E '^[0-9a-f]{4}:[0-9a-f]{2}:' | head -1)
if ls -d /sys/bus/pci_express/devices/"$root":pcie?02 >/dev/null 2>&1; then
	echo "--- AER: on (root port $root has the AER service; the counts above are live)"
else
	echo "--- AER: off for this card (no AER service on root port $root: no AER capability there, the firmware kept AER, or pci=noaer): the AER counts above can't move; UESta/CESta (lspci) still show error bits"
fi

if [ $NODBG = 1 ]; then
sec "Registers, ChipIO and codec state skipped"
echo "skipped: $DBGWHY"
else
sec "HDA controller and playback stream SD4 (BAR0)"
for o in 0x08 0x0c 0x0e 0x20 0x24 0x40 0x4c 0x58 0x5c 0x100 0x104 0x108 0x10c 0x110 0x118 0x11c; do
	printf '%-6s %s\n' "$o" "$(reg r0 "$o")"
done
echo "--- SD4 position x3 (should change while playing)"
for i in 1 2 3; do reg r0 0x104 | sed 's/^= //'; sleep 0.2; done | tr '\n' ' '; echo
if [ $BOARD = AE-7 ]; then
	echo "--- capture streams: SD0 (hw:$ID,0 card Line-in / Mic-in jack), SD2 (hw:$ID,2 What U Hear); SD1 and SD3 have no AE-7 device"
elif [ $BOARD = AE-5 ]; then
	echo "--- capture streams: SD0 (hw:$ID,0 card Mic In / Line In jack), SD2 (hw:$ID,2 What U Hear); SD1 and SD3 have no AE-5 device"
else
	echo "--- capture streams: SD0 (hw:$ID,0 head unit mic: XLR/TRS + 3.5 mm mic jack), SD1 (hw:$ID,1 optical in), SD2 (hw:$ID,2 What U Hear), SD3 (hw:$ID,3 head unit rear RCA in)"
fi
for o in 0x80 0x84 0x88 0x90 0xa0 0xa4 0xb0 0xc0 0xc4 0xd0 0xe0 0xe4 0xe8 0xf0; do printf '%-6s %s\n' "$o" "$(reg r0 "$o")"; done
# every board's optical out (the AE-7's since 0.14): device 4 on SD6
echo "--- optical out stream SD6 (hw:$ID,4)"
for o in 0x140 0x144 0x148 0x14c 0x150; do printf '%-6s %s\n' "$o" "$(reg r0 "$o")"; done

sec "Card registers (BAR2, the ones the driver logs at bring-up)"
for o in 0x4 0x1c 0x20c 0x304 0x320 0xc0c 0xc14; do printf '%-6s %s\n' "$o" "$(reg r2 "$o")"; done

# ChipIO reads go through codec 1 one verb at a time; hundreds of them
# (the router scan) while audio plays killed codec 1 on 2026-11-07 22:30
# (CORB timeouts, IOMMU faults, PSU cycle needed). That predates the RIRB
# fix (0.12.10) behind the reads' "wear". Card test 2026-11-25 (0.13.0, the
# AE-9, Tsi381): 9 dumps with the full scan while playing, DSP mode 48 kHz
# with SBX off and on, Direct Mode 192 kHz, 3 back to back: 0 unsteady
# reads, 0 verb timeouts, 0 DSP fails, 0 DAC NACKs, no IOMMU faults, nothing
# heard. The same test on an AE-7 (2026-11-26, 0.13.0, Kyr's Tsi381 card:
# 8 dumps, DSP mode 48 kHz SBX off and on, Direct Mode 192 kHz, 3 back to
# back): 0 verb timeouts, 0 DSP fails, no DAC NACKs after bring-up, router
# tables alike, audio fine throughout. So both read them while playing;
# ALLOW_PLAYING_CHIPIO=0 skips them while a stream runs (DRAINING too: its
# DMA still runs).
ALLOW_PLAYING_CHIPIO=${ALLOW_PLAYING_CHIPIO:-1}
running() { grep -lsE "^state: (RUNNING|DRAINING)" /proc/asound/"$ID"/pcm*/sub*/status 2>/dev/null | tr '\n' ' '; }
holders() { local f; for f in $1; do owner $f; done | sort -u | tr '\n' ' '; }
# /proc/asound/AE9/pcm0p/sub0/status -> pcm0p
short() { for f in $1; do f=${f%/sub*}; printf '%s ' "${f##*/}"; done; }
playing=$(running)
holder=$(holders "$playing")
if [ -n "$playing" ] && [ "${ALLOW_PLAYING_CHIPIO:-0}" != 1 ]; then
sec "ChipIO sections skipped"
echo "skipped (ALLOW_PLAYING_CHIPIO=0): $BOARD stream(s) running ($(short "$playing" | sed 's/ $//')), held by ${holder:-?}"
if echo "$holder" | grep -qE '\((pipewire|wireplumber)[^)]*\)'; then
	# a "no suspend" setting: session.suspend-timeout-seconds = 0 (or
	# "...": 0 in Lua), or a rule turning node suspend off
	nosusp=$(echo "$CONFS" | grep -E '\.(conf|lua)$' | while IFS= read -r f; do
		grep -qE 'suspend-timeout-seconds"?[]]?[[:space:]]*[=:][[:space:]]*0([^0-9.]|$)|suspend-node"?[[:space:]]*[=:][[:space:]]*false' "$f" 2>/dev/null &&
			{ [ "${f#"$H"/}" != "$f" ] && printf '~/%s ' "${f#"$H"/}" || printf '%s ' "$f"; }
	done)
	echo "Nothing playing? PipeWire keeps the card's stream running anyway when its suspend is turned off${nosusp:+ (here: $nosusp)}, or while a filter such as an EQ is linked to the card (\"links into\" above)."
else
	echo "Stop that program's playback and dump again for them."
fi
else
sec "ChipIO: I2S clocks, stream setup, SRC, router apply"
for a in 0x189000 0x189004 0x189008 0x189024 0x189028 0x18b008 0x18a020 0x18a024 0x18a028 0x19042c; do
	printf '%-9s %s\n' "$a" "$(cio "$a")"
done

sec "ChipIO: I2S output check and power registers"
# Windows' I2S DAC check (for its I2S-DAC cards) wants 0x189030 = 0x82 and
# 0x18902c = 3. A healthy AE-9 reads 0x81 / 0xf instead (2026-11-06, idle,
# audio fine; 0x81 = the rate class the 0x725 request sets for 44.1-192 kHz),
# so the notes compare against the AE-9's own values. 0x18b030 = PMR1 (bit 4
# PDSNS, bit 3 SNSP); 0x18b0a4 bit 1 is set at codec start-up; 0x18b008 bit 3
# is cleared at every stream start.
for a in 0x189030 0x18902c 0x18b030 0x18b0a4 0x18b008; do
	v=$(cio "$a")
	note=""
	case $BOARD:$v:$a in
	*:read\ failed:*) ;;	# no value: nothing to compare
	AE-7:*|AE-5:*) ;;	# the notes are the AE-9's values
	*:*:0x189030) [ "$v" = "=0x81" ] && note="as usual (AE-9 0x81)" || note="<-- differs from the AE-9's usual 0x81" ;;
	*:*:0x18902c) [ "$v" = "=0xf" ] && note="as usual (AE-9 0xf)" || note="<-- differs from the AE-9's usual 0xf" ;;
	esac
	printf '%-9s %-12s %s\n' "$a" "$v" "$note"
done
# BAR2 0x800 is the DACs' I2C controller (a DW_apb_i2c). Never add 0x840,
# 0x854 or 0x860 here: they clear on read, and r2 doesn't take the driver's
# DAC lock, so such a read races the driver and steals a DAC command's NACK
# (0.12.16: the driver state's "DAC I2C" line counts them).
echo "--- BAR2 0x800 block (codec 2): 0x86c bit 0 enable, 0x89c bit 0 ack, 0x800 mode"
for o in 0x800 0x804 0x86c 0x89c; do printf '%-6s %s\n' "$o" "$(reg r2 "$o")"; done

sec "ChipIO: DSP (DBGCNTL x4, fw flags, overlay check, DMA)"
# DBGCNTL moves between reads on a running DSP: 0x470000, 0x490000,
# 0x4d0000, and also 0xbd..0000 or 0x8e..0000, are all seen on healthy
# cards; 0x0 every time is not.
for a in 0x100e30 0x100e30 0x100e30 0x100e30 0x801c 0x40004 0x3f3b4 0x110f00 0x110f04 0x110f08 0x110ff0 0x110ff8; do
	printf '%-9s %s\n' "$a" "$(cio "$a")"
done

sec "ChipIO: audio router 0x190000-0x1901fc (non-zero; src -> dst, state)"
# Single ChipIO reads glitch while audio plays (an entry can read as 0):
# read until two reads in a row agree, as the driver does; "unsteady" marks
# an entry that never did.
rt_read() {
	local p= v t
	for t in 1 2 3 4 5 6; do
		# a failed read prints "=0x0 ret=-19": no value, not a 0
		v=$(cio "$1" | grep -o '^=0x[0-9a-f]*' | tr -d =)
		[ -n "$v" ] && [ "$v" = "$p" ] && { echo "$v"; return; }
		p=$v
	done
	echo "$v unsteady"
}
rt_none=0
for i in $(seq 0 127); do
	a=$(printf '0x%x' $((0x190000 + i * 4)))
	set -- $(rt_read "$a"); v=${1:-}; note=${2:+  (reads unsteady)}
	# no value (a failed read, a card that doesn't answer): counted
	case $v in 0x*) ;; *) rt_none=$((rt_none + 1)); continue ;; esac
	[ -n "$v" ] && [ "$v" != 0x0 ] && printf '%s %-8s %02x -> %02x  state %d%s\n' "$a" "$v" \
		$((v & 0xff)) $(((v >> 8) & 0xff)) $(((v >> 16) & 3)) "$note"
done
[ $rt_none = 0 ] || echo "$rt_none of 128 entries gave no value"

# 0.15+: the driver's own read-only dump (debugfs router): every router
# entry, the router chip's stream lists and registers, three reads per word
# (flagged when they disagree); with no stream open also its XRAM tables.
# It refuses on its own (one "# refused:" line with the reason) while a
# stream starts or stops, the card comes back from a suspend, the AE-9's
# switch to DSP mode is due, the router chip is busy, or a stream runs on
# a DSP that refused a message; while streams run it reads paced (~1 s).
# Rows: kind, address, value, flag, reads.
sec "Router dump by the driver (debugfs router: router, router chip lists, XRAM)"
if [ -r "${CMD%/cmd}/router" ]; then cat "${CMD%/cmd}/router" 2>&1
else echo "(no router file: driver older than 0.15)"; fi

fi

sec "Codec converter state (GET verbs; replies in the log section below)"
# codec 1: DACs 0x02-0x04, 0x05, mic ADC 0x07, What U Hear ADC 0x0a;
# codec 2: optical out 0x05, head unit rear RCA in ADC 0x08, optical in 0x09
CNODES="1:0x02 1:0x03 1:0x04 1:0x05 1:0x07 1:0x0a 2:0x05 2:0x08 2:0x09"
# the AE-7 and AE-5: codec 1 only (no codec 2 on this driver), mic ADC 0x07, What U Hear 0x0a
[ $BOARD = AE-7 ] || [ $BOARD = AE-5 ] && CNODES="1:0x02 1:0x03 1:0x04 1:0x05 1:0x07 1:0x0a"
# only replies after this mark are ours (an older dump's are in the log too)
mark="ae9-full-dump: codec queries ($$, $(date +%s%N))"
echo "<6>$mark" > /dev/kmsg 2>/dev/null
for cn in $CNODES; do
	for v in 0xa0000 0xf0600 0xf0500 0xf0d00; do	# format, stream/channel, power, digital conv
		printf -v w '0x%x%02x%05x' ${cn%%:*} $((${cn#*:})) $((v))
		echo "verb $w" > $CMD
	done
done
nv=$(( $(echo $CNODES | wc -w) * 4 ))
# codec 1's pins and the AE-7's Line-In ADC: power only (0x33 = asleep, as
# another driver can leave them across a warm reboot). On the AE-9 0x08, 0x0c
# and 0x11 are asleep on purpose
for n in 0x08 0x09 0x0b 0x0c 0x0e 0x0f 0x10 0x11 0x12 0x13; do
	printf -v w '0x1%02xf0500' $((n))
	echo "verb $w" > $CMD
	nv=$((nv + 1))
done
sleep 0.5
# our replies: the dbg verb lines after the mark (one per verb sent). Decoded
# here: mawk (Debian, Ubuntu) has no strtonum() or and()
replies=$(dmesg 2>/dev/null | awk -v m="$mark" 'p {print} index($0, m) {p = 1}' |
	grep -oE 'dbg verb 0x[0-9a-f]+ -> .*' | tail -$nv)
got=0
while read -r _ _ w _ resp ret; do
	[ -n "$w" ] || continue
	got=$((got + 1))
	c=$(((w >> 8) & 0xfff))
	[ $(((w >> 16) & 0xf)) = 10 ] && c=$((0xa00))
	printf 'codec %d node 0x%02x verb 0x%03x -> %s %s\n' $((w >> 28)) $(((w >> 20) & 0xff)) $c "$resp" "$ret"
done <<< "$replies"
if [ $got = 0 ]; then echo "no replies in the kernel log"
elif [ $got != $nv ]; then echo "only $got of $nv replies in the kernel log"; fi

fi	# NODBG

sec "Driver log (last 60 lines, no head-unit chatter or debugfs reads)"
# local time to the millisecond, then the message without this card's
# prefix; with two cards only this one's lines (and those that name none).
# The journal first (the kernel's buffer wraps, and dmesg's times are off
# after a suspend), then what only the buffer has: the lines after the
# journal's last one (a journald that stopped taking kernel lines), with
# their seconds since boot. No journal: the buffer alone.
drvlines() {
	grep -E "creative.ae9" |
	awk -v n=${#FUNCS[@]} -v me="$PCI" '
		n > 1 && match($0, /creative-ae9 [0-9a-f]+:[0-9a-f]+:[0-9a-f]+\.[0-9]:/) &&
			me != "" && substr($0, RSTART + 13, RLENGTH - 14) != me {next} {print}' |
	grep -vE "hu_debug|head unit: volume|dbg (verb|dacr)" |
	sed -E 's/^([0-9T:-]+)[.,]([0-9]{3})[0-9]*[+-][0-9:]+ (kernel: )?/\1.\2 /
		s/^([^ ]+ |\[ *[0-9.]+\] )snd-hda-codec-creative-ae9 '"${PCI:-none}"': /\1/'
}
jl=$(journalctl -k -b -o short-iso-precise --no-hostname --no-pager 2>/dev/null | drvlines)
if [ -n "$jl" ]; then
	last=$(journalctl -k -b -o short-monotonic --no-hostname --no-pager 2>/dev/null |
		grep -o '^\[ *[0-9.]*\]' | tail -1 | tr -d '[] ')
	{ echo "$jl"
	  dmesg 2>/dev/null | awk -v t="${last:-0}" '{s = $0; sub(/^\[ */, "", s); split(s, a, "]"); if (a[1] + 0 > t + 0) print}' | drvlines
	} | tail -60
else
	{ dmesg --time-format iso 2>/dev/null || dmesg 2>/dev/null; } | drvlines | tail -60
fi
} 2>&1 | redact > "$OUT"
chown "$U": "$OUT"
# a line in the kernel log (dmesg / journalctl -k), so a later log shows
# that a dump was taken, when, and where it went
echo "<5>ae9-full-dump: saved ${OUT##*/} (driver $(cat /sys/module/snd_hda_codec_creative_ae9/version 2>/dev/null) $(cat /sys/module/snd_hda_codec_creative_ae9/srcversion 2>/dev/null))" > /dev/kmsg 2>/dev/null
[ $REPORT = 1 ] || { echo "saved $OUT"; [ -z "$OLDNOTE" ] || echo "$OLDNOTE"; exit 0; }

# --report: what the issue checklist asks for, beside the dump
{
echo "# $BOARD report $(date -Is)"
echo "--- system"
uname -r
grep -E "^(PRETTY_NAME|VERSION_ID)=" /etc/os-release 2>/dev/null
echo "--- driver"
for f in version srcversion; do
	printf '%-11s %s\n' $f "$(cat /sys/module/snd_hda_codec_creative_ae9/$f 2>/dev/null)"
done
printf '%-11s %s\n' file "$(modinfo -n snd-hda-codec-creative-ae9 2>/dev/null)"
echo "--- install"
command -v dkms >/dev/null && dkms status 2>/dev/null | grep -i ae9
command -v rpm >/dev/null && rpm -qa 2>/dev/null | grep -i creative-ae9
command -v dpkg-query >/dev/null && dpkg-query -W 2>/dev/null | grep -i creative-ae9
command -v pacman >/dev/null && pacman -Q 2>/dev/null | grep -i creative-ae9
echo "--- firmware"
fw=$(command -v ae-get-firmware || echo "$REPO/scripts/ae-get-firmware.sh")
if [ -x "$fw" ]; then "$fw" --check 2>&1; else echo "(ae-get-firmware not found)"; fi
echo "--- audio stack"
asuser pipewire --version 2>/dev/null | tail -1
asuser wireplumber --version 2>/dev/null | tail -1
amixer -c "$ID" cget name='Driver Health' 2>/dev/null | tail -1 | sed 's/^ *: /Driver Health /'
echo "--- card (lspci)"
lspci -nnk -d 1102: 2>/dev/null
} 2>&1 | redact > "$RDIR/system.txt"
# this boot's driver lines and IOMMU faults (no host name)
{
KPAT="creative.ae9|ae9-full-dump|AMD-Vi|DMAR|IO_PAGE_FAULT"
jl=$(journalctl -k -b -o short-monotonic --no-hostname --no-pager 2>/dev/null |
	grep -iE "$KPAT" | grep -vE "dbg verb|hu_debug")
[ -n "$jl" ] && echo "$jl"
# lines the journal doesn't have (a journald that stopped taking kernel
# lines, or none at all): the kernel's buffer after the journal's last one
last=$(echo "$jl" | grep -o '^\[ *[0-9.]*\]' | tail -1 | tr -d '[] ')
newer=$(dmesg 2>/dev/null | awk -v t="${last:-0}" '{s = $0; sub(/^\[ */, "", s); split(s, a, "]"); if (a[1] + 0 > t + 0) print}' |
	grep -iE "$KPAT" | grep -vE "dbg verb|hu_debug")
if [ -n "$newer" ]; then
	echo "--- newer than the journal's last line (dmesg, the kernel's own buffer: not written to the journal yet, or a journald that stopped taking kernel lines)"
	echo "$newer"
fi
# how the last boot left the card (a dark card after a warm reboot)
echo "--- previous boot: the driver's last 40 lines"
journalctl -k -b -1 -o short-monotonic --no-hostname --no-pager 2>/dev/null |
	grep -iE "creative.ae9" | grep -vE "dbg verb|hu_debug" | tail -40
} | redact > "$RDIR/kernel-log.txt"
TGZ=$LOGS/$PFX-report-$STAMP.tar.gz
chown -R "$U": "$RDIR"
tar -C "$LOGS" --owner=0 --group=0 --numeric-owner -czf "$TGZ" "$PFX-report-$STAMP"
chown "$U": "$TGZ"
echo "saved $RDIR/ (to read)"
echo "and   $TGZ (attach this one to your issue)"
[ -z "$OLDNOTE" ] || echo "$OLDNOTE"
