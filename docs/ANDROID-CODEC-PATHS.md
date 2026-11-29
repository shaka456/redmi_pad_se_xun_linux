# Mapa del decoder/encoder por hardware en Android (xun) y pseudocódigo REA

Fecha: 2026-11-29. Dispositivo: `adb-45b62c0c-BAaynB._adb-tls-connect._tcp`
(Android 15, slots A/B, actualmente arrancado en `_a`).

Objetivo: servir de base para un port propio a Linux. **No es código original**:
el pseudocódigo es salida de Ghidra 12.1.2 a través de REA y puede contener
inferencias del decompilador.

## 1. Artefactos analizados

Extraídos de `/vendor/lib64/` con `su -c 'cat ...'` (el shell sin root no podía
hacer `stat`/`pull` por SELinux). Copia local: `/home/deck/xun-codec-re/`.

| Artefacto | SHA-256 | Estado REA |
|---|---|---|
| `libqcodec2_v4l2codec.so` (1,5 MB) | `124d38fa1c85100527e94035a6489fcab52a4fdf7db13bf1b8c091eab2e50cab` | Abierto en Ghidra; 4008 procedimientos, 2874 cadenas |
| `libqcodec2_core.so` (369 KB) | `383740ab01adf73db300b157d5b3437d6f99138a92c30a2626ca925a86248a56` | Abierto en Ghidra |
| `libcodec2_hidl_plugin.so`, `libcodec2_vndk.so`, `libqcodec2_*.so` (23 archivos) | — | Extraídos, mapeados con `readelf -d` / `nm -D` / `strings`; **pendiente de REA** |
| `/vendor/etc/media_codecs.xml`, `media_codecs_khaje_v0.xml` | — | Configuración de componentes leída |

## 2. Ruta completa observada

```
MediaCodec (framework)
  └─ Codec2 HIDL  android.hardware.media.c2@1.0
       └─ libcodec2_hidl_plugin.so            (FilterWrapper::createFilters / createBlockPool)
            └─ libqcodec2_core.so
                 QC2ComponentStoreFactoryGetter   @0x153d30   (ACEPTA SOLO versión 1.0)
                 QC2ComponentStore::init          @0x147898
                    QC2CodecRegistry::ListCodecs(...)
                    QC2Component::GetComponentTraits(name)
                    QC2Component::GetCapabilities(name)
                 QC2ComponentStore::listComponents @0x14d818
                 QC2ComponentStore::createComponent @0x14cf98
            └─ libqcodec2_v4l2codec.so
                 QC2V4l2DecoderFactory::createCodec @0x24e960
                 QC2V4l2EncoderFactory::createCodec @0x24e59c
                 QC2V4l2Decoder::QC2V4l2Decoder     @0x22b7e8   (referencia a "/dev/video32")
                 QC2V4l2Codec::configureV2          @0x215410
                 QC2V4l2Codec::queueInputs          @0x21d59c
                 QC2V4l2Codec::allocateAndQueueOutputs @0x22996c
                 QC2V4l2Driver::createDriverFd      @0x231128   (open del nodo V4L2)
                 QC2V4l2Driver::setCodecConfig      @0x23e09c   (ioctl VIDIOC_S_CTRL)
                 QC2V4l2Caps::queryControl          @0x210a1c
            └─ /dev/video32 (decode), /dev/video33 (encode)  [cadenas en la .so]
                 └─ kernel msm_vidc (downstream Qualcomm)
                      └─ firmware venus*.mbn / vpu20_*.mbn
```

### Evidencia de cada eslabón

- **Configuración**: `media_codecs.xml` declara `c2.qti.avc.decoder`,
  `c2.qti.avc.decoder.low_latency`, `c2.qti.avc.decoder.secure`,
  `c2.qti.hevc.decoder`, `c2.qti.vp9.decoder` y sus encoders, con alias
  `OMX.qcom.video.*`. Límites típicos: AVC hasta 4096x2176, 480 fps,
  34816 blocks, 100 Mbps.
- **Dependencias** (`readelf -d`): `libqcodec2_core.so` depende de
  `libcodec2_vndk`, `libqcodec2_base`, `libqcodec2_hooks`, `libqcodec2_utils`,
  `libqcodec2_platform`, `libqcodec2_basecodec` y
  `qti.video.utils.videobufferlayout`. `libqcodec2_v4l2codec.so` depende
  además de `libvmmem.so`.
- **Nombres de componentes**: presentes como cadenas en
  `libqcodec2_v4l2codec.so` (`c2.qti.avc.decoder`, `c2.qti.hevc.encoder`,
  `c2.qti.vp9.decoder.secure`, etc.), no en `libqcodec2_core.so`. El core
  obtiene los nombres vía `QC2CodecRegistry::ListCodecs`.
- **Nodos de dispositivo**: cadenas `/dev/video32` y `/dev/video33` en
  `libqcodec2_v4l2codec.so`. La referencia a `/dev/video32` está en el
  constructor del decoder (xref `0x22b984` dentro de `0x22b7e8`;
  Evidence `ev_1652a2da1172ee760a2f60be1209fecad9863df5bb658b4c8ac708c4e947be21`).
  **Inferencia**: `/dev/video32` = decoder, `/dev/video33` = encoder, por el
  contexto del constructor; no hay una asignación explícita observada en una
  tabla.

## 3. Pseudocódigo REA (Ghidra)

### 3.1 `QC2ComponentStoreFactoryGetter` — `libqcodec2_core.so` @0x153d30

```c
undefined8 * QC2ComponentStoreFactoryGetter(int param_1, int param_2) {
  if ((param_1 == 1) && (param_2 == 0)) {           // version 1.0
    __android_log_print(4,"QC2CompStore","... version %d.%d",1);
    puVar1 = operator_new(8);
    *puVar1 = &PTR___on_zero_shared_001567a8;
    return puVar1;                                   // shared_ptr del store
  }
  __android_log_print(6,"QC2CompStore","Unsupported version %d.%d",param_1);
  return NULL;
}
```

Implicación para el port: el store expone **una sola versión (1.0)** de la
interfaz Codec2; un reemplazo debe respetar ese contrato.

### 3.2 `QC2ComponentStore::init` — `libqcodec2_core.so` @0x147898

```
std::mutex::lock();
if (this[0x30] == NULL) {
  qc2::TargetSpec::Get(); isFeatureEnabled("standalone_filters")
  __android_log_print(4,"QC2CompStore","Query Component names");
  iVar4 = QC2CodecRegistry::ListCodecs(names_list, vector@this+0x78, false);
  if (iVar4 == 0) {
    for (name : nombres) {
      QC2Component::GetComponentTraits(name, &traits);
      QC2Component::GetCapabilities(name, &caps);
      traits.push_back(...);
      unordered_map[name] = caps;              // "Added capabilities for %s"
      param_reflector = new QC2ParamReflector(map);
    }
    this[0x30] = 1;
  } else "Failed to query component names";
}
```

Implicación: los componentes se **registran dinámicamente** desde la librería
del proveedor; el core no tiene los nombres hardcodeados. El capabilities
map es la fuente de `listComponents()` (copia del vector a la salida).

### 3.3 `QC2V4l2DecoderFactory::createCodec` — `libqcodec2_v4l2codec.so` @0x24e960

```
if (out_codec == NULL) return -2;
name = this->device_name + std::to_string(instance_id);   // p.ej. "/dev/video32" + N
codec = operator_new(0x490);
codec->QC2V4l2Decoder(codec, this+8, instance_id, &name,
                      this+0x38, *(uint*)(this+0x50), event_handler);
*out_codec = codec;
return 0;                                                  // o 0xc = no memory
```

El sufijo numérico se construye en tiempo de creación; por eso cada sesión
abre su propio fd.

### 3.4 `QC2V4l2Driver::createDriverFd` — @0x231128
Evidence: `ev_7a853b0000e05cc4120b93be2c10af123758d54825ea39b30ee2fb7da379aceb`

```c
iVar6 = -100;
do {
  fd = __open_2(device_path, O_RDWR);              // flags = 2
  this->fd = fd;
  if (fd >= 0) {
    __android_log_print(4,"QC2V4l2Driver","[%s] Device %s opened with fd: %d", tag, path, fd);
    return 0;
  }
  errno = __errno();
  __android_log_print(6,"QC2V4l2Driver","[%s] Opening ... errno: %d", tag, path, *errno);
  if (*errno == 0xc) return 0xc;                  // ENOMEM observado
  usleep(100000);                                 // reintento cada 100 ms
} while (iVar6++ != -1);                           // ~100 intentos
return -1;
```

Implicación: el driver **reintenta el open ~100 veces** antes de fallar. Es
importante si el nodo V4L2 tarda en aparecer (firmware todavía cargando).

### 3.5 `QC2V4l2Driver::setCodecConfig` — @0x23e09c

```c
if (fd < 0) { log("Invalid device driver fd"); return; }
local_30 = 0x100992004;                 // struct v4l2_control { id, value }
rc = ioctl(fd, 0xc008561c, &local_30);  // VIDIOC_S_CTRL
if (rc != 0) log("Failed to set codec config %d");
```

Decodificación (inferencia acotada): `0xc008561c` es `_IOWR('V', 28, 8)` =
`VIDIOC_S_CTRL`. El valor `0x100992004` leído como dos `__u32` da
`id = 0x00992004`, `value = 1`. `0x00992004` pertenece a la clase privada
`V4L2_CTRL_CLASS_CODEC + 0x2004`, típica de los controles `V4L2_CID_MPEG_VIDC_*`
del kernel `msm_vidc` downstream. **Los números de control exactos no se
recuperaron de las fuentes locales**: hace falta el header
`msm_vidc_controls.h` del kernel Qualcomm para nombrarlos.

### 3.6 `QC2V4l2Codec::queueInputs` — @0x21d59c y `configureV2` — @0x215410

`configureV2` es una función grande que recibe `vector<unique_ptr<C2Param>>`
y devuelve `vector<uint>` de IDs de parámetros, y llama a los setters del
driver (`setResolution`, `setProfileLevel`, `setBitRateMode`, `setFrameRate`,
`setIntraPeriod`, etc.). `queueInputs` gestiona la cola de `InputBufferPack`,
locks, `steady_clock` y reanuda la asignación de outputs. Ambas salieron con
warning de propagación de tipos; **no se transcriben íntegramente** porque el
pseudocódigo es largo y contiene mucho andamiaje C++ del compilador.

## 4. Consecuencias para el port a Linux

1. **El backend Android habla `msm_vidc`, no `qcom-venus`.** Los nodos
   `/dev/video32`/`33` y los controles `0x009920xx` son downstream. El kernel
   mainline 7.3.5-xun expone `qcom-venus` en `/dev/video13` sin esos controles.
   Esto coincide con lo ya documentado en `VAAPI-XUN.md`: el port de
   `droidspaces-media-decode` falló con `EINVAL` en `VIDIOC_S_CTRL`.
2. **Un port no puede traducir 1:1 los C2Param.** Hay que reconstruir
   bitstream Annex-B (SPS/PPS/slices) y usar controles V4L2 estándar,
   que es justo lo que hace `snowf14k3/venus-vaapi-driver` (v0.12.0 + parches
   `docs/venus-vaapi-xun-full.patch`).
3. **Lo reutilizable del código Android es el contrato, no la implementación**:
   - nombres y límites de componentes (`media_codecs.xml`);
   - secuencia de configuración (resolución → perfil/nivel → bitrate →
     framerate → intra period → CSD/extradata);
   - estrategia de colas y reintentos de open;
   - mapeo de formatos `C2` ↔ `V4L2` (strings `Added c2 format/profile/level
     for v4l2 ...` en `libqcodec2_v4l2codec.so`).

## 4b. Segunda tanda de librerías pasadas por REA

### `libqcodec2_platform.so`
SHA-256 `c02b05cdc80d749ab558d0fa1e315e5c194190100942b487322ff0f5afc388c3`.
413 procedimientos, 377 cadenas. Evidence `ev_bb3b0d6db6e01896329cc44f55a8e2a5d4772ed24ff39dcbb388b7e8a37ce0ac`.

`qc2::TargetSpec::readTargetVariant()` @0x10e4f8:

```c
qc2::OS::SystemProperty::Get("vendor.media.target_variant", "default");
if (valor == "default") log("Couldn't read target-id, default chosen");
path = "/vendor/etc/media" + variant + "video_system_specs.json";
```

En el dispositivo: `vendor.media.target_variant = _khaje_v0`,
`ro.hardware = qcom`, `ro.board.platform = bengal`. El archivo resoluto es
`/vendor/etc/media_khaje_v0/video_system_specs.json` (7025 bytes, copia local
en `xun-codec-re/config/media_khaje_v0/`). Es JSON con comentarios `//` y
contiene:

- `Features` (flags como `platform_disable_ubwc: true`,
  `dec_linear_color_format: 3`, `sw_cache_coherency: true`);
- `Presets` (p.ej. `vidc_disable_hdr: 3`);
- `codecs-available.decoders` y `.encoders` con la lista exacta de componentes
  habilitados para este target (los mismos 9 decoders / 4 encoders de
  `media_codecs.xml`).

`getCodecPlugins()` @0x111cf0 solo copia una lista ya parseada del TargetSpec.
`getSupportedCodecs()` @0x111f34 advierte "List of Supported Codecs is Empty.
All codecs will be enabled.." si no hay lista.

### `libqcodec2_basecodec.so`
SHA-256 `5f52781fd99a4abbbc78d92fa351e5347568296f2b92ba7507ca6202aa3255be`.
1378 procedimientos, 1274 cadenas. Evidence `ev_aeaff49ab912a6e64a92c65665b328bf67b7cda86d178f4aa4849e07d43b57b9`.

`QC2CodecRegistry::Impl::loadDecPlugins()` @0x132e28 (resumen del pseudocódigo):

```c
plugins = ["libqcodec2_v4l2codec.so"];
plugins += TargetSpec::getCodecPlugins();
for (lib : plugins) {
  h = dlopen(lib, RTLD_NOW);
  fn = dlsym(h, "QC2Codec_GetPlugin");          // símbolo exportado @0x150350
  plugin = fn();
  codecs = plugin->getCodecs();                  // vtable +0x20
  name   = plugin->getName();                    // vtable +0x10
  ver    = plugin->getVersion();                 // vtable +0x18
  for (entry : codecs) { mEntries[name]=entry; mCodecNames.push_back(name); }
}
```

`QC2CodecRegistry::ListCodecs()` @0x135db0 filtra los nombres registrados por
los roles que pide el store (offset `0x20` para todos, `0x88` para el otro
modo) y hace `find` en `mEntries` y en `mPreProcessingEntries`.

`loadEncPlugins()` @0x133508 hace lo mismo pero para los filtros de
preprocesamiento de `TargetSpec::getPreprocessingFilters()`.

Implicación: **el registro es por `dlopen` + `dlsym("QC2Codec_GetPlugin")`**,
no por tabla estática. Un port propio puede reemplazar ese plugin sin tocar
el core.

### `libcodec2_hidl_plugin.so`
SHA-256 `ebe8cbbc6a9d484d755bb9b200296c86d9e9be5eb049ca267af6643d8a9b4109`.
269 procedimientos, 166 cadenas. Evidence `ev_f254422c4df1c42b525ae597c2d1cee80e3e474d619d1333f2e2355ee3d2fc01`.

`android::FilterWrapper::createFilters()` @0x108430 recorre el vector de
traits del store, llama a `createComponent(name, &component)` y guarda cada
componente junto con sus `C2Component::Traits`. Es el eslabón entre el
servicio HIDL Codec2 y el store QC2.

### `libOmxCore.so` — ruta OMX (vestigial)
SHA-256 `b3bdd6b9c3d2b57090617958ee833e86e5388a7cd9acfed67f20c3e86d818c7b`.
95 procedimientos, 103 cadenas. Evidence `ev_833c4819fd7d496bd698d67d442c6cd74d2fd55c0846864aadfed5bbab6805c2`.

`omx_core_load_cmp_library()` @0x1039f0:

```c
if (strcmp(lib, "libOmxVpp.so") == 0) h = dlopen(lib, 0x102);
else h = dlopen(lib, RTLD_NOW);
fn = dlsym(h, "get_omx_component_factory_fn");
```

`OMX_GetHandle()` @0x103070:

- si el nombre contiene `avc` y `decoder`, intenta
  `dlopen("libOmxVideoDSMode.so")` y `dlsym("isDSModeActive")` para añadir el
  sufijo `.dsmode`;
- consulta `property_get("vendor.media.vpp.enable")` y puede redirigir a
  `OMX.qti.vdec.vpp`;
- busca en la tabla de componentes y carga `libOmxVdec.so` /
  `libOmxSwVdec.so` / `libOmxVpp.so`, luego llama
  `qc_omx_create_component_wrapper` → `qc_omx_component_init`.

**Hecho observado**: esos tres `.so` **no existen** en `/vendor/lib64` de este
dispositivo. Por lo tanto la ruta OMX está muerta aquí; `media_codecs.xml`
mantiene los alias `OMX.qcom.video.*` pero el backend real es C2/V4L2.

### `QC2Codec_GetPlugin` @0x150350 (`libqcodec2_v4l2codec.so`)

Evidence del pseudocódigo:
`ev_f98b41692e865cb5d12e3aad60312e4f9a5d72b8025fbc3e4cdd3cc30dc06d9b`.

```c
void QC2Codec_GetPlugin(void) {
  p = operator_new(8);
  *p = &PTR___on_zero_shared_00254918;   // vtable del plugin
  return;
}
```

La vtable en `0x254918` (leída con `read_bytes`, 48 bytes) resuelve a:

| Offset | Función |
|---|---|
| `+0x00` | `std::__shared_ptr_emplace<...>::__on_zero_shared` (`0x16ab04`) |
| `+0x08` | `std::__shared_ptr_pointer<QC2Buffer*>::__on_zero_shared_weak` (`0x16ab08`) |
| `+0x10` | `qc2::QC2V4l2CodecPlugin::name` (`0x24ebdc`) |
| `+0x18` | `qc2::QC2V4l2CodecPlugin::version` (`0x220dac`) |
| `+0x20` | `qc2::QC2V4l2CodecPlugin::getSupportedCodecs` (`0x24d9a4`) |

Esto confirma exactamente el orden de llamadas por vtable que usaba
`loadDecPlugins` (`+0x20` = codecs, `+0x10` = nombre, `+0x18` = versión).

`QC2V4l2CodecPlugin::getSupportedCodecs()` @0x24d9a4 (Evidence
`ev_2a38052623aaf457b177c093866d36445ae479109c66a7d03645cf60ce7f8eec`):

```c
log("getSupportedCodecs");
entries = copia de la tabla estática DAT_00264240 .. DAT_00264248;  // stride 0x98
supported = TargetSpec::getSupportedCodecs();                       // desde el JSON
for (entry : entries) {
  if (entry no está en supported) {
    log("Skipping V4L2 Codec %s as it is not listed in json", name);
    continue;
  }
  factory = (entry.kind == 1) ? new QC2V4l2DecoderFactory(...)
                              : new QC2V4l2EncoderFactory(...);
  out.push_back({name, codec_entry, factory});
}
```

Implicación directa para el port: el conjunto de códecs que Android expone es
**la intersección entre una tabla compilada en la librería y el JSON de
target**. En este dispositivo el JSON habilita 9 decoders y 4 encoders.

## 4c. Evidencia dinámica: strace de una sesión real (YouTube 1080p)

Comando (root por `su`, `strace` del sistema v4.25):

```sh
strace -f -tt -yy -p 1317 -e trace=ioctl -o /data/local/tmp/codec-hwcodec.log
strace -f -tt -yy -p 1770 -e trace=ioctl -o /data/local/tmp/codec-codec.log
strace -f -tt -yy -p 1794 -e trace=ioctl -o /data/local/tmp/codec-swcodec.log
```

Logs copiados a `xun-codec-re/traces/` (`codec-hwcodec.log` 6,4 MB / 54487
líneas). Resultados:

| ioctl en `/dev/video32` | cantidad |
|---|---:|
| `VIDIOC_DQBUF` | 9116 |
| `VIDIOC_QBUF` | 6140 |
| `VIDIOC_G_FMT` | 14 |
| `VIDIOC_S_CTRL` | 10 |
| `VIDIOC_ENUM_FMT` | 7 |
| `VIDIOC_STREAMON` | 6 |
| `VIDIOC_G_CTRL` | 6 |
| `VIDIOC_S_FMT` | 5 |
| `VIDIOC_REQBUFS` | 4 |
| `VIDIOC_STREAMOFF` | 2 |
| `SUBSCRIBE_EVENT` / `G_SELECTION` / `DQEVENT` | 1 cada uno |

IDs de control observados en `VIDIOC_S_CTRL` y su nombre real. Fuente:
`xun-codec-re/msm-vidc-headers/include/uapi/vidc/media/v4l2_vidc_extensions.h`
(clonado de `qualcomm-linux/video-driver`; `VIDC_BASE = V4L2_CTRL_CLASS_CODEC | 0x2000`):

| ID | Macro | Valor visto | Naturaleza |
|---|---|---|---|
| `0x00992015` | `V4L2_CID_MPEG_VIDC_METADATA_DPB_LUMA_CHROMA_MISR` | 1 | metadatos/telemetría |
| `0x00992016` | `V4L2_CID_MPEG_VIDC_METADATA_OPB_LUMA_CHROMA_MISR` | 1 | metadatos |
| `0x00992018` | `V4L2_CID_MPEG_VIDC_METADATA_CONCEALED_MB_COUNT` | 1 | metadatos |
| `0x00992019` | `V4L2_CID_MPEG_VIDC_METADATA_HISTOGRAM_INFO` | 1 → 0 | metadatos |
| `0x0099201e` | `V4L2_CID_MPEG_VIDC_METADATA_BUFFER_TAG` | 1 | metadatos |
| `0x0099201f` | `V4L2_CID_MPEG_VIDC_METADATA_SUBFRAME_OUTPUT` | 1 | metadatos |
| `0x00992023` | `V4L2_CID_MPEG_VIDC_MIN_BITSTREAM_SIZE_OVERWRITE` | 4 | reserva de buffer de entrada |
| `0x0099202a` | `V4L2_CID_MPEG_VIDC_PRIORITY` | 0 (x3) | prioridad de sesión |

Nota: el mismo rango numérico lo usa MediaTek (`V4L2_CID_MPEG_MTK_BASE`)
para otros controles; la identidad Qualcomm se confirmó porque el strace
muestra `msm_vidc` y el header de Qualcomm coincide offsets y valores.

**Conclusión clave para el port**: los 8 controles observados son metadatos,
reserva de buffer o prioridad. **Ninguno es necesario para decodificar**. El
único control funcional visto en el análisis estático fue
`CODEC_CONFIG` (`VIDC_BASE + 0x4` = `0x00992004`), que en Linux se sustituye
por insertar SPS/PPS/VPS en el bitstream (Annex-B), justo lo que ya hace
`venus-vaapi-driver`.

Secuencia de configuración observada ( coincide con el pseudocódigo de
`configureV2`):

1. `VIDIOC_SUBSCRIBE_EVENT`
2. `G_FMT` OUTPUT con `H264` 320x240; `S_FMT` OUTPUT `VP90` 96x96
   (sondeo de capabilities, no el vídeo real).
3. `S_CTRL 0x992023 = 4`
4. `G_FMT` CAPTURE `NV12` 384x256, `ENUM_FMT`, `S_FMT` CAPTURE
   **1920x1080 → el driver la redondea a 1920x1088**, `bytesperline=1920`,
   `sizeimage=3133440`.
5. `S_CTRL` en cadena: `0x99202a=0`, `0x99201e=1`, `0x992015=1`,
   `0x992016=1`, `0x992018=1`, `0x99201f=1`, `0x992019=1→0`.
6. `STREAMON` ×6, luego `QBUF`/`DQBUF` sostenidos.
7. Un `S_FMT` posterior a 1920x1080 devuelve `-EBUSY` mientras el stream
   sigue activo (esperado).

**Hechos importantes**:

- Solo aparece `/dev/video32`. **No hay ni un solo ioctl en `/dev/video33`**
  durante la reproducción: el encoder no se usa para este caso.
- El control `0x0099202a` se reenvía periódicamente (3 veces), probablemente
  un "keepalive"/config de sesión.
- La altura real del buffer es 1088 (alineamiento a 32/64 del hardware),
  dato crítico para un port que calcule `sizeimage`.

Esto confirma dinámicamente lo inferido del estático: el stack usa
`msm_vidc` con controles privados `0x009920xx`, salida NV12 multip lane y
V4L2 stateful M2M.

## 4d. Strace del encoder de la cámara (Android, grabación real)

El usuario grabó con la cámara de Android (docente viéndolo / asistencia) mientras
estaban enganchados `media.hwcodec` (PID 1318), `cameraserver` (1748) y el
proveedor de cámara (1279). Logs en `xun-codec-re/traces/enc-*.log`.

Resultado en `/dev/video33` (**encoder**, no se tocó `/dev/video32`):

| ioctl | veces |
|---|---:|
| `DQBUF` | 5738 |
| `QBUF` | 3832 |
| `S_CTRL` | 22 |
| `G_FMT` / `S_FMT` | 15 / 6 |
| `REQBUFS` | 8 |
| `STREAMON` / `STREAMOFF` | 6 / 6 |
| `G_CTRL` | 4 |
| `S_SELECTION` | 2 |
| `S_PARM` / `SUBSCRIBE_EVENT` / `UNSUBSCRIBE_EVENT` / `QUERYCTRL` / `ENCODER_CMD` | 1 cada uno |

Formato OUTPUT: primero sondeo con `Q1 2C` (UBWC) 384x256, luego
**NV12 1920x1080 → el driver devuelve 1920x1088**, `bytesperline=1920`,
`colorspace = V4L2_COLORSPACE_REC709`, `sizeimage=3133440`.
Formato CAPTURE: `H264` 320x240 visible.

Secuencia de controles (ground truth del hardware):

```
0x00992010  BLUR_TYPES                     = 0
V4L2_CID_MPEG_VIDEO_FRAME_RC_ENABLE        = 1
V4L2_CID_MPEG_VIDEO_BITRATE_MODE           = 0
V4L2_CID_MPEG_VIDEO_H264_LOOP_FILTER_MODE  = 0
..._LOOP_FILTER_ALPHA                      = 0
..._LOOP_FILTER_BETA                       = 0
0x0099200e  CONTENT_ADAPTIVE_CODING        = 1 → 0
V4L2_CID_MPEG_VIDEO_GOP_SIZE               = 29
V4L2_CID_MPEG_VIDEO_B_FRAMES               = 0
..._H264_HIERARCHICAL_CODING               = 1
..._H264_HIERARCHICAL_CODING_TYPE          = 1
..._H264_HIERARCHICAL_CODING_LAYER         = 0
V4L2_CID_MPEG_VIDEO_PREPEND_SPSPPS_TO_IDR  = 0
V4L2_CID_MPEG_VIDEO_HEADER_MODE            = 0
V4L2_CID_MPEG_VIDEO_H264_PROFILE           = 4
V4L2_CID_MPEG_VIDEO_BITRATE                = 20000000
0x0099202a  PRIORITY                       = 0
0x0099201e  METADATA_BUFFER_TAG            = 1
0x00992014  METADATA_SEQ_HEADER_NAL        = 1
0x0099201f  METADATA_SUBFRAME_OUTPUT       = 1 → **EINVAL (Android lo ignora)**
G_CTRL MIN_BUFFERS_FOR_OUTPUT = 7, MIN_BUFFERS_FOR_CAPTURE = 4
VIDIOC_ENCODER_CMD(STOP) al finalizar
```

**Conclusión**: el encoder de hardware funciona perfectamente en Android (tu
grabación lo demuestra). El cuelgue en Linux es del path VA-API, que no ponía
`colorspace=REC709` ni esta secuencia de controles, y además enviaba controles
de QP que Android no usa.

Acción tomada en el port: nuevo `patches/v4l2_encoder.c.patch` que fija
`V4L2_COLORSPACE_REC709` en OUTPUT y reproduce la secuencia de Android bajo
`VENUS_VAAPI_ANDROID_ENCODE_SEQUENCE=1` (para prueba A/B sin riesgo). El encode
sigue desactivado por defecto hasta verificarlo en Linux.

## 5. Incógnitas y trabajo pendiente

- [x] Pasar por REA `libqcodec2_basecodec.so`, `libqcodec2_platform.so`,
      `libcodec2_hidl_plugin.so` y `libOmxCore.so` (hecho en 4b).
- [x] Extraer `QC2Codec_GetPlugin` y su vtable (hecho arriba).
- [x] Confirmar con `strace -e ioctl` en el dispositivo cuáles controles se
      usan en una sesión real de decode (hecho en 4c).
- [x] Recuperar el header de controles Qualcomm (hecho: `v4l2_vidc_extensions.h`).
- [ ] Comprobar si `/dev/video33` es exclusivamente encoder y si las sesiones
      secure usan un nodo distinto (las cadenas `*.secure` existen, pero no
      se vio el path correspondiente).
- [ ] Los 23 `.so` ejecutables están en `/home/deck/xun-codec-re/libs`;
      aún no se exportó un bundle de evidencia REA completo.

## 7. Plan de port a Linux para todos los códecs soportados

### 7.1 Inventario objetivo (de `media_codecs.xml` + JSON)

| MIME | Variantes Android | V4L2 fourcc OUTPUT | VA-API |
|---|---|---|---|
| `video/avc` | decoder, low_latency, secure, encoder | `H264` | VLD + EncSlice |
| `video/hevc` | decoder, low_latency, secure, encoder, encoder.cq | `HEVC` | VLD + EncSlice |
| `video/x-vnd.on2.vp9` | decoder, low_latency, secure | `VP90` | VLD P0 |
| imagen HEIC | encoder | (HEVC still) | EncSlice |

`secure` depende de TrustZone/CPVP y **no es portable a Linux mainline**:
documentarlo como fuera de alcance, no intentarlo.

### 7.2 Base de implementación

Usar **`snowf14k3/venus-vaapi-driver` v0.12.0 + `docs/venus-vaapi-xun-full.patch`**
como backend, no `droidspaces-media-decode` (sus controles privados no existen
en `qcom-venus`). Ya está probado con mpv y Chromium en esta tablet.

### 7.3 Traducción de la configuración Android → Linux

Los controles privados observados **no son obligatorios**:

```
METADATA_* (0x15,0x16,0x18,0x19,0x1e,0x1f)  → ignorar (solo telemetría)
MIN_BITSTREAM_SIZE_OVERWRITE (0x23)          → reservar OUTPUT sizeimage amplio
PRIORITY (0x2a)                              → nice()/sched o ignorar
CODEC_CONFIG (0x04, visto en estático)       → Annex-B SPS/PPS/VPS insertados
LOWLATENCY_REQUEST (0x03)                    → pocos buffers + sin reordenamiento
```

La secuencia V4L2 estándar que queda es:

```
QUERYCAP (driver == "qcom-venus") → G_FMT/S_FMT OUTPUT (H264/HEVC/VP90)
→ S_FMT CAPTURE (NV12, altura alineada) → REQBUFS → QBUF/STREAMON
→ QBUF comprimido / DQBUF NV12 → STREAMOFF
```

### 7.4 Geometry crítica (medida en el strace)

* CAPTURE `NV12`, `bytesperline = 1920`, altura solicitada 1080 → **devuelta 1088**.
* `sizeimage = 3133440` (1920 × 1088 × 1,5).
* Hay que alinear la altura a 32/64 antes de calcular buffers; si no,
  `VIDIOC_S_FMT` devuelve valores distintos a los esperados o `EBUSY`.

### 7.5 Cobertura por códec

1. **H.264 decode** — ya funciona; mantener el ensamblador Annex-B con VUI
   (parche `src/h264_annexb.c`).
2. **VP9 decode** — ya funciona (VP9 Profile 0); ampliar a P1/P2/P3 solo si
   el firmware lo expone (`v4l2-ctl --list-formats-out`).
3. **HEVC decode** — implementar el equivalente a Annex-B: insertar
   VPS/SPS/PPS antes de cada IRAP y respetar `num_arrays` del CSD de VA-API.
   Es el Work Item 1.
4. **Low latency** — reducir `REQBUFS`, desactivar reordenamiento y usar
   `V4L2_CID_MPEG_VIDEO_DECODER_*` estándar donde exista.
5. **Encode AVC/HEVC** — verificar primero si `qcom-venus` ofrece encoding
   (`v4l2-ctl -d /dev/video13 --list-formats-out`); si no, los entrypoints
   `EncSlice` de VA-API no pueden completarse sin trabajo de kernel. Plan
   escalonado: decode primero, encode después, fallback software
   (`libx264`/`libx265`) mientras tanto.
6. **HEIC** — igual que HEVC still; baja prioridad.

### 7.6 Presentación (para Chromium, donde están las caídas)

* `--render-node-override=/dev/dri/renderD128`;
* udev con `MODE=0666` para `/dev/dma_heap/system` (`99-xun-venus-pm.rules`);
* importar buffers como GBM NativePixmap → EGLImage (no hay fallback CPU);
* drenar correctamente en reset/flush y exportar superficies antes del
  primer decode (requisitos de `CFM880/iris-vaapi`).

### 7.7 Matriz de validación

Para cada MIME: `vainfo`, `ffmpeg -hwaccel vaapi`, `mpv --hwdec=vaapi`,
Chromium con el launcher propio; comparar frames decodificados vs esperados
y caídas. El objetivo es cerrar las caídas residuales documentadas en
`VAAPI-XUN.md` (0,65 % a 720p, 3,4 % a 1080p), que son de presentación,
no de decode.

## 6. Notas de evidencia

- `binary_overview` de `libqcodec2_v4l2codec.so`:
  `ev_237496e453b205745cffd2c1d0f9566de33a19e1b2ddcfcbd29d6d2e3162723b`.
- `search_procedures("createDriverFd")`:
  `ev_bdc430087ccd349e7846fc96a721102fa0d6994a0f8fae03935b61d279fa7399`.
- `analyze_function(0x231128)`:
  `ev_7a853b0000e05cc4120b93be2c10af123758d54825ea39b30ee2fb7da379aceb`.
- `xrefs("/dev/video32")`:
  `ev_1652a2da1172ee760a2f60be1209fecad9863df5bb658b4c8ac708c4e947be21`.
- `binary_overview` de `libqcodec2_platform.so`:
  `ev_bb3b0d6db6e01896329cc44f55a8e2a5d4772ed24ff39dcbb388b7e8a37ce0ac`.
- `binary_overview` de `libqcodec2_basecodec.so`:
  `ev_aeaff49ab912a6e64a92c65665b328bf67b7cda86d178f4aa4849e07d43b57b9`.
- `binary_overview` de `libcodec2_hidl_plugin.so`:
  `ev_f254422c4df1c42b525ae597c2d1cee80e3e474d619d1333f2e2355ee3d2fc01`.
- `binary_overview` de `libOmxCore.so`:
  `ev_833c4819fd7d496bd698d67d442c6cd74d2fd55c0846864aadfed5bbab6805c2`.
- `procedure_pseudo_code(0x150350)` (`QC2Codec_GetPlugin`):
  `ev_f98b41692e865cb5d12e3aad60312e4f9a5d72b8025fbc3e4cdd3cc30dc06d9b`.
- `procedure_pseudo_code(0x24d9a4)` (`getSupportedCodecs`):
  `ev_2a38052623aaf457b177c093866d36445ae479109c66a7d03645cf60ce7f8eec`.
- El análisis de librerías es estático: **no observa ejecución**. La sección 4c
  añade evidencia dinámica real (strace), y los IDs de control ya están
  resueltos con el header de Qualcomm. Lo que sigue sin observarse es el
  comportamiento de las variantes `secure` y del encoder.

## 8. Comprobación de choques históricos (hardware / firmware)

Antes de escribir una línea del port hay que verificar estos puntos; todos
aparecieron en intentos anteriores:

| Punto | Estado actual | Acción para el port |
|---|---|---|
| **Firmware Venus** | `build/firmware/qcom/sm6225/xiaomi/xun/venus.mbn`, 1,8 MB, MD5 `39143501d82a590dc676d285c3eadba4` | Ya se mete en el initramfs como `/lib/firmware/qcom/venus-6.0/venus.mbn` (`initramfs.list:137-138`). **No moverlo de sitio**: Nura se quedó sin frames solo por no tenerlo. |
| **Versión de firmware** | el blob de Xiaomi es el que funciona hoy; la hipótesis `>= 6.0.55` quedó refutada en la práctica con la receta actual | No sustituir el blob por otro "más nuevo" sin prueba A/B. |
| **`HW_CTRL_TRIGGER`** | presente en el árbol de build, ausente en `xun-all-changes.patch` | **Fijado**: `build/patches/gcc-sm6225-hw-ctrl-trigger.patch` + enganche idempotente en `build/build-xun.sh`. Sin esto Venus no sale de reset en AR50_LITE tras un rebuild limpio. |
| **DTB** | `&venus { status = "okay"; }` y compatible `qcom,sm6225-venus`, `qcom,qcm2290-venus` (en `xun-all-changes.patch`) | Ya está; no regenerar el DTB sin conservar esos compatibles. |
| **Runtime suspend `-110`** | `venus_runtime_suspend()` → `hfi_core_suspend()` → `venus_suspend_3xx()` → `readx_poll_timeout` → `-ETIMEDOUT` | Mantener `power/control=on` y `docs/99-xun-venus-pm.rules`; el port debe asumir que el dispositivo puede estar suspendido y reintentar el open (ver patrón en `createDriverFd`). |
| **`/dev/video*` para todos** | los nodos `video4linux` solían depender del grupo `video` | Nueva regla `docs/99-xun-video.rules` → `GROUP="video", MODE="0666"` (también en `build/tapas-bringup/rootfs/etc/udev/rules.d/63-tapas-video.rules`). Cualquier usuario abre el decoder/encoder sin pertenecer al grupo. |
| **`/dev/dma_heap/system`** | tiene que ser accesible para el usuario | `chgrp video` + `chmod 660` y udev; para que el zero-copy funcione para **todos** hay que subirlo a `0666` (`62-tapas-dma-heap.rules`). Sin esto EGL no importa y sale pantalla negra / `eglCreateImage failed 0x00003003`, no un error de permisos evidente. |
| **Mínimo 16×16** | parcheado en el driver (`VENUS_MIN_WIDTH/HEIGHT = 16`) | Conservar el hunk en `docs/venus-vaapi-xun-full.patch`. |
| **Drenaje agresivo** | `DEC_CMD_STOP` + drenaje al cerrar disparó `System error has occurred, recovery failed to init HFI`; fue revertido | **No reintroducir**. El port debe drenar con los mecanismos actuales del driver. |
| **`rcg didn't update its configuration`** | WARN de `clk-rcg2.c:136`, desapareció con la config final | Vigilar; no es necesariamente la causa. |

Con esto, el plan de la sección 7 **no choca** con los fallos conocidos: el
firmware ya se carga en el initramfs, el GDSC ya tiene el flag fijado de forma
persistente, el nodo DTB está habilitado y el runtime PM está mitigado. El
único riesgo nuevo es el encoder: no se ha verificado que `qcom-venus`
mainline exponga encoding en `/dev/video13`.
