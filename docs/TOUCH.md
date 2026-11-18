# Touchscreen calibration (FT8203)

The Redmi Pad SE uses a FocalTech FT8203 on GENI SPI (`spi0.0`), driven by
`build/kernel-touch/ft8203-spi.c`. This note records the calibration work
done on the live unit (8 GB, panel `m84_42_03_0c`).

## Kernel mapping

The controller reports coordinates in a grid that the driver maps onto the
1200x1920 panel. The driver mirrors both axes because the panel is mounted
180 degrees relative to the splash scanout (`ft8203_report`):

```
x_out = 1199 - x_raw * 1200 / 1536
y_out = 1919 - y_raw * 1920 / 2400
```

## libinput X calibration (affine matrix)

Even after the kernel mapping, the touch point was offset horizontally:
pressing near the right edge painted ~0.5 cm to the left, and compressing X
with a plain scale fixed the right edge but pushed the left edge ~1 cm to
the right. The cause: the sensor does not report 0..1199 across the panel.
Measured with `evtest` on the live unit:

- physical LEFT edge  -> X ~= 30
- physical RIGHT edge -> X ~= 1199

A pure scale `x' = a*x` cannot align both ends, so udev applies an **affine**
libinput calibration matrix (`build/device/etc/udev/rules.d/99-xun-touch.rules`):

```
x' = 1.0257 * x - 0.0257     (normalized: 30/1199 -> 0, 1199/1199 -> 1)
y' = y
LIBINPUT_CALIBRATION_MATRIX = "1.0257 0 -0.0257 0 1 0"
```

Verified by drawing with a finger in Pinta: the stroke lands exactly under
the touch point on both edges.

## How to re-measure

```sh
evtest /dev/input/event3        # grep ABS_MT_POSITION_X
# touch the left edge, note the reported X; touch the right edge, note it.
# For sensor range [L, R] on a 1199-wide axis:
#   a = 1199 / (R - L)
#   c = -a * L / 1199
```
