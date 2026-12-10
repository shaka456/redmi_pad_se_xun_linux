# Switch My Slot — variante xun (slot B)

Proyecto: https://github.com/likeadragonmaid/Switch-My-Slot-Android

## Hallazgo importante

La app original usa el binario AOSP `bootctl`:

```
bootctl set-active-boot-slot <slot>
```

En este tablet **no funciona**:

```
Error getting bootctrl v1.0 module.
```

El motivo es que xun expone el HAL de arranque como **AIDL**:

```
service list → android.hardware.boot.IBootControl/default
            → [android.hardware.boot.IBootControl]
```

y el `bootctl` de KernelSU (`/data/adb/ksu/bin/bootctl`) es cliente **HIDL**
(`android.hardware.boot@1.0::IBootControl`), que no existe aquí.

## Llamada AIDL verificada

Mediante root (`su -c` por ADB en `192.168.0.4:36545`) se probaron las
transacciones de lectura del HAL:

| código | método | resultado |
|---|---|---|
| 1 | `getActiveBootSlot()` | `0` (A) |
| 2 | `getCurrentSlot()` | `0` (A) |
| 3 | `getNumberSlots()` | `2` |
| 5 | `getSuffix(int)` | `_a` / `_b` |
| 6 | `isSlotBootable(int)` | `true` |
| **9** | **`setActiveBootSlot(int)`** | confirmado con slot inválido → excepción, sin cambio |

Comando que usa la app modificada:

```sh
service call android.hardware.boot.IBootControl/default 9 i32 1
```

(`1` = slot B / Linux). Se ejecuta en shell root y solo se reinicia si la
llamada no devuelve `Operation failed`.

## Cambios en la app

- `MainActivity`:
  - ya no comprueba ni invoca `bootctl`;
  - al **iniciar la app** muestra automáticamente un `AlertDialog` Sí/No;
  - si acepta, ejecuta la transacción AIDL 9 con slot 1 y luego
    `svc power reboot || reboot`;
  - si la llamada falla, muestra el error y **no reinicia**;
  - el botón del layout sigue llamando a `switchSlot()` manualmente.
- `strings.xml` (en y es): texto del diálogo adaptado a "slot B (Linux)".
- Build modernizado para AGP 8.13.2 / Gradle 8.13 / JDK 17 / compileSdk 36 y
  `android:exported="true"` (necesario desde targetSdk 31).

## Estado

- APK generado: `switch-my-slot-xun-debug.apk` (4,2 MB), `applicationId`
  `org.shou.switchmyslot`.
- `xun-slot-b.patch`: diff contra el repo clonado.
- **Instalado por ADB** (`adb install -r`, `Success`, `versionName=0.8-xun`) y
  **probado por el usuario**: al abrirlo, aceptó el diálogo y el tablet reinició
  en Linux. Verificado en Linux: kernel `7.3.5-xun`, `qbootctl-fixed -a` →
  `Active slot: _b`. Ciclo B → A → B completo y funcional en ambos lados.
