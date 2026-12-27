# Estado de la suspensión — recordatorio (2026-12-05)

> **Estado actual (2026-12-27):** resuelto con el proxy de suspensión
> documentado en [`docs/SUSPEND-PROXY.md`](SUSPEND-PROXY.md). Este archivo se
> conserva como registro del diagnóstico del kernel (xHCI `-110`, fuel gauge,
> ADSP). Investigación completa en `/home/deck/xun-modern-suspend/INFORME.md`
> (sección 12) con dmesg crudos en `06-linux-resume/`.

## Contexto

El tablet está en **slot B, Arch Linux ARM**, kernel `7.3.5-xun #56`, con el
fix del fuel gauge compilado y flasheado a `boot_b`. Estado sano al escribir
esto: ADSP `running`, tarjeta `SM6225-Xun` presente, `suspend_stats` a cero.

## Lo que YA está resuelto

1. **Entry s2idle**: `mem_sleep=[s2idle] deep`, `PM: suspend entry (s2idle)`.
   El kernel Android usa el mismo esquema (escribe `"mem"` tras verificar
   `wakeup_count`).
2. **Fuel gauge / I2C**: `sh366101_work` pollaba cada 10 s durante suspend
   (`Transfer while suspended`, `geni_i2c Timeout cancel_m_cmd`).
   Parche en `build/kernel-battery/sh366101.c`: cancelar en `suspend`,
   reagendar en `resume`, flag `fg->suspended`.
   Commit `c813e96`, imagen md5 `4bc364ec6e554aeaada604485900aeae`.
   Verificado: 0 mensajes de transferencia durante suspend.
3. **Firmware ADSP en resume**: remoteproc intentaba cargar
   `qcom/sm6225/xiaomi/xun/adsp.mdt` y no estaba en el rootfs (solo en
   initramfs) → `sensor_process` crash + `request_firmware failed: -2`.
   Copiado `build/firmware/qcom/` y `focaltech_ts_fw_*.bin` a
   `/lib/firmware/` del rootfs. Ya no falla el load.

## Lo que SIGUE ABIERTO

1. **`xhci-hcd.1.auto` resume `-110`**:
   - `xHC error in resume, USBSTS 0x401, Reinit`, luego
     `PM: failed to resume async: error -110`.
   - `last_failed_dev=xhci-hcd.1.auto`, `last_failed_step=resume`.
   - Retardo de 23–135 s en el resume.
   - Hipótesis: `dwc3-qcom-legacy` re-enciende sus clocks en `.resume`,
     demasiado tarde para el xhci hijo (lee registros con clocks apagados).
   - Vía correcta: parchear `dwc3-qcom-legacy.c` (clocks en `resume_noirq`).
   - **NO repetir**: desvincular xhci con un hook de
     `/usr/lib/systemd/system-sleep/` — colgó el resume y requirió
     reinicio forzado. El hook ya fue eliminado.
2. **Periféricos dormidos tras resume**:
   - `4a84000.i2c`, `4a88000.i2c`, `4a80000.spi` quedan en
     `runtime_status=suspended` → touch muerto.
   - Coincide con el síntoma: "despierta y todo el hardware está dormido
     excepto el sistema y la pantalla".
3. **VA-API / Venus**: Chrome reporta `vaInitialize failed: unknown libva
   error` → render por software. Pendiente instalar driver (no relacionado
   con suspend, pero afecta rendimiento).

## Trampas de la prueba

- El RTC PM8XXX marca 1970 (`since_epoch≈145593`) mientras el sistema marca
  2026. **Nunca** escribir `date +%s` a `wakealarm`: la alarma queda ~56 años
  en el futuro y el tablet parece colgado (solo está dormido). Usar
  `rtcwake -m no -s N`.
- `systemctl suspend` es asíncrono: el SSH devuelve antes de que ocurra el
  suspend real. Sondear con ping/ssh hasta que vuelva.
- Cada resume fallado deja el ADSP en `offline`; recuperar con reboot.

## Comandos útiles

```sh
cat /sys/power/mem_sleep
for f in /sys/power/suspend_stats/*; do echo "$(basename $f)=$(cat $f)"; done
dmesg | grep -iE 'suspend entry|suspend exit|xHC error|failed to resume|Transfer while suspended'
for d in /sys/class/remoteproc/remoteproc*; do echo "$(cat $d/name)=$(cat $d/state)"; done
```

## Próximo paso (cuando se retome)

Escribir el parche de `dwc3-qcom-legacy.c` para el orden de clocks en resume,
recompilar `./build-xun.sh`, flashear `boot_b` con backup y hacer **una sola**
prueba controlada con `rtcwake -m no -s 25 && systemctl suspend`.
