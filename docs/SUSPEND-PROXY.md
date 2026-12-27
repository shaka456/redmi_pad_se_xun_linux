# Suspensión moderna en xun: proxy de standby (estado final)

Fecha: 2026-12-27. Rootfs: EndeavourOS ARM + Plasma 6, kernel `7.3.5-xun #72`.
Este documento reemplaza a `docs/SUSPEND.md` y `docs/SUSPEND-ESTADO.md` como
fuente de verdad para el comportamiento de suspensión en este rootfs.

## 1. Principio

**El kernel nunca escribe en `/sys/power/state`.** Plasma y `systemd-logind`
siguen ejecutando su ciclo de suspensión completo (`PrepareForSleep(true)` →
bloqueo de sesión → apagado de pantalla → `systemd-suspend.service` →
`PrepareForSleep(false)`), pero `systemd-suspend.service` tiene un drop-in que
sustituye `/usr/lib/systemd/systemd-sleep suspend` por
`/usr/local/bin/xun-suspend-proxy`.

```
Ajustes de Plasma (idle / botón / menú)
  └─> PowerDevil → org.freedesktop.login1.Manager.Suspend(true)
        └─> systemd-suspend.service  [ExecStart=/usr/local/bin/xun-suspend-proxy]
              ├─ 0,8 s: que NM reciba PrepareForSleep(true)
              ├─ NM.Sleep(false) vía polkit → wlan0 sigue conectado (power_save=on)
              ├─ perfil de ahorro (cpufreq/devfreq powersave, workqueue/cpumask=0f,
              │  vm.stat_interval=120, iw power_save on, SIGSTOP a apps pesadas)
              ├─ bloquea leyendo EV_KEY KEY_POWER en /dev/input/event1
              └─ al pulsar el botón: restaura perfil y sale 0
        └─> logind emite PrepareForSleep(false) → Plasma despierta con lockscreen
```

Es el mismo patrón que **Armada OS** (`/usr/libexec/armada/fake-suspend`) y
equivalente en resultado a **Mobile Power Saver** (Droidian/Nura/postmarketOS:
*"enables power saving without putting the device into the Suspend mode"*),
**repowerd `ScriptPerformanceBooster`** (Ubuntu Touch) y **op8-standby**
(ARMDeck). Todos los *timeouts* y acciones de Plasma siguen mandando porque no
se desactivó ninguna opción del escritorio.

## 2. Por qué se descartó la suspensión real del kernel

| Problema | Evidencia | Estado |
|---|---|---|
| `xhci-hcd.1.auto` falla al resumir | `xHC error in resume, USBSTS 0x401, Reinit` → `PM: failed to resume async: error -110`, 23–135 s de retardo (`last_failed_dev=xhci-hcd.1.auto`) | Parche upstream `usb-dwc3-xhci-power-lost.patch` aplicado en `build/patches/` y compilado (`c945fe2`), pero insuficiente: `dwc3-qcom-legacy 4ef8800.usb: port-1 HS-PHY not in L2` mantiene `device_may_wakeup`, el core no se apaga y `xhci_power_lost` no se marca |
| Tormenta de wakeups del RTC PMIC | `1c40000.spmi:pmic@0:rtc@6000` con 1,4 M eventos, `spmi spmi-0: disallowed SPMI write to sid=0, addr=0x6046`, 797 abortos de suspend con `-EBUSY` (`success=0`) | Mitigado con `xun-rtc-no-wake.service` (baja residual); innecesario con el proxy |
| Suspensión profunda / servicios cortados | `NetworkManager` → `DISABLED (ASLEEP)`, `wlan0` desconectado, `systemd-sleep` congela `user.slice`, pantalla quedaba `bl_power=4` y hacía falta pulsación larga para recuperar imagen | Resuelto: con el proxy no se congela `user.slice`, no hay `PM: suspend entry`, y la pantalla de bloqueo la gestiona Plasma |

La referencia de hardware y Android está en
`/home/deck/xun-modern-suspend/INFORME.md` (sección 12) y en
`docs/SUSPEND-ESTADO.md`.

## 3. Piezas instaladas en el tablet

| Ruta en el tablet | Origen en el repo | Función |
|---|---|---|
| `/usr/local/bin/xun-suspend-proxy` | `build/suspend-proxy/xun-suspend-proxy` | Proxy: perfil de ahorro + espera de `KEY_POWER` + restauración |
| `/etc/systemd/system/systemd-suspend.service.d/override.conf` | `build/suspend-proxy/override.conf` | `ExecStart=` (anula `systemd-sleep suspend`) + `ExecStart=/usr/local/bin/xun-suspend-proxy` + variables de bus de sesión |
| `/etc/polkit-1/rules.d/99-xun-nm-sleep.rules` | `build/suspend-proxy/99-xun-nm-sleep.rules` | Autoriza a root `org.freedesktop.NetworkManager.sleep-wake` para llamar `NM.Sleep(false)` durante el proxy |
| `/etc/systemd/system/xun-rtc-no-wake.service` | (creado en el tablet) | Desactiva RTC PMIC como wakeup al arrancar; remanente inofensivo |
| `/usr/lib/systemd/system-sleep/99-xun-unblank.sh` | (creado en el tablet) | Red de seguridad `post`-resume (`bl_power=0`); no se ejecuta con el proxy |

Instalador reproducible: `build/suspend-proxy/install.sh` (ejecutar como root).

### Configuración de escritorio conservada

`~/.config/powerdevilrc`:

```ini
[AC][SuspendAndShutdown]
AutoSuspendIdleTimeoutSec=900
PowerButtonAction=1

[Battery][SuspendAndShutdown]
AutoSuspendIdleTimeoutSec=900
PowerButtonAction=1

[LowBattery][SuspendAndShutdown]
AutoSuspendIdleTimeoutSec=600
PowerButtonAction=1

[General]
pausePlayersOnSuspend=false
```

`PowerButtonAction=1` = *Sleep* en Plasma 6.8; `logind.conf` quedó sin
override (`HandlePowerKey` por defecto) porque PowerDevil retiene el
inhibidor `handle-power-key`.

Se desactivaron los componentes en conflicto:

- `tabletd.service` (`--user`): abría `/dev/input/event1` en exclusiva y
  llamaba a `logind.Suspend` por su cuenta, compitiendo con Plasma y
  bloqueando la lectura del botón por el proxy. Su menú de pulsación larga
  queda desactivado.
- `xun-power-saver.service`: daemon intermedio de la iteración anterior,
  sustituido por el proxy.

## 4. Detalle del proxy

`xun-suspend-proxy` es un único script Python sin dependencias externas
(`gdbus`, `iw`, `ps` del sistema):

1. Registra `inicio` en `/var/log/xun-suspend-proxy.log`.
2. Duerme 0,8 s para que NetworkManager procese `PrepareForSleep(true)` y
   llama `gdbus call --system ... org.freedesktop.NetworkManager.Sleep false`
   (autorizado por la regla polkit). NM sale del estado `ASLEEP` y vuelve a
   conectar `wlan0`; el enlace tarda ~6 s en restablecerse, después queda
   conectado con `power_save=on` durante todo el standby.
3. Aplica el perfil de ahorro:
   - `scaling_governor=powersave` en todos los `cpufreq/policy*`
   - `governor=powersave` en `/sys/class/devfreq/*`
   - `/sys/devices/virtual/workqueue/cpumask=0f` (cluster Little, CPUs 0-3)
   - `/proc/sys/vm/stat_interval=120`
   - `iw dev wlan0 set power_save on`
   - **`power/control=on` en los tres controladores GENI** (`4a80000.spi`,
     `4a84000.i2c`, `4a88000.i2c`) **también durante el standby**: el FT8203
     se mantiene completamente despierto (sin modo gesto, ver sección 5)
   - `SIGSTOP` a procesos pesados del UID 1000 (`firefox`, `chromium`, `steam`,
     `kodi`, `mpv`, `vlc`, `soffice`, `libreoffice`, `boinc`, `gamescope`,
     `java`), guardando los PID para `SIGCONT` al despertar.
   No toca `bl_power` ni llama a `ScreenSaver.Lock`: **Plasma ya apagó la
   pantalla y bloqueó la sesión** como parte de `PrepareForSleep(true)`.
4. Espera en `select()` sobre **dos fuentes de despertar** (o `SIGTERM`):
   - `/dev/input/event1` (`pm8941_pwrkey`): `EV_KEY` `code=116` (`KEY_POWER`).
   - `/dev/input/eventN` del `Focaltech FT8203 Touchscreen` (localizado por
     nombre en `/proc/bus/input/devices`): dos `BTN_TOUCH=1` (`code=330`) en
     menos de 350 ms → **doble toque despierta**, sin que el chip haya entrado
     en modo gesto.
5. Al despertar: `bl_power=0` como red de seguridad, restaura gobernadores,
   `workqueue/cpumask=ff`, `vm.stat_interval=1`, `iw power_save off`,
   **`power/control=on` en los tres controladores GENI** (ver nota abajo),
   `SIGCONT` a los procesos congelados, registra `proxy exit` y devuelve `0`.
   Logind emite `PrepareForSleep(false)` y Plasma muestra la pantalla de
   bloqueo (no se desbloquea automáticamente, igual que una suspensión real).

## 5. Uso y verificación

Los ajustes de Plasma (Ajustes del sistema → Energía → Suspensión) gobiernan
los tiempos y la acción del botón; no hace falta tocar nada más. Al
cumplirse el timeout o pulsar el botón de encendido se entra en standby; una
pulsación corta del mismo botón lo despierta.

Comandos de comprobación:

```sh
systemctl cat systemd-suspend.service | tail -6     # ExecStart=/usr/local/bin/xun-suspend-proxy
cat /sys/power/suspend_stats/success                # permanece en 0: nunca hubo suspend del kernel
cat /var/log/xun-suspend-proxy.log                  # proxy start / power key / proxy exit
nmcli -g STATE general                               # connected tras el parpadeo inicial
cat /sys/class/backlight/ktz8866-backlight/bl_power  # 4 en standby, 0 despierto
cat /sys/devices/virtual/workqueue/cpumask           # 0f en standby, ff despierto
gdbus call --session --dest org.freedesktop.ScreenSaver \
  --object-path /ScreenSaver --method org.freedesktop.ScreenSaver.GetActive
```

Prueba controlada del 27/12 (slot B, `7.3.5-xun #72`):

```
01:38:27 proxy start: screen-off low-power standby
          bl=4, GetActive=(true,), wq=0f, suspend_stats.success=0
          NM: disconnected ~6 s → connected (wlan0 192.168.0.14, power_save=on)
01:39:42 power key val=1, waking
01:39:42 proxy exit: wake complete
          bl=0, gov=schedutil, wq=ff, suspend_ok=0, lockscreen activa, NM connected
```

### Nota crítica: el touchscreen NO debe dormirse en standby

Dos mecanismos del kernel podían dejar el FT8203 muerto al despertar, incluso
sin suspend del kernel:

1. **Modo gesto del panel follower**: `ft8203_panel_disabling()` llamaba a
   `ft8203_gesture_enter()` al apagarse la pantalla, poniendo el chip en modo
   de bajo consumo con el IRQ enmascarado. Se desactivó con
   `build/patches/ft8203-no-gesture-sleep.patch` (enganchado en
   `build/build-xun.sh`, incluido en `boot-xun.img #73`).
2. **Runtime-PM de los controladores GENI**: con `control=auto` y
   `autosuspend_delay_ms=250`, `4a80000.spi` (padre del FT8203) y los dos
   `i2c` entraban en `runtime_status=suspended`; el IRQ del hijo
   `spi0.0` (`wakeup=enabled`) **no despierta al padre suspendido**. Por eso
   el proxy mantiene `power/control=on` en los tres GENI **durante todo el
   standby**, no solo al salir.

Además, los firmware `focaltech_ts_fw_{huaxing,boe}_ft8203.bin` deben estar
tanto en el initramfs (`CONFIG_EXTRA_FIRMWARE`) como en `/lib/firmware/` del
rootfs, para que un re-probe del driver no falle con `firmware upload failed: -19`
(chip en modo ROM `id=0003/0004`).

Verificación en `#73` (`2026-12-27`): probe `id=8201`, cero mensajes
`gesture mode on`, buses `active (on)` en standby, y doble toque wake registrado
en `/var/log/xun-suspend-proxy.log` con `BTN_TOUCH` normales en `event3`.

## 6. Limitaciones y reversión

- **No elegir "Hibernar" en Plasma**: usa `systemd-hibernate.service`, que no
  está redirigido y sí escribiría `disk` en el kernel. "Suspender" siempre
  pasa por el proxy.
- Hay un parpadeo de Wi-Fi de ~6 s al entrar en standby mientras NM se
  despierta y vuelve a asociar `wlan0`; después la red permanece activa.
- El menú de pulsación larga de `tabletd` está desactivado al deshabilitar ese
  servicio (evita que intercepte `event1` y llame a `Suspend` directamente).

Para volver a la suspensión real del kernel:

```sh
sudo rm /etc/systemd/system/systemd-suspend.service.d/override.conf
sudo systemctl daemon-reload
```

(teniendo en cuenta el fallo `xhci-hcd.1.auto -110` descrito en la sección 2).
