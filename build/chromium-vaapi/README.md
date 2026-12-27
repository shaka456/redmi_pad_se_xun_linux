# Chromium 156 (Debian arm64) con VA-API para xun

El Chromium de Arch Linux ARM se compila con `use_vaapi=false,
use_v4l2_codec=true`, por lo que **nunca puede llamar a libva**. El de Debian
arm64 incluye ambos backends y permite elegir VA-API en runtime.

## Por qué este build

- Debian arm64 compila con `use_v4l2_codec=true` **y** `use_vaapi=true`.
- Feature `kPreferV4L2VideoAcceleration` (desactivada) permite seleccionar
  VA-API como backend por defecto; se fuerza con
  `--disable-features=PreferV4L2VideoAcceleration`.
- Verificado: el GPU process mapea `/usr/lib/dri/qcom_drv_video.so` y
  `libva-drm.so.2`; `SystemInfo.getInfo` → `video_decode: enabled`;
  `chrome://media-internals` → `VaapiVideoDecoder`,
  `kIsPlatformVideoDecoder: true`.

Cadena resultante:

```
Chromium 156 → libva → qcom_drv_video.so → V4L2 (/dev/video13) → Venus 6.0
```

## Paquetes (.deb incluidos)

- `chromium_156.0.8078.149-1_arm64.deb`
- `chromium-common_156.0.8078.149-1_arm64.deb`
- `chromium-sandbox_156.0.8078.149-1_arm64.deb`
- `libjpeg62-turbo_2.1.5-4_arm64.deb` (Arch solo trae `libjpeg.so.8`)
- `libxnvctrl0_470.239.06-1_arm64.deb` (no existe en ALARM)

## Instalación realizada en el tablet

```sh
# Extraer .deb (sin dpkg, con ar + tar) en /tmp/xun-venus/debian-chromium
for f in *.deb; do d="${f%%_*}"; mkdir -p "$d"; (cd "$d" && ar x "../$f" && tar xf data.tar.*); done
# Los 2 .deb de libs se extraen en libs/
sudo install -d -m 0755 /opt/chromium-vaapi
sudo cp -a chromium libs /opt/chromium-vaapi/
sudo install -m 0755 launch.sh /usr/local/bin/chromium-vaapi
sudo install -m 0644 chromium-vaapi.desktop /usr/share/applications/chromium-vaapi.desktop
```

Lanzador: `/usr/local/bin/chromium-vaapi`
Entrada de menú: **Chromium (VA-API xun)**

## Estado funcional

- H.264 **Baseline** 1920×1080@60: reproduce, `dmesg` limpio, sin wedge.
- H.264 **High profile**: `error decoding stream` + `SFR ... Err_Fatal` +
  `System error has occurred, recovery failed to init HFI`. Requiere reinicio.

El fallo con High profile (B-frames/CABAC) es el hueco ya identificado en
`docs/VAAPI-CONTRATO-XUN.md`: falta portar a Venus el parche de Iris
`0001 decode-order output` (`DECODE_ORDER_OUTPUT`). En Android el mismo vídeo
funciona porque `msm_vidc` (downstream) sí implementa ese contrato.
