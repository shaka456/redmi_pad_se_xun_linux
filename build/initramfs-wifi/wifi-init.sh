#!/bin/sh
# Bring wlan0 up from the initramfs (xun / WCN3990).
# ath10k needs the modem DSP, which loads wlanmdsp.mbn through rmtfs + tqftpserv.
# Only the DEVICE is created here; a later distro claims it with its own manager.
log() { echo "xun-wifi: $*" >/dev/kmsg; }

# Android GPT labels are not exposed in Linux; create the by-partlabel links
# that rmtfs expects (read-only symlinks into sysfs).
mkdir -p /dev/disk/by-partlabel
resolve() {
	name=$1
	for f in /sys/class/block/mmcblk*/mmcblk*p*/uevent; do
		[ -r "$f" ] || continue
		if grep -q "^PARTNAME=$name$" "$f"; then
			dev=$(sed -n 's/^DEVNAME=//p' "$f")
			[ -n "$dev" ] && { ln -sfn "/dev/$dev" "/dev/disk/by-partlabel/$name"; return 0; }
		fi
	done
	return 1
}
for n in fsg fsc modemst1 modemst2 persist; do resolve "$n"; done

# ath10k board table + API-5 firmware (already staged in the initramfs).
W=/lib/firmware/ath10k/WCN3990/hw1.0
X=$W/xiaomi-xun
mkdir -p "$W" "$X"
for f in board.bin board-2.bin firmware-5.bin; do
	[ -f "$X/$f" ] && cp "$X/$f" "$W/$f"
done

log "starting rmtfs"
/usr/bin/rmtfs -r -P -s >/dev/kmsg 2>&1 &
sleep 2
if [ -e /sys/class/remoteproc/remoteproc0/state ]; then
	log "starting modem DSP"
	echo start >/sys/class/remoteproc/remoteproc0/state 2>/dev/null
fi
sleep 5
mkdir -p /var/lib/tqftpserv/readwrite
/usr/bin/tqftpserv >/dev/kmsg 2>&1 &
sleep 5
# Re-probe ath10k now that the DSP serves the WLAN firmware over QMI.
# Wait long enough after tqftpserv so the DSP is ready (else: capability 90).
if [ -e /sys/bus/platform/drivers/ath10k_snoc ]; then
	echo c800000.wifi >/sys/bus/platform/drivers/ath10k_snoc/unbind 2>/dev/null
	sleep 1
	echo c800000.wifi >/sys/bus/platform/drivers/ath10k_snoc/bind 2>/dev/null
fi

# Wait for the interface.  No association, no NetworkManager here.
n=0
while [ ! -e /sys/class/net/wlan0 ] && [ "$n" -lt 120 ]; do
	sleep 1
	n=$((n + 1))
done
if [ -e /sys/class/net/wlan0 ]; then
	log "wlan0 LISTO en ${n}s"
	echo ready >/run/xun-wlan0 2>/dev/null || true
else
	log "wlan0 FALLÓ (timeout ${n}s)"
	echo timeout >/run/xun-wlan0 2>/dev/null || true
fi
