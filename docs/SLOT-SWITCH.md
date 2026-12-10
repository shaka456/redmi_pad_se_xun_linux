# Cambio de slot y arranque en xun

Estado (2026-12-10): Android en slot **A**, Linux en slot **B**. `boot_a` nunca se
modificó. El ciclo completo **B → A → B** está verificado: el lanzador **Cambiar a
Android** (diálogo Qt) reinició en Android y la app **Switch My Slot** (diálogo
Sí/No) reinició en Linux. Ambos lados quedaron funcionales.

## 1. Numeración del almacenamiento en el initramfs

`mmcblk0`/`mmcblk1` se intercambian entre arranques según qué controlador sondee
primero. El initramfs ya no confía en el número:

- `build/patches/initramfs-xun-p3.patch` añade `mmc_by_type()`, que lee
  `/sys/class/block/mmcblk*/device/type`:
  - `MMC` → eMMC (`EMMC_DEV`)
  - `SD` → microSD (`SD_DEV`)
- `boot_menu()`, `find_root()` y las rutas de recovery/fallback usan esos
  dispositivos en lugar de `/dev/mmcblk*p*` o `/dev/mmcblk0`.
- El log de SD usa el host real derivado del sysfs (`mmc1`) en vez de `mmc0`.
- Boot image reconstruida: `build/out/boot-xun.img`, md5
  `1ec0a594357d25ea3156f1c71ca88a03` (70.619.136 bytes), flasheada en `boot_b`.
  Se verificó que el initramfs contenido lleva `mmc_by_type`.

Nota: en las pruebas del usuario el eMMC apareció siempre como `mmcblk0`, pero el
código ya no depende de eso.

## 2. qbootctl corregido

`build/qbootctl/` guarda `xun-slot-a-only.patch` y el binario `qbootctl-fixed`
(md5 `10bbab68739c6d08550f5eb0723f8f2d`). Compilado desde
`linux-msm/qbootctl` HEAD `39a6e6d` con `aarch64-linux-gnu-gcc`.

### Bug original

`boot_ctrl_set_active_slot_for_partitions()` escribía siempre:

```c
UPDATE_SLOT(pentryA, active_guid,   a_state);
UPDATE_SLOT(pentryB, inactive_guid, b_state);
```

ABL localiza las particiones por GUID de tipo, no por el flag. Como
`active_guid` se copiaba del slot ya activo y `inactive_guid` del otro,
`qbootctl -s b` dejaba B marcado activo con el GUID placeholder
`77036CD4-03D5-42BB-8ED1-37E5A88BAA34` → ABL no encontraba `boot_b`/`abl_b`
→ fastboot eterno. No escribía más regiones de las debidas (solo los 4 bloques
del GPT), escribía valores equivocados dentro de ellas.

### Corrección

```c
const char *guidA = slot == 0 ? active_guid : inactive_guid;
const char *guidB = slot == 1 ? active_guid : inactive_guid;
```

El slot solicitado recibe el GUID real y el otro el placeholder, igual que
`fastboot set_active`. Además se aborta si A y B están activos a la vez.

Se añadió un guard: desde Linux solo se permite `-s a` (volver a Android);
`-s b` se rechaza antes de escribir:

```
Only slot A is allowed from Linux
```

Instalado en el tablet como `/usr/local/bin/qbootctl-fixed`. Verificado en modo
solo lectura: `SLOT _a Active: 0`, `SLOT _b Active: 1`.

## 3. Lanzador "Cambiar a Android"

| Archivo | Función |
|---|---|
| `/usr/share/applications/xun-switch-android.desktop` | entrada del menú |
| `/usr/local/bin/xun-cambiar-android` | fija `XDG_RUNTIME_DIR`/`QT_QPA_PLATFORM=wayland` y lanza el diálogo |
| `/usr/local/bin/xun-android-dialog.py` | diálogo **PyQt5** Sí/No; muestra el error real si falla |
| `/usr/local/sbin/xun-switch-android` | root-only: `qbootctl-fixed -s a`, sleep, `systemctl reboot` |
| `/etc/sudoers` | `gustavo ALL=(root) NOPASSWD: /usr/local/sbin/xun-switch-android` |
| `/etc/sudoers.d/xun-slot` | regla equivalente (incluida antes que la regla ALL) |

La regla NOPASSWD tuvo que añadirse **al final de `/etc/sudoers`**: `@includedir`
está antes de `gustavo ALL=(ALL:ALL) ALL`, y sudoers aplica la última regla que
coincide. Sin eso el diálogo devolvía código 1 con `a password is required`.

El guiño de root es **solo** para ese script; el resto de comandos siguen
pidiendo contraseña. El script es `root:root 0750`.

## 3b. App "Switch My Slot" en Android (volver a Linux)

Proyecto: https://github.com/likeadragonmaid/Switch-My-Slot-Android
Variante modificada: `build/switch-my-slot-xun/` (APK, parche y README).

La app original usa el binario AOSP `bootctl`, que **no funciona** en xun:

```
Error getting bootctrl v1.0 module.
```

Motivo: `/data/adb/ksu/bin/bootctl` es cliente **HIDL**
(`android.hardware.boot@1.0::IBootControl`), pero xun expone el HAL por **AIDL**:

```
android.hardware.boot.IBootControl/default
```

Transacciones AIDL verificadas por ADB con root (`su -c`):

| código | método | resultado |
|---|---|---|
| 1 | `getActiveBootSlot()` | `0` (A) |
| 2 | `getCurrentSlot()` | `0` (A) |
| 3 | `getNumberSlots()` | `2` |
| 5 | `getSuffix(int)` | `_a` / `_b` |
| 6 | `isSlotBootable(int)` | `true` |
| **9** | **`setActiveBootSlot(int)`** | confirmado con slot inválido → excepción, sin cambio |

La app modificada ya no comprueba ni invoca `bootctl`. Al **abrirla** muestra un
diálogo Sí/No; si se acepta ejecuta, en shell root:

```sh
service call android.hardware.boot.IBootControl/default 9 i32 1
```

y reinicia solo si la llamada no devuelve `Operation failed`. `1` = slot B
(Linux). No toca el GPT ni los GUID: usa el mecanismo del propio Android.

- Instalada por ADB en `192.168.0.4:36545`: `Success`, `versionName=0.8-xun`.
- Probada por el usuario: aceptó el diálogo y el tablet arrancó en Linux.
- Verificado en Linux: kernel `7.3.5-xun`, `qbootctl-fixed -a` → `Active slot: _b`.

El build se modernizó a AGP 8.13.2 / Gradle 8.13 / JDK 17 / compileSdk 36 y
`android:exported="true"` (obligatorio desde targetSdk 31).

## 4. Suspensión y rotación (fixes relacionados)

- `/usr/lib/systemd/system-sleep/xun-sensors.sh` para `hexagonrpcd-adsp-sensorspd`
  e `iio-sensor-proxy` antes de suspend y los reinicia después; evita el crash
  del ADSP `err_qdi.c:1045 ... sensor_process: frpc_dsp` al resumir.
- El mismo hook llama a `ClaimAccelerometer`: sin cliente, `iio-sensor-proxy`
  deja `AccelerometerOrientation=undefined` aunque `HasAccelerometer=true`.
- `build/kernel-touch/ft8203-spi.c` añade `ft8203_unmask_wake()` y lo llama desde
  `resume/thaw/restore` y `panel_enabled()`; evita que el touch quede enmascarado
  si un suspend se aborta.
- Firmware del ADSP/topología instalado en `/lib/firmware/qcom/...` (antes faltaba
  y la recuperación del ADSP fallaba con `-2`).
- Ajustes de PowerDevil del usuario restaurados: power = Sleep, idle 900/900/600.

## 5. Backups

- `build/gpt-backups/`: headers/arrays del GPT en estado bueno, `gpt_both0.bin`
  y volcados de `misc`.
- `build/gpt-backups/SD-MANIFEST.txt`: copia de todas las particiones de `boot_b`
  en la partición Ventoy (`xun-partitions/`), salvo `userdata`.
- `build/p91-repair/`: volcados y notas de la reparación f2fs de p91.

## 6. Comandos

```sh
# desde Linux, volver a Android
sudo /usr/local/bin/qbootctl-fixed -s a        # o el lanzador del menú
sudo /usr/local/bin/qbootctl-fixed             # dump (solo lectura)
sudo /usr/local/bin/qbootctl-fixed -a          # slot activo
```

Para volver a Linux desde Android, usar la app **Switch My Slot** (diálogo Sí/No,
transacción AIDL 9 con slot 1; instalada y probada) o `fastboot set_active b`
desde el host. El `bootctl` de KernelSU **no sirve** aquí: es cliente HIDL y el
tablet expone el HAL por AIDL (`Error getting bootctrl v1.0 module.`). **No** usar
`qbootctl -s b`.
