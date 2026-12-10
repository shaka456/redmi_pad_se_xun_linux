# Copias de seguridad del GPT de la tablet xun

Copias del GPT del eMMC (`/dev/mmcblk0`, 512 B/sector, 488.570.880 sectores)
tomadas el 2026-12-06 con `sgdisk -v /dev/mmcblk0` → *No problems found*.
No se ha flasheado nada con estas copias.

| Archivo | Tamaño | md5 | Uso |
|---|---|---:|---|
| `gpt_both0.bin` | 34.304 B (67 sectores) | `274a8b2a1179a22361ce22c3d2587f78` | **fastboot** |
| `gpt-good-sgdisk.bin` | 13.312 B | `05f7be122a7c8fa6c31f2fbaf2123c14` | `sgdisk --load-backup` |
| `gpt-primary-34s.bin` | 17.408 B (34 sectores, LBA 0-33) | `346fc456ffb3741e63aca079dd952922` | respaldo raw del primario |
| `gpt-backup-34s.bin` | 17.408 B (34 sectores, LBA 488570846-488570879) | `fc1cd4b9d9aefbc0066b0e79f74dc150` | respaldo raw del secundario |

## Cómo se generó

```sh
sudo sgdisk --backup=gpt-good-sgdisk.bin /dev/mmcblk0
sudo dd if=/dev/mmcblk0 of=gpt-primary-34s.bin bs=512 count=34 status=none
sudo dd if=/dev/mmcblk0 of=gpt-backup-34s.bin bs=512 skip=488570846 count=34 status=none

# gpt_both0.bin: formato de 67 sectores que espera fastboot
dd if=gpt-primary-34s.bin of=gpt_both0.bin bs=512 count=34
dd if=gpt-primary-34s.bin bs=512 skip=2 count=32 >> gpt_both0.bin
dd if=gpt-backup-34s.bin  bs=512 skip=33 count=1 >> gpt_both0.bin
```

Estructura de `gpt_both0.bin`: MBR (1) + header primario (1) + array de
entradas (32) + copia del array (32) + header de respaldo (1). Es equivalente
a lo que produce `mkgpt -i gpt.bin -o gpt_both0.bin` en las herramientas de
Qualcomm/96Boards.

## Restaurar

Desde fastboot (tablet en modo bootloader):

```sh
fastboot flash partition gpt_both0.bin     # también acepta partition:0 en eMMC
fastboot reboot-bootloader
fastboot getvar all | grep partition-size
```

Si el bootloader bloquea las particiones críticas: `fastboot flashing unlock_critical`.

Desde Linux (arrancar desde la SD Alpine; **no** con el rootfs de eMMC montado):

```sh
sudo sgdisk --load-backup=gpt-good-sgdisk.bin /dev/mmcblk0
```

O con las copias raw:

```sh
sudo dd if=gpt-primary-34s.bin of=/dev/mmcblk0 bs=512 seek=0 count=34
sudo dd if=gpt-backup-34s.bin  of=/dev/mmcblk0 bs=512 seek=488570846 count=34
sudo partx -u /dev/mmcblk0
```

## Por qué existe

`qbootctl -s b` reasigna mal los GUID de tipo A/B (el código fija el GUID real
en A y el placeholder en B, sin importar el slot pedido) y puede dejar el
bootloader en fastboot eterno. Ver el análisis en `docs/` y los PR #7/#10 de
`linux-msm/qbootctl`. Hasta aplicar el parche, usar `fastboot set_active` o
`qbootctl -u`.
