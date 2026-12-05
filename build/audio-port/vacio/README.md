# REA de audio — Redmi Pad SE (xun)

Contenido incorporado desde `~/vacio` (PC de trabajo) al proyecto principal.
Es la evidencia y la implementacion propia del subsistema de audio (4 altavoces
FS1815), documentada en `audio_re/INFORME.md`.

## Estructura

- `audio_re/` — datos crudos de la ingenieria inversa: INFORME.md (analisis
  completo), DTB/DTS, dumps de mixer/controles, strace del HAL, .ko del vendor,
  `mixer_paths_*.xml`, `kallsyms_builtin.txt`, imagenes de arranque de Android.
- `xun-audio/` — implementacion final: driver `kernel/fs1815.c`, librería
  `userspace/libxunaudio`, utilidad `xun-audioctl`, UCM (`ucm/HiFi.conf`,
  `ucm/SM6225-Xun.conf`), capturas de calibracion de las 4 esquinas (`jack/`),
  script de validacion (`tools/validate_corners.sh`).
- `*.wav` — locuciones usadas para verificar cada altavoz por separado.

## Imagenes comprimidas

`audio_re/boot.img.gz` y `audio_re/vendor_boot.img.gz` son los originales
comprimidos con gzip (el limite de GitHub es 100 MB por archivo). Restaurar:

```sh
gunzip -k audio_re/boot.img.gz
gunzip -k audio_re/vendor_boot.img.gz
```

## Estado

Este material es la fuente de verdad del fix de audio. La solucion aplicada al
rootfs Arch glibc/systemd esta en `build/audio-port/` (UCM + servicio) y en el
kernel (driver FS1815). No mezclar con los experimentos descartados que se
documentan en `docs/AUDIO.md`.
