# Cámaras: estado verificado (2026-12-02)

## Verificado HOY en Android vivo (única fuente de verdad)

- Trasera GC08A3 (0x20 8-bit / 0x10 7-bit): CAM_START_DEV Success, captura JPEG
  2448x3264 real (433 KB), pipeline completo funcionando (lente tapada → negro).
- Frontal GC05A2 (0x7e 8-bit / 0x3f 7-bit): CAM_START_DEV Success + preview
  visible en Aperture. Ambos sensores operativos en el mismo hardware.
- FDT en vivo: sensors en qcom,cam-sensor0 (rear, cci-master 0, MCLK0 GPIO20,
  reset GPIO18) y qcom,cam-sensor1 (front, cci-master 1, MCLK1 GPIO21, reset
  GPIO24); rails cam_vio=L13, cam_vana=L21, cam_vdig=L1, cam_clk=gcc_camss_top;
  VAF=L19 (solo trasera); CSIPHY rear=0 (4 lanes, 336MHz), front=2 (2 lanes,
  448MHz). Todo coincide con el DTS del port (kernel #23, boot_b).

## Estado del port (kernel ya desplegado)

- CONFIG_VIDEO_QCOM_CAMSS=y + CONFIG_VIDEO_GC08A3=y + CONFIG_VIDEO_GC05A2=y
- DTB con camera@10/camera@3f a 19.2 MHz, CAMSS sm6225 completo, CCI ok.
- PENDIENTE DE PROBAR: primer arranque de Linux con este kernel. Esperado:
  gc08a3 0-0010 y gc05a2 1-003f hacen probe; si -ETIMEDOUT revisar gate de
  MCLK/CAMSS GDSC; si probee pero sin stream, comparar chromatix vs driver.

## Falta en el rootfs EndeavourOS (verificado en /data/media/Linux)

- libcamera NO instalado (ni libcamera, ni pipewire-libcamera, ni qcam).
- Hay: v4l2-utils (media-ctl, v4l2-ctl), PipeWire 1.6.12, KDE Plasma 6.8.
- Para app de cámara: pacman -S libcamera pipewire-libcamera-session qcam
  (o snapshot/gnome-camera). CAMSS expone /dev/video* crudos con v4l2-ctl
  para el primer smoke test sin libcamera.

## Nota de REA (no accionable para el port)

El chromatix usa un mapa de registros con datos de 16 bits (protocolo
GalaxyCore) distinto del mapa mainline; solo 16 direcciones coinciden con el
mapa 8-bit del datasheet. No es acción: los drivers mainline gc08a3/gc05a2
siguen el datasheet estándar y comparten die con variantes portadas upstream.
El probe en Linux es el único test real.
