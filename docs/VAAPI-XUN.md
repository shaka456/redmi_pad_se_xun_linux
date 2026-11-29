# VA-API en xun / Nura: de “imposible” a funcionando, con caídas residuales

Este documento reconstruye **todo** el proceso, incluidos los diagnósticos que
después resultaron equivocados. No es un resumen de éxito: es el registro que
quiero poder leer dentro de dos semanas sin repetir los mismos errores.

Estado del documento: 2026-11-24. Rama: `xun-bringup-fixes`. Último commit de
esta línea de trabajo: `571f95a`. Sin push.

---

## 0. Resumen ejecutivo (y advertencia)

Hoy **VA-API funciona en `qcom-venus` (SM6225) sobre Linux mainline**, en dos
consumidores distintos:

| Consumidor | Estado |
|---|---|
| `mpv` nativo (musl) + ffmpeg flatpak (glibc) | ✅ VA-API real, 0 drops a 720p con `video-sync=display-resample` |
| Chromium flatpak 158 + launcher propio | ✅ VA-API real (`/dev/video13` en uso por el GPU process), **pero aún con caídas residuales** |

No está completo. Quedan caídas (~0,65 % a 720p en YouTube; ~3,4 % a 1080p)
mientras que en Android el usuario no las ve. Ese es el trabajo pendiente,
no un detalle cosmético.

Días antes yo había escrito que VA-API sobre Venus era **arquitectónicamente
inviable**. Esa conclusión era **correcta para el camino que había probado**
(`droidspaces-media-decode` sobre `msm_vidc` downstream) y **errónea como
afirmación general**. La refutó `snowf14k3/venus-vaapi-driver`.

---

## 1. Cronología: cómo se refutó el “imposible”

### 1.1 Diagnosis inicial (equivalente a commits `4b84f11`, `5c8d5b3`)

Hecho观察到的:
- `qcom-venus` abría y negociaba, pero no entregaba frames: `-110` (
  `wait for cpu and video core idle fail`) en la ruta GStreamer/ffmpeg de
  Alpine.
- Capabilities `0x84204000`: M2M mplane, streaming, extended pix format.
  Sin Request API. `v4l2-ctl --list-ctrls` no muestra `sps/pps/slice_param`.
- El formato OUTPUT enumera códecs completos (`H264`, `VP90`, `HEVC`, …
  `dyn-resolution`): el firmware parsea el bitstream.
- Porthole: **VA-API cannot be put on top of venus** (stateful V4L2 vs modelo
  stateless de VA-API).

Conclusión que escribí entonces: no existe VA driver para un decoder M2M
stateful; hace falta un cambio de kernel o abandonar VA-API.

**Por qué estaba mal:** era una inferencia sobre *la ausencia de un driver*,
no una prueba de imposibilidad. Porthole mismo decía “no existe *ningún*
driver para stateful M2M”; el proyecto `snowf14k3/venus-vaapi-driver` demostró
que sí existe: reensambla los parámetros VA-API en access units Annex-B y se
los entrega a `qcom-venus` por V4L2 stateful estándar.

### 1.2 Intento con `droidspaces-media-decode` (DMD)

Proyecto chino `Re-s/droidspaces-media-decode`, VA-API → V4L2 directo sobre
`/dev/video32` (`msm_vidc` downstream). Compilado v0.4.6 y HEAD `5543c8e6`
con toolchain aarch64-glibc y headers Debian arm64.

Resultado:
- El driver cargaba e inicializaba, abría `/dev/video13` y `/dev/dma_heap/system`.
- **0 frames**. `vaEndPicture ... operation failed`.
- strace: `VIDIOC_S_CTRL` con controles privados
  `V4L2_CTRL_CLASS_CODEC+0x2003 / +0x2011 / +0x2038 / +0x2016` → `EINVAL`.
  `qcom-venus` mainline no implementa los `V4L2_CID_MPEG_VIDC_*` de `msm_vidc`.
- Un port casero para saltarse esos controles **colgó la tablet**; hubo que
  reiniciar físicamente. Backup del port inestable:
  `/tmp/opencode/backup/dmd-venus-port.so` md5 `814fbd0505ffb136c0f3b8eb5da7eb7d`.
- Driver estable DMD v0.4.6 restaurado; md5 `58fb4ccf57980229e8008cdd8faa2ce9`.

Lección: DMD es un excelente mapa de **contratos de navegador**, pero su
backend no es portable a `qcom-venus` mainline.

### 1.3 Hallazgo de `venus-vaapi-driver`

Repositorio: `snowf14k3/venus-vaapi-driver` (MIT, v0.12.0).

- Detecta el dispositivo por `VIDIOC_QUERYCAP`: `cap.driver == "qcom-venus"`,
  `card` contiene `decoder`. No hardcodea número de `/dev/videoN` ni SoC.
- Tiene `venus_drv_video.so`, vtable libva completa y un ensamblador H.264
  Annex-B acotado: reconstruye SPS/PPS y valida cada rango de slice.
- `vainfo` expone H.264 Baseline/Main/High VLD + EncSlice, HEVC Main EncSlice,
  VP9 Profile 0 VLD.

Esto refutó el “no existe driver”. Lo que sí era cierta era la otra mitad:
el **modelo** de VA-API y el de Venus no encajan 1:1; el driver tiene que
inventar el bitstream que el cliente VA-API ya había parseado.

---

## 2. Por qué el entorno manda (Adreno/KGSL, no el chip)

Esta parte explica por qué un driver que decodifica bien en mpv no basta para
un navegador.

- En Qualcomm, el bloque de video (Venus) es IP separada del GPU. Mesa/freedreno
  **no tiene motor de video**: `mesa-va-gallium` no aplica. No hay VA-API de
  Adreno; hay que proveer un backend userspace.
- `/dev/dri/renderD128` es `msm_drm` (display controller), **no un render node
  del GPU**. El GPU usa KGSL (`/dev/kgsl-3d0`) con freedreno/Turnip. Por eso
  el nombre de driver VA-API que libva deriva es `msm_drm`, y por eso Chromium
  salta el nodo: `vaapi_wrapper.cc` enumera solo dispositivos DRM del bus PCI
  (`if (device->bustype != DRM_BUS_PCI) continue;`).
- Chromium necesita `--render-node-override=/dev/dri/renderD128` para bypassar
  esa enumeración (confirmado también en Rungic doc 74).
- Chrome saca frames como **GBM NativePixmap** y los importa con EGLImage;
  **no hay fallback a copia de CPU**. CFM880 (`docs/chromium-integration.md`)
  mide que en Adreno 640 + Wayland el único zero-copy que funciona es el
  `--vo=dmabuf-wayland` de mpv, que habla `linux-dmabuf` directo. Chrome no
  tiene equivalente.
- `CFM880` también deja una condición operativa dura: `/dev/dma_heap/system`
  debe ser escribible (`MODE=0666` vía udev). Con memfd, EGL no puede importar;
  el síntoma es pantalla negra o `eglCreateImage failed 0x00003003`, no un error
  de permisos evidente.
- Flatpak no puede exponer `/dev/dma_heap/system`: `tipo 0o20000` no soportado
  como `filesystem`; `devices=all` tampoco lo cubre. Otro bloqueo de
  presentación, independiente del decode.

Conclusión: el problema nunca fue “Venus no puede decodificar”. Fue **el
contrato del consumidor** (sincronía, presentación, DRC) y el entorno
(PCI-only enumeration, KGSL, sandbox).

---

## 3. Inventario de proyectos evaluados

| Proyecto | Aporte | Descarte / uso |
|---|---|---|
| `Re-s/droidspaces-media-decode` | Guía de browser VA-API; bugs v0.4.1→0.4.6; `Chrome no llama vaSyncSurface`; secuencia DRC con `FLUSH_DONE` | Backend para `msm_vidc` downstream; controles privados → incompatible |
| `snowf14k3/venus-vaapi-driver` | **Backend usado**. Venus mainline stateful; Annex-B sintetizado | Base del trabajo |
| `CFM880/iris-vaapi` | Requisitos de Chrome: dma-heap, superficies exportables antes del primer decode, generaciones, fences, drenaje en reset/flush | Iris ≠ Venus, pero sus notas explican el fallo de presentación |
| `radxa-pkg/qcom-va-driver` (= `qcom-va-driver` Debian sid 1.1.0-1) | Encode H.264/HEVC stateful | Solo Iris (SC8280XP/X1E80100); requiere parches de kernel |
| `code002-2/sm8750-video-accel`, `FFT-infra/sheng-video-accel` | Encode H.264/HEVC vía VA-API | Iris SM8750/SM8550 |
| `lfdevs/termux-va` | Encode AVC/HEVC/VP9 vía MediaCodec Android | Requiere lado Android; no aplica a Linux nativo |
| `amazingfate/chromium-libv4l2-patches` | Parches chinos para Chromium v114/v118 con Venus stateful (NV12→ARGB) | Ruta alternativa: requiere build propio de Chromium |
| `kevinzhow/Rungic` doc 74 | Análisis chino: glxtest/KGSL, RDD sandbox, `--render-node-override`, GBM NativePixmap | No implementa VA-API; explica el entorno |
| `cheetahbeatbeat/easy-for-gaokun` | El1 vs EL2; Venus + `h264_v4l2m2m` funciona | No VA-API; confirma Venus mainline sano |
| `Halhadus/va-v4l2`, `pty819/vaapi-v4l2-bridge` | Solo JPEG encode / VPP | No video encode |
| `jwinarske/dmabuf-codec` | WebRTC decoder stateful con dmabuf | No VA-API |
| `qualcomm-linux/video-driver` | VPU HFI con encode/decode | Driver de kernel para Iris/VPU, no backend VA-API |
| Porthole findings | stateful vs stateless; firmware assert → GDSC wedge; recovery 10 ms; wrapper clock gating (msm8998) | Marco conceptual; el finding de “no driver” quedó refutado |

---

## 4. Fallos, rollbacks y lecciones (no repetir)

1. **DMD con controles privados**: `EINVAL` en cada `S_CTRL`; 0 frames.
   No parchear DMD para Venus: hay que usar otro backend.
2. **Port DMD saltándose controles**: colgó la tablet; reboot físico. Guardar
   siempre backup del `.so` instalado antes de probar.
3. **SPS sin VUI**: el H.264 Main con B-frames no entregaba frames. Fix en
   `src/h264_annexb.c`: añadir VUI conservador con `max_num_reorder_frames=2`
   y `max_dec_frame_buffering=4`. (`docs/venus-vaapi-xun.patch`)
4. **Mínimo de superficie 48×32**: ffmpeg crea una auxiliar 16×16 para el
   uploader; `vaCreateSurfaces` devolvía `VA_STATUS_ERROR_INVALID_PARAMETER`
   y `--hwdec=vaapi` caía a software. Fix: `VENUS_MIN_WIDTH/HEIGHT = 16`.
5. **Firmware assert por drenaje agresivo**: añadir `DEC_CMD_STOP` + drenaje en
   el cierre disparó `System error has occurred, recovery failed to init HFI`.
   **Revertido**. No reintroducir sin una prueba A/B muy controlada.
6. **`-110` del runtime suspend**: `venus_runtime_suspend()` →
   `hfi_core_suspend()` → `venus_suspend_3xx()` →
   `readx_poll_timeout(venus_cpu_and_video_core_idle)` → `-ETIMEDOUT`.
   Mitigado con `power/control=on` + regla udev. El recovery del kernel
   (`core.c`) reintenta cada 10 ms sin backoff (patch 0209 de Porthole no
   aplicado: no hace falta si no hay `System error`, y no revive el hardware).
7. **Bloqueo de 30 s en Chromium**: mi primer `VENUS_VAAPI_SYNC_END` esperaba
   `VENUS_SYNC_TIMEOUT_MS=30000`. Eso era literalmente el congelamiento que
   vio el usuario. Fix: timeout 3 s + salida en orden de decode.
8. **`rcg didn't update its configuration`**: WARN de `clk-rcg2.c:136`
   durante playback; desapareció con la configuración final. No está claro si
   era síntoma o causa; vigilar.
9. **HW_CTRL_TRIGGER**: `gcc_vcodec0_gdsc` lleva `.flags = HW_CTRL_TRIGGER` en
   el árbol de build (`build/src/linux-7.3.5/drivers/clk/qcom/gcc-sm6225.c`).
   Antes no estaba commiteado ni incluido en `build/patches/xun-all-changes.patch`
   (`build/` está en `.gitignore`), así que un rebuild desde cero lo perdía y
   Venus no salía de reset en AR50_LITE. **Corregido**: el hunk vive ahora en
   `build/patches/gcc-sm6225-hw-ctrl-trigger.patch` y `build/build-xun.sh` lo
   reaplica de forma idempotente después del patch consolidado.

---

## 5. Receta exacta que funciona hoy

### 5.1 Source y patches

- Upstream: `https://github.com/snowf14k3/venus-vaapi-driver` @ `main` v0.12.0.
- Patch acumulado: `docs/venus-vaapi-xun-full.patch` (aplica limpio con
  `git apply --check` sobre el tarball v0.12.0). Incluye:
  - VUI en SPS;
  - mínimo 16×16;
  - `VENUS_VAAPI_SYNC_END=1` → `vaEndPicture` espera frame ≤3 s;
  - `DISPLAY_DELAY=0` + `DISPLAY_DELAY_ENABLE=1` → salida en orden de decode.

### 5.2 Build y despliegue

En la tablet (musl, nativo):

```sh
sudo apk add --no-cache build-base meson ninja libva-dev libdrm-dev vainfo v4l-utils yt-dlp
cd /tmp/venus-vaapi-driver-main
meson setup --prefix=/usr build
meson compile -C build
sudo install -m 0644 build/venus_drv_video.so /usr/lib/dri/venus_drv_video.so
```

En el PC (glibc para flatpak, cross-file `/tmp/opencode/aarch64-cross.ini`):

```sh
PKG_CONFIG_LIBDIR=/tmp/opencode/cross-pkgconfig \
meson setup --cross-file /tmp/opencode/aarch64-cross.ini --prefix=/usr -Dwerror=false build-cross
PKG_CONFIG_LIBDIR=/tmp/opencode/cross-pkgconfig meson compile -C build-cross
# instalar build-cross/venus_drv_video.so en los 4 dirs:
#   /var/lib/flatpak/{runtime,app}/.../lib/aarch64-linux-gnu/dri/
```

MD5 verificados en la sesión final:

| Artefacto | MD5 |
|---|---|
| `/usr/lib/dri/venus_drv_video.so` (musl) | `9d205af369ed8080eb623f2a71119082` |
| flatpak ×4 (glibc) | `041d6bc8a12370626e026b146f306dac` |

### 5.3 Permisos y energía

```sh
sudo chgrp video /dev/dma_heap/system
sudo chmod 666 /dev/dma_heap/system   # zero-copy también para usuarios fuera del grupo video
sudo tee /etc/udev/rules.d/99-xun-venus-pm.rules >/dev/null <<'EOF'
ACTION=="add", SUBSYSTEM=="platform", KERNEL=="5a00000.video-codec", ATTR{power/control}="on"
EOF

# /dev/video* accesible para cualquier usuario (no solo el grupo video)
sudo install -m 0644 docs/99-xun-video.rules /etc/udev/rules.d/99-xun-video.rules
sudo udevadm control --reload
sudo udevadm trigger --subsystem-match=video4linux
```

`gustavo` está en `video` y `render`. `renderD128` es `root:render 666`.
Con la regla `99-xun-video.rules` los nodos quedan `root:video 0666`, así que
cualquier usuario puede abrir `/dev/video*` sin pertenecer al grupo `video`.

### 5.4 Launcher de Chromium

Archivos en el repo:
- `scripts/chromium-vaapi` (copiar a `~/bin/chromium-vaapi`).
- `docs/99-xun-venus-pm.rules`.

En la tablet:

```
~/.local/share/applications/org.chromium.Chromium-xun-vaapi.desktop
	Name=Chromium (VA-API xun)
	Exec=/home/gustavo/bin/chromium-vaapi %U
```

El wrapper fija:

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

Importante: **no** poner `Vulkan` dentro de `--enable-features`; DMD midió que
eso reduce a cero los `CreateContext`. `--use-angle=vulkan` es otra cosa y en
esta generación tampoco se usa.

### 5.5 mpv / YouTube sin navegador

`~/.config/mpv/mpv.conf`:

```
hwdec=vaapi
vo=gpu
gpu-api=opengl
video-sync=display-resample
ytdl-format=bv*[vcodec^=avc1][height<=720]+ba/best[height<=720]
```

`~/.config/environment.d/99-xun-vaapi.conf`: `LIBVA_DRIVER_NAME=venus`.

`yt-dlp` **no descarga el vídeo para guardarlo**: mpv lee el stream directo.
Uso: `mpv "https://www.youtube.com/watch?v=ID"`.

---

## 6. Evidencia de que VA-API está activo

### 6.1 `vainfo`

```
Driver version: Qualcomm Venus stateful V4L2 VA-API backend 0.12.0
VAProfileH264ConstrainedBaseline: VAEntrypointVLD / EncSlice
VAProfileH264Main:                VAEntrypointVLD / EncSlice
VAProfileH264High:                VAEntrypointVLD / EncSlice
VAProfileHEVCMain:                VAEntrypointEncSlice
VAProfileVP9Profile0:             VAEntrypointVLD
```

### 6.2 mpv

- Local H.264 720p, `--hwdec=vaapi`, 30 s: `Using hardware decoding (vaapi)`,
  `DROPS=0`, sin errores Venus.
- Local VP9 720p, igual: `DROPS=0`.
- YouTube H.264 forzado 720p, 30 s: `DROPS=0`, `FMT=h264`.
- `--vo=dmabuf-wayland` con VA-API no funciona aquí (`hwupload` no soporta el
  formato), así que se usa `vo=gpu` + `display-resample`.

### 6.3 Chromium desde el lanzador

Media final verificada en la sesión:

- `fuser /dev/video13` → PID del GPU process (9399 en una medición).
- `ls -l /proc/<gpu>/fd | grep video13` → 1 fd abierto.
- `/proc/<gpu>/maps` → 4 entradas de `venus_drv_video.so`.
- `--enable-features=VaapiVideoDecodeLinux,VaapiVideoDecodeLinuxGL,VaapiVideoDecoder,...`.
- `dmesg`: 0 `System error`, 0 `wait for cpu`, 0 `rcg didn't update`.
- `/dev/video12` encoder y `/dev/video13` decoder presentes; `power/control=on`.
- CPU de renderer: ~56 % de un núcleo con VA-API vs ~140–160 % cuando cae a
  software.

### 6.4 Contadores de frames (YouTube, CDP `getVideoPlaybackQuality`)

| Escenario | Resolución | total | dropped | % |
|---|---|---:|---:|---:|
| Chromium VA-API | 1920×1080 | 1010 | 34 | 3,37 % |
| Chromium VA-API | 1280×720 | 925 | 6 | **0,65 %** |
| Chromium software | 1920×1080 | 1388 | 59 | 4,25 % |
| mpv VA-API | 1280×720 | — | 0 | 0 % |

Advertencia metodológica: no son mediciones simultáneas ni con el mismo
segmento de vídeo; sirven como orden de magnitud, no como benchmark.

---

## 7. Lo que NO está resuelto (trabajo para cero caídas)

El usuario reporta que en Android el mismo contenido no pierde frames. No
hemos medido Android todavía, así que no sabemos si es:
- distinta resolución/bitrate elegido por el cliente Android;
- distinta ruta (OMX/MediaCodec, `msm_vidc` downstream, surface superínea);
- distinta sincronía/fences; o
- simplemente que Android no cuenta `droppedVideoFrames` igual que Chrome.

Candidatos a investigar, en orden:

1. **Orden de display vs decode**: DMD midió que el modo display-order pierde
   99,79 % de frames en Firefox; el modo decode-order baja a 4,17 %. Ya
   forzamos decode-order en Venus, pero queda reordenamiento residual. Medir
   `timestamp` de QBUF/CAPTURE vs `VAPictureParameterBuffer` para ver si el
   surface correcto se entrega tarde.
2. **ABR de YouTube**: el vídeo de prueba se sirvió a 1080p aunque se pidió
   `vq=hd720`. Forzar 720p vía menú (CDP: `.ytp-settings-button` → Calidad →
   720p) bajó las caídas a 0,65 %. Hay que eliminar el cambio de resolución
   durante la reproducción (extensión h264ify no fija resolución).
3. **DRC**: el driver actual devuelve `EOVERFLOW` o reconfigura de forma
   todavía no validada. Un intento anterior de `DEC_CMD_STOP` + drenaje
   provocó un firmware assert (ver §4.5). Necesita secuencia type-stateful
   correcta y A/B con `CreateContext`.
4. **Presentación EGL/GBM**: Chrome usa EGLImage sobre `msm_drm`. CFM880
   sugiere que es frágil en Adreno/KGSL. Instrumentar
   `vaExportSurfaceHandle` (flags, fd, modifier, pitch) y comparar con mpv.
5. **Sandbox flatpak / dma-heap**: `/dev/dma_heap/system` no es visible dentro
   del sandbox; Chrome puede estar cayendo a memfd no importable en parte de
   los frames.
6. **Watchdog de Chrome**: DMD documenta que 16 frames lentos desactivan la
   decodificación por hardware (`media.ffmpeg.disable-software-fallback`).
   Por ahora no hay evidencia de que esté ocurriendo, pero hay que vigilarlo.

### Protocolo de medición recomendado

```sh
# 1. confirma decoder vivo
sudo fuser /dev/video13
ls -l /proc/$(pgrep -f -- '--type=gpu-process' | head -1)/fd | grep video13

# 2. CDP (si el Chromium se lanzó con --remote-debugging-port=9222)
#    evaluate:
(()=>{const v=document.querySelector('video');const q=v.getVideoPlaybackQuality();
 return JSON.stringify({t:v.currentTime,w:v.videoWidth,h:v.videoHeight,
 total:q.totalVideoFrames,dropped:q.droppedVideoFrames,corrupt:q.corruptedVideoFrames})})()

# 3. kernel
sudo dmesg | grep -iE 'venus|system error|wait for cpu|rcg didn'
```

### Regla de seguridad

Si aparece `System error has occurred, recovery failed to init HFI`, el
firmware quedó wedged: `rmmod/modprobe` y `unbind/bind` fallan con `-110` y
los nodos desaparecen. **Hay que reiniciar**. Antes de probar cambios en el
driver, guardar el `.so` bueno y tener reinicio físico disponible.

---

## 8. Commits y archivos relacionados

| Commit | Contenido |
|---|---|
| `4b84f11` | Venus abre pero no entrega frames (`-110`) |
| `5c8d5b3` | DMD bloqueado por controles privados `msm_vidc` |
| `ad3dd72` | VA-API funcionando en mpv/ffmpeg con `venus-vaapi-driver` |
| `571f95a` | Chromium VA-API: `vaEndPicture` síncrono + orden de decode; launcher |

Archivos:
- `docs/NURA.md`: registro cronológico dentro del documento de Nura.
- `docs/MEDIA.md`: diagnóstico original del fallo `-110`.
- `docs/venus-vaapi-xun.patch`: primeros dos fixes (VUI, mínimo 16×16).
- `docs/venus-vaapi-xun-full.patch`: patch acumulado v0.12.0 → estado final.
- `scripts/chromium-vaapi`: wrapper del lanzador.
- `docs/99-xun-venus-pm.rules`: regla udev de `power/control=on`.

---

## 9. Hipótesis a revisar (investigación en frío)

Lectura adicional posterior al commit `c696857`. **No se tocó Android ni el
plan de dual boot.** Todo lo de abajo son hipótesis con evidencia de
documentación/código, **no mediciones propias nuevas**.

### H1. Superficie reciclada sin generaciones ni fences

CFM880 (`docs/architecture.md` de `iris-vaapi`) indica tres requisitos que
Chrome necesita y nuestro driver no implementa explícitamente:

- superficies exportadas estables, que sobrevivan al ciclo del context;
- **generaciones** de superficie, para que un frame CAPTURE tardío no
  sobrescriba una superficie ya reutilizada;
- **fences** de reserva, para cubrir escrituras asíncronas sobre DMA-BUF
  exportado.

Nuestro `struct venus_surface` (`src/backend_internal.h`) no tiene generación
ni fence. `venus_decode_store_frame_locked()` busca la superficie por
`frame->tag`, que es el `VASurfaceID` enviado en el timestamp del buffer
OUTPUT. DMD v0.4.7 encontró exactamente este problema en AV1: el cliente
recicla `VASurfaceID` y hubo que añadir un `frame_seq` aparte.

Chrome exporta toda la piscina de superficies **antes** de decodificar y
decide con su propio DPB cuándo muestrearlas. Si un frame tardío se escribe en
un ID ya reciclado, el resultado es un frame viejo en la superficie nueva:
exactamente el tipo de pérdida/corrupción que estamos viendo.

Cómo probarlo: instrumentar `vaExportSurfaceHandle`, `vaBeginPicture` y el
callback de frame con `tag`, `VASurfaceID`, `frame_seq` y timestamp; buscar
casos en los que el frame recibido corresponda a un ID ya reasignado.

### H2. Mi `VENUS_VAAPI_SYNC_END` no es el contrato DMD v0.4.6

DMD v0.4.6 arregló “Chrome采样未写入的surface” así:

- Chrome nunca llama `vaSyncSurface` (0 llamadas; Firefox, 1500).
- La corrección **no bloquea** esperando el frame destino: antes de que
  vuelva `vaEndPicture`, escribe en las superficies los frames **ya listos**.
- Además aplica un gate: solo recoge frames de superficies que Chrome ya
  exportó como dmabuf (`s->exported`). DMD midió 33,0 → 56,1 fps.

Nuestro fix actual espera hasta 3 s por **la superficie destino** concreta.
Eso paró el congelamiento de 30 s, pero puede estar bloqueando o descartando
frames cuando todavía no hay nada listo, o escribiendo en una superficie que
Chrome aún no ha exportado. Es una aproximación burda del contrato real.

A/B a hacer:

1. Estado actual: espera bloqueante de 3 s por el target.
2. Modelo DMD: recoger frames ya listos, sin bloquear, solo superficies
   exportadas; `vaEndPicture` devuelve enseguida.

Medir drops y `CreateContext` en ambos.

### H3. `DISPLAY_DELAY` puede no ser equivalente a `OUTPUT_ORDER=1`

Puse `V4L2_CID_MPEG_VIDEO_DEC_DISPLAY_DELAY=0` y
`V4L2_CID_MPEG_VIDEO_DEC_DISPLAY_DELAY_ENABLE=1` para forzar salida en orden
de decode y quitar el bloqueo de 30 s.

Pero DMD usa un control privado de `msm_vidc`, `OUTPUT_ORDER=1`, y deja el
reordenamiento al DPB del cliente. En mainline Venus, `vdec_ctrls.c` solo
copia `display_delay` al HFI; no está demostrado que ambos controles sean
semánticamente iguales.

Cómo comprobarlo: comparar timestamps de QBUF/DQBUF y orden de
`VAPictureParameterBuffer`; hacer A/B `DISPLAY_DELAY` 0 vs 1 y ver si cambian
los drops o el orden de presentación.

### H4. La secuencia de DRC está incompleta

DMD v0.4.4 documenta la secuencia correcta sobre `msm_vidc`:
`FLUSH_CAPTURE` → esperar `FLUSH_DONE` → `STREAMOFF(CAPTURE)` →
`REQBUFS(CAPTURE,0)` → reconfigurar → `STREAMON(CAPTURE)` →
`SESSION_CONTINUE`.

`qcom-venus` mainline no ofrece `FLUSH_DONE` ni `SESSION_CONTINUE`, así que
no se puede copiar. Mi intento de añadir `DEC_CMD_STOP` + drenaje disparó un
firmware assert (ver §4.5). Hay que derivar la secuencia stateful estándar
para `V4L2_EVENT_SOURCE_CHANGE` y probarla con ABR real de YouTube.

### H5. PPS H.264 inicial: `num_ref_idx` de un IDR

`append_pps()` en `src/h264_annexb.c` escribe
`first_slice->num_ref_idx_l0_active_minus1`. DMD v0.4.6 midió que VA-API
reporta 0 para el primer IDR y que eso corrompe las primeras imágenes en
Chrome; su fix usa `num_ref_frames-1` cuando no hay slice parameter fiable.

Nuestro writer podría tener el mismo defecto. Es barato comprobarlo comparando
las primeras imágenes en Chrome contra la decodificación por software.

### H6. Propiedad de fd / ciclo de vida de sesión (prioridad baja)

DMD v0.4.7 encontró dos crashes de GPU en Chrome que no eran una carrera
de ejecución:

- `close(0)` 24 veces por session teardown, por un array `extra[]` no
  inicializado (Chrome intercepta `close()` y valida propiedad de fd);
- `io_busy` liberado antes de la última referencia, con `DestroyContext`
  cerrando el fd mientras un hilo aún lo usaba.

Nuestro driver no tiene ese array `extra[]` y el callback es síncrono, pero el
cierre hace `STREAMOFF` + `REQBUFS(0)` + `close(fd)` directamente. No hay
evidencia de que esté pasando aquí, pero conviene revisarlo si aparece un
`GPU process exited unexpectedly`.

### Orden de trabajo propuesto

1. H1 + H2 juntas: instrumentar superficies y probar el modelo DMD de
   `vaEndPicture` no bloqueante.
2. H3: verificar `DISPLAY_DELAY` vs orden real.
3. H4: DRC stateful correcta, con backup del `.so` y reinicio disponible.
4. H5: PPS inicial, si quedan defectos en las primeras imágenes.
5. H6 solo si aparece un crash de GPU.

Antes de cualquier prueba: medir Android con el mismo vídeo/códec/resolución
y duración. Sin esa base no se puede saber si el 0,65 % es aceptable o si el
objetivo real es 0.
