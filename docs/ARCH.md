# Arch Linux ARM on the xun (aarch64)

Third systemd distro in the multiboot set (Ubuntu=dpkg, Fedora=rpm, Arch=pacman).
Rootfs lives at `p91/Linux/Arch/rootfs`; the boot-menu depth-3 support detects it
as `Arch Linux ARM (Linux:/Arch/rootfs)`.

## Why Arch Linux ARM (ALARM), not Arch Linux Ports (drzee.net)

Arch Linux Ports builds its `core`/`extra`/`forge` repos for **ARMv8.2+ with
LSE/atomics** (`-march=armv8.2-a+lse`). On the xun every single binary from
those repos (even `bash`) dies with **SIGILL (rc=132)** under our kernel.

The cause: although the silicon is a real Cortex-A78 (MIDR `0x51af8014`), the
Qualcomm firmware (`xbl`/`ABL`) masks `ID_AA64ISAR0_EL1.Atomic` at EL1, so
`/proc/cpuinfo` reports only `fp asimd evtstrm aes pmull sha1 sha2 crc32 cpuid`
— **no `atomics`**. Fixing that needs firmware/kernel work, so we use ALARM:

> ALARM: "our package repositories work with any ARMv8-a device ... simply
> download the tarball that best fits and supply your own kernel."

We supply our own `7.2.1-xun` kernel — exactly the supported scenario.

## Download and extract

Bootstrap tarball (generic aarch64, ~791 MB) from the TUNA mirror (fast):

```sh
curl -fL -o ArchLinuxARM-aarch64-latest.tar.gz \
  https://mirrors.tuna.tsinghua.edu.cn/archlinuxarm/os/ArchLinuxARM-aarch64-latest.tar.gz
sudo bsdtar -xpf ArchLinuxARM-aarch64-latest.tar.gz -C /mnt/p91/Linux/Arch/rootfs
```

`bsdtar` (from `libarchive-tools` on Ubuntu) preserves xattrs/ACLs. ALARM
extracts directly into the target (no nested `root.aarch64` like drzee.net).

## pacman setup

`pacman.conf` from the tarball already points at ALARM repos
(`core`, `extra`, `alarm`, `aur` → `http://mirror.archlinuxarm.org/$arch/$repo`).
We add:

```ini
IgnorePkg = linux-aarch64 linux-firmware alsa-ucm-conf
```

so upgrades never replace our kernel or overwrite our UCM2/topology.

- `pacman-key --init` + `pacman-key --populate archlinuxarm`
- `pacman -Syu` → systemd 262.2 (must upgrade the base first; the tarball ships
  systemd 261.2 which conflicts with current `systemd-sysvcompat`).

### pacman inside the chroot on p91 (gotcha)

This rootfs is a subdirectory of a bind-mounted ext4 partition. `pacman` fails
with `could not determine root mount point /` / `could not determine cachedir
mount point`. Fix before running pacman in the chroot:

```sh
sudo mount --bind "$R" "$R"          # make / a real mount point
for m in dev proc sys run; do sudo mount --bind /$m "$R/$m"; done
sudo ln -sf /proc/self/mounts "$R/etc/mtab"
# (remount the binds AFTER the self-bind: it clears them)
```

## Packages

101 packages from the CachyOS-derived list (see `INVESTIGACION-ARCH.md`),
filtered against ALARM (only `hwinfo` was unavailable). 763 packages total
after dependencies. Key versions:

| Package | Version |
|---|---|
| plasma-desktop | 6.8.3 |
| pipewire / wireplumber | 1.6.11 / 0.5.19 |
| mesa (freedreno → Adreno 610) | 26.3.1 |
| alsa-ucm-conf | 1.2.16.1 |
| networkmanager | 1.58.1 |
| openssh | 10.6p2 |

## Display manager / on-screen keyboard

Fedora uses **`plasmalogin.service`** (Plasma 6.3+ login manager), not SDDM.
It provides the Qt6 virtual keyboard that works under Wayland — `onboard` is
X11-only and must NOT be used here.

We mirrored that on Arch:

```sh
pacman -S plasma-login-manager
systemctl enable plasmalogin.service
ln -sfn /usr/lib/systemd/system/plasmalogin.service \
  /etc/systemd/system/display-manager.service
```

`qt6-virtualkeyboard` 6.12.0 comes as a Plasma dependency. Wayland-only:
`/usr/share/wayland-sessions/plasma.desktop` (no xsessions dir). SDDM remains
installed but is no longer the display manager.

## Virtual keyboard / on-screen keyboard gotchas (2026-11-22)

The Qt6 virtual keyboard (used by both the plasmalogin greeter and the Plasma
Wayland session — `onboard` is X11-only and must not be used) failed to appear
in the Plasma session. Root causes found on the live rootfs:

1. **Home ownership mismatch**: `/home/gustavo` was owned by `installer` (uid
   1000 from the ALARM bootstrap), while `gustavo` is uid 1001. The session
   could not write its config, so KWin never got `VirtualKeyboardEnabled`.
   Fix: `chown -R gustavo:gustavo /home/gustavo`.
2. **Missing `input` group**: `gustavo` was not in the `input` group, so
   libinput/Qt did not see the touchscreen as an input device. Fix:
   `usermod -aG input gustavo`.
3. Pre-created `~/.config/kwinrc` with:

   ```ini
   [Wayland]
   VirtualKeyboardEnabled=true
   [Compositing]
   Enabled=true
   ```

4. **Autologin** (2026-11-22): since the greeter has no working virtual
   keyboard (cannot log in → no WiFi → no SSH), plasmalogin is configured to
   log in `gustavo` automatically. Drop-in
   `/etc/plasmalogin.conf.d/50-xun-autologin.conf`:

   ```ini
   [Autologin]
   User=gustavo
   Session=plasma.desktop
   Relogin=true
   ```

   This bypasses the greeter entirely: Arch boots straight into the Plasma
   Wayland session, WiFi/SSH come up, and the Qt6 virtual keyboard works in
   the session (where `VirtualKeyboardEnabled=true` applies).

Also generated the `es_MX.UTF-8` locale (`/etc/locale.gen` + `locale-gen`,
`/etc/locale.conf`) to stop setlocale warnings in the session.

### Full Plasma applications + NetworkManager (2026-11-22, continued)

`plasma-desktop` alone was not enough: no KDE apps and the WiFi could not be
managed (NetworkManager was installed but **disabled**, `systemd-networkd` was
active instead). Fixed:

```sh
pacman -S --needed plasma-meta kde-applications-meta
# 562 new packages: 768 -> 1330 total
systemctl disable systemd-networkd
systemctl enable NetworkManager
```

Note: the ALARM mirror is slow for large files — set `LowSpeedLimit = 0` in
`pacman.conf` and be patient (the 1 GB download took several retries). The
mirrorlist is set to `http://mirror.archlinuxarm.org/$arch/$repo`. Also
`/etc/resolv.conf` is a dangling symlink in this rootfs — replace it with a
real file (`nameserver 8.8.8.8` / `1.1.1.1`) or pacman inside the chroot cannot
resolve the mirror.

The full meta pulled in **`plasma-keyboard 6.8.3`** — the native Plasma Wayland
on-screen keyboard (better than generic `qt6-virtualkeyboard`). KWin rewrites
`~/.config/kwinrc` on each session, so `VirtualKeyboardEnabled=true` under
`[Wayland]` has to be (re)applied after the first boot. Apps now present:
`dolphin`, `konsole`, `kate`, `okular`, `gwenview`, `ark`, `discover`, etc.

Also copied Fedora's `/etc/plasmalogin{,.conf,.conf.d/}` config and
`/etc/sysconfig/plasmalogin` (QML cache workaround) to match the working
Fedora setup. Fedora itself needs no explicit virtual-keyboard config — it
works on pure defaults once ownership/groups are right.

## Hardware extras (from `build/fedora-extras/` and `build/ubuntu-extras/`)

- UCM2 tree → `/usr/share/alsa/ucm2/` + `SM6225-Xun-tplg.bin`
- `99-xun-touch.rules` — see the **X11 vs Wayland** note in `TOUCH.md`.
  Arch is **Wayland**, so it uses the plain matrix `1.0257 0 -0.0257 0 1 0`
  (NOT the inverted one used by Deepin, the only X11 rootfs).
- root + `gustavo` with password `astronema`
- `sshd` enabled
- hostname `xun-arch`, simplified fstab
- power key → suspend via `powerdevilrc`

## Updating safely

Keep the `IgnorePkg` line. Ignore the harmless warnings about `linux-aarch64`
and `linux-firmware` being held back — that is intentional; we use the kernel's
built-in firmware and our own boot_b.
