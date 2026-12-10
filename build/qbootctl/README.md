# qbootctl corregido para xun

Binario glibc aarch64 compilado desde `linux-msm/qbootctl` HEAD `39a6e6d`
con dos cambios:

1. **`xun-slot-a-only.patch`**: corrige la asignación de GUID de tipo A/B.
   - Antes: A recibía siempre `active_guid` y B siempre `inactive_guid`,
     así que `qbootctl -s b` dejaba B activo con el GUID placeholder
     `77036CD4-…` → ABL no encontraba `boot_b`/`abl_b` → fastboot eterno.
   - Ahora: el slot **solicitado** recibe el GUID real y el otro el placeholder
     (equivalente a `fastboot set_active`). Además aborta si ambos slots
     están marcados activos.
2. **Guard de slot**: `qbootctl -s b` se rechaza antes de escribir nada
   ("Only slot A is allowed from Linux"). Desde Linux solo se permite volver
   a Android (slot A).

El binario instalado en el tablet es `/usr/local/bin/qbootctl-fixed`
(md5 `10bbab68739c6d08550f5eb0723f8f2d`). Copia en `qbootctl-fixed`.

## Uso

```sh
sudo /usr/local/bin/qbootctl-fixed          # dump de slots (solo lectura)
sudo /usr/local/bin/qbootctl-fixed -a       # slot activo
sudo /usr/local/bin/qbootctl-fixed -s a     # volver a Android (slot A)
```

No usar `-s b`: está bloqueado a propósito. Para volver a Linux desde Android,
usar el mecanismo de Android (`bootctl set-active-boot-slot 1`) o `fastboot set_active b`.

## Verificación hecha

- `qbootctl-fixed` (sin args) reporta `SLOT _b Active: 1`, `SLOT _a Active: 0`.
- `-s b` devuelve `rc=1` con "Only slot A is allowed from Linux", sin escritura.
- No se ha ejecutado `-s a`: el tablet sigue en slot B / Linux.
