# Pruebas pendientes en la tablet (modo Linux)

Lista viva. Parte ya está implementado; lo que sigue necesita verificación.

## Altavoces desaparecen al conectar el jack ( WirePlumber, no hardware )

El usuario confirmó que en Linux, al insertar el jack, el sink de Speaker
desaparece en vez de quedar como secundario. Causa: en esta tarjeta todos los
outputs son **routes UCM de un mismo device**. WirePlumber selecciona una sola
ruta activa por device (`device/find-best-routes.lua` elige la de mayor
prioridad disponible y `apply-routes.lua` deshabilita las demás). Con
`Headphones` a prioridad 200 y `Speaker` a 100, al insertar el jack WP cambia
de ruta y el sink Speaker deja de existir. En un PC, Bluetooth y la tarjeta
interna son **devices distintos**, por eso ambos siguen disponibles.

No es una limitación del WCD937x: los paths `speaker-and-headphones` existen
en el mixer de Android y el UCM no declara `Speaker` en conflicto con
`Headphones`. Opciones (sin aplicar todavía):

1. Override de WirePlumber: script propio que devuelva varias routes en
   `selected-routes` y un `apply-routes` que las active todas. Es lo más
   fiel al PC, pero hay que probarlo.
2. Exponer los altavoces como un device/card separado (otro PCM/UCM) para
   que WP lo trate como dispositivo independiente. Más trabajo.
3. Aceptar el comportamiento de una ruta activa y documentarlo.

## Resultados de la primera sesión de prueba (2026-11-29, Linux)

El usuario probó en vivo y reportó:

* **4 altavoces suenan, pero mono.** Causa identificada: el UCM metía `RX0`
  y `RX1` en el **mismo** mixer `RX INT2_1 MIX1` (los suma) y ponía
  `RDAC3_MUX=RX3`, igual que AUX, así que EAR repetía AUX. Corregido en
  `build/audio-port/HiFi.conf`: `AUX=RX0`, `EAR=RX1`, `RDAC3_MUX=RX1`,
  con el otro input de cada mixer en `ZERO`. Aplicado en caliente y
  desplegado en el rootfs.
* **Micrófono no cambia al conectar jack con mic.** El jack reporta
  `SND_JACK_HEADPHONE` (0x4) y no `HEADSET`, por lo que `Mic Jack` queda
  `off` y PipeWire sigue en el mic interno. Además, tras desconectar el jack
  el estado **queda pegado** en HEADPHONE (muestreo 40×0,5 s sin cambio; IRQ
  `Elect Remove` a 0). Pendiente de arreglar en MBHC.
* **Brillo:** el mínimo ya no es cero (bien), pero el cambio se ve como
  barrido. El control real se llama `5e94000.dsi.0` (no `panel0-backlight`)
  y el sync script usaba nombres fijos; corregido para descubrir devices.
  KTZ8866 no probeaba: `devm_regulator_get_enable_optional()` devuelve
  `-ENODEV` cuando no hay rail y nuestro guard lo trataba como error.
  Corregido; rampa afinada a 24 niveles/16 ms.
* **Suspensión:** `/sys/power/mem_sleep` seguía `s2idle [deep]` porque el
  bootargs del DTS (`chosen`) sobrescribe el cmdline de mkbootimg. Añadido
  `mem_sleep_default=s2idle` al DTS y a `CONFIG_CMDLINE`. Tras resume se
  perdían todos los periféricos y el audio; debe reverificarse con s2idle
  real.
* **Cámaras:** `gc08a3 0-0010: Error reading reg 0x03f0: -6`; `gc05a2` ni
  aparece. CCI (`i2c-0/1`) no responde en 0x10/0x20/0x3f/0x51, mientras
  los FS1815 sí responden en `i2c-2/3` 0x34/0x35. Sigue pendiente.

Boot image con todas estas correcciones de kernel/DTB ya escrito en
`boot_b` desde el propio Linux; respaldo `build/out/boot-xun.prev-testing.img`.
Falta reiniciar para aplicarlo.

## Audio (port `90b8284`)

`docs/AUDIO-PORT.md`. Al arrancar Linux:

```
systemctl status xun-audio-ucm
amixer -c 0 sget 'AUX_RDAC Switch'      # debe estar 1
amixer -c 0 sget 'EAR_RDAC Switch'      # debe estar 1 (antes no existía en el path)
amixer -c 0 sget 'TX SMIC MUX1'         # debe mostrar SWR_MIC4
wpctl status                            # o: pactl list short sources
```

Reproducir un tono estéreo y confirmar que suenan los cuatro altavoces, y
grabar unos segundos para confirmar que el micrófono interno aparece y captura.
Pendiente además la comprobación física de qué par (AUX o EAR) queda a cada
lado en cada orientación; con eso se activará el conmutador por rotación.

## Cámaras (commits `8fe1340` … `55951d9`)

Boot image ya escrito en `boot_b` desde Android. Arrancar Linux y comprobar:

```
dmesg | grep -iE 'gc08a3|gc05a2|cci|camss'
```

Esperado: `gc08a3 0-0010` y `gc05a2 1-003f` en probe. Si sale `-ETIMEDOUT`,
sospechoso siguiente: gate de MCLK/CAMSS. Respaldo: `build/out/boot-xun.prev.img`.

## Rotación (commit `02e780f`)

Stack SSC compilado e instalado (`ssccli --sensor accelerometer` daba lecturas
reales en Android-side del rootfs). En la sesión gráfica de Linux comprobar que
aparece el toggle de rotación automática en Ajustes → Pantalla y que gira.

## Brillo (commit `d5baa16`, `docs/BRIGHTNESS.md`)

Boot image con KTZ8866 + rampa ya escrito en `boot_b` desde Android; respaldo
del image de cámaras en `build/out/boot-xun.prev-brightness.img`. Falta arrancar Linux:

```
dmesg | grep -iE 'ktz8866|backlight'
systemctl status xun-backlight-sync
cat /sys/class/backlight/ktz8866-backlight/brightness
echo 1 | sudo tee /sys/class/backlight/panel0-backlight/brightness    # luz tenue, no apagada
echo 2047 | sudo tee /sys/class/backlight/panel0-backlight/brightness
```

Comprobar que la transición es suave (rampa de 96 niveles/33 ms) y que
KTZ8866 sigue al panel DCS.

## Jack de 3,5 mm (documento `docs/JACK.md`)

Boot image con el parche `qcom-common-jack-lineout.patch` ya escrito en
`boot_b` (MD5 `cc038fb838029ead7baae5d576922245`, respaldo
`build/out/boot-xun.prev-jack.img`). Al arrancar Linux con los audífonos
conectados:

```
grep -i jack /proc/bus/input/devices
evtest /dev/input/eventN
amixer -c 0 sget 'Headphone Jack'
wpctl status
```

Android detecta el conector de 3 polos como `LINE-OUT=1` (`getevent -S` →
`00c0`), no como headset.

## Suspensión moderna (commit en curso, `docs/SUSPEND.md`)

Boot image con `mem_sleep_default=s2idle` ya escrito en `boot_b` (MD5
`e0d0b3dec8a937f07caabd56cba48552`, respaldo `build/out/boot-xun.prev-s2idle.img`)
y drop-in systemd `MemorySleepMode=s2idle` desplegado en el rootfs. Al arrancar Linux:

```
cat /sys/power/mem_sleep                 # esperado: [s2idle] deep
loginctl suspend                         # o botón de encendido
# despertar con el botón de encendido
dmesg | grep -iE 'suspend|resume|s2idle|geni_i2c|xhci'
journalctl -b -1 | tail -50
```

Comprobar que la sesión gráfica vuelve (Nura tuvo resume roto: `geni_i2c -13`,
`xhci -110`, kwin en tty). Si falla, ver el plan de reversión en
`docs/SUSPEND.md`.

## Gobernador de CPU

Ver `docs/CPU-GOVERNOR.md`. Tras arrancar:

```
systemctl status xun-cpu-governor
cat /sys/devices/system/cpu/cpu{0,4}/cpufreq/scaling_governor   # schedutil
cat /sys/fs/cgroup/user.slice/cpuset.cpus.effective            # 0-2,4-7
xun-cpu-probe <pid>      # reparto little (0-3) vs big (4-7) de una app
```

Comparar con la tabla de Android y decidir si hay que afinar los muxes por
orientación o añadir scopes de apps pesadas a `AllowedCPUs=4-7`.
