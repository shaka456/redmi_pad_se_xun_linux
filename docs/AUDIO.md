# Audio de xun — estado y configuración de referencia

Este documento es la fuente de verdad para el audio. Contiene hardware,
configuración conocida-buena y estado actual. El historial de pruebas no
pertenece aquí; está resumido en `docs/PENDIENTES.md`.

## Hardware

| Elemento | Dato |
| --- | --- |
| Codec | WCD937x en SoundWire (sdw:2 y sdw:3) |
| Altavoces | 4 × FS1815: `2-0034`, `2-0035`, `3-0034`, `3-0035` |
| Salidas del codec usadas | AUX (`RDAC4` vía `RX3`) y EAR (`RDAC3_MUX`) |
| Convertidor | AudioReach q6apm, FE `MultiMedia1`, BE `RX_CODEC_DMA_RX_0` |
| Jack 3,5 mm | MBHC del WCD937x; un conector de 3 polos se reporta como `SND_JACK_LINEOUT` |
| Micrófono interno | `AMIC1` → `ADC1`; ruta vendor `amic1`: `TX DEC1 MUX=SWR_MIC`, `TX SMIC MUX1=SWR_MIC4` |

Los SIA8159 del DTS están **sin poblar**: el HAL Android devuelve
`CHIP_TYPE_UNKNOWN` en los cuatro canales. No forman parte del camino de audio.

## Driver FS1815

`build/kernel-audio/fs1815.c` es el port que hizo encender los cuatro
amplificadores. Antes de él solo sonaba un altavoz. En el arranque actual los
cuatro chips muestran:

```
CHIPINI=0x0300  PWRCTRL=0x0000  SYSCTRL=0x8f00
0x19 = 0x0a00 (i2c-2) / 0x0900 (i2c-3)
```

Es decir, **el port está activo**: los cuatro amplificadores están encendidos.
El problema actual no es su alimentación sino que no llega señal de las dos
salidas del codec a los cuatro canales.

## Configuración conocida-buena (commit `5c416fc`)

UCM `build/audio-port/HiFi.conf`, Sección `Speaker`:

```
RX_MACRO RX0..RX3 MUX = AIF1_PB
RX INT2_1 MIX1 INP0 = RX0      # AUX
RX INT2_1 MIX1 INP1 = ZERO
RX INT0_1 MIX1 INP0 = ZERO
RX INT0_1 MIX1 INP1 = RX1      # EAR
RDAC3_MUX = RX1
AUX_RDAC Switch = 1
EAR_RDAC Switch = 1
LO Switch = 1
RX_EAR Mode Switch = 1
```

Valores ALSA esperados: `133=5`, `134=0`, `127=0`, `128=6`, `101=0`.
Este estado produjo **4 altavoces en estéreo con los canales invertidos**.
Es el estado de referencia al que hay que volver.

El UCM del rootfs (`/usr/share/alsa/ucm2/Qualcomm/sm6225/xun/HiFi.conf`) es
byte-idéntico a este archivo (MD5 `4fb96d297cd5c8af7cdfcd1209fa1b42`).

## Estado actual (resuelto / pendiente)

- Port FS1815: **resuelto** (4 amps con `power on` en dmesg).
- 4 altavoces en estéreo: **pendiente**. Con la configuración de referencia
  vuelve a sonar uno; la señal falta aguas arriba del amplificador.
- Inversión de canales: **pendiente**. No se ha encontrado una forma que no
  rompa el estéreo. Descartado: cambiar `0x19` de los FS1815; cambiar el UCM
  a `AUX=RX1`/`EAR=RX0`.
- Micrófono interno: **resuelto** en UCM (aparece como fuente PipeWire).
- Jack con mic: **pendiente**. Android reporta LINE-OUT; Linux reporta
  `HEADPHONE`/`LINEOUT`, pero `Mic Jack` no se activa de forma fiable.
- Altavoces como dispositivo secundario al conectar jack: **pendiente**, es
  una decisión de WirePlumber (ruta UCM única por device), no de hardware.

## Decisiones descartadas

- Driver OWI/SIA8159: no hace falta; los chips no están poblados.
- Daemon de rotación del audio: retirado; el audio no gira con la pantalla.
- Cambios de `DEM MUX`, `EAR_PA Volume`, `CLSH PA Switch`, `AUX_HPF Switch`:
  no restauran los 4 altavoces; revertidos.
- Swap de `0x19` en FS1815: no corrige canales y apaga un par; revertido.

## Puntos de partida para la próxima sesión

1. Verificar cuál de los cuatro altavoces suena (dato físico que falta).
2. Confirmar qué salida del WCD (AUX o EAR) está viva.
3. Volver al estado `5c416fc` y no cambiar más de una cosa a la vez.
4. Solo después aplicar la inversión de canales, preferiblemente en userspace.

## Nueva evidencia REA (2026-11-30)

El usuario confirma que **los 4 amps están encendidos pero solo suena uno**.
La causa más probable, según `docs/AUDIO-RE-ANDROID-HAL.md`, es que falta
programar el **campo de selección de canal** de cada FS1815 (reg `0x04`/`0x17`
bits 3-4), que el driver vendor escribe desde `fsm_swap_channel` y nuestro
`fs1815.c` nunca escribe.

Orden de prueba (sin recompilar kernel):

1. `sudo sh build/audio-port/re/fs-rotation-test.sh apply` y reproducir tono;
   el script guarda los valores originales y escribe el campo en los 4 chips.
2. Si no mejora, `... restore` y volver al punto 1 de "Puntos de partida".
3. El port permanente ya está preparado en `build/kernel-audio/fs1815.c`
   (parámetro `fsm_bf_regs`), pero **no está flasheado**: requiere validación
   previa en userspace y confirmación antes de recompilar el boot image.

La inversión de canales de Android es independiente: es un `channel_mapping`
`{2,1}` enviado al módulo MFC del DSP (`param_id 0x08001024`), no un cambio en
los FS1815 ni en el UCM. La herramienta glibc
`build/audio-port/re/xun-mfc-payload` genera ese payload.
