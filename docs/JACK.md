# Jack de 3,5 mm en xun

Fecha: 2026-11-29. Android con audífonos conectados durante el estudio.

## 1. Qué pasa en Android

Con los audífonos conectados:

```
/sys/class/extcon/extcon3   (wcd937x-codec)
  MICROPHONE=0  HEADPHONE=0  LINE-OUT=1  MECHANICAL=0

/proc/bus/input/devices:  "bengal-idp-snd-card Headset Jack"
getevent -il /dev/input/event3:
  SW_HEADPHONE_INSERT, SW_MICROPHONE_INSERT, SW_LINEOUT_INSERT,
  SW_JACK_PHYSICAL_INSERT
getevent -S /dev/input/event3 -> 00c0   (LINEOUT + PHYSICAL_INSERT)

dumpsys audio:
  setWiredDeviceConnectionState(type:20000 (sink) state:AVAILABLE name:h2w)
```

Es decir: los audífonos que tengo puestos son **de 3 polos** y Android los
clasifica como **LINE-OUT** (`AUDIO_DEVICE_OUT_LINE = 0x20000`), no como
headset ni headphone. El extcon del WCD937x y el evento SW coinciden.

El FDT de stock (`/tmp/opencode/live-fdt.dts`, nodo `bengal_snd`) declara:

```
qcom,msm-mbhc-gnd-swh   = <1>
qcom,msm-mbhc-hphl-swh  = <1>
qcom,msm-mbhc-usbc-audio-supported = <0>
```

Según el binding vendor, `1` = switch normalmente abierto, que es justo el
valor por defecto del mainline (`cfg->hphl_swh = cfg->gnd_swh = true`). Por
tanto **no faltan propiedades DT**; los umbrales por defecto del driver
(`hs_thr=1700 mV`, `hph_thr=50 mV`, `linein_th=5000 mV`) son los de Android.

## 2. Causa del fallo en Linux

El kernel mainline ya tiene todo el camino:

* `CONFIG_SND_SOC_WCD_MBHC=y`, `CONFIG_SND_SOC_WCD937X=y`.
* `wcd937x_probe()` llama a `wcd_dt_parse_mbhc_data()`.
* `machine driver sm8250.c` → `qcom_snd_wcd_jack_setup()` → `set_jack()` →
  `wcd_mbhc_start()`.
* `wcd-mbhc-v2.c` sí reporta `SND_JACK_LINEOUT` para un conector de 3 polos
  (`wcd_mbhc_report_plug(..., SND_JACK_LINEOUT)`).

Pero `sound/soc/qcom/common.c` define el pin del jack así:

```c
{
    .pin = "Headphone Jack",
    .mask = SND_JACK_HEADPHONE,     /* <-- falta LINEOUT */
},
```

Como este jack (3 polos) solo levanta `SND_JACK_LINEOUT`, el kcontrol ALSA
`Headphone Jack` nunca pasa a `on`, y UCM/PipeWire no habilitan el dispositivo
`Headphones`. Para el usuario eso es "no detecta la entrada".

## 3. Port aplicado

* `build/patches/qcom-common-jack-lineout.patch`: el pin `Headphone Jack`
  también escucha `SND_JACK_LINEOUT`. `build/build-xun.sh` lo aplica al
  árbol limpio.
* El UCM de `build/audio-port/HiFi.conf` ya tiene
  `JackControl "Headphone Jack"` en `Headphones`, así que con el cambio
  anterior el dispositivo se activará para el conector de 3 polos. Para un
  headset de 4 polos (`HEADSET`/`MICROPHONE`) sigue funcionando igual.
* No se tocó el DTS: los defaults del driver coinciden con el stock.

## 4. Estado del despliegue

Boot image reconstruido en `/tmp/opencode/rpse-build/build/out/boot-xun.img`
(MD5 `cc038fb838029ead7baae5d576922245`, con `mem_sleep_default=s2idle` en
la cabecera) y escrito en `boot_b` desde Android (`/dev/block/by-name/boot_b`,
slot activo `_a`). Verificado por MD5 del bloque de 67 MB y de la cola.
Respaldo del boot anterior (el de s2idle): `build/out/boot-xun.prev-jack.img`.

Falta comprobar:

```
cat /proc/bus/input/devices | grep -i jack
evtest /dev/input/eventN      # LINEOUT + JACK_PHYSICAL_INSERT al conectar
amixer -c 0 sget 'Headphone Jack'
wpctl status                  # o pactl list sinks
```

Si el jack aparece pero el audio no sale por los HPH, revisar que el UCM
haya aplicado `AUX_RDAC/HPHL_RDAC/HPHR_RDAC` y `RX HPH Mode`.
