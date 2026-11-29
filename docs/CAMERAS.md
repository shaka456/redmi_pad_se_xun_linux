# Cameras

Estado (2026-11-29): **cámara funcionando en Android; el root cause del fallo en
Linux identificado y corregido en el DTS, pendiente de probar en el próximo
arranque del kernel mainline**. Ya no se sostiene la hipótesis de "die
dañado / VANA desconectado": el sensor responde en Android en las mismas
patillas.

## 1. Evidencia nueva desde Android

Dispositivo: `192.168.0.35:36123`. App lanzada desde el asistente:

```
adb -s 192.168.0.35:36123 shell 'am start -n org.lineageos.aperture/.CameraLauncher'
```

Propiedades reales de esta unidad (corrigen el doc anterior):

```
persist.vendor.camera.mi.module.info = wide=aac_gc08a3_i;front=aac_gc05a2_ii;
persist.vendor.camera.wide            = aac_gc08a3_i
persist.vendor.camera.front           = aac_gc05a2_ii
```

La frontal **no es HI556**, es GC05A2. dmesg limpio, al abrir y al girar:

```
CAM_ACQUIRE_DEV Success, sensor_id:0x8a3,sensor_slave_addr:0x20   # trasera
CAM_START_DEV   Success, sensor_id:0x8a3,sensor_slave_addr:0x20
CAM_RELEASE_DEV Success, sensor_id:0x8a3,sensor_slave_addr:0x20
CAM_ACQUIRE_DEV Success, sensor_id:0x5a2,sensor_slave_addr:0x7e   # frontal
CAM_START_DEV   Success, sensor_id:0x5a2,sensor_slave_addr:0x7e
Probe success,slot:0,slave_addr:0x20,sensor_id:0x8a3
Probe success,slot:1,slave_addr:0x7e,sensor_id:0x5a2
```

Los `slave_addr` impresos por Qualcomm son direcciones de **8 bits**: el
código hace `cci_client->sid = i2c_info->slave_addr >> 1`
(`cam_sensor_update_i2c_info()`). El propio chromatix lo confirma: el EEPROM
tiene `slaveAddress = 0xa2` y en Linux responde en `0x51`. Por tanto las
direcciones de 7 bits son:

| Sensor | 8 bits (Android) | 7 bits (mainline `reg`) |
| --- | --- | --- |
| GC08A3 trasero | `0x20` | **`0x10`** |
| GC05A2 frontal | `0x7e` | **`0x3f`** |

El DTS mainline tenía `camera@31` (rear) y `camera@20` (front, además con
driver HI556). Es decir, **nunca se sondearon las direcciones correctas con
el driver correcto**. El log de arranque mainline lo corrobora:

```
gc08a3 0-0031: Error reading reg 0x03f0: -6
gc08a3 0-0031: failed to read chip id
hi556  1-0020: failed to find sensor: -5
```

El ID de chip coincide con los drivers mainline: `GC08A3_CHIP_ID = 0x08a3`,
`GC05A2_CHIP_ID = 0x05a2`, ambos en el registro `0x03f0`.

Otra diferencia real: el DTS ponía 24 MHz en MCLK0; el FDT de Android y el
chromatix (`powerSetting` → `19200000`) dicen **19,2 MHz** para ambos sensores.

## 2. Cableado (FDT de Android, `build/live-fdt.dtb`)

| | Trasera | Frontal |
| --- | --- | --- |
| CCI master | 0 (`i2c-bus@0`) | 1 (`i2c-bus@1`) |
| CSIPHY | 0 | 2 |
| MCLK | GPIO 20, 19,2 MHz | GPIO 21, 19,2 MHz |
| Reset | GPIO 18, activo bajo | GPIO 24, activo bajo |
| AVDD/VANA | PM6125 L21 | PM6125 L21 |
| DVDD/VDIG | PM6125 L1 | PM6125 L1 |
| DOVDD/VIO | PM6125 L13 | PM6125 L13 |
| VAF (actuator CN3927V) | PM6125 L19 | — |
| Data lanes | 4, 336 MHz | 2, 448 MHz |

Los phandles del FDT en vivo (`cam_vdig=0x1ab`, `cam_vio=0x1b2`,
`cam_vana=0x1b6`, `cam_clk=0x1dd`) resuelven a `pm6125_l1`, `pm6125_l13`,
`pm6125_l21` y `gcc_camss_top_gdsc`. Las tensiones y el orden de rails del
DTS actual ya son correctos; lo que faltaba era dirección, driver y reloj.

## 3. Cambio aplicado al DTS

En `build/kernel-dts/sm6225-xiaomi-xun.dts`:

* `rear_camera`: `camera@31` → `camera@10`, `reg = <0x10>`,
  `assigned-clock-rates = <19200000>`, y se añade `207000000` al menú de
  link-frequencies del endpoint.
* `front_camera`: `camera@20` → `camera@3f`, `reg = <0x3f>`,
  `compatible = "galaxycore,gc05a2"` (antes `hynix,hi556`), endpoint
  `gc05a2_ep`, link-frequencies `448000000 224000000` (antes `437000000`,
  valor del HI556).
* Comentario de cabecera actualizado.

Verificado con `cpp` + `dtc`: compila sin errores (solo los warnings
preexistentes de `simple_bus_reg`/`unique_unit_address`). Copiado también a
`build/src/linux-7.3.5/...` para el siguiente `build-xun.sh`.

## 4. strace de la pila Android

Trazas en `/home/deck/xun-codec-re/traces/camera/`
(`cam-provider.log`, `cam-server.log`, `logcat.txt`, `dmesg-cam.txt`):

* Proceso provider: `vendor.camera-provider-2-4-service_64`, PID 1268.
  `cameraserver`, PID 1734. App: `org.lineageos.aperture`, PID 6303.
* Nodos usados: `/dev/video0` (rear, 10 210 accesos) y `/dev/video1`
  (front, 26 237 accesos), ambos `char 81:x` (video4linux).
* ioctls dominantes sobre esos nodos:
  * `_IOC(_IOC_READ|_IOC_WRITE, 0x56, 0xc0, 0x18)` — 27 853 veces.
    `0x56='V'`, `0xc0 = BASE_VIDIOC_PRIVATE+0`: ioctl privado Qualcomm de
    configuración (paquetes CRMQ/CAM), no un ioctl V4L2 estándar.
  * `VIDIOC_DQEVENT` — 8 594 veces (eventos SOF).
* Librerías del sensor cargadas en el provider:
  `com.qti.sensor.m84_aac_gc08a3_i.so`,
  `com.qti.sensor.m84_aac_gc05a2_ii.so`, más módulos
  `com.qti.sensormodule.*.bin`, chromatix, EEPROM y actuator.
* `Skip Frame: req … not ready on link … dev: cam-sensor` es ruido normal del
  request-manager mientras se estabiliza el stream; no es un error de I2C.

Conclusión: el camino útil para Linux no es replicar esos ioctls privados,
sino dejar que CAMSS/mainline hable CCI y CSI directamente con el sensor.

## 5. REA: la librería del sensor no contiene el hardware

Analizado `com.qti.sensor.m84_aac_gc08a3_i.so`
(SHA-256 `d6daf5dd268f7d96a1610495becab4ae139ee587a654bf3641e59f44b5d00d69`).

Solo cuatro funciones propias: `CalculateExposure`, `FillExposureSettings`,
`GetSensorLibraryAPIs`, `FUN_001050e0`. `GetSensorLibraryAPIs` rellena una
tabla de cuatro entradas:

```
api[0x10] = &DAT_00107464
api[0x18] = CalculateExposure
api[0x20] = FillExposureSettings
api[0x04] = 1                       // versión
```

La librería de la frontal (`com.qti.sensor.m84_aac_gc05a2_ii.so`, SHA-256
`b60a715cdbe75933811e60d612a1bda496383a7e3adf0fc2cc0860997595b140`) es
estructuralmente idéntica: mismas cuatro funciones y la misma tabla de APIs.

No hay register maps, GPIOs, relojes ni direcciones I2C en los `.so`. Todo eso
vive en `com.qti.sensormodule.*.bin`. Por tanto REA no aporta más para el
bring-up una vez decodificado el chromatix; el trabajo está en el DTS y en el
driver mainline.

Datos decodificados con `go-chromatix2libcamera` (guardados en
`/home/deck/xun-codec-re/camera/sensorDriverData-*.json`):

| | GC08A3 | GC05A2 |
| --- | --- | --- |
| `slaveAddress` (8 bits) | `0x20` | `0x7e` |
| resolución | 3264×2448 | 2592×1944 |
| MCLK | 19 200 000 | 19 200 000 |
| EEPROM `slaveAddress` | `0xa2` | `0xa2` |
| actuator | CN3927V | — |

## 6. Reproducir los datos vendor

El vendor partition es `vendor_a` dentro de `super`. En Android:

```
L=$(losetup -f)
losetup -o $((11073536*512)) --sizelimit $((1009488*512)) $L \
	/dev/disk/by-partlabel/super
mount -t erofs -o ro $L /mnt/vendor
```

Decodificar el módulo:

```
go-chromatix2libcamera dump -name sensorDriverData \
	/mnt/vendor/lib64/camera/com.qti.sensormodule.m84_aac_gc08a3_i.bin
```

## 7. Siguiente paso

Hecho: `build/build-xun.sh` terminó correctamente tras corregir el guard del
initramfs (`build/build-xun.sh`, commit `1e013ad`). El DTB generado contiene
`camera@10` con `reg = <0x10>` y `camera@3f` con `reg = <0x3f>`, ambos a
19,2 MHz, y ya no aparece ningún nodo `hi556`/`camera@31`. Boot image:
`build/out/boot-xun.img` (68 MB). **No se ha flasheado nada**: la tablet está
en Android y el image debe escribirse desde el lado Linux con
`build/deploy-boot.sh`, que conserva el boot anterior en
`build/out/boot-xun.prev.img`.

1. El boot image **ya fue desplegado desde Android** (hecho el 2026-11-29):
   slot activo `_a`, así que se escribió el inactivo `boot_b` sin tocar
   `boot_a`. En Android el enlace no es `/dev/disk/by-partlabel/` sino
   `/dev/block/by-name/boot_b` → `mmcblk0p86` (128 MB):

```
adb -s 192.168.0.35:36123 push build/out/boot-xun.img /data/local/tmp/
adb -s 192.168.0.35:36123 shell 'su -c "dd if=/data/local/tmp/boot-xun.img \
    of=/dev/block/by-name/boot_b bs=1M; sync"'
```

   Respaldo del boot_b anterior: `build/out/boot-xun.prev.img` (128 MB).
   Verificación: md5 del image `668158443d431305a075c1af70516e90`; la
   partición coincide en los 67 MB completos y en la cola de 364 544 bytes.
   Queda arrancar Linux desde el menú del initramfs; si se prefiere el
   método clásico, `deploy-boot.sh` sigue disponible desde el lado Linux.
2. Verificar en el primer arranque:

```
dmesg | grep -iE 'gc08a3|gc05a2|cci|camss'
media-ctl -p -d /dev/media0
v4l2-ctl -d /dev/video0 --list-formats-ext   # o el nodo que corresponda
```

Esperado: `gc08a3 0-0010` y `gc05a2 1-003f` hacen probe y crean subdevs.
Si falla con `-ETIMEDOUT`, el siguiente sospechoso es el gate de MCLK/CAMSS
(no el address). Si hace probe pero no hay stream, comparar los registros de
`regSetting` del chromatix con las tablas `mode_*` de los drivers mainline.

Plan de reserva si el camino nativo no prospera: el bridge de Rungic
(`docs/CAMERAS-SOURCES.md`, doc 33), APK Camera2 + socket Unix + PipeWire,
sin depender de que los sensores probeen en Linux.
