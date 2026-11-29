# Port VA-API nuevo para Venus (xun)

Directorio de trabajo: `/home/deck/xun-venus-port` (fuera de este repo).

## Estado

* Basado en `snowf14k3/venus-vaapi-driver` v0.12.0 `main` intacto
  (`src-clean/`), con 5 patches pequeños y reproducibles en `patches/`.
* Compila cross aarch64 glibc: `out/venus_drv_video.so`, MD5
  `3b14b9745597c65d00c6463d84717ad1`, exporta `__vaDriverInit_1_24`.
* Cubre H.264 (VLD+EncSlice), HEVC (VLD+EncSlice, activo por defecto en xun),
  VP8 (VLD+EncSlice) y VP9 (VLD). Coincide con `media_codecs.xml` salvo
  `secure` y HEIC.
* **Pendiente**: prueba real arrancando Linux (`vainfo`, mpv, Chromium).

## Diferencia con el trabajo anterior

El driver anterior usaba un único diff acumulado con fuzz y HEVC decode
dependía de `VENUS_VAAPI_EXPERIMENTAL_HEVC_DECODE=1`. Aquí cada cambio es un
patch independiente que aplica limpio sobre el upstream, y HEVC está activo
por defecto con `VENUS_VAAPI_DISABLE_HEVC_DECODE=1` como salida de emergencia.

Ver `README.md` del proyecto para build, instalación y requisitos de
firmware/udev.
