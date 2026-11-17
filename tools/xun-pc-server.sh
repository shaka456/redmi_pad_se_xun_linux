#!/usr/bin/env bash
set -Eeuo pipefail

# Serve the xun Alpine/Wi-Fi files over the USB ECM link and keep the process
# in the foreground. Run this script on the Linux PC connected to the tablet.
# Stop it with Ctrl-C; the files remain staged in XUN_SERVE_DIR.

PC_USB_IF=${PC_USB_IF:-enp0s20u1}
PC_NET_IF=${PC_NET_IF:-eno1}
USB_PC_IP=${USB_PC_IP:-172.16.42.2}
USB_NET=${USB_NET:-172.16.42.0/24}
PORT=${PORT:-8000}
SCRIPT_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
PROJECT_DIR=$(cd "$SCRIPT_DIR/.." && pwd)
XUN_SERVE_DIR=${XUN_SERVE_DIR:-/tmp/xun-serve}

die() { echo "xun-pc-server: $*" >&2; exit 1; }
need() { command -v "$1" >/dev/null 2>&1 || die "missing command: $1"; }

need sudo
need ip
need nft
need python3
need curl

PC=/home/deck
REMOTE_PROJECT=$PC/redmi_pad_se_xun_linux/build
DAEMONS=$PC/xun-daemons
FIRMWARE=$REMOTE_PROJECT/firmware/ath10k/WCN3990/hw1.0/xiaomi-xun

mkdir -p "$XUN_SERVE_DIR/rmtfs" "$XUN_SERVE_DIR/qrtr/include" \
         "$XUN_SERVE_DIR/ath10k/WCN3990/hw1.0"

# Keep the source tree needed to rebuild the daemon inside Alpine.
cp "$DAEMONS/rmtfs/"*.c "$DAEMONS/rmtfs/"*.h "$DAEMONS/rmtfs/Makefile" \
   "$XUN_SERVE_DIR/rmtfs/"
cp "$DAEMONS/qrtr/include/libqrtr.h" "$XUN_SERVE_DIR/qrtr/include/"

# Keep the verified xun WLAN files and the latest startup script available.
cp "$FIRMWARE/board-2.bin" "$XUN_SERVE_DIR/ath10k/WCN3990/hw1.0/"
cp "$FIRMWARE/firmware-5.bin" "$XUN_SERVE_DIR/ath10k/WCN3990/hw1.0/"
cp "$REMOTE_PROJECT/device/etc/local.d/60-modem.start" "$XUN_SERVE_DIR/"

# Configure the USB side and forwarding. Existing rules are harmlessly ignored.
sudo ip link set "$PC_USB_IF" up
sudo ip addr replace "$USB_PC_IP/24" dev "$PC_USB_IF"
sudo sysctl -w net.ipv4.ip_forward=1 >/dev/null
sudo nft list table ip xun_nat >/dev/null 2>&1 || sudo nft add table ip xun_nat
sudo nft list chain ip xun_nat forward >/dev/null 2>&1 || \
  sudo nft 'add chain ip xun_nat forward { type filter hook forward priority 0; policy accept; }'
sudo nft list chain ip xun_nat postrouting >/dev/null 2>&1 || \
  sudo nft 'add chain ip xun_nat postrouting { type nat hook postrouting priority 100; policy accept; }'
sudo nft add rule ip xun_nat forward iifname "$PC_USB_IF" oifname "$PC_NET_IF" accept 2>/dev/null || true
sudo nft add rule ip xun_nat forward iifname "$PC_NET_IF" oifname "$PC_USB_IF" ct state established,related accept 2>/dev/null || true
sudo nft add rule ip xun_nat postrouting oifname "$PC_NET_IF" ip saddr "$USB_NET" masquerade 2>/dev/null || true

# Forward DNS requests from Alpine to the upstream router/public resolvers.
if command -v dnsmasq >/dev/null 2>&1; then
  sudo pkill -f 'dnsmasq.*listen-address=172\.16\.42\.2' 2>/dev/null || true
  sudo dnsmasq --no-daemon --keep-in-foreground --bind-interfaces \
    --interface="$PC_USB_IF" --listen-address="$USB_PC_IP" \
    --server=1.1.1.1 --server=8.8.8.8 \
    --no-dhcp-interface="$PC_USB_IF" >/tmp/xun-dnsmasq.log 2>&1 &
  DNS_PID=$!
else
  DNS_PID=
fi

echo "Serving: $XUN_SERVE_DIR"
echo "Tablet HTTP URL: http://$USB_PC_IP:$PORT/"
echo "USB interface: $PC_USB_IF ($USB_PC_IP)"
echo "Press Ctrl-C to stop the server."

cleanup() {
  [ -n "${DNS_PID:-}" ] && sudo kill "$DNS_PID" 2>/dev/null || true
}
trap cleanup EXIT INT TERM

cd "$XUN_SERVE_DIR"
exec python3 -m http.server "$PORT" --bind 0.0.0.0
