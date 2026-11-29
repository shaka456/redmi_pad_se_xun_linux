# Pruebas pendientes en la tablet (modo Linux)

Lista viva. Todo lo que aquí aparece ya está implementado o desplegado; solo
falta verificar con el dispositivo arrancado en Linux (actualmente está en
Android).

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
