# Ingeniería inversa del audio de xun desde Android (2026-11-30)

Documento complementario de `docs/AUDIO.md` y `docs/AUDIO-FS1815-RE.md`.
Todo lo de abajo es observación de binarios/firmware extraídos del dispositivo
con REA (Ghidra 12.1.2), no suposición. El bundle completo de evidencia está en
`build/audio-port/re/evidence-bundle.json.gz`.

## 0. Acceso al dispositivo

- El dispositivo responde en `adb-45b62c0c-BAaynB._adb-tls-connect._tcp`.
- El endpoint TCP `192.168.0.35:44445` estuvo disponible al inicio; se cayó al
  ejecutar `adb root` (root ADB desactivado en Ajustes). No es necesario: el
  dispositivo tiene **KernelSU** y `adb shell su -c ...` da root
  (`context=u:r:ksu:s0`). Para reactivar el endpoint TCP hay que reconectar
  desde el propio Android.

## 1. Inventario de librerías de audio extraídas

Directorio: `build/audio-port/re/libs/`. Todas son ELF arm64.

| Archivo | SHA-256 (inicio) | Papel |
| --- | --- | --- |
| `audio.primary.bengal.so` | `6d77ac75…` | HAL primary de Qualcomm; expone `SetParameters`/`GetParameters` a AudioFlinger |
| `libar-pal.so` | `5a087bbf…` | AudioReach PAL: `ResourceManager`, `Session`, `Speaker`, rotación de altavoces |
| `libar-acdb.so` | — | Parser ACDB (calibración/graph del DSP) |
| `libalsautils.so`, `libtinyalsa.so`, `libaudioroute.so`, `libpalclient.so` | — | Capa ALSA/TinyALSA de la HAL |
| `vendor.qti.hardware.pal@1.0-impl.so` | — | Servicio HIDL PAL |
| `sound_trigger.primary.bengal.so` | — | Voice wake-up |
| `libadsprpc.so` | — | fastRPC a ADSP/CDSP |

Firmware relacionado (no hace falta portarlo: Linux ya tiene copia):

- `/vendor/firmware_mnt/image/adsp.mdt` + `adsp.b00..b35` (~17,96 MB) y
  `cdsp.mdt` + `cdsp.bXX`. Copia local: `build/firmware/qcom/sm6225/xiaomi/xun/`.
- `/vendor/dsp/adsp/*`: módulos cargables del DSP (`fastrpc_shell_0`, codecs,
  `fluence_*`, `lsm6dso*`, etc.). Linux no los necesita para AudioReach básico.
- `/vendor/etc/acdbdata/bengal_idp/IDP_acdb_cal.acdb` (1,8 MB) y
  `IDP_workspaceFileXml.qwsp`: calibración Android. Linux usa topology en
  su lugar (`SM6225-Xun-tplg.bin`), no ACDB.
- `/vendor/firmware/sipa.bin` y `/vendor/firmware/fs1815.fsm`: firmware de los
  amplificadores. `fs1815.fsm` ya está decodificado en `fsm-preset.py`.

## 2. Cómo hace Android la inversión de canales

REA sobre `libar-pal.so`:

| Función | Dirección | Evidencia | Resultado |
| --- | --- | --- | --- |
| `AudioDevice::SetParameters` | `0x17ddbc` | `ev_79763159…` | Parsea la clave `rotation` que envía AudioFlinger (`"error unexpected rotation of %d"` en 0x115eed) |
| `ResourceManager::handleDeviceRotationChange` | `0x41debc` | `ev_c6873ffc…` | Guarda el valor en `this+0x240`; para el dispositivo estéreo (`id==3`, `channels==2`) llama `Stream::setParameters(10, &rotation)` en los streams activos |
| `Session::handleDeviceRotation` | `0x39a468` | `ev_95d451de…` | Para cada dispositivo asociado busca el MIID con `getModuleInstanceId()`, construye `payloadMFCConfig()` y lo envía con `setMixerParameter()` |
| `SessionAlsaUtils::getModuleInstanceId` | `0x3c93bc` | `ev_dcd6c3da…` | Lee el control ALSA `<dev>getTaggedInfo` y devuelve el `miid` del tag |
| `SessionAlsaUtils::setMixerParameter` | `0x3c9ee0` | `ev_196b9231…` | Compone `<dev>setParam` y hace `mixer_ctl_set_array()` (bytes) |
| `PayloadBuilder::payloadMFCConfig` | `0x39c3ac` | `ev_201e46bd…` | Construye el payload: `param_id = 0x08001024`, `param_size = 2*nch+8`, y un `channel_mapping[]` |

Pseudocódigo relevante de `payloadMFCConfig` (resumido, ver Evidence):

```c
p->module_instance_id = miid;          // +0x00
p->param_id           = 0x08001024;    // +0x04  PARAM_ID_MFC_OUTPUT_MEDIA_FORMAT
p->param_size         = nch * 2 + 8;   // +0x08
p->error_code         = 0;             // +0x0c
p->sample_rate        = rate;          // +0x10
p->bit_width          = bits;          // +0x14
p->num_channels       = nch;           // +0x16
p->channel_mapping[0..nch-1] = {1,2,...};  // +0x18
/* EXCEPCIÓN descubierta: con nch==2 y rotation==1 (param_4+0x20 == 1) */
if (nch == 2 && rotation == 1)
        p->channel_mapping = {2,1};    // valor previo: 0x10002 vs 0x20001
```

**Conclusión:** la "inversión de canales" de Android no se hace en el FS1815 ni
en el UCM: es un `channel_mapping` invertido enviado al módulo MFC del DSP.
Linux 7.3.5 ya define exactamente el mismo id en
`build/src/linux-7.3.5/sound/soc/qcom/qdsp6/audioreach.h:730`
(`#define PARAM_ID_MFC_OUTPUT_MEDIA_FORMAT 0x08001024`) y el mismo
`struct param_id_mfc_media_format`. Por tanto **no hace falta recompilar
`libar-pal.so` para glibc**: basta con generar el payload y enviarlo, o invertir
los canales en userspace (PipeWire).

Herramienta generada: `build/audio-port/re/xun-mfc-payload.c`, compilada para
aarch64/glibc (`xun-mfc-payload`) y para host (`xun-mfc-payload.host`). Ejemplo:

```
$ ./xun-mfc-payload.host --angle 90 --miid 0x11223344
miid=0x11223344 param_id=0x08001024 param_size=12 rate=48000 bits=16 channels=2 map={2,1}
```

## 3. Por qué no suenan 3 de los 4 altavoces (nueva hipótesis)

El usuario confirma: **los 4 amplificadores informan `power on`, pero solo uno
emite sonido**. Eso descarta alimentación y apunta a que falta la
**selección de canal** dentro del FS1815.

REA sobre `fs1815_dlkm.ko` (SHA256 `b101aa7f…`):

| Función | Dirección | Evidencia | Hallazgo |
| --- | --- | --- | --- |
| `fsm_swap_channel` | `0x10459c` | `ev_73577fb2…` | Ángulo 0° → máscara `0x0c`. `field = 1` si `(position & 0x0c) != 0`, si no `2`. Escribe `fsm_set_bf(dev, 0x1304/0x1317, field)` |
| `fsm_set_bf` | `0x102b60` | `ev_a93851c4…` | `field = 0x1304` = reg `0x04`, shift 3, ancho 2 (o `0x1317` = reg `0x17` si el chip tiene el bit `0x20`) |
| `fsm_stereo_rotation` | `0x105fb8` | `ev_3a2bcb68…` | Normaliza el ángulo y aplica lo mismo a todos los chips activos |
| `fsm_speaker_onn` | `0x105be8` | `ev_ae0d35d8…` | Cambia preset y hace `start_up`, **pero no escribe el campo de canal** |
| `fs1815_reg_init` | `0x1024d0` | `ev_7ee9a2ea…` | No escribe `0x04`/`0x17`; solo `0x10`, `0x0e`, `0x14` y las tablas del `.fsm` |

Las tablas del `fs1815.fsm` (decodificadas con `fsm-preset.py`) **no contienen
los registros 0x04 ni 0x17**; por tanto el campo solo se programa desde la
función de rotación/swap. Nuestro `fs1815.c` actual **no lo escribe en ningún
momento** (verificado: no hay `stereo_rotation` ni `0x04`/`0x17` en
`build/kernel-audio/fs1815.c` ni en la copia compilada en `build/src/...`).

Valores que Android escribiría con el teléfono en vertical (0°):

| Bus Linux | `foursemi,dev-addr` | posición del preset | campo bits 3-4 | valor del registro |
| --- | --- | --- | --- | --- |
| i2c-2 | 0x34 | 1 | 2 | `(reg & ~0x18) \| 0x10` |
| i2c-2 | 0x35 | 2 | 2 | `(reg & ~0x18) \| 0x10` |
| i2c-3 | 0x36 | 8 | 1 | `(reg & ~0x18) \| 0x08` |
| i2c-3 | 0x37 | 4 | 1 | `(reg & ~0x18) \| 0x08` |

Se desconoce si en este hardware el registro efectivo es `0x04` o `0x17` (el
vendor decide por un bit de configuración que no pudimos leer sin esquemático).
La prueba userspace escribe **ambos** y permite revertir.

### Prueba a realizar en la tablet con Linux arrancado

```
sudo i2cdetect -y 2 ; sudo i2cdetect -y 3
sudo sh build/audio-port/re/fs-rotation-test.sh apply
# reproducir tono estéreo; comprobar si suenan los 4 altavoces
sudo sh build/audio-port/re/fs-rotation-test.sh restore   # si no mejora
```

`fs-rotation-test.sh` guarda los valores originales en
`/var/lib/xun-fs1815-backup.txt` antes de escribir.

### Cambio permanente preparado

`build/kernel-audio/fs1815.c` ya contiene el port:
- guarda la posición lógica del preset (1/2/8/4) en `pos_bit`;
- `fs1815_channel_select()` escribe el campo en `0x04` y `0x17` antes de
  habilitar la salida;
- parámetro de módulo `fsm_bf_regs` (bitmask, por defecto 3 = ambos registros).

**No se ha recompilado ni flasheado el boot image**: hay que probar primero la
vía userspace y confirmar con el usuario antes de cambiar el kernel.

## 4. Otras diferencias HAL/Android que conviene probar (una a la vez)

Del path `speaker` de `mixer_paths_bengal_idp.xml` (copia en
`/home/deck/xun-audio-re/mixer_paths_bengal_idp.xml`):

| Control | Android | Nuestro UCM |
| --- | --- | --- |
| `FSM_Scene` | 0 | implícito (music en el driver) |
| `AUX PATH Mode` | `HP_MODE` | no se escribe |
| `RX_MACRO RX2/RX3 MUX` | `AIF2_PB` | `AIF1_PB` |
| `RX INT0 DEM MUX` | `CLSH_DSM_OUT` | no se escribe |
| `RX_EAR Mode` | `ON` | `RX_EAR Mode Switch = 1` |
| `SpkrMono WSA_RDAC` | `Switch` | no se escribe |

Los cuatro paths individuales (`speaker-rd/ru/lu/ld`) usan `FSM_Scene` 7/11/9/13
y `wcd937x_sia81xx_index` 0/1/2/3: Android puede direccionar cada altavoz por
separado. Eso refuerza la idea de que el campo de selección de canal del
FS1815 es la pieza que falta en Linux.

## 5. Lecciones sobre "recompilar para glibc"

- No es necesario portar las `.so` de Android: son bionic/C++ con dependencias
  HIDL/fastRPC y Linux ya implementa el mismo protocolo DSP
  (`PARAM_ID_MFC_OUTPUT_MEDIA_FORMAT`, `struct param_id_mfc_media_format`).
- Lo que sí se ha recompilado para glibc (aarch64) son dos utilidades propias:
  `xun-mfc-payload` (genera/escribe el payload MFC) e `i2c-regdump` (volcado
  I²C; en Android no hay nodos `/dev/i2c-*`, pero sí en Linux).
- El único cambio de kernel preparado es el driver `fs1815.c`, pendiente de
  validación en userspace antes de flashear.

## 6. Referencias de evidencia

Evidence IDs REA (también en `evidence-bundle.json`):

- `ev_79763159192611a1a49f1c5dca718f040e5c9b28ad088ecaa4cb1ef913528b3b` — `AudioDevice::SetParameters`
- `ev_c6873ffc9535d296d7bb64660ccb19d488e6677ca3432abd2f5c3a7e221c9b1c` — `handleDeviceRotationChange`
- `ev_95d451de0bb16f559775164f91d9a976e2445730000a0eb4a4154539136a8bb6` — `Session::handleDeviceRotation`
- `ev_196b923104bbbf098ffb5faca6b748d2c16cf63dfd3d9c57ba70653146abd0e4` — `setMixerParameter`
- `ev_dcd6c3da56fbdb7916b70ef3ef2629d8914c32f3ea778b02b3298af997b4f89b` — `getModuleInstanceId`
- `ev_201e46bda2f7767cfa500fa69adf9c9ba241869c7701e65fdf40ed6d4d1bdbb6` — `payloadMFCConfig`
- `ev_73577fb2a6bf83adebbcbaca351a305372faeb6d3a69ba2c2cd2ebae62672777` — `fsm_swap_channel`
- `ev_a93851c46840ce6fcd629c83e189279e831b12d5e40aaba6edb8565128363c37` — `fsm_set_bf`
- `ev_3a2bcb68c84d86cb917062b62598c246a071929fca7f906382fdb75706e17291` — `fsm_stereo_rotation`
- `ev_ae0d35d8a35312c1abe7de8474cfef45b8063c9b348f7aa5806379f1825a96d6` — `fsm_speaker_onn`
- `ev_7ee9a2ea6930e7e9f4ca0a1b44ef550fe7c29e45bb88306fc40cf2356c29bbb9` — `fs1815_reg_init`

Limitaciones: Ghidra muestra pseudocódigo, no fuente original; los valores de
`fsm_bf_regs` y el registro efectivo (0x04 vs 0x17) siguen siendo una
hipótesis hasta probarlos en hardware. La lectura de registros en Android no
fue posible porque el sistema no expone `/dev/i2c-*`.
