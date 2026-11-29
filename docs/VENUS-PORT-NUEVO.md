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

## Encoder: bloqueo conocido

`h264_vaapi` y `hevc_vaapi` **cuelgan el core de vídeo** en SM6225 y obligan a
reiniciar la tablet (se repitió dos veces). Por eso los entrypoints
`VAEntrypointEncSlice` están **ocultos por defecto**; se pueden habilitar solo
para experimentos controlados con `VENUS_VAAPI_ENABLE_ENCODE=1`.

Esto contradice la tabla teórica del upstream (que anunciaba encode): el
hardware de esta tablet solo puede usar decode de forma fiable por ahora.

## Diferencia con el trabajo anterior

El driver anterior usaba un único diff acumulado con fuzz y HEVC decode
dependía de `VENUS_VAAPI_EXPERIMENTAL_HEVC_DECODE=1`. Aquí cada cambio es un
patch independiente que aplica limpio sobre el upstream. Los antiguos
`decode.c.patch` y `v4l2_decoder.c.patch` se retiraron porque el upstream ya
trae esas funciones y generaban un símbolo inexistente.

Ver `README.md` del proyecto para build, instalación, udev y requisitos de
firmware.
