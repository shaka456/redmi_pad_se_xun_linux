# bootctl de Android (KernelSU)

Copiado de `/data/adb/ksu/bin/bootctl` en la partición `userdata` (p91),
el 2026-12-06. Es el binario que usa Android para cambiar de slot y **sí
funciona** en este tablet.

- md5: `1973d5f9388421c25fa6b05f6b42b212`
- ELF aarch64, PIE, dinámico con `/system/bin/linker64` (bionic), Android 31,
  stripped, 154.248 bytes. No se puede ejecutar desde Linux: necesita el
  linker de Android y el servicio HIDL.

## Por qué funciona

No abre ningún `/dev/block`/`/dev/disk` ni escribe el GPT: sus únicas
llamadas relevantes son al HAL HIDL `android.hardware.boot@1.0/1.1/1.2::IBootControl`
(`android.hardware.boot.IBootControl/default`, proveído por
`hal_bootctl_default`, según los logs de KernelSU). El HAL del vendor es el
que aplica el cambio de slot usando el mecanismo correcto del dispositivo
(metadatos en `misc`/bootctrl), que ABL lee al arrancar.

`qbootctl` es un port de ese mismo HAL que reimplementa la escritura en
userspace tocando directamente los headers y las entradas del GPT, y en
`main`/0.2.2 asigna el GUID real siempre a A y el placeholder siempre a B.
Por eso `qbootctl -s b` deja B activo con GUID placeholder y el bootloader
cae en fastboot eterno.

## Uso (desde Android con root/KSU)

```sh
adb shell su -c '/data/adb/ksu/bin/bootctl get-current-slot'
adb shell su -c '/data/adb/ksu/bin/bootctl set-active-boot-slot 0'   # A = Android
adb shell su -c '/data/adb/ksu/bin/bootctl set-active-boot-slot 1'   # B = Linux
```

Comandos disponibles: `get-number-slots`, `get-current-slot`,
`mark-boot-successful`, `get-active-boot-slot`, `set-active-boot-slot SLOT`,
`set-slot-as-unbootable SLOT`, `is-slot-bootable SLOT`,
`is-slot-marked-successful SLOT`, `get-suffix SLOT`.

Alternativa equivalente y segura desde el host: `fastboot set_active a|b`.
