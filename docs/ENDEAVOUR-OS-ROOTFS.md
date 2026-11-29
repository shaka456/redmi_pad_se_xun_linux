# Rootfs EndeavourOS ARM en p91/media/Linux

## Origen

Imagen: `enosLinuxARM-odroid-n2-latest.img.xz` del release
`odroid-n2-image` de `endeavouros-arm/images`.

* Descargada en la PC con `aria2c -x 4 -s 4 --file-allocation=none`
  (sin esa opción falla `fallocate` en btrfs).
* `.xz` 1,4 GB → `.img` 8,5 GB.
* MD5 del `.img` en la tablet: `e85906a7a85ab2293940f49027107a68`.

Estructura del img (MBR):

| Partición | Inicio (sector) | Tamaño | Tipo |
|---|---:|---:|---|
| 1 | 4096 | 512 MB | FAT32 (boot) |
| 2 | 1052672 | 7,5 GB | ext4 (root) |

## Instalación en la tablet

El rootfs se montó con `losetup -o 538968064` (1052672 × 512) y se copió con
`cp -a` a:

```
/mnt/p91/media/Linux/EndeavourOS        (ruta lógica: p91/media/Linux/EndeavourOS)
```

* `p91` = `/dev/mmcblk1p91`, f2fs, 224 GB, montado en `/mnt/p91`.
* Contenido copiado: **5,3 GB**.
* `etc/os-release` confirma `NAME=EndeavourOS`, `ID=endeavouros`, `ID_LIKE=arch`.
* El initramfs escanea `/media/Linux/<distro>` (profundidad 3) y detecta
  `etc/os-release`, así que el menú de arranque debería ofrecer esta entrada.

## Pendiente

* Probar el arranque desde el menú (no se hizo aún para no salir del Alpine).
* Revisar `/etc/fstab` del rootfs: viene de la imagen Odroid N2 y referencia
  UUIDs que no existen aquí; probar con `systemd` y, si hace falta, quitar
  entradas o usar `systemd-gpt-auto-generator`.
* Ajustar display/touch si el perfil Odroid N2 no coincide con SM6225.
