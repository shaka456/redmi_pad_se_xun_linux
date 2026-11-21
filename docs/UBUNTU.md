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

## Audio on Ubuntu 26.10 — the real fix (UCM2, not ACP bypass)

**Sound works.** The fix is to install a **complete, readable UCM2 profile
tree** so that ALSA Card Profile (ACP) / WirePlumber can import it. The
previous attempts (driving `amixer` by hand, and disabling ACP with a
WirePlumber rule) were wrong turns: they create a sink but `Dummy Output` or
silence. Do **not** disable ACP.

The card is named `SM6225-Xun` (long name `SM6225-Xun`, driver `sm4250`), and
ACP looks up `/usr/share/alsa/ucm2/conf.d/sm4250/SM6225-Xun.conf`. That file
must exist, must be **world-readable**, and the top-level `ucm.conf`, the
`codecs/`, `lib/` and `Qualcomm/sm6225/xun/HiFi.conf` files must all be present.

| File (this repo) | Installed as |
| --- | --- |
| `build/ubuntu-extras/ucm2-final/ucm2.tar` | `/usr/share/alsa/ucm2/` (full tree, root:root, dirs 755 / files 644) |
| `build/firmware/qcom/sm4250/SM6225-Xun-tplg.bin` | `/lib/firmware/qcom/sm4250/SM6225-Xun-tplg.bin` (root:root 0644) |
| `build/ubuntu-extras/install-audio.sh` | helper that installs both into a rootfs |

Apply with:

```sh
sudo build/ubuntu-extras/install-audio.sh /
systemctl --user restart wireplumber.service
```

Verify:

```sh
alsaucm -c SM6225-Xun set _verb HiFi   # must not print an error
wpctl status                            # sink: "Audio Interno Speaker"
pw-play /tmp/tone.wav                   # audible
```

Result: sink **`Audio Interno Speaker`** (source `Audio Interno Internal
microphone`), `hw:0,0` at 48 kHz/2ch, sound audible from boot. The UCM `Speaker`
device enables the correct path: `LO Switch`, `AUX_RDAC`, `RX0/RX1` macro muxes
and `RX INT2_1 MIX1 INP0/INP1` — so the separate `xun-audio.service`/`amixer`
hack is not required (leave it installed; it is harmless).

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
- Do not install a WirePlumber rule with `api.alsa.use-acp = false` — it was
  tried and only produced a silent `Audio Interno` sink / `Dummy Output`.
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
| `build/ubuntu-extras/` | Ubuntu-only extras: audio, zram, tmp drop-in, dconf |
| `build/ubuntu-extras/install-audio.sh` | Install full UCM2 tree + AudioReach topology (the real audio fix) |
| `build/ubuntu-extras/install-dconf.sh` | Install GNOME dconf defaults (power key → suspend) |
| `build/ubuntu-extras/install-xdg-dirs.sh` | Create Gustavo's library folders in Spanish (Descargas, Documentos, Imágenes, Música, Vídeos, …) |
| `build/ubuntu-extras/install-touch.sh` | Install the FT8203 libinput X-axis calibration (`99-xun-touch.rules`) |
| `build/config/xun.config` | Kernel config (squashfs compressors, AppArmor, Landlock, drivers) |

## Power key in GNOME

A short press of the power key **suspends** instead of showing the shutdown
dialog. Set for the user with `gsettings set
org.gnome.settings-daemon.plugins.power power-button-action 'suspend'` (needs
the session `DBUS_SESSION_BUS_ADDRESS`), and permanently via the system dconf
database installed by `build/ubuntu-extras/install-dconf.sh`:

```
/etc/dconf/profile/user:      user-db:user / system-db:local
/etc/dconf/db/local.d/00-xun: power-button-action='suspend'
                              sleep-inactive-ac-type='nothing'
```

`sleep-inactive-ac-type='nothing'` keeps the tablet awake on external power so
the USB gadget (ECM network + ACM console) survives. The shutdown dialog is
still in the quick settings menu, and `loginctl poweroff` still works.

## User folders (Spanish)

Gustavo's XDG user directories are in Spanish, created by
`build/ubuntu-extras/install-xdg-dirs.sh` and declared in
`~/.config/user-dirs.dirs`: `Escritorio`, `Descargas`, `Documentos`, `Imágenes`,
`Música`, `Vídeos`, `Plantillas`, `Público`, `Proyectos` (plus `Capturas de
pantalla`). Verify with `xdg-user-dir DOWNLOAD` → `/home/gustavo/Descargas`.

## Touchscreen calibration

The FT8203 touch X axis does not cover 0..1199 but 30..1199 on this panel, so
libinput needs an affine calibration matrix. Without it taps land ~30 px to the
right of the finger. The same rule is used on the Alpine rootfs and is installed
on Ubuntu by `build/ubuntu-extras/install-touch.sh`:

```
/etc/udev/rules.d/99-xun-touch.rules:
ACTION=="add|change", KERNEL=="event*", ATTRS{name}=="Focaltech FT8203 Touchscreen", \
  ENV{LIBINPUT_CALIBRATION_MATRIX}="1.0257 0 -0.0257 0 1 0"
```

Verify under GNOME with `libinput debug-events` (or draw with a finger in Pinta):
the stroke must land exactly under the touch point.
