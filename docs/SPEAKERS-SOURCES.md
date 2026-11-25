# Altavoces de xun: fuentes, evidencia y estado real

Este documento separa **lo que está probado** de **lo que es hipótesis** sobre los
cuatro altavoces de la Redmi Pad SE (xun, SM6225). El objetivo práctico era
conseguir **un altavoz por lado**; no hace falta que suenen los cuatro.

Fecha: 2026-11-24. Rama: `xun-bringup-fixes`.

## 1. Conclusión corta

En Linux mainline (`7.3.5-xun`) suena **un solo altavoz**. No es un problema del
UCM ni del enrutado userspace: es que **los amplificadores SIA8159 están
apagados y no responden en I²C**. Nuestro UCM enciende los FS1815 (que sí
responden), pero los FS1815 no son los altavoces principales de este diseño.

El cambio de enrutado estéreo en caliente (AUX + EAR/RDAC3) **no sacó el otro
lado**. Eso descarta el UCM como causa y sitúa el bloqueo aguas abajo, en los
propios amplificadores.

## 2. Qué hay en el hardware según el DTS de stock

`docs/reference/xun-merged.dts` declara dos juegos de cuatro amplificadores:

### SIA8159 (Silan) — los altavoces reales

- Nodos plataforma `si_pa_L_one`, `si_pa_L_two`, `si_pa_R_one`, `si_pa_R_two`
  (líneas 754-784), todos con:
  - `compatible = "si,sia81xx"`
  - `si,si_pa_type = "sia8159"`
  - `si,si_pa_disable_pin = <1>`
  - `channel_num = <0..3>`
- Nodos I²C `sipa_i2c_L@one/@two` en `0x4a84000` y
  `sipa_i2c_R@one/@two` en `0x4a88000`:
  - `compatible = "si,sia81xx-i2c"`
  - `reg = <0x28>` / `<0x29>`
  - `si,sipa-dev = <0x332..0x335>` (phandle al `si_pa_*`)
- Los cuatro prefijos de kcontrol: `SpkrLeft_One`, `SpkrLeft_Two`,
  `SpkrRight_One`, `SpkrRight_Two` (línea 12746), con controles
  `Sipa Power` y `Sipa Audio Scene`.

### FS1815 (Foursemi) — subsistema distinto

- Nodos `fs16xx@34` y `fs16xx@35` en cada bus, con
  `fsm,rst-gpio` apuntando a GPIO 106 (`tlmm`) en el bus L y a otro GPIO en el R.
- Nuestro driver `build/kernel-audio/fs1815.c` los inicializa y los deja
  encendidos (`power on` en el log).

### `mixer_paths_bengal_idp.xml` (stock Android)

El path `speaker` configura **ambos** juegos:

```
FSM_Scene = 0
SpkrLeft_One  Sipa Audio Scene = Playback
SpkrLeft_Two  Sipa Audio Scene = Playback
SpkrRight_One Sipa Audio Scene = Playback
SpkrRight_Two Sipa Audio Scene = Playback
wcd937x_sia81xx_index = 4
AUX PATH Mode = HP_MODE
RX_MACRO RX2 MUX = AIF2_PB ; RX_MACRO RX3 MUX = AIF2_PB
RX INT0_1 MIX1 INP1 = RX2 ; RX INT2_1 MIX1 INP0 = RX3
AUX_RDAC Switch = 1 ; EAR_RDAC Switch = 1
RDAC3_MUX = RX1 ; RX_EAR Mode = ON
```

Es decir, en Android el camino de altavoz usa AUX **y** EAR, y los SIA8159
reciben `Sipa Audio Scene = Playback`. Nuestro UCM no tiene ningún control Sipa
porque el driver no está cargado.

## 3. Evidencia REA sobre el módulo vendor

Módulo: `/tmp/opencode/sipa_dlkm.ko`, extraído de
`/mnt/vendor_dlkm/lib/modules/sipa_dlkm.ko`.

- SHA256: `0be021031153f13d41bde956e22d930fddfb9bf5329b26b097249d37578c268e`
- MD5: `40f18c651cfd42c8e3e727b5f84f2c83`
- Tamaño: ~1.7 MB, ELF arm64, analizado con Ghidra 12.1.2 (REA).
- Firmware: `/tmp/opencode/sipa.bin`, MD5 `108a4c207d3e63b723142f8a2396b905`.

### Funciones descompiladas (IDs de evidencia REA)

| Función | Dirección | Evidencia | Hallazgo |
|---|---|---|---|
| `sipa_multi_channel_power_on_and_set_scene(uint32 scene, uint8 pa_idx)` | `0x106ab0` | `ev_8a5e49cf36495eeae330745b5240de3057fc7d3930b8a40d3967ad6d65fa0291` | Bitmask `pa_idx >> channel_num & 1` selecciona qué chips enciende; por cada uno llama `sipa_scene_set`, y si el chip no está habilitado ejecuta `sipa_reg_init` → `sipa_regmap_set_chip_on` → trimming |
| `sipa_scene_set(si_pa, scene)` | `0x106bf0` | `ev_785424034c11f6da31334644ed4a756fa51d4cfb55fc0d822c800f17e2d61dec` | Acepta solo `scene < 4`; con `disable_pin == 1` usa `sipa_regmap_get_chip_en` (I²C), no GPIO |
| `sipa_reg_init(si_pa)` | `0x10692c` | `ev_d04bbf0d393eff77f2bc7d66973bb580e8f0c64947149c3e6773284d6f3c89fa` | Escribe registros por regmap, espera ~430 µs y verifica `sipa_regmap_check_chip_id` |
| `sipa_regmap_set_chip_on` | `0x10adb8` | `ev_4fee24096c445bd7d4051d6f069c1749dc8aa74d47a9e2cebdf0581b761430a0` | Lee `SIPA_CHIP_CFG` desde `sipa.bin` y aplica `chip_en` / `startup` / `init` / trimming |
| `sipa_regmap_get_chip_en` | `0x10b1d8` | `ev_3a51721cc2e4f6b3842361fa6171893275a3599e24197d84fae59fce82d9bdd6` | Lee el registro `chip_en.addr` por I²C y compara `(val ^ chip_en.val) & chip_en.mask` |
| `sipa_regmap_check_trimming` | `0x10b464` | `ev_ca09c07b3b4fb5b59cf260a6a2248916172657c5e3792d84ee8bd9cd1e173eed` | Aplica trimming/efuse/CRC desde la configuración del firmware |
| `sipa_power_set` | `0x10906c` | `ev_87ca36fbb6d5382e9466199a077ec2540897e858105ec2e3cfefd73d221668fd` | kcontrol `Sipa Power`: `1` → `sipa_resume`, `0` → `sipa_suspend` |

### Corrección al diagnóstico anterior

`docs/SPEAKERS-LIMITATION.md` decía que los SIA8159 **requerían** el bus OWI
propietario y que no había forma de encenderlos desde userspace. El source y el
REA muestran que eso **no es cierto para esta configuración**: con
`si,si_pa_disable_pin = <1>` (que es lo que tiene el DTS de stock) el driver
**no pide ningún GPIO** —ni `si,si_pa_reset`, ni `si,si_pa_owi`— y habla con los
chips **solo por I²C/regmap**. El bloque `if (0 == disable_pin)` en
`sipa.c:2263` y `sipa.c:2394` es el único que llama a `of_get_named_gpio`.

Source vendor: `/tmp/opencode/siparepo/qcom/opensource/audio-kernel/asoc/codecs/sipa/`
(clon de `Xiaomi-Redmi-Pad-SE-Resources/android_kernel_xiaomi_sm6225-modules`,
rama `lineage-22.2`).

## 4. Evidencia I²C real en la tablet

Instalado `i2c-tools` (`/usr/sbin/i2cget`, `/usr/sbin/i2cdetect`). resultadocon `sudo`:

```
Buses y dispositivos registrados:
  i2c-0: 0-0031                         (compatible "i2c-bus", reg 0)
  i2c-1: 1-0020                         (compatible "i2c-bus", reg 1)
  i2c-2: 2-0034 2-0035 2-0060 2-006a    (qcom,geni-i2c @ 0x4a84000)
  i2c-3: 3-0034 3-0035 3-0055 3-005a    (qcom,geni-i2c @ 0x4a88000)

i2cdetect:
  i2c-2: solo 0x34, 0x35 (UU = ocupados por el driver FS1815)
  i2c-3: solo 0x34, 0x35 (UU), 0x5a
  i2c-0 / i2c-1: vacíos (ni 0x28 ni 0x29)

Lectura del registro 0x0e:
  i2c-0..3, 0x28: Error: Read failed
  i2c-0..3, 0x29: Error: Read failed
```

**Conclusión:** los SIA8159 no responden en ningún bus. Los buses GENI SE donde
el DTS stock los coloca son `i2c-2` e `i2c-3` (confirmado por `of_node/reg`),
y en ellos solo responden los FS1815. No son buses deshabilitados ni falta de
sondeo: están `status = okay` y el driver GENI los registró.

## 5. El GPIO 106 no es de los SIA8159

El DTS stock define `spkr_1_sd_n` (pinctrl, GPIO 106, estado `active` =
`output-high`). Parecía el pin de encendido de los altavoces, pero:

- En el DTS mainline (`build/kernel-dts/sm6225-xiaomi-xun.dts:413,420`) el
  GPIO 106 aparece como `reset-gpios = <&tlmm 106 GPIO_ACTIVE_LOW>` en los
  nodos FS1815.
- En la tablet, `/sys/kernel/debug/gpio` muestra
  `gpio106 : out high func0 2mA pull down` — ya está en alto por el driver
  FS1815.

Por tanto **no es un GPIO disponible para encender los SIA8159**.

## 6. Prueba de enrutado estéreo (descartada)

Se aplicaron en caliente estos controles y se reprodujo un tono estéreo
(440 Hz izquierda, 880 Hz derecha, generado con Python porque el `ffmpeg`
nativo de la tablet tiene símbolos rotos):

```
numid=133 RX INT2_1 MIX1 INP0 = RX0
numid=134 RX INT2_1 MIX1 INP1 = ZERO
numid=128 RX INT0_1 MIX1 INP1 = RX1
numid=101 RDAC3_MUX            = RX1
numid=38  RX_EAR Mode Switch   = on
numid=103 AUX_RDAC Switch      = on
numid=102 EAR_RDAC Switch      = on
numid=16  LO Switch            = on
```

**Resultado del usuario:** solo sonó el lado que ya conocemos. El otro lado
siguió mudo. Eso descarta el UCM y el enrutado del WCD937x como causa.

Los controles se restauraron después de la prueba a su estado original:

```
INT2_1_INP0=5(RX0) INT2_1_INP1=6(RX1) INT0_1_INP1=0(ZERO)
RDAC3_MUX=0(RX1) EAR_MODE=off AUX_RDAC=on EAR_RDAC=off LO=on
```

## 7. Hipótesis abiertas

1. **Alimentación de los SIA8159.** Los nodos `si_pa_*` del DTS stock no
   declaran `vdd-supply` ni GPIO de enable. En Android podrían alimentarse
   desde un rail del PMIC o un load switch que mainline no habilita. Esta es
   la hipótesis más probable para explicar que no respondan en I²C.
   *Cómo comprobarlo:* localizar en el esquemático/dump de Android el GPIO del
   PMIC que controla la alimentación de los amps y medir con `i2cget` antes y
   después de activarlo.
2. **Los chips están en sleep y requieren despertar por OWI.** Quedaría para
   el modo `disable_pin=0`, que **no es** el de este DTS. No aplica salvo que
   el DTS stock esté mal y el hardware real use otro pin.
3. **El DTS stock no corresponde al cableado real.** Es un DTS de plataforma
   `bengal IDP`; los cuatro `sipa_i2c_*` pueden ser referencia y no hardware.
   En contra: los prefijos `SpkrLeft/Right_*` y los diez años de mixer paths
   apuntan a que sí están conectados.

## 8. Qué haría falta para seguir

- No recompilar el kernel: el source SIPA se puede compilar como módulo
  externo contra `build/work/kernel-out` (hay `.config` con
  `CONFIG_MODULES=y`, `CONFIG_OF_OVERLAY=y`, sin `MODVERSIONS`; falta generar
  `Module.symvers`). APIs a corregir: `of_gpio.h`, `asm/uaccess.h`,
  `CONFIG_SND_SOC_SIPA`.
- Añadir los nodos `si_pa_*` / `sipa_i2c_*` como overlay si se decide portar
  el driver, e instanciar los dispositivos I²C en `0x28/0x29`.
- Antes de eso, resolver la hipótesis 1: sin alimentación, ningún driver
  software podrá hablar con los chips.
- **No tocar el plan de dual boot del usuario ni Android/eMMC** mientras no
  haya un rollback verificado.

## 9. Referencias

- `docs/SPEAKERS-LIMITATION.md` — diagnóstico previo (parcialmente corregido
  aquí en el apartado 3).
- `docs/AUDIO.md` — signal path, UCM y FS1815.
- `docs/CAMERAS-SOURCES.md` — patrón de separación fuentes externas vs. locales.
- `docs/reference/xun-merged.dts` — DTS stock (nodos `si_pa_*`, `sipa_i2c_*`).
- `/mnt/vendor/etc/mixer_paths_bengal_idp.xml` — paths `speaker`, `speaker-rd/ru/lu/ld`.
- `/tmp/opencode/siparepo/qcom/opensource/audio-kernel/asoc/codecs/sipa/` — source vendor.
- `/tmp/opencode/sipa_dlkm.ko`, `/tmp/opencode/sipa.bin` — módulo y firmware para REA.
