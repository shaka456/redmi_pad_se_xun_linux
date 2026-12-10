# Reparación de p91 (f2fs) — 2026-12-06

Después de reiniciar el tablet, `mount /dev/mmcblk0p91` fallaba con
`can't read superblock`. El GPT estaba sano y `blkid` veía el superblock f2fs,
pero `dmesg` mostraba `inconsistent node block, nid:773691` y el `fsck`
encontraba inconsistencias en NAT/SIT y contadores contra el checkpoint.

## Lo que se hicieron (en este orden)

1. `fsck.f2fs -l /dev/mmcblk0p91` y `fsck.f2fs -a --dry-run` (solo lectura).
2. `fsck.f2fs -a -y /dev/mmcblk0p91` → eliminó las entradas NAT inalcanzables
   (`[FIX] nullify_nat_entry`), escribió el checkpoint y terminó en ~670 s.
3. Verificación: `mount -o ro /dev/mmcblk0p91 /mnt/p91check` → OK.
   Rootfs visibles en `media/Linux/EndeavourOS/rootfs` y `media/Linux/archlinux/rootfs`.
   `adb/ksu/bin/bootctl` de Android sigue presente.
4. Copia de seguridad de los metadatos f2fs (700 MB, checkpoint+SIT+NAT+SSA):
   `/mnt/ventoy/p91-metadata-backup.img`, md5 `dadc18600b47b3639139d7ff1bef2840`.

Logs: `fsck-dryrun.log`, `p91-repair.log`, `p91-post-repair.log`.

## Pendiente / nota

- No se hizo copia del contenido de `userdata` (el rootfs Linux ocupa 8,5 GiB).
  La copia en Ventoy cubre solo los metadatos; conviene hacer un `tar` del
  rootfs de EndeavourOS si se quiere un恢复 completo.
- El fallo fue de metadatos f2fs, no del GPT ni del cambio de slot.
- No se ejecutó ningún cambio de slot durante esta reparación.
