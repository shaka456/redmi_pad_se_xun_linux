# Limitación de altavoces (4 altavoces → 1 funcional)

La tablet tiene 4 altavoces, pero en Linux mainline **solo suena 1**. En Android
suena los 4. Esta nota explica por qué y qué haría falta para arreglarlo.

## Investigación (evidencia de REA sobre los módulos vendor)

Los 4 altavoces **no son los FS1815** que controla `build/kernel-audio/fs1815.c`.
Los FS1815 (I2C 0x34/0x35 en dos buses) son un subsistema distinto. Los altavoces
reales son **SIA8159** (`si,sia81xx`, fabricante Silan):

- 4 chips en I2C **0x28/0x29**, con `channel_num` 0..3 y prefijos
  `SpkrLeft_One`, `SpkrLeft_Two`, `SpkrRight_One`, `SpkrRight_Two`.
- El driver vendor es `sipa_dlkm.ko` (símbolos `sipa_driver`, `soc_sia81xx_init`)
  y usa un firmware `sipa.bin` con contenedor + CRC32.
- Controla los chips por un bus **OWI (One-Wire Interface)** propietario,
  además de I2C: `sipa_owi_init 0..3`, `sipa_multi_channel_power_on_and_set_scene`,
  `sipa_power_set` (kcontrols `Sipa Power` / `Sipa Audio Scene`).

En Linux mainline, sondeando el bus I2C (con `I2C_SLAVE_FORCE`):

```
i2c-2/3 0x28/0x29: NO RESPONDE   <- los SIA8159 están apagados
i2c-2/3 0x34/0x35: RESPONDE      <- los FS1815 (subsistema distinto)
```

Los nodos `si_pa_*` del DTS de stock **no declaran GPIO ni regulador externo**
(`si,si_pa_disable_pin` es un valor interno del chip, manejado por OWI). Por eso
no hay forma de encenderlos desde userspace: requieren el driver OWI completo.

## Conclusión

Tuvo que portarse el driver SIA8159/OWI a mainline: implementar el bus OWI,
el parser de `sipa.bin`, los 4 canales y los kcontrols. Es un trabajo de varias
horas, sin garantía de éxito (protocolo propietario sin documentación).

Mientras tanto, el único altavoz que suena es el que quedó cableado al camino
FS1815/AUX genérico. Todos los intentos de enrutado (AUX+EAR, registros `0x19`,
`0x1f`) actuaban sobre los FS1815 y no podían afectar a los otros 3 altavoces:
eran el hardware equivocado.

## Referencias

- Módulo vendor: `/vendor_dlkm/lib/modules/sipa_dlkm.ko` (SHA256 `92a94ecb...`)
- Firmware: `/vendor/firmware/sipa.bin`
- DTS de stock: `docs/reference/xun-merged.dts` (nodos `si_pa_*`, `sipa_i2c_*`)
- `mixer_paths_bengal_idp.xml`: paths `speaker-rd/ru/lu/ld`,
  `FSM_Scene` 7/11/9/13, controles `Spkr* Sipa Audio Scene`.
