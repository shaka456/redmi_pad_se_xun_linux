# Contrato VA-API en xun: qué debemos responder nosotros

Fecha: 2026-12-10. Estudio de `/tmp/opencode/qcom-va-driver` (Iris, HEAD
`3392309`) frente a `/home/deck/xun-venus-port` (Venus).

## 1. El contrato, pregunta por pregunta

| App pregunta | Respuesta que debe dar VA-API | Estado en Venus |
|---|---|---|
| ¿Cómo te cargo? | `.so` en `/usr/lib/dri/`, `vaInitialize` sobre `/dev/dri/renderD128` | OK: `venus_drv_video.so`, `LIBVA_DRIVER_NAME=venus`, `vainfo` funciona |
| ¿Qué códecs tienes? | H.264 Main/High VLD, VP9 P0 VLD, HEVC Main/Main10 VLD | OK: los expone `vainfo` |
| ¿Dame superficies exportables? | `vaExportSurfaceHandle`: fd DMA-BUF, pitch, modifier lineal; `/dev/dma_heap/system` | Parcial: solo `SEPARATE_LAYERS`, sin PRIME1/PRIME2 ni `acquire_buffer_handle` |
| ¿Quién sincroniza? | `vaSyncSurface` / `vaQuerySurfaceStatus`, sin bloquear al productor | Parcial: mutex global retenido hasta 30 s; `query_surface_status` no bombea la cola |
| ¿Dame buffers CAPTURE en orden de decode y reciclables? | Pool grande, decode-order real, timestamps en error, reciclado seguro | **Falta**: pool 20→32, MMAP, reencolado inmediato, sin correlación por token; aquí rompe Chromium |

Chromium añade dos exigencias propias: `--render-node-override=/dev/dri/renderD128`
porque `msm_drm` no es PCI, y el feature `AcceleratedVideoDecoder` (nombre
correcto; `AcceleratedVideoDecode` no existe).

## 2. Lo que Iris hace y Venus no

Ideas limpias del driver Iris, por orden de retorno:

1. **Alias `msm_drv_video.so`** junto a `qcom_drv_video.so`: libva autodetecta en
   MSM sin `LIBVA_DRIVER_NAME`. En Venus hoy dependemos de la variable global.
2. **`GST_VA_ALL_DRIVERS=1`** y ranks en environment.d/profile.d para GStreamer.
3. **`persistent_export`**: la primera export antes del primer frame congela el
   storage; el decoder copia dentro en vez de cambiar el buffer. Venus ya copia
   dentro, pero no lo declara ni cuenta handles derivados/mapas.
4. **`end_picture` sincroniza si hay export persistente**: Chromium no llama
   `vaSyncSurface` tras `vaEndPicture`. Venus lo parchea con un wait de 250 ms.
5. **`vaQuerySurfaceStatus` con `refresh()` no bloqueante** (`try_lock` + pump 0).
6. **`finish()` drena pending antes de destruir el contexto**.
7. **`capture_pool_size()` con presupuesto**: preferido `surfaces+4`, clamp
   32–64, límite por `sizeimage` (768 MiB en Iris). Venus usa `min+2`, clamp 32.
8. **Reencolado solo si `use_count()==1`**: nadie más (superficie, imagen
   derivada, copia GPU) retiene el CAPTURE. Venus reencola en caliente.
9. **Errores por token con timestamp conservado** y relleno gris neutro sin
   sobrescribir storage exportado. Venus solo marca `ready=true`.
10. **`COMPOSED_LAYERS` y PRIME1/PRIME2** con validación estricta (incluido
    `lseek` para comprobar tamaño real del fd).

## 3. Los 5 parches de kernel de Iris

Todos aplican `git apply --check` limpio sobre `build/src/linux-7.3.5`, pero
tocan `drivers/media/platform/qcom/iris/`, que está presente y **inactivo**
(`CONFIG_VIDEO_QCOM_IRIS=m` frente a `CONFIG_VIDEO_QCOM_VENUS=y`). Hay que
traducirlos a `drivers/media/platform/qcom/venus/`:

| Parche Iris | Aplicable a Venus |
|---|---|
| `0001 decode-order output` (HFI gen2 → `DECODE_ORDER_OUTPUT`) | Concepto sí; verificar que firmware 6.0 respete `DISPLAY_DELAY=0` con B-frames |
| `0002 larger capture pools` (máx. 64) | Sí: subir el clamp de 32 con presupuesto de memoria |
| `0003 deblocking controls` | No: encoder-only, y EncSlice sigue oculto |
| `0004 preserve timestamps on error buffers` | Sí: comprobar `vb2_buffer_done` de Venus y añadir correlación en userspace |
| `0005 recycle non-display/NOSHOW` | No: AV1/HFI-gen2; Venus no tiene AV1 HW |

## 4. Plan de implementación (rutas de destino)

Toda mejora durable debe entrar como parche en `/home/deck/xun-venus-port/patches/`
porque `build.sh` borra y regenera `src/` desde `src-clean/`.

| Paso | Archivo destino | Cambio |
|---|---|---|
| A. Alias y environment | `src/meson.build`, `packaging/` | symlink `msm_drv_video.so`, environment.d con `GST_VA_ALL_DRIVERS=1` |
| B. Export | `src/src/objects.c` | `COMPOSED_LAYERS`, `acquire_buffer_handle`, flags `persistent_export`/`acquired_handles` en `backend_internal.h` |
| C. Formatos y contexto | `src/src/backend.c`, `decode.c`, `objects.c` | NV12+P010 para HEVC Main10, contexto con 0 render targets, PRIME opcional |
| D. Sync | `src/src/decode.c` | `refresh()` no bloqueante en `query_surface_status`, soltar mutex global, timeout 5 s, `finish()` en destroy, contador de token global |
| E. Pool y reencolado | `src/src/v4l2_decoder.c` | `capture_pool_size()` con presupuesto, EXPBUF opcional, reencolado con `use_count()==1` |
| F. Errores | `src/src/decode.c`, `objects.c` | correlación por tag, `fill_neutral_surface()`, timestamp preservado (parche kernel Venus si hace falta) |
| G. Kernel | `build/patches/venus-*.patch`, `build/build-xun.sh` | traducir 1, 2 y 4; reconstruir `build/out/boot-xun.img` y flashear `boot_b` (**pedir permiso antes**) |
| H. Chromium | `scripts/chromium-xun-vaapi-native` | mientras no esté F+G, `--disable-accelerated-video-decode`; después, `AcceleratedVideoDecoder` + `VaapiIgnoreDriverChecks` |

## 5. Verificación del contrato

1. `vainfo --display drm --device /dev/dri/renderD128`: perfiles/entrypoints.
2. `ffmpeg -hwaccel vaapi` y `mpv --hwdec=vaapi`: `fuser /dev/video13`.
3. Chromium: `chrome://gpu` → `video_decode: enabled`; `fuser /dev/video13`;
   `dmesg` sin `CAPTURE queue failed` ni `System error` durante 5 min.
4. `getVideoPlaybackQuality()` vía CDP para caídas.

## 6. Riesgos

- Firmware 6.0: no probado con B-frames; mínimo 16×16 no subir.
- Sin AV1 HW: no publicar `VAProfileAV1Profile0`; no portar NOSHOW.
- Encode inestable: mantener oculto `VAEntrypointEncSlice`.
- `MSM_BO_WC` frente a coherente: no importar DMABUF directo sin probe de
  `MSM_BO_CACHED_COHERENT`.
- Presupuesto de CAPTURE: SM6225 tiene menos IOVA que SC8280XP; medir.
- Vendor `kOther` implica global VA lock: conservar el mutex único de Venus.
- Cambios en `src/` se pierden; siempre parche. Los `.so` glibc se reinstalan
  también en los cuatro runtimes Flatpak.
