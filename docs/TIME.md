# Sincronización de hora (xun)

xun no tiene un RTC que sobreviva a la pérdida de energía: en cada arranque en
frío el reloj arranca con una fecha obsoleta hasta que NTP responde.

## Configuración actual

- **chrony** (`chronyd`, paquete `chrony-openrc`) corre como servicio en el
  runlevel `default` y mantiene la hora sincronizada continuamente.
- Servidor: `time.google.com` (docs/WIFI-INITRAMFS.md explica por qué
  `pool.ntp.org` no siempre responde en estas redes). Ver
  `build/device/etc/chrony/chrony.conf`: `initstepslew 30` + `makestep 1.0 3`
  para corregir el gran salto inicial en cuanto hay red.
- `timedatectl` es un shim mínimo (`build/device/usr/bin/timedatectl`) para
  GNOME Settings; delega `set-ntp` en `chronyd`.

## La trampa del `date -s` fijo (resuelto)

Durante el bring-up se creó directamente en la tablet un script
`/etc/local.d/05-ssh-recover.start` que hacía:

```sh
date -s "2026-11-15 20:00:00"   # workaround para host keys con fecha 1969
```

Eso hacía que, cada vez que se conectaba a internet, la hora "apareciera" en
**15 nov 20:00** (un valor fijo, no el reloj del sistema). El script ya no setea
la fecha; `install-image-inner.sh` elimina cualquier `date -s "20xx-..."` de los
`local.d` al construir la imagen, para que no reaparezca.

## Verificación

```sh
rc-service chronyd status
chronyc tracking          # Stratum 2, ^* time.google.com
date
```

Si `chronyc tracking` muestra `Stratum: 0`, aún no ha sincronizado (esperar
unos segundos tras conectar).
