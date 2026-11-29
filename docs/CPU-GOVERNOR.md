# Gobernador de CPU y afinidad en xun

Fecha: 2026-11-29. Dispositivo en Android: `192.168.0.35:36123`.

## 1. Topología real

`/proc/cpuinfo` y `/sys/devices/system/cpu/cpu*/cpufreq` en Android:

| CPUs | Núcleo | `CPU part` | capacity (mainline DTS) | max |
| --- | --- | --- | --- | --- |
| 0-3 | Cortex-A53 (eficiencia) | `0x801` | `1024` | 1 900 800 kHz |
| 4-7 | Cortex-A73 (potencia) | `0xd09` | `1638` | 2 400 000 kHz |

Los núcleos de eficiencia son **los primeros** (cpu0-3), como decía el
usuario. El DTS mainline `sm6225.dtsi` ya trae `capacity-dmips-mhz`
(1024 / 1638) y `dynamic-power-coefficient` (100 / 282), y el kernel tiene
`CONFIG_ENERGY_MODEL=y` + `CONFIG_CPU_FREQ_GOV_SCHEDUTIL=y`, así que EAS sabe
qué cluster es caro. `CONFIG_UCLAMP_TASK` **no** está activado.

## 2. Qué hace Android (medido)

Android usa el gobernador `walt` y cpusets:

```
foreground          cpus=0-2,4-7      (excluye cpu3)
foreground_window   cpus=0-7
background          cpus=0-2
system-background   cpus=0-3
top-app             cpus=0-7          (<-- todas las apps en primer plano)
camera-daemon       cpus=0-7
```

Método: lancé apps con `am start` y muestreé
`/proc/<pid>/task/<tid>/stat` (campo `utime+stime` y última CPU) cada 0,5 s
durante 5-8 s, agregando ticks por CPU. `tinymix`/`strace` no aplican aquí.

| App | Reparto observado (ticks de sus hilos) |
| --- | --- |
| Chrome (primer plano) | c0 28 %, c7 21 %, c4 13 %, c1/c2/c3 11-13 % |
| Aperture (cámara) | c7 38 %, c5 21 %, c4 14 %, c6 9 %; little 3-6 % cada una |
| Ajustes | c2 30 %, c3 55 % (casi todo en eficiencia) |
| YouTube (home) | mezcla, c3 28 %, c1 23 %, c6 15 % |
| YouTube (reproduciendo) | mayoría en little (c3 36 %, c1 23 %), algo en c6 — el decode es hardware, la UI es ligera |

Conclusión: Android **no fija** todas las apps a los cores grandes; deja que
WALT/EAS coloque cada hilo según su carga (player y cámara → big; UI ligera →
little) y reserva los cores pequeños para background. La evidencia local más
clara del efecto en Linux es `scripts/chromium-vaapi`: al fijar los 4 hilos del
decoder a `taskset -c 4-7`, los frames perdidos bajaron de 32 a 6 en un AV1
de 60 s.

## 3. Qué pasa en Linux

El kernel arranca con cmdline vacío y sin servicio de gobernador: queda
`schedutil` por defecto en todas partes y ningún cpuset restrictivo. Como los
cores de eficiencia son los primeros, el planificador puede llenar cpu0-3 con
trabajo ligero y también usar cpu4-7 para todo lo demás; no hay separación
foreground/background como en Android.

## 4. Port aplicado

Ficheros nuevos en `build/cpu-port/`, desplegados en el rootfs (p91) desde
Android:

* `xun-cpu-governor` + `xun-cpu-governor.service`: fijan `schedutil` en los
  8 CPUs y reducen `up_rate_limit_us` a 1000 en el cluster grande y 4000 en el
  pequeño. Servicio oneshot en `multi-user.target`.
* `10-xun-cpus.conf` → `/etc/systemd/system/user.slice.d/`: `AllowedCPUs=0-2,4-7`
  para `user.slice`, réplica del cpuset `foreground` de Android (deja cpu3
  libre para el sistema).
* `xun-run-big` → `/usr/local/bin`: envoltorio `taskset -c 4-7` para apps
  pesadas. Se aplicó al `Exec=` de `/usr/share/applications/mpv.desktop`.
* `xun-cpu-probe` → `/usr/local/bin`: muestrea los hilos de un PID e imprime
  el reparto little (0-3) frente a big (4-7).

No se recompiló el kernel: el cambio es de gobernador + cpusets de userspace.
Si se quiere ir más lejos, el siguiente paso sería activar
`CONFIG_UCLAMP_TASK`/`CONFIG_UCLAMP_TASK_GROUP` y dar `uclamp.min` a las apps
de primer plano, pero eso exige reconstruir el boot image.

## 5. Verificación (pendiente, ver `docs/PENDIENTES.md`)

```
systemctl status xun-cpu-governor
for c in 0 4; do cat /sys/devices/system/cpu/cpu$c/cpufreq/scaling_governor; done
cat /sys/fs/cgroup/user.slice/cpuset.cpus.effective
xun-cpu-probe $(pidof mpv) 8
```

Comparar el reparto con la tabla de Android y decidir si el wrapper de mpv
debe extenderse a Chromium u otras apps.
