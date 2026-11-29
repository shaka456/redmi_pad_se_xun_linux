# Port VA-API nuevo para Venus (xun)

Directorio de trabajo: `/home/deck/xun-venus-port` (fuera de este repo).

## Estado validado en el Alpine SD (2026-11-29)

* Basado en `snowf14k3/venus-vaapi-driver` v0.12.0 `main` intacto
  (`src-clean/`), con 3 patches pequeños y reproducibles en `patches/`.
* Compilado **nativamente en musl** dentro de la tablet e instalado en
  `/usr/lib/dri/venus_drv_video.so` (MD5 `d63757060c70516a57808b54e5d7f4c6`).
* `vainfo`: H.264 VLD, HEVC Main/Main10 VLD, VP9 P0 VLD. HEVC decode está
  activo por defecto (antes era experimental).
* Decode hardware verificado con `ffmpeg -hwaccel vaapi`: **H.264, HEVC y VP9**,
  60 frames cada uno, sin errores; `fuser /dev/video13` confirma el uso real
  del nodo durante la reproducción.

## Encoder: el hardware funciona, el fallo es del path VA-API

`h264_vaapi` y `hevc_vaapi` **cuelgan el core de vídeo** en Linux (dos veces).
Pero la cámara de Android grabó vídeo con el encoder de hardware sin problema:
el strace mostró 5738 `DQBUF` + 3832 `QBUF` en `/dev/video33`. Por tanto el
chip no está roto; lo que falla es la secuencia de configuración del driver
VA-API (falta `colorspace=REC709`, orden de controles y valores distintos).

El port incluye ahora `patches/v4l2_encoder.c.patch` con la secuencia exacta
de Android detrás de `VENUS_VAAPI_ANDROID_ENCODE_SEQUENCE=1`. Los entrypoints
`VAEntrypointEncSlice` siguen **ocultos por defecto** hasta que se valide con ese
flag en Linux; `VENUS_VAAPI_ENABLE_ENCODE=1` los habilita.

## Medición de fotogramas con vídeo real (Gangnam Style)

El archivo de `~/Descargas/Video` es **AV1 1920x1080 23.976 fps** (6046
frames, 252 s). Se verificó en Android que **tampoco hay decoder AV1 por
hardware**: `/vendor/etc/media_codecs_khaje_v0.xml:224` solo define
`c2.android.av1.decoder` con `variant="slow-cpu"`, y no existe
`c2.qti.av1.decoder`. Durante la reproducción en Android, el strace de
`media.hwcodec` y `mediaserver` registró **cero** `VIDIOC_*` y ningún nodo
`/dev/video*`: el vídeo se decodifica por CPU. Por eso se transcodificó a H.264
manteniendo resolución y fps (muestra de 60 s, **1439 frames**) para medir el
pipeline VA-API.

Resultados en mpv 0.40 (Xwayland, `--vo=gpu`, 60 s, `--no-config`):

| Modo | `hwdec-current` | `decoder-frame-drop-count` | `frame-drop-count` |
|---|---|---:|---:|
| Software | `no` | 0 | **4** (0,28 %) |
| VA-API Venus | `vaapi` | 0 | **27** (1,88 %) |

Conclusión: **el decoder no pierde frames** en ninguno de los dos modos. Las
pérdidas están en la presentación (`frame-drop-count`), coherente con lo ya
documentado en `VAAPI-XUN.md`: el problema es el pipeline de display/GBM, no
el decode de Venus. El `--hwdec=vaapi` funciona (`Using hardware decoding
(vaapi)`, `VO: [gpu] 1920x1080 vaapi[nv12]`).

Nota: `ffmpeg -hwaccel vaapi ... -vf format=nv12,hwupload -f null` dio solo
~8 fps (0,34x) porque fuerza una copia CPU innecesaria; no es representativo
del rendimiento real del driver.

## Optimizaciones del decoder AV1 software de Android

El decoder usado es software: `/apex/com.android.media.swcodec/lib64/`
contiene `libcodec2_soft_av1dec_dav1d.so` y `libcodec2_soft_av1dec_gav1.so`.

Pseudocódigo REA de `android::C2SoftDav1dDec::initDecoder()` @0x167f10
(Evidence `ev_7e7efdf79c931af8f9e59c70ec68625360f356f638d9430753fd22f6624d3919`):

```c
dav1d_default_settings(&settings);
cpuCoreCount = sysconf(_SC_NPROCESSORS_ONLN);   // 8 en xun
if (cpuCoreCount < 1) CHECK_FAILED;
n_threads = cpuCoreCount >> 1;                  // 4 por defecto
if (n_threads < 2) n_threads = 1;
value = GetIntProperty("debug.dav1d.numthreads", ...);
if (value > 0) n_threads = value;               // override
settings.n_threads = n_threads;
dav1d_open(&ctx, &settings);
log("dav1d_open succeeded(n_threads=%d, version=%s)");
```

Es decir, Android usa **la mitad de los cores (4 de 8)** para dav1d, con
`dav1d_default_settings` (SIMD NEON, frame/tile threading) y un override por
propiedad (`debug.dav1d.numthreads`, vacía en este dispositivo). El variante
gav1 tiene el análogo `debug.c2.gav1.numthreads`.

Esto explica por qué el AV1 se ve fluido en Android con CPU: no es magia del
hardware, es un decoder software bien paralelizado. En Linux, mpv/ffmpeg
también usan libdav1d, pero el número de hilos y la afinidad son distintos.

### A/B en Linux con el vídeo AV1 real (60 s, 1439 frames)

Topología: `cpu0-3` = 507 de capacidad / 1,9 GHz (eficiencia);
`cpu4-7` = 1024 / 2,4 GHz (potencia). mpv 0.40 con
`--vd-lavc-threads=4 --vo=gpu`, sin VA-API:

| Afinidad | `decoder-frame-drop-count` | `frame-drop-count` |
|---|---:|---:|
| `taskset` por defecto | 0 | **32** (2,22 %) |
| `taskset -c 4-7` (cores de potencia) | 0 | **6** (0,42 %) |

Fijar los 4 hilos del decoder a los cores grandes reduce las caídas de
presentación un ~81 %. El decoder sigue sin perder frames en ambos casos.
Esto confirma que el cuello está en la presentación/scheduler, y que la
elección de cores importa más que el algoritmo del decoder.

## Medición en YouTube (Chromium Flatpak)

URL: `https://youtu.be/9bZkp7q19f0` (Gangnam Style). `yt-dlp` confirma que
YouTube sirve **VP9 1080p24** (formato 248); no AV1 ni H.264.

Metodología: Chromium lanzado con `~/bin/chromium-vaapi` +
`--remote-debugging-port=9222`, y lectura vía CDP de
`video.getVideoPlaybackQuality()` (`totalVideoFrames`, `droppedVideoFrames`).

| Ventana | frames totales | frames perdidos | duración |
|---|---:|---:|---:|
| inicio | 4604 | 120 | — |
| +30 s | 5336 | 120 (0 nuevos) | ~30 s |

En una ventana anterior se midieron 28 caídas en 30 s; en esta última, cero.
`corruptedVideoFrames = 0` siempre.

**Pero**: un sondeo de `fuser /dev/video13` cada 0,2 s durante la ventana no
encontró ningún proceso usando el nodo. `chrome://gpu` dice
`Video Decode: Hardware accelerated`, aunque el log muestra
`EGL display does not support requested client API 'OpenGL' (supported:
OpenGL_ES)`, lo que rompe la ruta GL de VA-API (`VaapiVideoDecodeLinuxGL`).
Es decir, Chromium está cayendo a decode software de VP9; la medición de
caídas es del pipeline software, no de Venus. Falta arreglar la interop
EGL/VA-API antes de poder atribuirle el resultado al driver.

### **PENDIENTE** — interop EGL/VA-API en Chromium

Antes de atribuir las caídas al decoder hay que hacer que `fuser /dev/video13`
muestre el PID del GPU process. Bloqueado por
`EGL display does not support requested client API 'OpenGL' (supported:
OpenGL_ES)`. Investigar `--use-gl=egl`, `--use-angle=gl-egl`, quitar
`MESA_LOADER_DRIVER_OVERRIDE=msm` y/o `--ozone-platform=x11`.

## ¿Nura o una distro glibc?

Nura es el proyecto antes llamado postmarketOS; la UI que elegimos en
`pmbootstrap` fue **`plasma-mobile`** (`kwin_wayland` + `plasmashell`), con
`systemd` como gestor de servicios. El rootfs que genera pmbootstrap es
**musl** (Alpine por debajo).

Los hallazgos son portables a glibc porque están a nivel de ABI/kernel, no de libc:

| Hallazgo | ¿Depende de musl? |
|---|---|
| `HW_CTRL_TRIGGER`, DTB, firmware `venus.mbn`, udev (`/dev/video*`, `dma_heap`), `power/control=on` | No |
| Secuencia de ioctls de Android (`/dev/video32/33`, controles `0x009920xx`) | No |
| Driver VA-API (compilado en musl y en glibc; expone `__vaDriverInit_1_0..1_24`) | No, pero el `.so` nativo debe compilarse para la libc del sistema |
| Chromium Flatpak (runtime glibc) y medición CDP | No |
| Afinidad `taskset -c 4-7` y governor | No |
| EGL/GLES interop con VA-API | No (depende de Mesa/KGSL, no de libc) |

Lo **no portable** es el método de construcción: pmbootstrap/pmaports,
`hexagonrpcd`, `libssc`, `qrtr` y los parches de sensores de Nura son
paquetes musl. En glibc habría que reconstruirlos o usar lo que ya existe en
el multiboot (Ubuntu 26.10 con GNOME, Arch/Fedora con Plasma y
`plasmalogin.service`).

Conclusión corregida: si el objetivo es glibc, **no queda ningún rootfs glibc
en la tablet**. La restauración de la tabla de particiones stock (tras el
cuelgue en fastboot) borró Ubuntu, Arch, Fedora y Nura del eMMC. Solo está el
Alpine musl de la SD. Los hallazgos del decoder siguen siendo válidos para
cualquier distro glibc que se instale en el futuro, pero habría que crear ese
rootfs desde cero (SD o nueva partición). Nura aportaría poco: su rootfs es
musl y su UI es Plasma Mobile.

## Apps nativas en EndeavourOS (sin env por app)

Instalado:

* `venus_drv_video.so` (glibc, alias `1_0..1_24`) en `/usr/lib/dri/`.
* `mpv 0.42.0` vía `pacman`.
* Configuración **global**, no por app:
  * `/etc/environment` → `LIBVA_DRIVER_NAME=venus`
  * `/etc/profile.d/venus-vaapi.sh` → export del mismo valor
  * `/etc/mpv/mpv.conf` → `hwdec=vaapi`, `vo=gpu-next`
* Drivers VA-API competidores (Mesa: `virtio_gpu`, `i965`, `radeonsi`,
  `nouveau`, `msm_drm`) retirados a `/root/va-drivers-bak/`.

Resultado: `mpv /tmp/gangnam60.mp4` **sin flags** da
`Using hardware decoding (vaapi)` y `VO: [gpu-next] 1920x1080 vaapi[nv12]`.
También se inyectó la variable en el entorno del usuario actual con
`dbus-update-activation-environment --systemd`, para no exigir reinicio.

Nota: libva **no auto-detecta** este backend porque `msm_drm` es un nodo
plataforma (no PCI) y no aparece en su lista de nombres conocidos. Por eso
hace falta una única variable global; no hay que ponerla en cada app.

## Flatpak: librería + override global, sin env por app

Instalado `io.mpv.Mpv 0.42.0` desde Flathub (usuario) y el runtime
`org.freedesktop.Platform 26.08`.

* `venus_drv_video.so` copiado al DRI del runtime:
  `~/.local/share/flatpak/runtime/org.freedesktop.Platform/aarch64/26.08/.../files/lib/aarch64-linux-gnu/dri/`.
* Override **global** de Flatpak (`flatpak override --user`, sin app):
  `LIBVA_DRIVER_NAME=venus`, `devices=all;dri;`, `filesystems=home`.
  No hay `--env` por aplicación.
* Config de mpv dentro de su sandbox:
  `~/.var/app/io.mpv.Mpv/config/mpv/mpv.conf` → `hwdec=vaapi`, `vo=gpu-next`.

Prueba: `flatpak run io.mpv.Mpv /home/gustavo/Videos/gangnam60.mp4` sin flags
da `Using hardware decoding (vaapi)` y `VO: [gpu-next] 1920x1080 vaapi[nv12]`.
`fuser /dev/video13` mostró el PID 6735 durante la reproducción. Hay warnings
no fatales de Vulkan (`Failed initializing vulkan device`).

## Diferencia con el trabajo anterior

El driver anterior usaba un único diff acumulado con fuzz y HEVC decode
dependía de `VENUS_VAAPI_EXPERIMENTAL_HEVC_DECODE=1`. Aquí cada cambio es un
patch independiente que aplica limpio sobre el upstream. Los antiguos
`decode.c.patch` y `v4l2_decoder.c.patch` se retiraron porque el upstream ya
trae esas funciones y generaban un símbolo inexistente.

Ver `README.md` del proyecto para build, instalación, udev y requisitos de
firmware.
