# Suspensión moderna (s2idle) en xun

> **Estado actual (2026-12-27):** el rootfs EndeavourOS/Plasma ya no usa
> `mem`/s2idle del kernel. La solución final es un proxy de `systemd-suspend.service`
> descrito en [`docs/SUSPEND-PROXY.md`](SUSPEND-PROXY.md). Este documento se
> conserva como historial del port s2idle.

Fecha: 2026-11-29. Dispositivo en Android: `192.168.0.35:36123`.

## 1. Evidencia

Android (kernel GKI con WALT) trae modern standby por defecto:

```
/sys/power/state     = freeze mem disk
/sys/power/mem_sleep = [s2idle] deep
```

`dumpsys power` muestra `mUseAutoSuspend=true`; el HAL no necesita elegir,
el kernel ya tiene `s2idle` como estado `mem` por defecto. No forcé una
suspensión real porque el RTC de esta unidad no despierta de forma fiable
(`docs/SESSION.md`: 1 acierto de varios intentos) y no hay nadie junto al
tablet para pulsar el botón de encendido.

En el kernel mainline 7.3.5-xun la situación es distinta:

```
CONFIG_SUSPEND=y
CONFIG_HIBERNATION=y
CONFIG_PM_SLEEP_SMP=y
CONFIG_QCOM_SCM=y
CONFIG_QCOM_RPMH=y
cmdline = ""            (build-xun.sh usaba --cmdline "")
```

`kernel/power/suspend.c`:

```c
suspend_state_t mem_sleep_default = PM_SUSPEND_MAX;   /* sin param */
...
if (mem_sleep_default >= PM_SUSPEND_MEM)
        mem_sleep_current = PM_SUSPEND_MEM;           /* deep */
```

Es decir, **sin `mem_sleep_default=` el kernel elige `deep`**, aunque
`s2idle` esté disponible (`freeze` sigue presente en `/sys/power/state`).
Eso explica exactamente lo observado: "solo hay profunda; la moderna está
disponible pero no se activa y cae en profunda".

## 2. Port aplicado

* `build/build-xun.sh`: el boot image lleva ahora
  `--cmdline "mem_sleep_default=s2idle"`. Como `suspend_set_ops()` solo
  respeta el parámetro si `PM_SUSPEND_MEM` es válido, el resultado esperado
  es `/sys/power/mem_sleep = [s2idle] deep` al arrancar.
* Rootfs EndeavourOS (p91, desplegado desde Android):
  `/etc/systemd/sleep.conf.d/99-xun-sleep.conf`:

  ```
  [Sleep]
  AllowSuspend=yes
  SuspendState=mem
  MemorySleepMode=s2idle
  ```

  `SuspendState=mem` evita que systemd escoja `freeze` (que no es modern
  standby) y `MemorySleepMode=s2idle` fuerza el modo aunque otro cambio de
  config intentara volver a `deep`.

No se toca `logind.conf`: el botón de encendido ya está configurado para
`suspend` y el auto-suspend sigue gobernado por el perfil de Plasma.

## 3. Antecedentes y cautelas

* `docs/NURA.md`: en ese rootfs s2idle estaba activo pero el resume fallaba
  (`geni_i2c -13`, `xhci ... error in resume -110`, kwin se quedaba en tty).
  Conviene verificar el resume completo en esta imagen antes de dejar el
  auto-suspend activo en batería.
* `docs/SESSION.md`: en Alpine se usaba PSCI deep suspend con el botón de
  encendido como fuente fiable; el RTC no lo era.
* Si el resume vuelve a fallar, la salida rápida es mantener
  `MemorySleepMode=s2idle` pero subir `SuspendState=freeze` temporalmente,
  o desactivar el auto-suspend y apagar solo la pantalla (patrón de Nura).
  El cambio de cmdline se revierte quitando `mem_sleep_default=s2idle` y
  reempaquetando el boot image.

## 4. Estado del despliegue

Boot image reempaquetado con el cmdline nuevo: MD5
`e0d0b3dec8a937f07caabd56cba48552`, `strings` confirma
`mem_sleep_default=s2idle` en la cabecera. Escrito en `boot_b` desde Android
(`/dev/block/by-name/boot_b`, slot activo `_a`, Android intacto) y verificado
por MD5 del bloque de 67 MB y de la cola. Respaldo del boot anterior (el de
brillo): `build/out/boot-xun.prev-s2idle.img`.

Falta comprobar:
`cat /sys/power/mem_sleep`, `loginctl suspend`, despertar con el botón y
revisar `dmesg`/`journalctl` y la sesión gráfica tras el resume.
