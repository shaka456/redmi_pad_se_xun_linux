#!/bin/bash
# Chromium 156 (Debian arm64) con backend VA-API.
# Cadena: Chromium -> libva -> /usr/lib/dri/qcom_drv_video.so -> Venus V4L2.
P=/opt/chromium-vaapi
export LD_LIBRARY_PATH="$P/libs/usr/lib/aarch64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export LIBVA_DRIVER_NAME=qcom
export LIBVA_DRIVERS_PATH=/usr/lib/dri
export MESA_LOADER_DRIVER_OVERRIDE=msm
export GST_VA_ALL_DRIVERS=1
export XDG_RUNTIME_DIR=/run/user/1000
export WAYLAND_DISPLAY=${WAYLAND_DISPLAY:-wayland-1}
exec "$P/chromium/usr/lib/chromium/chromium" \
  --ozone-platform=wayland \
  --use-gl=angle --use-angle=gl \
  --render-node-override=/dev/dri/renderD128 \
  --ignore-gpu-blocklist \
  --disable-gpu-driver-bug-workaround \
  --enable-features=VaapiIgnoreDriverChecks \
  --disable-features=PreferV4L2VideoAcceleration \
  --user-data-dir="${XDG_CONFIG_HOME:-$HOME/.config}/chromium-vaapi" \
  "$@"
