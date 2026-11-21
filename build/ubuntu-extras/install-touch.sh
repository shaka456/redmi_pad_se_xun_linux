#!/bin/sh
# Install the FT8203 libinput calibration on an Ubuntu rootfs.
# Without it the touch X axis is offset ~30px on this panel.
set -e
ROOT="${1:-/}"
mkdir -p "$ROOT/etc/udev/rules.d"
install -m 644 "$(dirname "$0")/udev/rules.d/99-xun-touch.rules" \
	"$ROOT/etc/udev/rules.d/99-xun-touch.rules"
echo "touch calibration instalada"
