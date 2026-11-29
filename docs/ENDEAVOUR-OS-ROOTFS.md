# Rootfs EndeavourOS ARM en p91/media/Linux

## Origen

Imagen: `enosLinuxARM-odroid-n2-latest.img.xz` del release
`odroid-n2-image` de `endeavouros-arm/images`.

* Descargada en la PC con `aria2c -x 4 -s 4 --file-allocation=none`
  (sin esa opción falla `fallocate` en btrfs).
* `.xz` 1,4 GB → `.img` 8,5 GB.
* MD5 del `.img` en la tablet: `e85906a7a85ab2293940f49027107a68`.

Estructura del img (MBR):

| Partición | Inicio (sector) | Tamaño | Tipo |
|---|---:|---:|---|
| 1 | 4096 | 512 MB | FAT32 (boot) |
| 2 | 1052672 | 7,5 GB | ext4 (root) |

## Instalación en la tablet

El rootfs se montó con `losetup -o 538968064` (1052672 × 512) y se copió con
`cp -a` a:

```
/mnt/p91/media/Linux/EndeavourOS        (ruta lógica: p91/media/Linux/EndeavourOS)
```

* `p91` = `/dev/mmcblk1p91`, f2fs, 224 GB, montado en `/mnt/p91`.
* Contenido copiado: **5,3 GB**.
* `etc/os-release` confirma `NAME=EndeavourOS`, `ID=endeavouros`, `ID_LIKE=arch`.
* El initramfs escanea `/media/Linux/<distro>` (profundidad 3) y detecta
  `etc/os-release`, así que el menú de arranque debería ofrecer esta entrada.

## Fixes glibc aplicados al rootfs copiado

Aplicados en frío sobre `/mnt/p91/media/Linux/EndeavourOS` (script
`fix-endeavour.sh`, sin autologin — ese fix es solo para X11 sin teclado en
pantalla):

* Usuario `alarm` (uid 1000) renombrado a **`gustavo`**, con contraseña
  **`astronema`** (SHA-512 en `/etc/shadow`), `/home/gustavo` con dueño
  1000:1000.
* `gustavo` añadido a `wheel`, `audio`, `input`, `video`, `render`, `storage` y
  `network`.
* `hostname = xun-endeavouros`.
* `sshd.service` habilitado en `multi-user.target.wants`.
* Audio (mismo fix que Ubuntu/Fedora/Arch):
  - árbol UCM2 completo en `/usr/share/alsa/ucm2/`
    (incluye `conf.d/sm4250/SM6225-Xun.conf`),
  - `/lib/firmware/qcom/sm4250/SM6225-Xun-tplg.bin` (16 KB, MD5
    `7a94bf425d51fc528477efd9a172f163`),
  - regla errónea `99-xun-audio.conf` de WirePlumber eliminada.
* Reglas udev copiadas a `/etc/udev/rules.d/`:
  - `99-xun-touch.rules` → matriz affine de libinput
    `1.0257 0 -0.0257 0 1 0` (válida en Wayland; en X11 requiere la
    invertida, ver `TOUCH.md`).
  - `99-xun-video.rules` → `/dev/video*` `0666`.
  - `99-xun-venus-pm.rules` → `power/control=on` para Venus.
  - `64-xun-dma-heap.rules` → `/dev/dma_heap/system` `0666`.
  - `80-xun-iio-sensor-accel.rules` → etiqueta `ssc-accel` para el
    acelerómetro SSC.

## Primer arranque: fallo y fix

El primer arranque entró en **emergency mode** con:

```
[DEPEND] Dependency failed for /boot.
[DEPEND] Dependency failed for Local File Systems.
```

Causa confirmada por chroot desde Alpine: el fstab de la imagen Odroid N2
tenía una única entrada activa:

```
UUID=C2C1-AEF0  /boot  vfat  defaults  0  0
```

Ese UUID no existe en xun: el rootfs se monta bind desde
`p91/media/Linux/EndeavourOS`, sin partición `/boot` separada.

Fix aplicado: entry comentada en `/etc/fstab` (backup en
`/etc/fstab.pre-xun`). Ahora el fstab no tiene entradas activas.

Nota no fatal: el chroot avisa `setlocale: LC_ALL: cannot change locale
(es_ES.UTF-8)`; generar el locale dentro del rootfs si se quiere limpiar.

## Setup oficial ejecutado por chroot

Encontré el setup real: `/root/config-eos.sh`, arrancado por
`/etc/systemd/system/config-eos.service` en `tty2` (por eso aparecía un TTY y
no se podía completar sin teclado). Lo ejecuté por pasos desde Alpine, dentro
del rootfs, con bind de `/dev`, `/proc`, `/sys` y `/run`.

Datos introducidos:

* Idioma: **`es_MX.UTF-8`** (en `locale.gen` y `/etc/locale.conf`).
* Zona horaria: **`America/La_Paz`** (`/etc/localtime` + `/etc/timezone`,
  `date` da `-04`).
* Hostname: `xun-endeavouros`; usuario `gustavo`, password `astronema`;
  root con la misma password.
* Desktop: **PLASMA** (opción 1 del menú del setup).
* Mirror: el script ofrece Dinamarca, Francia, Alemania, Grecia, Hungría,
  Taiwán y EE.UU. **No hay mirror boliviano**, así que se mantuvo el Geo-IP
  por defecto (`mirror.archlinuxarm.org`). ParallelDownloads = 5.

Incidencias resueltas durante el chroot:

* `pacman` fallaba con `could not determine cachedir mount point` → era
  `/etc/mtab` ausente; se creó como archivo con `/ / f2fs rw,relatime 0 0`.
* Luego falló por keyring → `pacman-key --init`,
  `--populate archlinuxarm endeavouros` y `--lsign-key` para
  `EndeavourOS` y `builder@archlinuxarm.org`.
* Instalados los 29 paquetes de la entrada `PLASMA` de `DE-pkglist.txt`
  (`plasma-meta 6.8-1`, `plasma-desktop`, `plasma-workspace`,
  `plasma-login-manager`, `konsole`, `okular`, etc.).
* Habilitado `plasmalogin.service` y `display-manager.service`.
* El propio setup, al terminar, desactiva y borra `config-eos.service`,
  `resize-fs.service` y sus scripts: ya no debe aparecer el TTY de configuración.

## Rotación automática (compilada desde fuente)

En EndeavourOS no existían `iio-sensor-proxy`, `hexagonrpcd`, `libssc` ni el
registry de sensores. Se compilaron en la tablet (glibc/Arch) desde fuente:

* `libssc 0.4.4` — `codeberg.org/DylanVanAssche/libssc`, meson/ninja.
* `iio-sensor-proxy 3.9` — `gitlab.freedesktop.org/hadess/iio-sensor-proxy`,
  con `-Dssc-support=enabled` (ya trae los patches SSC upstream).
* `hexagonrpcd 0.5.0` — `github.com/linux-msm/hexagonrpc`.

Datos copiados del rootfs Alpine (SD, `/dev/mmcblk1p3`):

* 315 archivos del registry a `/usr/share/qcom/sm6225/xiaomi/xun`, dueño
  `fastrpc:fastrpc` (uid 110/gid 119, creados).
* Servicio `hexagonrpcd-adsp-sensorspd.service` con
  `-f /dev/fastrpc-adsp -d adsp -s -R /usr/share/qcom/sm6225/xiaomi/xun`.
* Regla udev `/etc/udev/rules.d/80-xun-iio-sensor-accel.rules` con
  `IIO_SENSOR_PROXY_TYPE += " ssc-accel"`.
* Regla polkit para permitir a `gustavo` hacer `ClaimAccelerometer`.

Verificación:

* `udevadm info /dev/fastrpc-adsp` → `ssc-light ssc-compass  ssc-accel`.
* `gdbus ... HasAccelerometer` → `(<true>,)`.
* `ssccli --sensor accelerometer` → lecturas reales (~9,4 m/s² en Z).
* `/dev/fastrpc-adsp` existe y los servicios están `active`.

Falta una **sesión nueva** (relogin) para que KWin vea el sensor al arrancar y
muestre el toggle de rotación automática en Ajustes → Pantalla.

## Pendiente

* Probar el arranque desde el menú (no se hizo aún para no salir del Alpine).
* Revisar `/etc/fstab` del rootfs: viene de la imagen Odroid N2 y referencia
  UUIDs que no existen aquí; probar con `systemd` y, si hace falta, quitar
  entradas o usar `systemd-gpt-auto-generator`.
* Ajustar display/touch si el perfil Odroid N2 no coincide con SM6225.
