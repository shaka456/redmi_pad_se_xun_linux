# Nura (formerly postmarketOS) rootfs on xun — build, sensors, rotation, audio (2026-11-24)

> **VA-API / Venus / Chromium:** see [`VAAPI-XUN.md`](VAAPI-XUN.md) for the
> full investigation (including the initial "impossible" diagnosis, all
> failed attempts, the working recipe, and the remaining dropped-frame
> problem). The sections below are the chronological log inside this file.

Nura (the project formerly called postmarketOS, renamed 2026-09-27) has **no
device package for `xun` / SM6225**. There is no `device/xiaomi/xun` in
pmaports; SM6225 devices in Nura's device list are absent. The only other
project carrying an `xun` (SM6225) port is UniXNU, which is an XNU/iOS-like
port, not Linux.

## Why this rootfs exists (Option B)

We build a **generic aarch64 rootfs** and boot it with **our own kernel
7.3.5-xun** from `boot_b` (slot B), instead of building a device port:

- Our kernel already has all the xun hardware working (display, touch, GPU,
  WiFi, ADSP, audio).
- The tapa initramfs (in `boot_b`) mounts p91 and `switch_root`s to
  `Linux/<distro>/rootfs`; it detects depth 3, so `Linux/Nura/rootfs` is found
  automatically by the boot menu.
- Nura carries the exact sensor stack that works on Alpine: `hexagonrpcd`,
  `iio-sensor-proxy` (with SSC), `libssc`, `qrtr`.

The project rename does **not** change pmbootstrap/pmaports/package/channel
names or the repository paths (compatibility aliases). Only branding/docs
URLs moved to `nura.eco`.

## Building the rootfs (from Alpine on the tablet)

pmbootstrap from the Alpine repo (`3.10.3`) is too old: pmaports requires
`>= 3.11.0`. Clone current pmbootstrap from git:

```sh
git clone --depth 1 https://gitlab.nura.eco/nura/pmbootstrap.git ~/pmbootstrap-git
```

`pmbootstrap init` device/UI choices:

- channel: `edge` (default)
- vendor `qemu`, device codename `aarch64` (NOT `qemu-aarch64`: the codename
  alone is `aarch64`)
- kernel: `stable`
- username: `gustavo`
- UI: **`plasma-mobile`** (KDE Plasma Mobile; `plasma-desktop` also available)
- service manager: `systemd` (plasma-mobile does not support OpenRC)

If the interactive init ends up with the wrong UI, set it afterwards (the
config lives in `~/.config/pmbootstrap_v3.cfg`):

```sh
python3 ~/pmbootstrap-git/pmbootstrap.py config ui plasma-mobile
```

Known issues during `pmbootstrap install` on Alpine:

- **sudo**: pmbootstrap calls `sudo` without a tty from its own process, so
  the password cache is not shared. Add a temporary
  `/etc/sudoers.d/zz-gustavo-nopass` with `gustavo ALL=(ALL) NOPASSWD: ALL`
  (the `zz-` prefix makes it load last, after the system's password rule).
- **`/tmp` is `noexec`** on Alpine: pmbootstrap executes a downloaded
  `apk.static` from its temp dir and fails with `Permission denied`. Set
  `TMPDIR` to an executable directory (e.g. `~/tmp-exec`).
- **Truncated downloads** on the tablet's network: large apks (kwin,
  postmarketos-artwork-wallpapers) fail with `Connection aborted`. Download
  those two `.apk` files on the PC and drop them into
  `~/.local/var/pmbootstrap/cache_apk_aarch64/` with the correct
  `<name>-<ver>-<rel>.<hash>.apk` filenames (reuse the names from the log).

Build command:

```sh
TMPDIR=/home/gustavo/tmp-exec python3 ~/pmbootstrap-git/pmbootstrap.py install \
  --add "hexagonrpcd,iio-sensor-proxy,libssc,qrtr" --password astronema
```

Then `pmbootstrap export` produces `qemu-aarch64.img` (boot FAT32 + root ext4,
~4.2G). Extract the root partition and copy it into p91:

- root partition starts at sector `999424` (offset `999424 * 512`);
- mount with `mount -o ro,loop,offset=... qemu-aarch64.img /mnt`;
- `cp -a /mnt/. /tmp/p91mnt/Linux/Nura/rootfs/` (~2.9G).

## Rootfs fixes applied (userspace, on p91)

1. `etc/fstab`: single comment line (the initramfs mounts the root; the
   qemu image's UUIDs do not exist here).
2. `etc/hostname`: `xun-nura`; `/etc/hosts` match.
3. `etc/sudoers.d/zz-gustavo-nopass` for the local account.
4. `gustavo` added to the `audio` group (gid 18) — see Audio below.

## Sensors (accelerometer / rotation) — VERIFIED WORKING

The served tree must be copied from the working Alpine rootfs (mount
`/dev/mmcblk?p3` and copy `/usr/share/qcom/sm6225/xiaomi/xun` → Nura's same
path). It contains 213 registry files from `persist` plus `sns_reg_version`
(9 bytes, `version=1`). `chown -R fastrpc:fastrpc` it.

Create the `fastrpc` user **with gid 119 and a free uid** (uid 110 is taken by
`dnsmasq` in Nura; we used 111):

```sh
addgroup -g 119 -S fastrpc
adduser -S -D -u 111 -G fastrpc -h /var/lib/fastrpc fastrpc
```

**CRITICAL**: Nura's `hexagonrpcd-adsp-sensorspd.service` lacks the `-R`
flag that Alpine's conf.d adds. Without it hexagonrpcd serves the wrong root
and the ADSP dies with `sns_registry_sensor.c:154 SNS_RC_SUCCESS == rc`
(no `fastrpc-adsp` node, no audio card either). Fix `ExecStart`:

```
ExecStart=/usr/bin/hexagonrpcd -f /dev/fastrpc-adsp -d adsp -s -R /usr/share/qcom/sm6225/xiaomi/xun
```

`systemctl daemon-reload` + reboot (a plain restart while the ADSP is crashed
just loops). After a clean reboot:

- `remoteproc1` (adsp) = `running`, 0 crashes
- `hexagonrpcd-adsp-sensorspd` = active
- `iio-sensor-proxy` = active
- `HasAccelerometer=true`; `AccelerometerOrientation` changes
  (`normal`/`bottom-up`/`left-up`) when the tablet is turned

KDE Plasma Mobile (`kwin_wayland` + `plasmashell`) consumes the sensor; the
panel is advertised upside-down by the cmdline
`video=DSI-1:panel_orientation=upside_down`. The mount matrix from the udev
rule is `1.0257 0 -0.0257 0 1 0` (Wayland-style, see TOUCH.md).

## Audio — VERIFIED WORKING (after a long chain of fixes)

The audio path is Apps → PipeWire → ALSA UCM2 → AudioReach in ADSP → WCD937x.
Fixes needed on the generic Nura rootfs:

1. **Firmware**: copy Alpine's `/lib/firmware/qcom/sm6225/xiaomi/xun` (127
   files, incl. `adsp.*` and `a610_zap*`) into Nura's same path. Same firmware
   as Alpine; `CONFIG_EXTRA_FIRMWARE` in our kernel does not include ADSP, so
   it comes from the rootfs at runtime.
2. **UCM2 files**: copy `build/ucm2/` into `/usr/share/alsa/ucm2/` **including
   the `ucm2/` subdirectory** (`conf.d/sm4250/SM6225-Xun.conf` and
   `Qualcomm/sm6225/xun/HiFi.conf`). Also place `SM6225-Xun.conf` in
   `/usr/share/alsa/ucm2/sm4250/` (alsa-lib looks up the card by its driver
   name `sm4250`).
3. **Topology**: `build/fedora-extras/SM6225-Xun-tplg.bin` →
   `/usr/lib/firmware/qcom/sm4250/`.
4. **Permissions**: `chmod -R a+rX /usr/share/alsa/` (the `cp -a` from the
   repo preserved `1000:1000` and `drwx------`, so `gustavo` could not read
   `alsa.conf` and WirePlumber fell back to `auto_null`).
5. **Groups**: `gustavo` must be in `audio` (gid 18).
6. **Packages**: `pipewire-pulse` + `pipewire-pulse-systemd` from the pmOS repo
   (without it `pactl` has no socket and only `auto_null` exists).
7. **WirePlumber ACP off**: write
   `/etc/wireplumber/wireplumber.conf.d/99-xun-ucm.conf`:
   ```
   monitor.alsa.rules = [
     { matches = [ { device.name = "alsa_card.platform-sound" } ]
       actions = { update-props = { api.alsa.use-acp = false
                                    api.acp.auto-profile = false
                                    api.acp.auto-port = false } } }
   ]
   ```
   ACP only exposes `pro-audio` (0 sinks); UCM2 exposes the real sink
   `alsa_output.platform-sound.playback.0.0` on `hw:0,0`.
8. **Enable the speaker UCM verb** (the missing piece from Alpine's
   `xun-audio` init script; run after each boot or on cold boot when the card
   registers late):
   ```sh
   printf 'set _verb HiFi\nset _enadev Speaker\n' >/run/ucm-speaker.txt
   alsaucm -c SM6225-Xun -b /run/ucm-speaker.txt
   ```
   Without this, `qcom-apm ... CMD timeout` appears and the amplifier is not
   enabled even though a sink exists.

Final state: default sink real (not `auto_null`), volume controllable via
`pactl`, `aplay -l` lists `card 0: SM6225-Xun`, no APM timeouts.

## GPU / performance

Our kernel goes up to 1.114 GHz (`simple_ondemand`, min 320 MHz). On battery
it sits at 320 MHz; to force max for testing:

```sh
echo 1114800000 >/sys/devices/platform/soc@0/5900000.gpu/devfreq/5900000.gpu/min_freq
echo 1114800000 >/sys/devices/platform/soc@0/5900000.gpu/devfreq/5900000.gpu/max_freq
```

The `spmi spmi-0: disallowed SPMI write to sid=0, addr=0x6046` flood is from
the firmware/sensor probe and is present on Alpine too. When the system gets
degraded by it, `sysctl -w kernel.printk="0 4 1 7"` reduces the console noise
(it does not stop the underlying writes).

## Status (2026-11-24)

- Plasma Mobile boots from `p91/Linux/Nura/rootfs` with our 7.3.5-xun kernel.
- Sensors: working, orientation reported, ADSP stable after reboot.
- Audio: sink + UCM + speaker verb working; no APM timeouts.
- All fixes are userspace on p91 (no kernel changes, no commits to pmaports).

## Suspend / resume on Nura (2026-11-24)

Nura uses **s2idle** (`/sys/power/mem_sleep` = `[s2idle]`): while "suspended"
the WiFi stays up and the tablet still answers ping/SSH. Resume is **broken**:
the kernel logs `geni_i2c ... -13`, `xhci-hcd ... xHC error in resume,
USBSTS 0x401`, `PM: failed to resume async: error -110`, kwin loses the
FT8203 wake-key input device and the graphical session gets stuck on the tty
(the compositor processes stay alive but stop rendering). Restarting
`display-manager` sometimes recovers it; a clean reboot always does.

To avoid the broken deep-suspend path while still saving battery, disable
automatic suspend and turn the screen off instead (applied to Nura's rootfs):

- `/etc/systemd/sleep.conf.d/99-xun-sleep.conf`:
  ```
  [Sleep]
  SuspendState=freeze
  ```
  so `loginctl suspend` uses `freeze` (light, no s2idle) if ever called.
- `/etc/systemd/logind.conf.d/99-xun-idle.conf`:
  ```
  [Login]
  IdleAction=lock
  IdleActionSec=15min
  ```
  → `busctl get-property ... IdleAction` = `"lock"`, `IdleActionUSec` =
  900000000. The tablet never auto-suspends on idle; it only locks.
- `~/.config/kscreenlockerrc`: `[Daemon] Timeout=5` → the screen blank after
  5 minutes of inactivity (the actual battery saving; no kernel suspend).

Originals backed up to `~/config-backup/{sleep,logind}.conf.orig`.
After a reboot Plasma comes back normally (`kwin_wayland`, `plasmashell`,
`display-manager active`) and the settings persist.

## Venus video decoder status on Nura (2026-11-24) — opens but no frames

Investigation after the Alpine `-110` defeat (docs/MEDIA.md):

- Nura lacked `/lib/firmware/qcom/venus-6.0/venus.mbn` (Alpine had it).
  Copied from Alpine's rootfs (`venus-6.0`, 1.7M, md5
  39143501d82a590dc676d285c3eadba4). After reboot the driver probes cleanly
  (`qcom-venus 5a00000.video-codec: non legacy binding`) with **no `-110`**.
- `gustavo` was added to the `video` group (gid 27). With
  `flatpak run --device=all --filesystem=home
  --env=GST_PLUGIN_PATH=<freedesktop runtime>/lib/aarch64-linux-gnu/gstreamer-1.0`
  the `v4l2h264dec` element appears and `/dev/video13` opens:
  `Card type: Qualcomm Venus video decoder`, formats **H264, VP90, HEVC**.
- **But decoding a real H.264 file fails**: `v4l2h264dec ... Could not read
  from resource ... poll error 1: Success (0)` with both `capture-io-mode=4`
  (mmap) and `2` (userptr). No kernel error in dmesg. The conversion to VP9
  produced a 0-byte file. So the firmware loads and the decoder negotiates,
  but no frames come out — same underlying firmware/GDSC problem as Alpine's
  `wait for cpu and video core idle fail (-110)`.
- Root cause suspected (from upstream QCM2290 work): the video GDSC needs
  `HW_CTRL_TRIGGER` in gcc-sm6225, and Venus firmware must be >= 6.0.55
  (ours is the 1.7M `venus-6.0` blob from Xiaomi; Qualcomm tested 6.0.52-54
  on RB1). Note QCM2290 (same AR50_LITE core) is the fallback compatible in
  our DTB (`qcom,sm6225-venus`, `qcom,qcm2290-venus`).
- Chromium/Angelfish does **not** use Venus: `/dev/video13` has no users
  while playing video. QtWebEngine needs VAAPI, and there is no VAAPI driver
  for Venus here (`libva` present but no `v4l2`/`msm` VAAPI .so).
  YouTube playback used ~70% CPU; a local mp4 ~20% (still software decode).
- `apk add v4l-utils ffmpeg` fails because edge has a broken dependency
  (`dnsmasq-dnssec-dbus` missing); the flatpak runtimes supply the tools
  but Chromium cannot use v4l2m2m and GStreamer's V4L2 decoder needs the
  plugin path override above.

## VA-API hardware decode attempt (2026-11-24) — blocked by msm_vidc vs qcom-venus

Goal: make Chromium/mpv/players use Venus via VA-API. Found two projects:
- `lfdevs/termux-va` — MediaCodec bridge via Android daemon (not usable here).
- `Re-s/droidspaces-media-decode` — **VA-API driver talking directly to
  msm_vidc V4L2**, no Android daemon/root. Built v0.4.6 + git HEAD
  (`5543c8e6`) cross-compiled on PC with aarch64 gcc and libva/libdrm headers
  from Debian arm64 .debs (installed in flatpak runtimes and /usr/lib/dri).

Status: the driver loads and initialises (`DroidSpaces V4L2 VA-API driver
0.4.6`), opens `/dev/video13` (we symlinked `/dev/video32` → video13) and
`/dev/dma_heap/system` (chgrp video), but **0 frames decode**:
`vaEndPicture ... operation failed`, `Failed to sync surface`, 2348 decode
errors. strace shows the exact cause: DMD sets **private Qualcomm controls**
`V4L2_S_CTRL id=V4L2_CTRL_CLASS_CODEC+0x2003/0x2011/0x2038/0x2016` which
`qcom-venus` (mainline stateful V4L2) does not implement → `EINVAL` on every
S_CTRL, session never configures. DMD was written for downstream msm_vidc
(kernel 4.14/6.6, `msm_vidc_decoder` card) which has those private controls.
GStreamer `v4l2h264dec` works because it uses standard V4L2 stateful API only
(proved: H.264→VP9 conversion succeeded after adding `HW_CTRL_TRIGGER`).

Native mpv (musl) additionally cannot dlopen the glibc-built `.so`
(`ld-linux-aarch64.so.1` missing) — mixing musl/glibc loaders is impossible.

Conclusion: VA-API hardware decode needs a port of DMD's control setup to
mainline `qcom-venus` (drop/conditionalise the private V4L2_CID_MPEG_VIDC_*
controls), or a mainline-aware VAAPI driver. Not achieved in this session.

## VA-API funcionando con `venus-vaapi-driver` (2026-11-24) — RESUELTO

El finding de Porthole ("no existe VA driver para un decoder V4L2 stateful")
quedó **refutado en la práctica**: `snowf14k3/venus-vaapi-driver` (v0.12.0,
MIT) es un backend VA-API escrito específicamente para `qcom-venus` stateful
V4L2 M2M. Reconstruye los SPS/PPS y los slices que VA-API entrega ya parseados
a un Annex-B que el firmware pueda consumir; detecta el dispositivo por
`VIDIOC_QUERYCAP` (`driver == "qcom-venus"`, `card` contiene `decoder`), sin
hardcodear SoC ni número de `/dev/videoN`.

### Estado anterior aclarado

El port casero sobre `droidspaces-media-decode` (saltar los `S_CTRL` privados
`V4L2_CTRL_CLASS_CODEC+0x2003/0x2011/0x2038/0x2016`) **colgó la tablet** y fue
descartado. Se restauró el release estable v0.4.6 en `/usr/lib/dri/`,
`/usr/lib/aarch64-linux-gnu/dri/` y los flatpaks. Ese driver carga pero no
decodifica en `qcom-venus` mainline; no es la ruta a seguir.

### Compilación e instalación en Nura (musl)

```sh
sudo apk add --no-cache build-base meson ninja libva-dev libdrm-dev
# source: https://github.com/snowf14k3/venus-vaapi-driver @ main (v0.12.0)
cd /tmp/venus-vaapi-driver-main
meson setup --prefix=/usr build
meson compile -C build
sudo install -m 0644 build/venus_drv_video.so /usr/lib/dri/venus_drv_video.so
```

Requisitos previos ya presentes en la tablet: `/dev/dma_heap/system` en
`root:video 660` (se resetea en cada boot), `/dev/dri/renderD128` accesible,
usuario `gustavo` en `video` y `render`.

### Dos parches necesarios para SM6225 (`docs/venus-vaapi-xun.patch`)

1. **`src/h264_annexb.c`**: el SPS reconstruido no emitía VUI. Sin él, Venus
   no entrega frames para H.264 Main con B-frames (el SPS original sí tiene
   `bitstream_restriction` / `max_num_reorder_frames`). Se añade un VUI
   conservador con `max_num_reorder_frames=2`, `max_dec_frame_buffering=4`.
2. **`src/backend_internal.h`**: `VENUS_MIN_WIDTH/HEIGHT` bajados de 48x32 a
   16x16. ffmpeg crea una superficie auxiliar de 16x16 para el uploader; con
   el mínimo original fallaba con `VA_STATUS_ERROR_INVALID_PARAMETER` (18)
   y la ruta zero-copy (`--hwdec=vaapi`) caía a software.

### Verificación

`vainfo` carga `Qualcomm Venus stateful V4L2 VA-API backend 0.12.0` y expone
H.264 Baseline/Main/High VLD + EncSlice, HEVC Main EncSlice y VP9 Profile 0 VLD.

Con `LIBVA_DRIVER_NAME=venus`, mpv nativo (musl) y ffmpeg dentro de flatpak
(variante glibc compilada con `aarch64-linux-gnu-g++`, instalada en los 4
directorios `dri` de flatpak) decodifican por hardware:

| Archivo | `mpv --hwdec=vaapi` (zero-copy) | ffmpeg flatpak `-hwaccel vaapi` |
|---|---|---|
| `test-baseline.mp4` (H.264 Baseline) | `Using hardware decoding (vaapi)`, exit 0 | 72 frames / 3 s |
| `videoplayback.mp4` (H.264 Main + B) | `Using hardware decoding (vaapi)`, exit 0 | 72 frames / 3 s |
| `videoplayback-venus.webm` (VP9 P0) | `Using hardware decoding (vaapi)`, exit 0 | 72 frames / 3 s |

Durante la reproducción `/dev/video13` tiene un usuario (confirmado con
`fuser`). No se recompiló el kernel: el único cambio previo necesario,
`HW_CTRL_TRIGGER` en `gcc-sm6225.c`, ya estaba flasheado.

### Límites conocidos

- HEVC decode queda desactivado por defecto en el driver (`VENUS_VAAPI_EXPERIMENTAL_HEVC_DECODE=1`);
  en el hardware de referencia bloquea el encoder hasta reboot.
- No hay navegadores nativos en Nura; los flatpak (Firefox/Chromium) tienen
  sus propios issues reportados (parpadeo/fault de GPU, primer frame verde)
  y no se probaron aquí. La ruta verificada es mpv/ffmpeg.
- `AUTO` de libva: hace falta `LIBVA_DRIVER_NAME=venus` (o el alias
  `msm_drv_video.so` que crea `scripts/install.sh`) porque el nombre derivado
  del render node es `msm_drm`.

## Chromium con VA-API sobre Venus — solución final (2026-11-24)

`mpv` funciona con VA-API desde antes; Chromium no porque su contrato de
VA-API es distinto:

- Chromium **nunca llama `vaSyncSurface`**. Exporta el render target apenas
  vuelve `vaEndPicture`. Nuestro driver entregaba el frame de forma
  asíncrona y exportaba una superficie todavía no escrita — el mismo bug que
  `droidspaces-media-decode` corrigió en v0.4.6.
- Venus entrega en **orden de display** por defecto y retiene varias imágenes
  para reordenar (`droidspaces-media-decode` midió hasta 7 frames de retraso),
  así que esperar el frame dentro de `vaEndPicture` bloqueaba 30 s y
  congelaba el navegador.
- El driver de Radxa/CFM880 requiere `/dev/dma_heap/system` accesible y una
  ruta EGLImage que en Adreno/KGSL+Wayland no funciona; mpv tiene
  `--vo=dmabuf-wayland`, Chrome no.

### Fix aplicado (userspace, sin recompilar kernel)

Patch: `docs/venus-vaapi-xun-full.patch` (aplica limpio sobre
`snowf14k3/venus-vaapi-driver` v0.12.0). Añade sobre los fixes anteriores
(VUI en SPS y mínimo de superficie 16x16):

1. `VENUS_VAAPI_SYNC_END=1`: con esa variable, `vaEndPicture` espera a que
   el frame esté escrito en la superficie antes de devolver. No afecta a
   mpv/ffmpeg (no la definen).
2. `S_CTRL(VIDIOC_DECODER_CMD...)`: fuerza salida en **orden de decode** con
   `V4L2_CID_MPEG_VIDEO_DEC_DISPLAY_DELAY=0` y
   `..._DISPLAY_DELAY_ENABLE=1`, para que no haya lag de reordenamiento.
3. Timeout del sync síncrono reducido de 30 s a 3 s.

### Resultado medido

- `/dev/video13` en uso por el GPU process de Chromium (`fuser` = PID del GPU).
- YouTube H.264 forzado (extensión h264ify), **720p**: 6 drops / 925 frames
  (0,65 %) en ~54 s, `corrupt=0`; 1080p daba 34/1010 (3,4 %) y software
  59/1388 (4,25 %) en tiempo comparable.
- Sin `System error`, sin `-110`, sin `rcg didn't update` en `dmesg`.
- mpv sigue con VA-API y 0 drops a 720p con `video-sync=display-resample`.

### Launcher persistente

`~/.local/share/applications/org.chromium.Chromium-xun-vaapi.desktop`
(“Chromium (VA-API xun)”) llama a `~/bin/chromium-vaapi`, que fija:

```sh
LIBVA_DRIVER_NAME=venus
LIBVA_DRIVERS_PATH=/usr/lib/aarch64-linux-gnu/dri
MESA_LOADER_DRIVER_OVERRIDE=msm
VENUS_VAAPI_SYNC_END=1
--ozone-platform=wayland
--render-node-override=/dev/dri/renderD128
--ignore-gpu-blocklist
--enable-features=VaapiVideoDecodeLinux,VaapiVideoDecoder,VaapiVideoDecodeLinuxGL
```

Además quedó fijado `power/control=on` para `5a00000.video-codec` mediante
`/etc/udev/rules.d/99-xun-venus-pm.rules`, para evitar el `-110` del runtime
suspend. Reinicio necesario tras un firmware assert; el recovery del kernel
no revive el hardware.
