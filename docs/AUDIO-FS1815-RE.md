# Ingeniería inversa de los altavoces FS1815 (Android)

Fuente: `/vendor_dlkm/lib/modules/fs1815_dlkm.ko` (SHA-256
`b101aa7ff2d262bd399cc7d37fb2a748bd9508e2fe35a4389a78e43937d565f9`) y
`/vendor/firmware/fs1815.fsm` (SHA-256
`f00d8f7f7fc520e2a115e497a1baa140c95eff7c66bdd2c62dca798e3c62c5eb`),
extraídos de Android. Todo lo de abajo es observación del binario, no
suposición.

## 1. Presets del firmware (`fs1815.fsm`)

`fsm-preset.py` da cuatro `dev_list`, uno por dirección lógica:

| `dev-addr` | `position` | `0x19` (music) | bus Linux |
| --- | --- | --- | --- |
| `0x34` | 1 | `0x000a` | i2c-2 |
| `0x35` | 2 | `0x000a` | i2c-2 |
| `0x36` | 8 | `0x0009` | i2c-3 |
| `0x37` | 4 | `0x0009` | i2c-3 |

Los cuatro tienen la misma tabla common y la misma escena "music" salvo
`0x19`. Nuestro driver `fs1815.c` ya escribe estos valores de `0x19`
(agrupados por bus, que coincide con la tabla). La escena `music` es la que
usa Android para altavoz (`FSM_Scene=0`).

## 2. Funciones clave del módulo

| Dirección | Función | Qué hace |
| --- | --- | --- |
| `0x1024d0` | `fs1815_reg_init` | reset I²C (0x10=2 → 0x10=1, poll `0x0e==3/0x300`), escribe `0x14 = tcoef<<1`, tabla common y escena activa |
| `0x1027a4` | `fs1815_start_up` | arranque del chip |
| `0x10459c` | `fsm_swap_channel` | **intercambia canales según posición y rotación** |
| `0x105fb8` | `fsm_stereo_rotation` | exported; recibe el ángulo de pantalla y llama a `fsm_swap_channel` en los chips aplicables |
| `0x105be8` | `fsm_speaker_onn` | aplica preset y `start_up` a los chips activos |
| `0x105dcc` | `fsm_speaker_off` | apaga |
| `0x1052d8` | `fsm_set_scene` | escena (music/voice/ringtone/voip/...) |
| `0x1053a0` | `fsm_set_volume` | volumen |
| `0x102b60` | `fsm_set_bf` | escribe un campo de bits codificado en el parámetro |

## 3. Campo de intercambio de canales

`fsm_set_bf(dev, field, value)` codifica el campo en `field`:
- byte bajo: registro (`0x04` o `0x17`);
- bits 8-11: desplazamiento;
- bits 12-15: ancho-1.

`fsm_swap_channel` usa `field = 0x1304` (reg `0x04`, shift 3, ancho 2) o
`0x1317` (reg `0x17`, shift 3, ancho 2), según un bit de configuración del
chip. Escribe el valor **1 o 2** en esos dos bits:

```
pos = position del preset (1, 2, 4 u 8)
ángulo 0°   -> mask 0x0c
ángulo 90°  -> mask 0x05
ángulo 180° -> mask 0x03
ángulo 270° -> mask 0x0a
valor = 1 si (pos & mask) != 0, si no 2
```

`fsm_stereo_rotation(angle)` normalize el ángulo módulo 360 y aplica este
cambio a todos los chips cuyo `position` coincide con la orientación.

Esto explica por qué en Android los pares de altavoces siguen la rotación:
no se cambia el enrutado del codec, se cambia este campo en cada FS1815.

## 4. Lo que falta en mainline

Nuestro `fs1815.c` **nunca escribe el campo de intercambio** (`0x04`/`0x17`
bits 3-4). Por eso, al arrancar, los cuatro amps quedan en la configuración
por defecto y solo un par recibe la señal útil. El driver vendor sí lo
programa en el probe y lo actualiza con la rotación.

Port aplicado (commit en curso):
1. `fs1815.c` guarda `position` por amp (0x34=1, 0x35=2, 0x37=4, 0x36=8).
2. Tras `fs1815_start()` escribe reg `0x04` bits 3-4 con el valor para 0°.
3. Expose `/sys/bus/i2c/devices/*-0034/stereo_rotation`; escribir un ángulo
   reescribe el campo en los cuatro amps.
4. `build/fs-orientation-port/xun-fs-rotation` conecta iio-sensor-proxy
   (normal=0, bottom-up=180, left-up=90, right-up=270) con ese sysfs.
5. Boot image con el driver ya escrito en `boot_b`; falta verificar en Linux.

## 5. Método

- `tinymix` estático arm64 para volcar controles (no había binario en Android).
- `fsm-preset.py` para decodificar el `.fsm`.
- REA/Ghidra para `fs1815_dlkm.ko` (pseudocódigo de las funciones de arriba).
- `dynamic_debug` sobre `fs1815_dlkm` para capturar los writes en vivo al girar.
