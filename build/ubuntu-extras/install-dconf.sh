#!/bin/sh
# Install xun GNOME dconf defaults (power key -> suspend) into a rootfs.
set -e
ROOT="${1:-/}"
mkdir -p "$ROOT/etc/dconf/db/local.d" "$ROOT/etc/dconf/profile"
install -m 644 "$(dirname "$0")/dconf/db/local.d/00-xun" \
	"$ROOT/etc/dconf/db/local.d/00-xun"
install -m 644 "$(dirname "$0")/dconf/profile/user" \
	"$ROOT/etc/dconf/profile/user"
chroot "$ROOT" dconf update 2>/dev/null || true
echo "dconf instalado"
