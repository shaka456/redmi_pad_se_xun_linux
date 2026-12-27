#!/bin/sh
# Install the xun suspend proxy on the tablet (EndeavourOS / Plasma rootfs).
# Run as root. See docs/SUSPEND-PROXY.md for the full rationale.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)

install -d -m 755 /etc/systemd/system/systemd-suspend.service.d /etc/polkit-1/rules.d
install -m 755 "$HERE/xun-suspend-proxy" /usr/local/bin/xun-suspend-proxy
install -m 644 "$HERE/override.conf" /etc/systemd/system/systemd-suspend.service.d/override.conf
install -m 644 "$HERE/99-xun-nm-sleep.rules" /etc/polkit-1/rules.d/99-xun-nm-sleep.rules

# Conflicting handlers from earlier iterations (idempotent).
systemctl disable --now xun-power-saver.service 2>/dev/null || true
systemctl --user disable --now tabletd.service 2>/dev/null || true

systemctl daemon-reload
systemctl restart polkit.service

echo "xun suspend proxy instalado. Verificar:"
echo "  systemctl cat systemd-suspend.service | tail -6"
echo "  cat /sys/power/suspend_stats/success   # debe permanecer en 0"
