# VA-API en Chromium nativo (xun) — estado 2026-12-10

## Resumen

El decoder Venus **sí funciona** en Linux y VA-API está correctamente instalado.
Chromium 159 nativo (Arch Linux ARM) también puede usarlo: el bloqueo no era
realmente una blocklist, sino que estábamos activando un feature con un nombre
**equivocado** (`AcceleratedVideoDecode`). El nombre correcto es
**`AcceleratedVideoDecoder`**. Con ese flag Chromium reportó
`video_decode: enabled` y abrió `/dev/video13` (PID 12746).

El rootfs quedó con el core Venus wedged tras repetir muchas sesiones de prueba
(`recovery failed to init HFI`), así que hace falta reiniciar para validar el
estado final de forma estable. Ver la sección final.

## Lo que sí quedó funcionando

Tras reiniciar el tablet (el core Venus había quedado wedged por una prueba
fallida previa con `h264_v4l2m2m`):

- `/lib/firmware/qcom/venus-6.0/venus.mbn` instalado desde
  `qcom/sm6225/xiaomi/xun/venus.mbn` (md5 `39143501d82a590dc676d285c3eadba4`).
  El kernel pedía exactamente esa ruta y antes daba `-2` / `System error`.
- `/usr/lib/dri/venus_drv_video.so` (glibc, md5 `e80d7c3779cde85740bb7dfc6a8341bd`,
  compilado en `/home/deck/xun-venus-port/out`).
- Ruta de compatibilidad `/usr/lib/aarch64-linux-gnu/dri -> /usr/lib/dri`.
- Reglas udev: `99-xun-video.rules`, `99-xun-venus-pm.rules` y
  `64-xun-dma-heap.rules` en `/etc/udev/rules.d/`.
- Variables globales (todas las apps):
  - `/etc/environment`: `LIBVA_DRIVER_NAME=venus`, `LIBVA_DRIVERS_PATH=/usr/lib/dri`,
    `MESA_LOADER_DRIVER_OVERRIDE=msm`.
  - `/etc/profile.d/venus-vaapi.sh`: exports equivalentes.
  - `/home/gustavo/.config/environment.d/99-xun-vaapi.conf`: lo mismo para la
    sesión systemd del usuario.
  - Inyectado en la sesión actual con `dbus-update-activation-environment --systemd`.
- Lanzador nativo: `~/bin/chromium-xun-vaapi` (copia de
  `scripts/chromium-xun-vaapi-native`) y entrada de menú
  `~/.local/share/applications/chromium-xun-vaapi.desktop`.

Pruebas con el backend VA-API:

```
vainfo --display drm --device /dev/dri/renderD128
  Driver version: Qualcomm Venus stateful V4L2 VA-API backend 0.12.0
  H264 Baseline/Main/High VLD, HEVC Main/Main10 VLD, VP9 P0 VLD

ffmpeg -init_hw_device vaapi=va:/dev/dri/renderD128 -hwaccel vaapi ... \
  frame=90 ... (3 s, 1280x720) ; fuser /dev/video13 -> PID del decoder

mpv --no-config --hwdec=vaapi --vo=gpu-next /tmp/vaapi-h264.mp4
  Using hardware decoding (vaapi).
  VO: [gpu-next] 1280x720 vaapi[nv12]
```

## El problema: Chromium no abre `/dev/video13`

Con el Chrome nativo abierto a través del lanzador:

- `pgrep -af chromium` mostraba los flags del wrapper correctamente.
- `fuser -v /dev/video13` → **vacío**.
- `/proc/<gpu-process>/fd` → **ningún fd de video13**.
- `/proc/<gpu-process>/maps` → **cero mapas de `venus_drv_video.so`** (ni `libva`).
- CDP `SystemInfo.getInfo`: `video_decode: disabled_software`,
  `videoProfiles: []`.
- `chrome://gpu`: *“Accelerated video decode has been disabled, either via
  blocklist, about:flags or the command line.”*
- GPU device: `ANGLE (angleisbroken, FD610, OpenGL ES 3.2 Mesa 26.3.1-arch1.3)`,
  `displayType: ANGLE_OPENGL`.

Las variables sí llegan al GPU process (`LIBVA_DRIVER_NAME`,
`LIBVA_DRIVERS_PATH`, `MESA_LOADER_DRIVER_OVERRIDE` verificadas en
`/proc/<pid>/environ`), pero Chromium nunca inicializa libva.

## Flags probados (todos con el mismo resultado)

Se lanzaron instancias aisladas con `--user-data-dir` propio y
`--remote-debugging-port`, reproduciendo un vídeo H.264 local
(`autoplay muted loop`, verificado con `document.title = T=… W=1280`):

1. Flags antiguos del repo: `VaapiVideoDecodeLinuxGL`, `VaapiVideoDecoder`,
   `VaapiVideoDecodeLinuxGL` → `disabled_software`.
2. Nombres actuales (Chromium ≥131): `AcceleratedVideoDecodeLinuxGL`,
   `AcceleratedVideoDecodeLinuxZeroCopyGL`, `VaapiIgnoreDriverChecks`,
   `AcceleratedVideoEncoder` → `disabled_software` (el de encode sí pasa a
   `enabled`, así que los flags se reconocen).
3. `--use-gl=angle --use-angle=gl`, `--use-angle=gl-egl`, `--use-gl=egl`,
   sin `MESA_LOADER_DRIVER_OVERRIDE`, `--disable-features=UseChromeOSDirectVideoDecoder`,
   `--disable-gpu-driver-bug-workaround` → `disabled_software`.
4. `--ozone-platform=x11` → no se pudo probar: el usuario no tiene `DISPLAY`
   definido (hay sockets X0/X1 pero Chromium dice *Missing X server or $DISPLAY*).

Nota: los nombres `VaapiVideoDecodeLinuxGL` están obsoletos desde Chromium 131;
el wrapper del repo usaba eso. Se actualizó a los nombres nuevos, pero eso por
sí solo **no** reactiva el decode aquí.

## Causa real: nombre de feature equivocado

El código actual de Chromium (`media/base/media_switches.cc`) define:

```c
BASE_FEATURE(kAcceleratedVideoDecodeLinux,
             "AcceleratedVideoDecoder",
#if BUILDFLAG(USE_VAAPI)
             base::FEATURE_ENABLED_BY_DEFAULT);
...
BASE_FEATURE(kAcceleratedVideoDecodeLinuxGL, base::FEATURE_ENABLED_BY_DEFAULT);
BASE_FEATURE(kVaapiIgnoreDriverChecks, base::FEATURE_DISABLED_BY_DEFAULT);
```

Es decir: el feature se llama **`AcceleratedVideoDecoder`**, no
`AcceleratedVideoDecode` ni `VaapiVideoDecodeLinuxGL` (este último quedó
obsoleto). Estábamos pasando un nombre que no existe, así que Chromium dejaba
`video_decode` desactivado y el mensaje genérico de `chrome://gpu`
(*blocklist, about:flags o command line*) inducía a error.

Combinación verificada (una vez, antes del wedge del core):

```sh
--use-gl=angle --use-angle=gl
--ozone-platform=wayland
--render-node-override=/dev/dri/renderD128
--ignore-gpu-blocklist
--disable-gpu-driver-bug-workaround
--enable-features=AcceleratedVideoDecoder,VaapiIgnoreDriverChecks,\
AcceleratedVideoDecodeLinuxGL,AcceleratedVideoDecodeLinuxZeroCopyGL
```

Resultado:

```
CDP SystemInfo.getInfo: video_decode: enabled
fuser -v /dev/video13 -> gustavo <pid> chromium
```

Esa es la combinación que quedó en `scripts/chromium-xun-vaapi-native` y en
`~/bin/chromium-xun-vaapi`.

## Resultado real: Chromium abre Venus pero hace wedgear el firmware

Con el feature correcto Chromium abrió `/dev/video13` (PID 12746) y reportó
`video_decode: enabled`, pero en cuanto empezó a decodificar falló:

```
chromium-xun-vaapi: v4l2_stateful_video_decoder.cc:1070
  CAPTURE queue failed to enqueue an MMAP buffer
qcom-venus: no valid instance(pkt session_id:ff, pkt:21001)
qcom-venus: SFR message from FW: Exception ... cause = 0x6
qcom-venus: System error has occurred, recovery failed to init HFI
```

Tras eso `/dev/video13` queda en EIO (`v4l2-ctl --info` falla, `fuser` vacío,
`vainfo` -> `vaInitialize failed`) y **todos** los reproductores pasan a
decodificación por software, con las caídas consiguientes. Es el riesgo ya
descrito en `docs/VAAPI-XUN.md` §4.5 y §7: un drenaje/secuencia agresiva
provoca un firmware assert del que solo sale con reinicio.

Por tanto, el flag correcto arregla el *bloqueo de Chromium*, pero el backend
VA-API de Chromium **no es estable en xun**. mpv/ffmpeg con VA-API sí son
estables y no pierden frames del decoder; el problema de Chromium está en la
cola CAPTURE MMAP del `v4l2_stateful_video_decoder`.

## Estado actual / decisión

El core está wedged otra vez (dmesg en bucle `recovery failed to init HFI`).
Hay que reiniciar. La decisión pendiente es:

1. **Dejar Chromium en software** (`--disable-accelerated-video-decode`) y
   mantener VA-API global para mpv/ffmpeg. Es la opción segura: evita que
   Chromium tumbe el decoder para todos.
2. Mantener Chromium con VA-API y arreglar el driver (generaciones/fences y
   drenaje de la cola CAPTURE; hipótesis H1/H4 de `docs/VAAPI-XUN.md` §9).
3. Usar Firefox con VA-API, que no pasa por esta ruta de Chromium.

## Limpieza

Se cerraron las instancias de prueba de Chromium. Si el navegador del usuario
estaba abierto, puede necesitar reabrirse con
`/home/gustavo/bin/chromium-xun-vaapi` o el menú *Chromium (VA-API xun)*.

## Archivos creados

- `scripts/chromium-xun-vaapi-native`
- `docs/VAAPI-CHROMIUM-NATIVO.md`
- En la tablet: `/usr/lib/dri/venus_drv_video.so`, `/lib/firmware/qcom/venus-6.0/venus.mbn`,
  `/etc/udev/rules.d/{99-xun-video,99-xun-venus-pm,64-xun-dma-heap}.rules`,
  `/etc/environment`, `/etc/profile.d/venus-vaapi.sh`,
  `~/.config/environment.d/99-xun-vaapi.conf`, `~/bin/chromium-xun-vaapi`,
  `~/.local/share/applications/chromium-xun-vaapi.desktop`.
