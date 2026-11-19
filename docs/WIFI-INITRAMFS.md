# WiFi desde el initramfs (xun)

`wlan0` se crea **antes de `switch_root`**, en el initramfs del kernel. Cualquier
distribución Linux que arranque después solo tiene que reclamar el interfaz con
su propio gestor (NetworkManager, NetworkManager en Nura, systemd-networkd...).

## Por qué en el initramfs y no en userspace

El chip es WCN3990 (ath10k). `ath10k` no puede inicializarse sin el DSP del
modem, que a su vez necesita `rmtfs` (QRTR service 14) y `tqftpserv` para que
le sirvan `wlanmdsp.mbn`. En este puerto, levantar esa cadena desde el rootfs
(servicios OpenRC, `local.d`, `xun-wifi-start`, autostart de GNOME) **no funcionó
de forma fiable** en múltiples intentos: el interfaz aparecía tarde o quedaba
`unmanaged`. Hacerlo en el initramfs, antes de que arranque cualquier distro,
es lo único que ha funcionado de forma consistente.

## Qué se empaqueta en el initramfs

`build/build-xun.sh` añade al `initramfs.list`:

- Firmware del módem: `modem.mdt`, `modem.b*`, `wlanmdsp.mbn`, `bdwlan.*`
  (~37 MB).
- `rmtfs` y `tqftpserv` (binarios musl) y sus librerías:
  `libqrtr.so.1`, `liblzma.so.5`, `libzstd.so.1`, `libc.musl-aarch64.so.1`,
  más el loader `ld-musl-aarch64.so.1`. Todos en `build/initramfs-wifi/`.
- `/wifi-init.sh` (el script que hace el trabajo).
- **Firmware del touch** `focaltech_ts_fw_*_ft8203.bin` (ver sección crítica).

El initramfs pasó de ~60 MB a ~66 MB de imagen boot; `boot_b` tiene 128 MB, así
que queda margen.

## Secuencia (`build/initramfs-wifi/wifi-init.sh`)

1. Crear los symlinks `/dev/disk/by-partlabel/{fsg,fsc,modemst1,modemst2,persist}`
   que `rmtfs` espera (Linux no expone las etiquetas GPT de Android).
2. Copiar `board.bin`/`board-2.bin`/`firmware-5.bin` de ath10k a
   `/lib/firmware/ath10k/WCN3990/hw1.0/`.
3. `rmtfs -r -P -s` en background → arranca el remoteproc0 (módem).
4. `tqftpserv` en background (necesita `/var/lib/tqftpserv/readwrite/`).
5. Re-probe de ath10k (`unbind`/`bind` de `c800000.wifi`) **después** de que
   `tqftpserv` esté sirviendo; si se hace antes, el DSP responde
   `host capability request rejected: 90`.
6. Esperar a `/sys/class/net/wlan0` (máx. 120 s). Escribir el resultado en
   `/dev/kmsg` (`xun-wifi: wlan0 LISTO en Ns`).

En el arranque típico el DSP arranca ~15 s y `wlan0` aparece ~26 s.

## Cómo verificar que fue desde el initramfs

```sh
dmesg | grep xun-wifi
# xun-wifi: wlan0 LISTO en 1s   <- antes del switch_root
ip link show wlan0
```

## CRÍTICO: el firmware del touch también debe ir en el initramfs

Los altavoces no funcionan (SIA8159, ver `AUDIO.md`), pero el **touch sí**.
Se descubrió que al meter nuevos archivos en `/lib/firmware/` del initramfs,
`request_firmware()` del driver `ft8203` resolvía distinto y el chip respondía
`id=0004` (modo ROM) en vez de `8201`, fallando con `firmware upload failed:
-19`. La solución fue **añadir también `focaltech_ts_fw_*_ft8203.bin` al
initramfs**. Sin eso, el initramfs con WiFi **rompe el touch**. No es el tamaño
ni el shim: con ambos firmwares en el initramfs, touch y WiFi funcionan juntos.

## Puntos abiertos

- El flag `/run/xun-wlan0` no sobrevive al `mount --move /run` del rootfs;
  el marcador fiable es el mensaje en `/dev/kmsg`.
- Quedan procesos `rmtfs`/`tqftpserv` del initramfs al hacer switch_root;
  el rootfs inicia los suyos sin conflicto observado.
- Si se cambia el initramfs, **siempre** recompilar y reflashear `boot_b`, y
  verificar el hash read-back. Backup del boot funcional:
  `/home/gustavo/boot_b-pre-wifi.img` en la tablet.
