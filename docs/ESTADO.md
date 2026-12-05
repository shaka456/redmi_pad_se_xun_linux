# Estado actual del port (resumen)

Fecha: 2026-11-30. Fuente de verdad por subsistema: los documentos enlazados.
Este archivo solo indica qué está resuelto y qué no.

## Resuelto
- **Android intacto**: GPT y sistema stock conservados; Linux vive en p91/media/Linux.
- **VA-API** nativo y Flatpak con `LIBVA_DRIVER_NAME=venus` global.
- **Sensores/rotación**: stack SSC compilado; `ssccli` lee el acelerómetro.
- **Audio**: driver FS1815 en el kernel; los 4 amplificadores encienden; UCM con ruta de mic interno.
- **Brillo**: stock-exact (2026-12-02): todo el dimming runtime es el KTZ8866
  por I2C (sin DBV runtime, demostrado por REA de `msm_drm.ko`); registros del
  chip idénticos a Android y sweep sysfs→chip lineal verificado; KDE controla
  `ktz8866-backlight` 0..2047 sin script de sincronización.
- **Suspensión**: `mem_sleep_default=s2idle` en el cmdline real del DTS.
- **CPU**: `schedutil` + cpuset `0-2,4-7`; script `xun-cpu-probe`.

## Pendiente
- **Audio**: solo suena un altavoz; hace falta recuperar los 4 en estéreo y luego corregir la inversión de canales. Ver `docs/AUDIO.md`.
- **Brillo**: resuelto el "máximo bajo": la causa no era CABC sino el doble
  dimming DBV+KTZ del diseño de 2026-11-29; con el control único por el KTZ
  el rango raw completo está disponible (verificado 2047 en el chip).
- **Cámaras**: GC08A3 no hace probe en `0-0010`; GC05A2 no aparece.
- **Suspensión**: verificar resume sin pérdida de periféricos.
- **Jack**: cambio de mic y altavoces como dispositivo secundario (WirePlumber).

## Regla de oro para la próxima sesión
No cambiar más de una cosa a la vez. Los detalles y decisiones descartadas
están en cada documento; el historial de experimentos no se reproduce aquí.
