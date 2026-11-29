# Audio y micrófono en xun: estudio desde Android y port a Linux

Fecha: 2026-11-29. Dispositivo: `192.168.0.35:36123` (modo Android).

## 1. Corrección importante: los cuatro altavoces son FS1815

El doc anterior `SPEAKERS-LIMITATION.md` atribuía los cuatro altavoces a
SIA8159 (`si,sia81xx`) y los FS1815 a "otro subsistema". El FDT **en vivo** de
esta unidad (`build/live-fdt.dtb`, decompilado a `/tmp/opencode/live-fdt.dts`)
muestra que hay **cuatro FS1815** — `fs16xx@34` y `fs16xx@35` en cada uno de
los dos buses (`0x4a84000`, `0x4a88000`, gpio reset 106) — que son exactamente
los cuatro altavoces. Los nodos SIA8159 también existen, pero **no están
poblados**: al activar sus kcontrols con `tinymix` el HAL contesta:

```
[debug][sipa_driver] sipa_power_get: ucontrol = 0, channel_num = 3
[  err][sipa_driver] sipa_power_set: CHIP_TYPE_UNKNOWN == chip_type !!!
```

para los cuatro canales. Por tanto el camino de cuatro canales no requiere el
driver OWI propietario: basta con enrutar los dos outputs analógicos del
WCD937x (AUX y EAR) hacia los cuatro FS1815, como hace Android.

## 2. Evidencia de Android (métodos usados)

* `tinymix`/`tinyplay`/`tinycap` compilados estáticos para arm64
  (`aarch64-linux-gnu-gcc -static`, fuente `tinyalsa`) y pusheados a
  `/data/local/tmp`. Android no los trae.
* Controles en vivo: `Spkr{Left,Right}_{One,Two} Sipa Power` (todos Off),
  `FSM_Scene`, `wcd937x_sia81xx_index`, `TX DEC0..3 MUX`, `TX SMIC MUX0..3`
  (`SWR_MIC0..11`), `ADC1 Volume`, `ADC1_MIXER Switch`, `AUX_RDAC Switch`,
  `EAR_RDAC Switch`, `LO Switch`, `RDAC3_MUX`.
* `/vendor/etc/mixer_paths_bengal_idp.xml`, copiado a
  `/home/deck/xun-audio-re/`:
  * `speaker`: FSM_Scene 0, cuatro `Sipa Audio Scene=Playback`,
    `wcd937x_sia81xx_index=4`, `AUX PATH Mode=HP_MODE`,
    `RX_MACRO RX2/RX3 MUX=AIF2_PB`, `RX INT0_1 MIX1 INP1=RX2`,
    `RX INT2_1 MIX1 INP0=RX3`, `AUX_RDAC=1`, `EAR_RDAC=1`,
    `RDAC3_MUX=RX1`, `RX_EAR Mode=ON`.
  * `speaker-rd/ru/lu/ld`: FSM_Scene 7/11/9/13, una sola esquina por
    orientación (Left_One, Left_Two, Right_One, Right_Two), con AUX para
    `rd/ru` y EAR para `lu/ld`. Es el mecanismo de "pares según
    orientación".
  * `amic1` (micrófono interno, usado por `main-mic`):
    `TX DEC1 MUX=SWR_MIC`, `TX SMIC MUX1=SWR_MIC4`,
    `TX_AIF1_CAP Mixer DEC1=1`, `ADC1 Volume=8` (12 en `main-mic`),
    `ADC1_MIXER Switch=1`, `ADC1 ChMap=SWRM_TX2_CH1`.
* `tinyplay` sobre los front-ends AudioReach devuelve
  `SNDRV_PCM_IOCTL_WRITEI_FRAMES: EINVAL`; no sirve para disparar el path,
  pero `tinymix` sí permitió leer y activar controles.

## 3. Por qué Linux suena genérico y no hay micrófono

El rootfs EndeavourOS instalado (`/data/media/Linux/EndeavourOS`, p91) tiene
el UCM `SM6225-Xun` con secciones `Speaker` y `Mic`, **pero usa PipeWire**:

```
paquetes: pipewire, pipewire-pulse, wireplumber, pipewire-alsa
/usr/bin/pulseaudio: NO existe
/etc/xdg/autostart: no hay pulseaudio.desktop
/etc/local.d: no existe (el repo sí trae 45-audio.start)
```

Los scripts del repo estaban escritos para PulseAudio y nunca se desplegaron
en este rootfs. Resultado: nadie aplica el verb `HiFi` ni habilita los
dispositivos UCM; PipeWire cae en el perfil genérico, con un solo altavoz y
sin fuente de micrófono. El driver `fs1815.c` sí está en el kernel y enciende
los cuatro amplificadores.

## 4. Port aplicado

Ficheros nuevos en `build/audio-port/`:

* `HiFi.conf`: UCM con
  * `Speaker`: enruta los cuatro RX del LPASS, AUX (`RX INT2`) más EAR
    (`RX INT0` / `RDAC3_MUX`) y enciende `AUX_RDAC`, `EAR_RDAC`, `LO` y
    `RX_EAR Mode Switch`. Nombres de control validados contra
    `lpass-rx-macro.c`, `lpass-tx-macro.c` y `wcd937x.c` del kernel 7.3.5.
  * `Mic`: ruta `amic1` de stock — `TX DEC1 MUX=SWR_MIC`,
    `TX SMIC MUX1=SWR_MIC4`, `TX_AIF1_CAP Mixer DEC1=1`, `ADC1 Volume=12`,
    `ADC1_MIXER Switch=1`, `ADC1 Switch=1`.
* `xun-audio-ucm-apply`: espera a `/dev/snd/controlC0` y ejecuta
  `alsaucm -c SM6225-Xun` con un batch que hace `set _verb HiFi`,
  `set _enadev Speaker`, `set _enadev Mic`.
* `xun-audio-ucm.service`: servicio systemd oneshot que lo ejecuta en
  `multi-user.target` después de `sound.target`.

Despliegue en el rootfs Linux (hecho desde Android, sin tocar Android):

```
/usr/share/alsa/ucm2/Qualcomm/sm6225/xun/HiFi.conf
/usr/local/bin/xun-audio-ucm-apply
/etc/systemd/system/xun-audio-ucm.service
/etc/systemd/system/multi-user.target.wants/xun-audio-ucm.service -> ../xun-audio-ucm.service
```

## 5. Orientación

Android selecciona una esquina con `speaker-rd/ru/lu/ld` (FSM_Scene
7/11/9/13). En mainline no existe el kcontrol `FSM_Scene` ni los controles
`Sipa Audio Scene`, porque los SIA8159 no están poblados; lo que sí se puede
replicar es la **elección del par AUX/EAR** que queda a cada lado. El perfil
de este port habilita los cuatro altavoces a la vez (AUX = un par, EAR =
otro), que es el equivalente funcional al path `speaker` de Android. El
ajuste por orientación queda como trabajo pendiente de verificación con el
tablet en la mano: habrá que medir qué par (AUX o EAR) corresponde a cada
lado en cada rotación y, si hace falta, añadir un pequeño servicio que
escuche `net.hadess.SensorProxy.AccelerometerOrientation` y conmute los
muxes `RX INT0_1 MIX1 INP1` / `RX INT2_1 MIX1 INP0`.

## 6. Verificación pendiente

Con el tablet arrancado en Linux:

```
systemctl status xun-audio-ucm
alsaucm -c SM6225-Xun list | grep -iE 'Speaker|Mic'
amixer -c 0 sget 'AUX_RDAC Switch'
amixer -c 0 sget 'EAR_RDAC Switch'
amixer -c 0 sget 'TX SMIC MUX1'
pactl list short sources     # o wpctl status con PipeWire
```

Y reproducir un tono estéreo para confirmar los cuatro altavoces.
