#!/bin/sh
# Make the xun power key suspend instead of showing the logout/shutdown dialog.
# PowerDevil already grabs handle-power-key via logind, so no logind.conf change
# is needed. Plasma 6.8 enum: PowerButtonAction::Sleep = 1, SleepMode::S2Ram = 1.
set -e
ROOT="${1:-/}"
HERE=$(cd "$(dirname "$0")" && pwd)
FILE="$HERE/powerdevilrc"

# System-wide default (any user) plus the main user's config.
install -d -m 755 "$ROOT/etc/xdg"
install -m 644 "$FILE" "$ROOT/etc/xdg/powerdevilrc"
if [ -d "$ROOT/home/gustavo" ]; then
	install -d -m 700 "$ROOT/home/gustavo/.config"
	install -m 644 "$FILE" "$ROOT/home/gustavo/.config/powerdevilrc"
	chown 1000:1000 "$ROOT/home/gustavo/.config/powerdevilrc" 2>/dev/null || true
fi
echo "power key -> suspend instalado"
