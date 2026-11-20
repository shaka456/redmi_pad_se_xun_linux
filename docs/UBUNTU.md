# Ubuntu 26.10 on xun (slot B)

Alongside the Alpine reference rootfs (slot A, `userdata` p91), the tablet can
boot a full Ubuntu 26.10 desktop from its own ext4 partition on the eMMC.
This is the "real dual boot": slot A = Android, slot B = Ubuntu on p92.

## Layout

| Item | Value |
| --- | --- |
| Slot B kernel | `boot_b` (`mmcblk*p86`) — the same mainline 7.2.1-xun build, with an initramfs that prefers p92 |
| Root partition | `mmcblk*p92`, label `droidspaces-root`, ext4, 64 GiB |
| Slot A | Android, untouched (`userdata` p91 was shrunk from 177 GiB to 113 GiB) |
| microSD | not needed for booting Ubuntu anymore |

The GPT edit (shrink p91, add p92) has its original backup at
`/root/gpt-backup-pre-userdata.bin` on the device. The p91 `PARTUUID`,
`PARTNAME` and type GUID were preserved.

## Initramfs: how p92 is selected

`build/patches/initramfs-xun-ubuntu-img.patch` makes `find_root()` probe, in
order:

1. `/dev/mmcblk*p92` with ext4 label `droidspaces-root` (the Ubuntu root) —
   the glob covers `mmcblk0` vs `mmcblk1` enumeration swapping between boots.
2. `/sd/rootfs.img` on the SD card's exFAT partition (old image-based test).
3. `/dev/mmcblk*p3` labelled `droidspaces-root` (the Alpine partition).

`build-xun.sh` applies the patch (idempotently) before building the initramfs;
this is how the boot image that selects p92 gets made.

## Rootfs migration

Ubuntu was populated into p92 from the live system with:

```sh
mount -t ext4 /dev/mmcblk1p92 /mnt/p92
rsync -aHAX --numeric-ids \
  --exclude='/proc/*' --exclude='/sys/*' --exclude='/dev/*' \
  --exclude='/run/*' --exclude='/tmp/*' --exclude='/mnt/*' --exclude='/media/*' \
  / /mnt/p92/
```

`-aHAX --numeric-ids` is essential: it preserves permissions, ownership,
timestamps, symlinks, hardlinks, ACLs and xattrs (SELinux labels/xattrs) so the
copy is a faithful rootfs, not just a pile of files.

## Audio under systemd (the important part)

Ubuntu's ALSA (26.10) **cannot import the Alpine UCM2 profile** shipped in
`build/ucm2/Qualcomm/sm6225/xun/HiFi.conf` — it fails with:

```
cdev is not defined
failed to parse value 'PlaybackPCM'   (with ${CardId})
```

So UCM is bypassed for Ubuntu and the same switches are driven directly with
`amixer`, via a user systemd unit:

| File (this repo) | Installed as |
| --- | --- |
| `build/ubuntu-extras/xun-audio-setup` | `/usr/local/sbin/xun-audio-setup` (root:root 0755) |
| `build/ubuntu-extras/systemd-user/xun-audio.service` | `~/.config/systemd/user/xun-audio.service` (gustavo) |

`xun-audio.service` is a `Type=oneshot` unit with `Before=pipewire.service`,
`WantedBy=default.target`, enabled for gustavo. It runs after a 2 s delay (so
the sound card has probed) and sets:

```
RX_CODEC_DMA_RX_0 Audio Mixer MultiMedia1 = on
AUX_RDAC = on
CLSH PA  = on                 # class-D amplifier; without it you only get pops
RX_MACRO RX0/RX1 MUX = AIF1_PB
RX INT2_1 MIX1 INP0/INP1 = RX0/RX1
```

Result: `hw:0,0` opens at 48 kHz/2ch, PipeWire creates the sink
`Audio Interno Pro` (no more "Dummy Output"), and sound works from boot.

Notes:
- The "Front Right" half of the `MultiMedia1` switch is switched off again by
  the AudioReach/q6apm DSP when no stereo graph is loaded — harmless; audio
  still comes out of the one physically working speaker.
- GNOME's sound test may report "0 speakers" because the DSP does not expose a
  channel count to the desktop, even though sound is audible.
- Only **one of the four speakers** works in mainline (SIA8159/OWI limitation,
  see `SPEAKERS-LIMITATION.md`) — unchanged by this setup.
- `linux-firmware` updates replace `board-2.bin` with a `.zst` copy in
  `/lib/firmware/ath10k/WCN3990/hw1.0/`; our uncompressed xun files live in
  `hw1.0/xiaomi-xun/` and are copied over at boot by the initramfs.

## Unattended upgrades

`unattended-upgrades` installs generic `linux-image/headers/modules 7.3.0-*`
packages into p92. They are **not used** (the boot kernel is our 7.2.1-xun in
`boot_b`), but they waste space. They can be removed with `apt purge` and
future installs blocked via `/etc/apt/apt.conf.d/` `Package-Blacklist`.

## Files

| File | Role |
| --- | --- |
| `docs/SESSION.md` | Power key / suspend (Alpine reference) |
| `docs/USB-MODES.md` | USB gadget vs host |
| `docs/MEDIA.md` | Music indexing and Venus status |
| `docs/TIME.md` | chrony clock sync |
| `docs/SPEAKERS-LIMITATION.md` | Why only 1 of 4 speakers works |
| `docs/UBUNTU.md` | This document |
