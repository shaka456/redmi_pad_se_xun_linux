# Rotación automática en xun: de Plasma Mobile a Plasma Desktop

Fecha: 2026-11-25. Rama: `xun-bringup-fixes`. Estado: **resuelto y verificado**.

Este documento reconstruye por qué el interruptor de "Rotación automática" de KDE
desapareció al sustituir Plasma Mobile por Plasma Desktop, cuál era la causa real
(y no las hipótesis que se barajaron), y la corrección definitiva: **una sola regla
udev**.

## 1. Retrospectiva: qué pasó

La tablet arrancaba Plasma Mobile con rotación automática funcionando
(`HasAccelerometer=true`, `AccelerometerOrientation` cambiando). Tras desinstalar
Plasma Mobile e instalar Plasma Desktop, el interruptor desapareció de
**Ajustes → Pantalla** y `kscreen-doctor` reportaba `Auto Rotate Policy: incapable`.

Durante la investigación se probaron, y se descartaron, varias hipótesis:

| Hipótesis | Resultado |
|---|---|
| Los plugins `librotationplugin.so` / `libscreenrotationplugin.so` de Plasma Mobile hacían la rotación | **Falso**: al extraerlos, no devolvieron la rotación; solo fuerzaon las apps a pantalla completa (script `convergentwindows` de KWin), efecto no deseado que se revirtió. |
| Había un dispositivo iio en `/sys/bus/iio/devices` que se perdió | **Falso**: siempre estuvo vacío. El acelerómetro no es un driver IIO del AP. |
| El daemon `hexagonrpcd` necesitaba otra línea de ejecución | **Falso**: ya tenía `-s -R /usr/share/qcom/sm6225/xiaomi/xun`. |
| El árbol de sensores estaba incompleto o con permisos malos | **Falso**: 315 archivos, idénticos a los del rootfs Alpine de referencia (md5 de `sns_rotv.json` coincidente), dueño `fastrpc:fastrpc`, usuario `fastrpc` uid 111/gid 119, `sns_reg_version=1`. |
| Faltaba la regla de mount matrix | **Falso**: `99-xun-touch.rules` contiene `1.0257 0 -0.0257 0 1 0` (para el panel, no para el sensor). |
| Un script userspace leyendo `ssccli` y rotando vía D-Bus | **Descartado**: era un parche sintomático, no la causa. Se eliminó por completo. |

**Error propio a registrar**: se intentó reiniciar el ADSP en caliente
(`echo stop/start > /sys/class/remoteproc/remoteproc1/state`) para "recargar" el
sensor. El DSP entró en `crashed` con `Servreg ack timedout:msm/adsp/audio_pd` y
entró en bucle; no respondió a `stop`/`start` posteriores. Se recuperó con un
reinicio forzado por SysRq (`echo b > /proc/sysrq-trigger`), previo aviso al
usuario. **No volver a hacer esto**: la documentación ya advertía que reiniciar el
ADSP con el DSP crashed solo genera un bucle (`docs/NURA.md:118-119`).

## 2. Cadena real de hardware/software

La ruta del sensor de orientación en xun **no** pasa por un driver IIO del
aplicador (AP):

```
MiraMEMS mir3da (acelerómetro, bus del DSP)
  → ADSP / SSC (SLPI)            [remoteproc1, firmware adsp.mdt/.bXX]
  → hexagonrpcd -s -R /usr/share/qcom/sm6225/xiaomi/xun
        sirve el registry de sensores al DSP por fastrpc
  → QRTR (PF_QIPCRTR, nodo 5, servicio SSC 769)
  → /dev/fastrpc-adsp            [misc]
  → etiqueta udev IIO_SENSOR_PROXY_TYPE
  → iio-sensor-proxy (D-Bus net.hadess.SensorProxy)
  → KWin lee HasAccelerometer / AccelerometerOrientation
  → toggle "Rotación automática" en Ajustes → Pantalla (KCM Screen)
```

`docs/HARDWARE.md:171` lo resume: el acelerómetro está en el ADSP SSC, no en I²C
del AP, y no hay driver IIO en el AP. `docs/NURA.md:94-130` documenta los
requisitos del stack (`hexagonrpcd` con `-R`, usuario `fastrpc`, 213 archivos de
registry, reinicio limpio).

## 3. Qué espera encontrar KDE exactamente

KWin no mira el kernel directamente. Necesita que `iio-sensor-proxy` publique en
el **bus de sistema**:

```
destino:  net.hadess.SensorProxy
objeto:   /net/hadess/SensorProxy
interfaz: net.hadess.SensorProxy
propiedades:
  b HasAccelerometer          → debe ser true
  s AccelerometerOrientation  → "undefined" | "normal" | "left-up" |
                                 "right-up" | "bottom-up"
métodos: ClaimAccelerometer() / ReleaseAccelerometer()
```

`HasAccelerometer=true` es lo que habilita el interruptor; `AccelerometerOrientation`
es lo que KWin usa para girar. Si `HasAccelerometer=false`, KWin marca la salida
como `Auto Rotate Policy: incapable` y el toggle ni aparece.

`iio-sensor-proxy` decide qué sensores sondear leyendo la variable de entorno udev
`IIO_SENSOR_PROXY_TYPE` del dispositivo `/dev/fastrpc-adsp`. Esa variable la
asigna `/usr/lib/udev/rules.d/80-iio-sensor-proxy.rules:24`:

```udev
SUBSYSTEM=="misc", KERNEL=="fastrpc-adsp*", ENV{IIO_SENSOR_PROXY_TYPE}+="ssc-light ssc-compass"
```

## 4. Causa raíz

**A la regla udev stock le falta `ssc-accel`.** Por eso:

- `udevadm info /sys/devices/virtual/misc/fastrpc-adsp` mostraba
  `IIO_SENSOR_PROXY_TYPE=ssc-light ssc-compass`.
- `iio-sensor-proxy` solo descubría `ambient_light` y buscaba `rotv`
  ("No 'rotv' sensor available"), nunca sondeaba el acelerómetro.
- `HasAccelerometer=false` → KWin sin toggle.

El acelerómetro físico y el DSP funcionaban todo el tiempo: `ssccli --sensor
accelerometer` devolvía lecturas reales (X/Y/Z ~ m/s²). El症状 era puramente de
enumeration/userspace, no de hardware ni de kernel.

Nota: con el boot de Plasma Mobile, el journal de `iio-sensor-proxy` mostraba dos
veces `Mount matrix provided by firmware is all 0, falling back to identity
matrix!` — ese mensaje aparece ahora igual tras la corrección, confirmando que el
sensor volvió a enumerarse.

## 5. La corrección

Un único archivo nuevo en el rootfs persistente (`/etc`, en `mmcblk1p91`):

**`/etc/udev/rules.d/80-xun-iio-sensor-accel.rules`**

```udev
# xun: the ADSP SSC exposes the accelerometer (mir3da). The stock
# iio-sensor-proxy rule only tags fastrpc-adsp as light+compass, so the
# accelerometer is never probed and KDE gets HasAccelerometer=false.
SUBSYSTEM=="misc", KERNEL=="fastrpc-adsp*", ENV{IIO_SENSOR_PROXY_TYPE}+=" ssc-accel"
```

Aplicación (sin tocar el kernel ni el DSP):

```sh
sudo udevadm control --reload-rules
sudo udevadm trigger --subsystem-match=misc --action=add
sudo systemctl restart iio-sensor-proxy
```

Tras esto, hace falta una **sesión nueva** (login o reboot) para que KWin arranque
con el sensor ya disponible y muestre el toggle. Reiniciar solo KWin mientras la
sesión está activa puede devolver el sistema al greeter; no es necesario.

## 6. Verificación

Antes → después:

| Comando | Antes | Después |
|---|---|---|
| `udevadm info /sys/devices/virtual/misc/fastrpc-adsp \| grep IIO_SENSOR_PROXY_TYPE` | `ssc-light ssc-compass` | `ssc-light ssc-compass  ssc-accel` |
| `gdbus call ... Properties.Get ... HasAccelerometer` | `(<false>,)` | `(<true>,)` |
| `gdbus call ... Properties.Get ... AccelerometerOrientation` (tras `ClaimAccelerometer`) | `'undefined'` | `'left-up'` |
| `kscreen-doctor -o` | `Auto Rotate Policy: incapable` | toggle disponible en Ajustes (confirmado por el usuario) |

Comando de verificación rápida (bus de sistema):

```sh
gdbus call --system --dest net.hadess.SensorProxy \
  --object-path /net/hadess/SensorProxy \
  --method org.freedesktop.DBus.Properties.Get \
  net.hadess.SensorProxy HasAccelerometer
```

## 7. Persistencia (revisada sin reiniciar)

Verificado el 2026-11-25 **sin efectuar reboot**:

- `/etc/udev/rules.d/80-xun-iio-sensor-accel.rules` existe, `root:root` `0644`, 292
  bytes.
- `/etc` está montado desde `/dev/mmcblk1p91` (rootfs Nura): la regla sobrevive a
  cualquier reinicio.
- `udevadm info` confirma que la propiedad `ssc-accel` ya está aplicada al
  dispositivo.
- `iio-sensor-proxy`, `hexagonrpcd-adsp-sensorspd` y
  `hexagonrpcd-adsp-rootpd` están `enabled` (se arrancan solos).
- No quedan restos del daemon de rotación casero:
  `/usr/local/bin/xun-autorotate.py`, `/etc/xun-autorotate.conf` y el servicio de
  usuario están ausentes.
- No quedan plugins de Plasma Mobile reintroducidos (`librotationplugin.so`,
  `convergentwindows`).
- `sshd`, `NetworkManager` y `wpa_supplicant` activos; `wlan0` con
  `192.168.0.12/24`.

**Conclusión**: el cambio es userspace y persistente. No depende de `/tmp`, de un
proceso en memoria ni de ningún servicio manual.

## 8. Lecciones

1. Antes de escribir código, comprobar qué interfaz espera el consumidor (KWin →
   D-Bus de `iio-sensor-proxy`), no qué parece que debería hacer el hardware.
2. Los cambios de sesión gráfica pueden eliminar reglas/configs de arranque; al
   sustituir un UI Complete conviene comparar servicios y reglas udev, no solo
   paquetes.
3. `iio-sensor-proxy` con SSC se enumera por etiquetas udev en `/dev/fastrpc-*`,
   no por `/sys/bus/iio/devices`.
4. **Nunca reiniciar el ADSP en caliente**; si está `crashed`, solo un arranque
   limpio lo recupera (y avisar al usuario antes de forzar reboot).
5. No "maquillar" el síntoma con un daemon paralelo cuando la causa es una
   etiqueta udev faltante.

## 9. Referencias

- `docs/NURA.md:94-130` — stack de sensores, flag `-R`, usuario `fastrpc`,
  mount matrix.
- `docs/HARDWARE.md:163-171` — acelerómetro MiraMEMS mir3da en ADSP SSC.
- `docs/SENSORS-ROTATION.md` — este documento.
- `/usr/lib/udev/rules.d/80-iio-sensor-proxy.rules:24` — regla stock incompleta.
- `/etc/udev/rules.d/80-xun-iio-sensor-accel.rules` — corrección.
