# Brillo en xun: estudio y port

Fecha: 2026-11-29. Dispositivo en Android: `192.168.0.35:36123`.

## 1. Evidencia de Android

Android expone **dos** backlights:

```
/sys/class/backlight/bkl-bl            -> i2c-0/0-0011 (KTZ8866), max 2047
/sys/class/backlight/panel0-backlight  -> Panel DCS, max 2047
```

Barrí `settings put system screen_brightness` de 1 a 255 leyendo ambos nodos:

| setting | panel DCS |
| --- | --- |
| 1 | 73 |
| 5 | 105 |
| 10 | 143 |
| 40 | 377 |
| 80 | 687 |
| 128 | 1060 |
| 200 | 1620 |
| 255 | 2047 |

Es una recta con suelo: `DCS ≈ 73 + setting * (2047-73)/255`. El **mínimo
real es 73/2047 ≈ 3,6 %**, nunca 0; 0 está reservado para apagar.

Strace al lights HAL (`PID 1275`, `strace -e write,openat,ioctl`) más dmesg
limpio durante el cambio de brillo muestra la transición suave:

```
[drm:dsi_panel_set_backlight] lvl:567, 629, 701, 782, 875, 981, 1060, ...
[ktz8866_leds] bkl_brightness_set 255: backlight brightness is 0x237, 0x275, ...
[DisplayFeatureHal] Display brightness brightness=1066, 1198, 1350, ...
```

Los valores suben en escalones ~33 ms hasta el objetivo, y **ambos** devices
(panel y KTZ8866) se actualizan juntos. La rampa está en el HAL de Xiaomi,
no en el kernel.

## 2. Qué hacía Linux

`build/kernel-panel/panel-xiaomi-m84-*.c`:

```c
u16 level = brightness << 1;
ctx->bl_value = ((level >> 4) << 8) | (level & 0xf);   // nibble-swap
mod_delayed_work(..., 150 ms);                         // un solo DCS write
```

Eso explica los dos síntomas:

* `brightness=1` → nivel casi 0 → pantalla apagada (no hay suelo 73).
* Un único DCS write tardío, sin rampa, aplica el cambio de golpe; en este
  panel ese write perturba el vídeo y se ve media pantalla oscurecida antes
  que la otra.

Además el KTZ8866 no estaba habilitado: el driver mainline existe
(`drivers/video/backlight/ktz8866.c`) pero `CONFIG_BACKLIGHT_KTZ8866` no estaba
activo y el DT no tenía el nodo `bkl-bl@11`.

## 3. Port aplicado

Kernel/DTS:

* Los tres `panel-xiaomi-m84-*.c` ahora mapean
  `brightness → 73 + brightness*(2047-73)/2047` (0 sigue siendo apagado) y
  hacen una rampa de 96 niveles cada 33 ms hasta el objetivo, escribiendo DCS
  en cada paso, en vez de un único write a los 150 ms.
* `build/config/xun.config`: `CONFIG_BACKLIGHT_KTZ8866=y`.
* `build/patches/ktz8866-optional-regulators.patch`: hace `vddpos`/`vddneg`
  opcionales, porque el DT de stock (`bkl-bl@11`, GPIO 102) no declara esos
  rails; el chip se alimenta de un rail siempre activo y se habilita por GPIO.
* `build/kernel-dts/sm6225-xiaomi-xun.dts`: nodo `backlight@11` en `&i2c1`
  (4a84000) con `enable-gpios = <&tlmm 102 GPIO_ACTIVE_HIGH>` y estados
  pinctrl `bkl_active`/`bkl_sleep`, más `current-num-sinks = <6>` y rampas.

Userspace (`build/backlight-port/`, desplegado en el rootfs):

* `xun-backlight-sync` + `.service`: cada 100 ms copia
  `panel0-backlight/brightness` a `ktz8866-backlight/brightness`, para que
  ambos suban juntos como en Android.

## 4. Estado del despliegue

`build-xun.sh` terminó correctamente (tras mover el build a `/tmp` mientras
`/home` estaba al 98 %; ya hay 44 GB libres). El boot image nuevo
(`/tmp/opencode/rpse-build/build/out/boot-xun.img`, MD5
`3a468154e1a340d29a0f7252d493928a`) fue escrito en `boot_b` desde Android
usando `/dev/block/by-name/boot_b`, con slot activo `_a` (Android intacto).
Respaldo del boot anterior (el de cámaras): `build/out/boot-xun.prev-brightness.img`.
Verificación: coinciden los 67 MB completos y la cola de 364 544 bytes.

Falta arrancar Linux y comprobar:

```
dmesg | grep -iE 'ktz8866|backlight'
cat /sys/class/backlight/panel0-backlight/max_brightness   # 2047
cat /sys/class/backlight/ktz8866-backlight/brightness
systemctl status xun-backlight-sync
echo 1 | sudo tee /sys/class/backlight/panel0-backlight/brightness   # debe verse luz tenue
echo 2047 | sudo tee /sys/class/backlight/panel0-backlight/brightness
```

Verificar visualmente que la transición es suave y que el mínimo no apaga la
pantalla. Añadido a `docs/PENDIENTES.md`.

## 5. Variantes de panel ("kits") según fuentes públicas

El repo oficial de Xiaomi `MiCode/vendor_qcom_proprietary_display-devicetree`,
rama `xun-t-oss`, trae **dos** paneles M84:

* `panel_m84_36_02_0a_fhdp_video` (el por defecto en
  `display/khaje-sde-display-idp.dtsi`)
* `panel_m84_35_03_0b_fhdp_video`

`specdeviceinfo.com` muestra una unidad xun real con
`LCM panel_m84_35_03_0b_fhdp_video`. Nuestra unidad arranca con un **tercer**
kit, `m84_42_03_0c`, que viene del dump de stock y no está en el DTS público
de Xiaomi. En la práctica hay **al menos tres kits** M84 para xun; el nuestro
es el 42.

Los tres usan el mismo esquema: `bkl-bl@11` (KTZ8866) + DCS brightness con
`qcom,mdss-brightness-max-level = <2047>`. La diferencia sospechosa para el
brillo bajo es que el DTS oficial programa comandos CABC completos
(`qcom,mdss-dsi-dispparam-cabc-*-command`, con `0x55 01/02/03`), mientras
nuestro driver `panel-xiaomi-m84-42-03-0c.c` solo escribe
`MIPI_DCS_SET_CABC_MIN_BRIGHTNESS` y `WRITE_CONTROL_DISPLAY = 0x2c` en el init.
No está demostrado que sea la causa; queda como hipótesis pendiente.

## 6. Medición en Android con el brillo máximo y mínimo (2026-11-29)

El usuario puso el panel primero al máximo y después al mínimo mientras se
muestreaban `/sys/class/backlight/{bkl-bl,panel0-backlight}/brightness` y
`dmesg` cada 100 ms (`/tmp/opencode/bl-measure.txt`,
`/tmp/opencode/bl-dmesg.txt`):

| Estado | `screen_brightness` | DCS `panel0-backlight` | KTZ register |
| --- | --- | --- | --- |
| máximo | 255 | **2047** (0x7ff) | **0x7ff** |
| mínimo | 1 | **73** (0x49) | **0x49** |

Ambos dispositivos suben y bajan en escalones de ~10-20 ms; la secuencia
completa hacia el máximo tiene ~1011 escrituras DCS. El valor 73/2047 es
exactamente el suelo que ya implementamos en
`panel-xiaomi-m84-*.c`, así que el mínimo de Linux coincide con Android.
`/sys/class/backlight/bkl-bl/brightness` se queda en 1140 durante toda la
medición: es un valor de la clase LED que no sigue al register del KTZ;
no se debe usar como referencia.

## 7. Init del KTZ8866 del vendor (REA)

Módulo `/vendor_dlkm/lib/modules/ktz8866_leds.ko` (SHA-256
`34455a66bc190b8b6982b70c3be99e5e7d50fabca2ad9c6bc875a1d819dfa5ab`).
`bkl_probe` escribe, después de registrar el backlight:

```
0x0c = 0x30, 0x0d = 0x28, 0x0e = 0x28, 0x09 = 0x9e,
msleep(10), 0x03 = 0xcd, 0x04 = 0x07, 0x05 = 0xff, 0x08 = 0x5f
```

El driver mainline escribía `0x08 = 0x3f` (6 sinks), `0x03 = 0xbd` y
`0x09 = 0x9f`, y no tocaba 0x0c/0x0d/0x0e. Esa diferencia es la causa
más probable del brillo bajo en Linux; se portó el set de registros del
vendor al final de `ktz8866_init()` en
`build/patches/ktz8866-optional-regulators.patch`.

Además se acortó la rampa DCS de 24 niveles/16 ms (~1,3 s) a
**32 niveles/4 ms** (~0,25 s), más cerca de los ~0,33 s de Android.
