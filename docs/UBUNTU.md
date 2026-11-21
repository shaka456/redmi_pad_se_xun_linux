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

Result: `hw:0,0` opens at 48 kHz/2ch. **But the sink is not enough**: by default
PipeWire/WirePlumber uses ALSA Card Profile (ACP) on this card, cannot import a
valid UCM2 profile, and exposes only **"Dummy Output"**. Ubuntu 26.10 needs an
extra WirePlumber rule to disable ACP for the platform sound card:

| File (this repo) | Installed as |
| --- | --- |
| `build/ubuntu-extras/wireplumber/99-xun-audio.conf` | `/etc/wireplumber/wireplumber.conf.d/99-xun-audio.conf` |

```
monitor.alsa.rules = [
  {
    matches = [ { device.name = "alsa_card.platform-sound" } ]
    actions = { update-props = {
      api.alsa.use-acp = false
      api.alsa.acp.device = false
    } }
  }
]
```

After `systemctl --user restart wireplumber.service`, `wpctl status` shows a
real sink **`Audio Interno`** (id varies) backed by `api.alsa.path = hw:0,0`.
Verify with:

```sh
wpctl get-volume @DEFAULT_AUDIO_SINK@
pw-play /tmp/tone.wav
```

Status of the bring-up: the sink is created and the ALSA switches are correct,
but **audible output is still not confirmed** on the current build — this is
the remaining audio issue. Do not assume "sink exists" means "sound works".

Notes:
- The "Front Right" half of the `MultiMedia1` switch is switched off again by
  the AudioReach/q6apm DSP when no stereo graph is loaded. The working speaker
  is on the left channel; a mono tone must be played as stereo (duplicate the
  sample to both channels) or it will be silence.
- `amixer -c 0 sget 'stream0.vol_ctrl0 MultiMedia1 Playback Volu'` reports a
  bogus `[8192.00dB]` at 8192/65535; do not trust the dB value, use the percent.
- GNOME's sound test may report "0 speakers" because the DSP does not expose a
  channel count to the desktop.
- Only **one of the four speakers** works in mainline (SIA8159/OWI limitation,
  see `SPEAKERS-LIMITATION.md`) — unchanged by this setup.
- `linux-firmware` updates replace `board-2.bin` with a `.zst` copy in
  `/lib/firmware/ath10k/WCN3990/hw1.0/`; our uncompressed xun files live in
  `hw1.0/xiaomi-xun/` and are copied over at boot by the initramfs.

## Snap / snapd on xun

snapd used to be masked because its self-refresh got stuck in a restart loop.
The root cause was in **our kernel**, not in snapd: `CONFIG_SQUASHFS` had only
ZLIB enabled, while snaps are squashfs images compressed with **xz**, **lzo**
(the Ubuntu 26.10 seed uses lzo + xz), zstd or lz4. Mounting a snap failed with
`wrong fs type, bad option, bad superblock on /dev/loopN`, snapd declared the
system unsupported and the self-refresh looped (~1.5 GB peak RSS).

`build/config/xun.config` now enables:

```
CONFIG_SQUASHFS_XZ=y
CONFIG_SQUASHFS_ZSTD=y
CONFIG_SQUASHFS_LZO=y
CONFIG_SQUASHFS_LZ4=y
CONFIG_SQUASHFS_XATTR=y
CONFIG_SECURITY_APPARMOR=y
CONFIG_LSM="landlock,lockdown,yama,loadpin,safesetid,ipe,apparmor,bpf"
```

AppArmor is required for confinement; `CONFIG_LSM` must list it explicitly.
After reflashing `boot_b`, the units had to be unmasked again:

```sh
systemctl unmask snapd.service snapd.socket snapd.apparmor.service \
  snapd.seeded.service snapd.snap-repair.service snapd.snap-repair.timer \
  snapd.mounts.target snapd.mounts-pre.target snapd.system-shutdown.service
systemctl enable --now snapd.socket snapd.service snapd.apparmor.service
```

The rootfs came from a squashfs, which had stripped the file capabilities of
`snap-confine` — snaps then failed with `cap_dac_override not found`. Restore
them the same way the snapd postinst does:

```sh
setcap -q - /usr/lib/snapd/snap-confine < /usr/lib/snapd/snap-confine.caps
```

After that, the seeded snaps install on first boot (`snap wait system
seed.loaded` confirms it) and **Ubuntu Software is the `snap-store` snap** —
no need for the deb `gnome-software`. The ratings provider may log gRPC errors
connecting to `ratings.ubuntu.com:43312`; that is cosmetic.

## Time / GNOME Settings (chrony)

`systemd-timedated` (used by GNOME Settings) delegates NTP to
`chrony.service` on this system. If `/etc/chrony/chrony.conf` is missing,
chrony exits with `Could not open /etc/chrony/chrony.conf`, `timedatectl
set-ntp true` silently does nothing and the clock stays at the ISO/OEM date
(2026-10-02), ~49 days slow. Restore the xun config:

```
server time.google.com iburst
initstepslew 30 time.google.com
driftfile /var/lib/chrony/chrony.drift
rtcsync
makestep 1.0 3
cmdport 0
```

Then `systemctl restart chrony.service`. Verify `timedatectl` shows
`System clock synchronized: yes` and `NTP service: active`, and
`sudo chronyc sources` shows `^* time.google.com`. The RTC on xun is not
battery-backed reliably, so the initial step is required.

## /tmp and zram

`/tmp` is a **tmpfs** (RAM), mounted by systemd's `tmp.mount`. The drop-in
`build/ubuntu-extras/tmp-mount.d/10-xun.conf` makes it explicit:
`mode=1777,strictatime,nosuid,nodev,size=50%,nr_inodes=1048576`. With 7.4 GiB
RAM that yields a ~3.7 GiB `/tmp`.

There is no flash swap. zram is provided by a best-effort oneshot service,
mirroring the Alpine `15-zram.start` script:

| File (this repo) | Installed as |
| --- | --- |
| `build/ubuntu-extras/xun-zram-setup` | `/usr/local/sbin/xun-zram-setup` (root:root 0755) |
| `build/ubuntu-extras/systemd-system/xun-zram.service` | `/etc/systemd/system/xun-zram.service` (enabled) |

It creates a 2 GiB `lzo-rle` zram device (the only algorithms this kernel
offers), enables it as priority-100 swap and sets `vm.swappiness=120`. A
failure never blocks boot. Verify with `cat /proc/swaps` and `zramctl`.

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
| `build/ubuntu-extras/` | Ubuntu-only extras: audio unit, snap fixes, zram, tmp drop-in |
| `build/config/xun.config` | Kernel config (squashfs compressors, AppArmor, Landlock, drivers) |
