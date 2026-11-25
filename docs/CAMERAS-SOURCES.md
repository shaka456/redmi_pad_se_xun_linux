# Cámaras en xun: qué dicen las fuentes externas

Documento complementario de `docs/CAMERAS.md`. Aquí separo **lo que xun ya
sabe de sus cámaras** de **lo que aportan las fuentes externas que hemos estado
usando para VA-API**. Estas fuentes son valiosas por su **método**, no porque
sus dispositivos sean el nuestro.

Estado del documento: 2026-11-24. Sin acceso a Android todavía, salvo el plan
de dual boot que tiene el usuario. No se modificó nada en la tablet.

---

## 1. Lo que ya sabemos de xun (fuente local)

`docs/CAMERAS.md` es la referencia primaria y no la repito aquí. Resumen:

| | Trasera | Frontal |
|---|---|---|
| Módulo | GalaxyCore **GC08A3**, 8 MP | Hynix **HI556**, 5 MP |
| Variantes en libs vendor | GC05A2, HI556 | HI556, GC05A2 |
| CCI | `cci_i2c0` (master 0), addr `0x31` | `cci_i2c1` (master 1), addr `0x20` |
| CSI PHY | CSIPHY0 | CSIPHY2 |
| MCLK | GPIO 20, 19.2 MHz | GPIO 21, 19.2 MHz |
| Reset | GPIO 18 | GPIO 24 |
| Rail VIO | L13 (confirmado por EEPROM) | L13 |
| Rail VAF | L19 (confirmado por actuador) | — |

Lo que responde hoy en CCI:

- CCI0 `0x0c`: actuador **CN3927V**, solo con L19 (VAF) encendido.
- CCI0 `0x51`: EEPROM del módulo trasero (fuse ID).
- CCI1 `0x51`: EEPROM del módulo frontal.
- CCI1 `0x59`: `0xff`, no es un chip ID de HI556.
- Los dies de sensor (`0x31/0x36/0x37` trasero, `0x20` frontal) **no hacen ACK**.

Conclusión local: CAMSS/CCI funciona, las fuentes y el DT están bien, pero
faltan VANA/DVDD en el módulo o los dies están dañados. Es una hipótesis de
hardware; el software ya siguió la secuencia de power vendor y probó MCLK,
reset y rails.

Estado actual verificado en Nura:

- `qcom-camss` presente (`/dev/media0`, entidades `msm_csiphy*`, `msm_csid*`,
  `msm_vfe*`), con `power/runtime_status = suspended`.
- `/dev/video0..11` son VFE, `video12/13` son Venus. No hay nodos de sensor.
- `dmesg` sin mensajes `gc08a3|hi556|camss|cci` recientes.

---

## 2. Porthole: módulos de cámara complejos (no aplica directamente, sí el método)

Finding: **“taimen's rear camera module is three I2C parts — IMX362 (0x1a),
LC898214XD focus (0x72) and LC898123F40 OIS controller (0x3e) that also holds
the module calibration”**.

URL:
`https://porthole-dev.github.io/porthole/brain/findings/taimen-rear-module-is-three-i2c-parts/`

Es de Google Pixel 2 XL (taimen, msm8998), no de xun. Los direccionamientos y
las piezas no aplican. Lo que sí aplica es el **método de investigación**:

1. Leer el XML de cámara del vendor (`/etc/camera/camera_config.xml`) para
   identificar sensor, actuador, EEPROM y OIS.
2. Buscar en el vendor `libois_*.so`, `libmmcamera_*_eeprom.so`,
   `libmmcamera2_sensor_modules.so` y extraer direcciones I2C y mapas de
   memoria.
3. Confirmar en vivo con escaneo CCI y leer la calibración antes de inventar
   un driver.
4. Descompilar con Ghidra si hace falta (Porthole lo hizo para el mapa EEPROM
   `0x1A00`).
5. Un mismo módulo puede tener **tres dispositivos I2C**; el actuador y el OIS
   pueden estar en el mismo flex que el sensor y no estar en el reset del
   sensor.

Aplicación a xun:

- Ya encontramos un actuador (`CN3927V` en `0x0c`) y EEPROM (`0x51`) en el
  mismo CCI0 que el sensor muerto. Eso corrobora que el flex tiene más de un
  chip.
- El `0x59` de CCI1 que responde `0xff` merece el mismo trato: podría ser un
  chip auxiliar del módulo frontal, no necesariamente el sensor.
- Conviene buscar en el vendor de xun los `libois_*`, EEPROM y Chromatix para
   ver si algún otro chip del módulo está en el bus y si la calibración está
   en EEPROM o en OTP del sensor.

No aplicar: direcciones `0x1a/0x72/0x3e`, firmware `LC898123F40`, ni los
offsets de calibración de taimen.

---

## 3. Porthole: los sensores pueden costar mucha corriente en idle

Finding: **“The 244 mW of always-on idle was the camera sensors alone; venus
and Easel are inside the noise”**.

URL:
`https://porthole-dev.github.io/porthole/brain/findings/the-camera-hold-was-the-whole-244mw/`

También es de taimen. Medición: mantener `pm_runtime_get_noresume()` sin
liberar en `imx179_probe()` / `imx362_probe()` costaba ~48 mA con pantalla
apagada; al quitar ese hold, el idle volvía al suelo mientras Venus y Easel
seguían alimentados.

Aplicación a xun:

- En xun `qcom-camss` está `suspended`, y los sensores ni siquiera probean,
  así que **no deberíamos estar pagando ese coste**.
- Pero es una cosa a verificar cuando los sensores empiecen a funcionar: un
  `pm_runtime_get_noresume()` sin `put` en el probe puede convertir un sensor
  en un sumidero de batería aunque nadie abra la cámara.
- Regla para el futuro: medir `runtime_status` de sensores y CAMSS con la
  pantalla apagada, y comparar con/sin hold antes de culpar a Venus o al
  display.

No aplicar la cifra de 244 mW a xun: es de otro SoC y otro conjunto de
sensores.

---

## 4. Rungic doc 33: cámaras vía Android, no driver nativo

Fuente: `kevinzhow/Rungic`, `docs/research/33-capture-integration.md`
(“麦克风、相机、拍照和录像接入”).

Es el modelo que encaja con el plan de **dual boot**: mientras Android esté
funcionando, no hace falta que los sensores probeen en Linux para tener
cámara y micrófono en el escritorio.

Resumen del enfoque:

- Un APK Android usa APIs públicas: `Camera2`/`ImageReader` para vídeo YUV y
  `AudioRecord` para micrófono, con permisos runtime y foreground service.
- Un socket Unix privado pasa los frames a Linux.
- En Linux, un bridge publica:
  - `PipeWire Video/Source` para cámara frontal/trasera;
  - `PulseAudio module-pipe-source` para el micrófono.
- GNOME Snapshot y Firefox consumen esos nodos mediante XDG Camera portal y
  PipePipe, sin permisos especiales ni `/dev/video*`新增.
- Calidad verificada: 720p/30 fps, foto y vídeo, WebRTC en navegador con
  VP8/Opus; **codificación por software**.
- Lecciones operativas:
  - PipeWire con Realtime portal sin RTKit puede hacer que el kernel mate el
    proceso de cámara (`RLIMIT_RTTIME=0`); desactivar `module.rt` en clientes
    de vídeo.
  - Hay que escribir `pts` monotonic real; `pts=-1` rompe la grabación MP4.
  - Los frames se entregan con stride y rotación explícitos y se convierten
    con `libyuv`.
  - Solo se mantiene el frame más reciente para no acumular lag.

Aplicación a xun:

- Es la ruta más barata para “tener cámaras” sin resolver el misterio I2C:
  arrancar Android, usar Camera2 y publicar PipeWire en Nura.
- Encaja con el usuario: **primero Android funcionando**, después VA-API y
  REA; esta ruta depende de Android, no compite con él.
- No resuelve el bug de los sensores: es una alternativa de producto, no un
  fix del driver `gc08a3`/`hi556`.

---

## 5. DMD / CFM880 / VAAPI: no dicen nada de cámaras

Revisado:

- `Re-s/droidspaces-media-decode`: README, `browser-vaapi-guide.md`,
  `upgrade-and-pitfalls.md`, CHANGELOG completo. Cero contenido de cámara.
- `CFM880/iris-vaapi`: índice de `docs/` y `architecture.md`. Cero cámaras.
- Porthole findings listados: solo los dos de la §2 y §3.
- `kevinzhow/Rungic`: además del doc 33, el índice de `docs/research/` no
  muestra ningún otro doc específico de cámara sensor/nativa.

Conclusión: esas fuentes son valiosas para VA-API, pero **no aportan un fix
para los sensores de xun**. No conviene forzar una analogía.

---

## 6. Hipótesis ordenadas para el futuro

1. **Hardware**: medir VANA (2.8 V) y DVDD (1.2 V) en el conector; reseat del
   módulo; arrancar Android y ver si la cámara funciona allí. Es lo único que
   separa “rail no llega” de “die dañado” (`docs/CAMERAS.md` §114).
2. **Más chips en el módulo**: repetir el método de Porthole sobre el vendor
   de xun: `libois_*`, EEPROM, `0x59` de CCI1, mapa de calibración. Buscar si
   falta alimentar o resetear un tercer chip.
3. **Alimentación en idle**: cuando los sensores probeen, verificar que no
   queden con `pm_runtime_get_noresume()` sin liberar (finding Porthole §3).
4. **Ruta AndroidBridge**: si el objetivo es **usar** cámaras pronto y el dual
   boot funciona, implementar el modelo de Rungic antes que insistir en el
   driver nativo.
5. **REA**: si se quiere el contrato legible para portear, aplicar REA a los
   blobs de cámara de xun con el mismo criterio que ya acordamos para video:
   extraer hechos (direcciones, secuencias de power, calibración), no copiar
   código byte a byte.

---

## 7. Referencias

- Local: `docs/CAMERAS.md`, `docs/CAMERAS.md.append`, `docs/RESOURCES.md`,
  `docs/HARDWARE.md`.
- Porthole, módulo de tres chips:
  `https://porthole-dev.github.io/porthole/brain/findings/taimen-rear-module-is-three-i2c-parts/`
- Porthole, coste de idle de sensores:
  `https://porthole-dev.github.io/porthole/brain/findings/the-camera-hold-was-the-whole-244mw/`
- Rungic doc 33:
  `https://github.com/kevinzhow/Rungic/blob/main/docs/research/33-capture-integration.md`
- `go-chromatix2libcamera`: `https://github.com/W-Floyd/go-chromatix2libcamera`
