#!/bin/sh
# Installs the Corne dongle clock and weather sync as a login service.
#   curl -fsSL https://raw.githubusercontent.com/prdlk/zmk-corne-dongle/main/install.sh | sh
# Options for dongle-sync.py go after `sh -s --`, e.g. `| sh -s -- --celsius`.
set -eu

TAG="${DONGLE_SYNC_TAG:-dongle-sync-v2026.12.18}"
BASE="https://github.com/prdlk/zmk-corne-dongle/releases/download/$TAG"
RULE=/etc/udev/rules.d/70-corne-dongle.rules

os=$(uname -s)
case "$os" in
  Linux | Darwin) ;;
  *)
    echo "This installer supports Linux and macOS. On Windows, download dongle-sync.py from"
    echo "https://github.com/prdlk/zmk-corne-dongle/releases/tag/$TAG and run: py dongle-sync.py --install"
    exit 1
    ;;
esac

# The systemd unit runs the script with this interpreter, so prefer a path that survives upgrades.
if [ "$os" = Linux ] && [ -x /usr/bin/python3 ]; then
  py=/usr/bin/python3
else
  py=$(command -v python3 || true)
fi
if [ -z "$py" ] || ! "$py" -c 'import sys; sys.exit(sys.version_info < (3, 9))' 2>/dev/null; then
  echo "dongle-sync needs Python 3.9 or newer as python3." >&2
  if [ "$os" = Darwin ]; then
    echo "Install it with: xcode-select --install (or Homebrew: brew install python)" >&2
  else
    echo "Install your distribution's python3 package, e.g. sudo apt install python3" >&2
  fi
  exit 1
fi

fetch() {
  if command -v curl >/dev/null 2>&1; then
    curl -fsSL -o "$2" "$BASE/$1"
  elif command -v wget >/dev/null 2>&1; then
    wget -qO "$2" "$BASE/$1"
  else
    echo "Need curl or wget to download $1" >&2
    exit 1
  fi
}

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

fetch dongle-sync.py "$tmp/dongle-sync.py"

if [ "$os" = Linux ] && [ ! -e "$RULE" ]; then
  if [ "$(id -u)" -eq 0 ]; then
    sudo=
  elif command -v sudo >/dev/null 2>&1; then
    sudo=sudo
  else
    sudo=skip
  fi
  if [ "$sudo" = skip ]; then
    echo "sudo not found: skipping the udev rule; as root, install 70-corne-dongle.rules from"
    echo "$BASE/ to $RULE, then replug the dongle"
  else
    fetch 70-corne-dongle.rules "$tmp/70-corne-dongle.rules"
    echo "Installing the udev rule $RULE (lets your user write to the dongle)"
    $sudo install -Dm644 "$tmp/70-corne-dongle.rules" "$RULE"
    $sudo udevadm control --reload-rules && $sudo udevadm trigger --subsystem-match=hidraw
    echo "If the dongle is already plugged in and the clock doesn't update, unplug and replug it"
  fi
fi

"$py" "$tmp/dongle-sync.py" --install "$@"
