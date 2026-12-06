# Índice de fixes — rootfs EndeavourOS ARM (xun)

Este documento lista **todos los fixes aplicados** al rootfs EndeavourOS instalado
en `p91/media/Linux/EndeavourOS/rootfs`, con su origen y ubicación. Los archivos
reutilizables están en `build/endeavour-port/`.

## 1. Instalación base

| Aspecto | Valor |
|---|---|
| Imagen | `enosLinuxARM-odroid-n2-latest.img.xz` (1,49 GB → 8,5 GB) en `~/Descargas` del tablet |
| Partición root | `img2`, offset `1052672×512`, copiada con `cp -a` (5,3 GB → 8,0 GB instalado) |
| fstab |uuid de `/boot` eliminado (initramfs monta la root por bind) |
| Script oficial | `/root/config-eos.sh` (whiptail) ejecutado de forma automatizada: `DE-pkglist.txt` → PLASMA, locale, zona, usuario, display manager. Luego borrado como hace el script. |
| Usuario | `gustavo`, uid 1000, password `astronema`, grupos `wheel,sys,rfkill,users,audio,video,input,power,storage,optical,disk,network,bluetooth,render,kvm,seat,dialout,lp,games,adm,systemd-journal,uucp` |
| Root | password `astronema` |
| Idioma / zona | `LANG=es_MX.UTF-8`, `LC_TIME=es_MX.UTF-8`, `KEYMAP=es`; `America/La_Paz` |
| XDG | Escritorio, Descargas, Plantillas, Público, Documentos, Música, Imágenes, Vídeos |
| Desktop | Plasma 6.8.3, kwin 6.8.3-3, `plasma-login-manager` 6.8.3-1 |

## 2. Audio (4 altavoces FS1815)

| Archivo | Destino en el rootfs | Origen |
|---|---|---|
| `audio/xun-audioctl` | `/usr/local/bin/xun-audioctl` | binario glibc estático del rootfs Arch |
| `audio/xun-audioctl-apply` | `/usr/local/bin/xun-audioctl-apply` | ídem (reintenta 45 s) |
| `audio/libxunaudio.a` | `/usr/local/lib/libxunaudio.a` | ídem |
| `audio/fs1815.fsm` | `/usr/lib/firmware/fs1815.fsm` | preset de los 4 amps |
| `audio/HiFi.conf` | `/usr/share/alsa/ucm2/Qualcomm/sm6225/xun/HiFi.conf` | UCM con fix L/R y DEM MUX |
| `audio/SM6225-Xun.conf` | `/usr/share/alsa/ucm2/conf.d/sm4250/` y `/usr/share/alsa/ucm2/Qualcomm/sm4250/` | **faltó en la primera pasada**: sin él PipeWire crea `auto_null` en vez del sink `HiFi__Speaker__sink` |
| `systemd/xun-audio.service` | `/etc/systemd/system/` | oneshot habilitado |

Topology `SM6225-Xun-tplg.bin` se copió del rootfs Arch a `/usr/lib/firmware/qcom/sm4250/`.
Verificado: `pactl list short sinks` → `alsa_output.platform-sound.HiFi__Speaker__sink RUNNING`.

## 3. Rotación automática (SSC / hexagonrpcd)

| Archivo | Destino | Origen |
|---|---|---|
| `rotation/hexagonrpcd` | `/usr/local/bin/hexagonrpcd` | compilado glibc desde `linux-msm/hexagonrpc` **v0.4.0** |
| `rotation/libhexagonrpc.so.0.4` (+ symlinks `.so.0`, `.so`) | `/usr/lib/` | compilado con `aarch64-linux-gnu-gcc` desde **la misma fuente v0.4.0**. ⚠️ El par debe ser de la misma versión: mezclar el binario v0.4.0 con la lib v0.5.0 da `undefined symbol: fastrpc2` y `HasAccelerometer=false` |
| `rotation/libssc.so.2` | `/usr/lib/libssc.so.2` (+ `libssc.so.1`) | rootfs Arch (libssc 0.4.4) |
| `rotation/ssccli` | `/usr/bin/ssccli` | ídem |
| `systemd/hexagonrpcd-adsp-sensorspd.service` | `/etc/systemd/system/` | `-f /dev/fastrpc-adsp -d adsp -s -R /usr/share/qcom/sm6225/xiaomi/xun`, `User=fastrpc` |
| `systemd/iio-sensor-proxy.service` | `/usr/lib/systemd/system/` | con soporte SSC |
| `rotation/registry/` (315 archivos) | `/usr/share/qcom/sm6225/xiaomi/xun`, dueño `fastrpc:fastrpc` | rootfs Alpine SD |
| `udev/80-xun-iio-sensor-accel.rules` | `/etc/udev/rules.d/` | etiqueta `ssc-accel` en `fastrpc-adsp` |
| `udev/61-xun-accel.rules` | `/etc/udev/rules.d/` | mount matrix |
| `udev/80-iio-sensor-proxy.rules` | `/etc/udev/rules.d/` | regla stock |

Se creó el usuario `fastrpc` (uid 110, gid 119, `/usr/sbin/nologin`) — sin él el servicio
fallaba con `status=217/USER`.

## 4. Touchscreen

| Archivo | Destino | Contenido |
|---|---|---|
| `udev/99-xun-touch.rules` | `/etc/udev/rules.d/` | `ENV{LIBINPUT_CALIBRATION_MATRIX}="1.0257 0 -0.0257 0 1 0"` para `Focaltech FT8203 Touchscreen` |

## 5. Suspensión

| Archivo | Destino | Contenido |
|---|---|---|
| `config/99-xun-sleep.conf` | `/etc/systemd/sleep.conf.d/` | `AllowSuspend=yes`, `SuspendState=mem`, `MemorySleepMode=s2idle` |
| `config/powerdevilrc` | `/home/gustavo/.config/powerdevilrc` | `PowerButtonAction=1`, `AutoSuspendIdleTimeoutSec=900/900/600` |

El kernel es el mismo `7.3.5-xun` con `mem_sleep_default=s2idle` y el fix `sh366101`
(commit `c813e96`) ya flasheado en `boot_b`.

## 6. Servicios habilitados

`plasmalogin`, `xun-audio`, `hexagonrpcd-adsp-sensorspd`, `iio-sensor-proxy` (static, vía D-Bus),
`NetworkManager`, `sshd`, `upower`, `bluetooth`. Desactivados: `systemd-networkd`,
`config-eos.service`, `resize-fs.service`.

## 7. Notas

- `config-eos.sh` es interactivo (whiptail) y no había `expect` en el rootfs; se ejecutaron
  sus acciones equivalentes de forma automatizada.
- La primera instalación de Plasma falló por timeout DNS del mirror; se reintentó con
  mirrors US (`va.us`, `ca.us`) y `resolv.conf` con 8.8.8.8/1.1.1.1.
- Los binarios y configuraciones de audio/rotación/touch están ahora versionados en
  `build/endeavour-port/` para poder reaplicarlos sin depender del rootfs Arch.
