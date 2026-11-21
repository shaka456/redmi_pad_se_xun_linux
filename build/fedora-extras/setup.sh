#!/bin/sh
# Ajustes userspace para el rootfs Fedora KDE en xun (p91/Linux/Fedora/rootfs).
# El firmware (WiFi/BT/touch/topology) ya viaja embebido en el kernel/initramfs;
# aqui solo se instala lo que necesita el userspace: UCM2, regla tactil, fstab.
set -e
ROOT="${1:-/}"
HERE=$(cd "$(dirname "$0")" && pwd)

echo "== fstab =="
cat > "$ROOT/etc/fstab" <<'FSTAB'
# xun: el initramfs monta la root (p91, ext4). No hay montajes adicionales.
FSTAB

echo "== UCM2 (audio) =="
UCM="$HERE/ucm2.tar"
[ -f "$UCM" ] || UCM="$HERE/../ubuntu-extras/ucm2-final/ucm2.tar"
mkdir -p "$ROOT/usr/share/alsa"
tar -C "$ROOT/usr/share/alsa" -xf "$UCM"
chmod -R a+rX "$ROOT/usr/share/alsa/ucm2"

echo "== topology AudioReach =="
mkdir -p "$ROOT/usr/lib/firmware/qcom/sm4250"
install -m 644 "$HERE/SM6225-Xun-tplg.bin" \
	"$ROOT/usr/lib/firmware/qcom/sm4250/SM6225-Xun-tplg.bin"

echo "== calibracion tactil FT8203 =="
mkdir -p "$ROOT/etc/udev/rules.d"
install -m 644 "$HERE/99-xun-touch.rules" "$ROOT/etc/udev/rules.d/99-xun-touch.rules"

echo "== SELinux permissive (bring-up) =="
if [ -f "$ROOT/etc/selinux/config" ]; then
	sed -i 's/^SELINUX=enforcing/SELINUX=permissive/' "$ROOT/etc/selinux/config"
fi

echo "== hostname =="
echo xun-fedora > "$ROOT/etc/hostname"
grep -q 'xun-fedora' "$ROOT/etc/hosts" || echo '127.0.1.1 xun-fedora' >> "$ROOT/etc/hosts"

echo "listo"
