#!/usr/bin/env bash
# Build one Eyelash Corne firmware in ZMK's Docker image and flash it to a
# nice!nano in UF2 bootloader mode (the NICENANO drive).
#
# Usage: flash.sh [dongle|left|right|reset] [--build-only | --no-build]
#   dongle (default)  eyeslash_corne_central_dongle + dongle_display, Studio on
#   left | right      eyeslash_corne_peripheral_{left,right} + nice_view
#   reset             settings_reset (erases pairing and saved settings)
#   --build-only      build, don't flash
#   --no-build        flash the last build of the target
#
# Env: ZMK_WS  west workspace (default ~/zmk-corne-ws); kept outside the repo
#              because the repo's zephyr/ folder clashes with west's checkout.
set -euo pipefail

target=dongle build=1 flash=1
for a in "$@"; do
	case $a in
	dongle | left | right | reset) target=$a ;;
	--build-only) flash=0 ;;
	--no-build) build=0 ;;
	-h | --help)
		sed -n '/^set -/q;2,$s/^# \{0,1\}//p' "$0"
		exit 0
		;;
	*)
		echo "unknown argument: $a (try --help)" >&2
		exit 2
		;;
	esac
done

REPO=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
WS=${ZMK_WS:-$HOME/zmk-corne-ws}
UF2=$WS/build/$target/zephyr/zmk.uf2
LOG=${TMPDIR:-/tmp}/zmk-$target-build.log

snippet='' extra=''
case $target in
dongle)
	shield='eyeslash_corne_central_dongle dongle_display'
	snippet='-S studio-rpc-usb-uart'
	extra='-DCONFIG_ZMK_STUDIO=y -DCONFIG_ZMK_STUDIO_LOCKING=y'
	;;
left | right) shield="eyeslash_corne_peripheral_$target nice_view" ;;
reset) shield=settings_reset ;;
esac

if ((build)); then
	update=0
	mkdir -p "$WS/config"
	if [ ! -d "$WS/.west" ] || ! cmp -s "$REPO/config/west.yml" "$WS/config/west.yml"; then
		cp "$REPO/config/west.yml" "$WS/config/west.yml"
		update=1
		echo "west.yml changed or workspace new: running west update (first run takes minutes)"
	fi
	echo "building $target ($shield) -> $LOG"
	if ! docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp \
		-e UPDATE="$update" -e TARGET="$target" -e SHIELD="$shield" -e SNIPPET="$snippet" -e EXTRA="$extra" \
		-v "$WS":/work -v "$REPO":/repo:ro -w /work zmkfirmware/zmk-build-arm:stable bash -c '
			set -e
			[ -d .west ] || west init -l config
			[ "$UPDATE" = 0 ] || west update
			west zephyr-export >/dev/null
			west build -p -s zmk/app -d "build/$TARGET" -b nice_nano//zmk $SNIPPET -- \
				-DZMK_CONFIG=/repo/config -DZMK_EXTRA_MODULES=/repo -DSHIELD="$SHIELD" $EXTRA' >"$LOG" 2>&1; then
		grep -nE 'error|Error|FAILED' "$LOG" | tail -20 || true
		tail -20 "$LOG"
		echo "BUILD FAILED: full log in $LOG" >&2
		exit 1
	fi
	grep -E '^ *(FLASH|RAM):' "$LOG" || true
fi

[ -f "$UF2" ] || {
	echo "no build at $UF2; run without --no-build" >&2
	exit 1
}

# Adafruit nRF52 bootloader 0.6.x rejects blocks past 0xAD000: the copy would
# "succeed" but the board would never leave the bootloader.
python3 - "$UF2" <<'PY'
import struct, sys
data = open(sys.argv[1], "rb").read()
end = max(sum(struct.unpack_from("<II", data, off + 12)) for off in range(0, len(data), 512))
print(f"image ends at {end:#x} (bootloader limit 0xad000)")
sys.exit(end > 0xAD000)
PY

((flash)) || {
	echo "built $UF2"
	exit 0
}

# Block device of the NICENANO drive, or nothing. udev's probe of the bootloader's
# drive sometimes fails and leaves no by-label link; the desktop automounter still
# mounts it under its label.
find_drive() {
	if [ -e /dev/disk/by-label/NICENANO ]; then
		readlink -f /dev/disk/by-label/NICENANO
	else
		findmnt -rn -o SOURCE,TARGET | awk '$2 ~ /\/NICENANO$/ { print $1; exit }'
	fi
}

blk=$(find_drive)
if [ -z "$blk" ]; then
	echo ">>> Put the $target into bootloader mode: double-press its reset button. Waiting up to 5 minutes."
	for _ in $(seq 300); do
		blk=$(find_drive)
		[ -n "$blk" ] && break
		sleep 1
	done
	[ -n "$blk" ] || {
		echo "NICENANO drive never appeared" >&2
		exit 1
	}
fi
mnt=''
for _ in $(seq 10); do # give the desktop automounter a moment
	mnt=$(findmnt -n -o TARGET -S "$blk" || true)
	[ -n "$mnt" ] && break
	sleep 0.5
done
if [ -z "$mnt" ]; then
	udisksctl mount -b "$blk" --no-user-interaction >/dev/null
	mnt=$(findmnt -n -o TARGET -S "$blk")
fi
grep -m1 Board-ID "$mnt/INFO_UF2.TXT" || true

echo "flashing $UF2 -> $mnt"
cp "$UF2" "$mnt/"
sync 2>/dev/null || true # the drive may vanish mid-sync once the bootloader reboots

for _ in $(seq 60); do
	[ -e "$blk" ] || break
	sleep 1
done
if [ -e "$blk" ]; then
	echo "NICENANO is still there after 60 s: the bootloader did not accept the image." >&2
	echo "Double-press reset again for a fresh bootloader session and rerun with --no-build." >&2
	exit 1
fi
echo "flashed: drive gone, board rebooted"

if [ "$target" = dongle ]; then
	for _ in $(seq 15); do
		grep -qx 615e /sys/bus/usb/devices/*/idProduct 2>/dev/null && {
			echo "dongle is back on USB as 1d50:615e"
			exit 0
		}
		sleep 1
	done
	echo "warning: dongle did not re-enumerate as 1d50:615e within 15 s" >&2
	exit 1
fi
