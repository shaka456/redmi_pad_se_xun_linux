# Media / música (xun)

## GNOME Music y el indexador de metadatos

GNOME Music no escanea archivos por sí solo: consulta el indexador de
metadatos del sistema (antes Tracker3, ahora **TinySPARQL / LocalSearch** en
Alpine). Si el indexador falta o no puede extraer metadatos, los archivos
aparecen como "archivos genéricos" y la app no los muestra en la biblioteca,
aunque el códec esté instalado.

### Lo que faltaba (resuelto 2026-11-19)

Un FLAC en `~/Música` no aparecía en GNOME Music. Diagnóstico por capas:

1. Códec: `libgstflac.so` (paquete `gst-plugins-good`) — **presente**.
2. Indexador: no estaba instalado (`tracker3`/`tinysparql` ausentes).
   Instalados **`tinysparql`** y **`localsearch`**.
3. Extractor de audio: `localsearch` trae `libextract-libav.so` (vía
   ffmpeg/libav) que sí lee FLAC, pero al ejecutarse abortaba:
   ```
   Could not get landlock supported ABI: Function not implemented
   Tracker:ERROR: extractor_child_setup: code should not be reached
   Bail out!
   ```
   El extractor se auto-aísla con **Landlock** (LSM del kernel). El kernel no
   lo tenía: `# CONFIG_SECURITY_LANDLOCK is not set` (aunque `CONFIG_LSM`
   lo nombraba). Activado **`CONFIG_SECURITY_LANDLOCK=y`** en
   `build/config/xun.config` y recompilado el boot image.

Tras reiniciar, `localsearch extract <flac>` produce metadatos correctos
(`nmm:MusicPiece`, título "Oh Lord", duración 251 s, artista "Foxy Shazam") y
el indexador crea el `MusicPiece`. GNOME Music vuelve a ver la música.

### Verificación

```sh
S=$(pgrep -u gustavo -f gnome-shell.real | head -1)
BUS=$(tr '\0' '\n' < /proc/$S/environ | sed -n 's/^DBUS_SESSION_BUS_ADDRESS=//p')
# extraer metadatos de un archivo directamente
su gustavo -c "DBUS_SESSION_BUS_ADDRESS=$BUS XDG_RUNTIME_DIR=/run/user/1000 \
    localsearch extract '/home/gustavo/Música/Foxy Shazam - Oh Lord.flac'"
# estado del indexador
su gustavo -c "DBUS_SESSION_BUS_ADDRESS=$BUS XDG_RUNTIME_DIR=/run/user/1000 localsearch status"
# contar MusicPieces (guardar la query en un fichero para evitar problemas de comillas)
su gustavo -c "DBUS_SESSION_BUS_ADDRESS=$BUS XDG_RUNTIME_DIR=/run/user/1000 \
    tinysparql query -b org.freedesktop.Tracker3.Miner.Files -f /tmp/q.txt"
```

`localsearch reset` borra y reindexa todo si un archivo quedó indexado como
genérico tras instalar los paquetes (como pasó aquí).

### Directorio de música

`~/.config/user-dirs.dirs` apunta `XDG_MUSIC_DIR="$HOME/Música"` (locale
`es_MX.UTF-8`), y `index-recursive-directories` incluye `&MUSIC`. La ruta con
acento es correcta; no es un problema de codificación.

## Decodificación por hardware (Venus)

`/dev/video12` (encoder) y `/dev/video13` (decoder) existen desde el arranque
y ffmpeg ve los wrappers `h264_v4l2m2m`, `hevc_v4l2m2m`, `vp8_v4l2m2m`,
`vp9_v4l2m2m`. Pero una conversión real falla:

```
output VIDIOC_REQBUFS failed: Operation timed out
qcom-venus 5a00000.video-codec: wait for cpu and video core idle fail (-110)
```

El core de video no llega a idle durante el power-collapse; es un problema de
firmware/hardware (como los altavoces SIA8159), no de disponibilidad del
dispositivo, así que moverlo al initramfs no ayudaría: el firmware `venus.mbn`
ya está ahí. Sin solución por ahora.
