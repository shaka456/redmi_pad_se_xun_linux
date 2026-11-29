# Cutefish Desktop — disponibilidad y backend

Investigación para la instalación de Nura en la tablet xun.

## Disponibilidad en Alpine

- `apk search cutefish` en la tablet (Alpine v3.23 `main` + `community` y
  repositorio `@pmos` v25.12): **sin resultados**.
- No hay APKBUILD en `alpinelinux/aports` ni paquetes en pmOS.
- Cutefish se distribuye como **ISO/paquetes Debian amd64/arm64** o se compila
  desde el código fuente.

Conclusión: en Alpine no está empaquetado. Hay que compilarlo desde source o
instalarlo desde el repo Debian de Cutefish (mezcla de glibc en musl, con
riesgo).

## Backend / arquitectura (Cutefish 2026)

La versión actual (2026) fue reescrita desde cero; **no es la de Qt 5/KWin**.

| Capa | Tecnología |
|---|---|
| Compositor | `cutefish-compositor`, **Wayland** propio, con shell, dock, launcher, lock screen y efectos. Sin GNOME/KWin debajo. |
| Toolkit | `cutefish-toolkit`, C++ nativo renderizado con **Skia sobre GLES**. |
| Apps | nativas sobre ese toolkit (Files, Settings, Terminal, Video Player...). |
| Display manager | `cutefish-dm` (opcional; se puede usar SDDM/GDM/LightDM). |
| X11 | `XWayland` opcional (`-DCUTEFISH_ENABLE_XWAYLAND=OFF` para compilar sin él). |

## Requisitos (de `docs/building.md`)

- GPU con **EGL + OpenGL ES 2** y kernel modesetting.
- **systemd + systemd-logind** (Alpine usa OpenRC: incompatibilidad directa).
- Wayland >= 1.23, wayland-protocols >= 1.39, PipeWire >= 0.3.65,
  CMake >= 3.22, compilador C++20, Clang (para Skia).
- Skia y PDFium se descargan en pinned revisions durante el build.
- `cutefish-core` usa `gbm`, `libdrm`, `libavcodec`, `libavformat`, `libavutil`,
  `libswscale` y **`libva`**.
- `video-player` usa `libmpv >= 2.0` (libmpv 0.35).

## Implicación para xun

El requisito de **systemd** es el bloqueo principal para instalarlo sobre el
Alpine actual (OpenRC). Además, el compositor dibuja con GLES sobre EGL, que es
exactamente el punto donde Chromium tuvo el conflicto
`EGL display does not support requested client API 'OpenGL' (supported:
OpenGL_ES)`. Antes de instalar Cutefish conviene resolver la interop EGL/VA-API,
porque el nuevo desktop dependerá del mismo stack.

Estado: **pendiente**. No se instala todavía.
