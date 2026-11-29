# Super en RW, reparticionado y DFE en xun

Este documento registra el procedimiento usado para obtener un `super` con
particiones logicas RW y espacio util real, la tabla de espacio final, y que
archivos modifica exactamente el DFE. Todo se hizo sobre el slot `_a`
(serial `45b62c0c`).

## 1. Herramienta usada

`Zoniik/Super-Image-Tool` clonado en `/home/deck/Super-Image-Tool`.

* ZIP flashable generado: `Super-Image-Tool-v1.2-flashable.zip`
  (MD5 `9d773d9e6816c7f7df8fe8427956f5f5`), copiado a `/sdcard`.
* Se instala como modulo de KernelSU y se abre en Termux con `su -c super`.
* Instala las herramientas en `/data/local/Super_Image/SUPER_BIN` y el comando
  `super` en `/system/bin`.

**No existe una opcion "RW" explicita.** El RW se produce al reempaquetar: el
script registra las particiones como `readonly` al leer el super
(`super_image.sh:308`) pero las reescribe con `none` al compilar
(`super_image.sh:586` y `:859`). `none` es el atributo RW de `lpmake`, por eso
el resultado se llama `repacked_super_rw.img`.

Las opciones del submenu 2 son:

```
1) Automatic Debloat
2) Manual Debloat Console
3) Manual Debloat
4) Fix Overlay RW Xiaomi Devices
5) DFE Decrypt
6) Adjust & Compile Super Image
7) Exit
```

## 2. Procedimiento para el super RW

1. Opcion 1: extraer el super del dispositivo a
   `/data/local/Super_Image/UNPACKED/`.
2. Opcion 2 -> opcion 6: por cada imagen ejecuta `e2fsck -fy` y
   `resize2fs -M` (encoge al minimo), calcula el espacio libre real del super
   (en este dispositivo reporto **4130 MB**) y pregunta cuanto espacio extra
   se asigna a cada particion. Luego hace `resize2fs` al tamano final y
   reempaqueta con:

   ```sh
   lpmake --metadata-size N --super-name super --metadata-slots N \
          --device super:TAMANO --group qti_dynamic_partitions_a:SUMA \
          --output repacked_super_rw.img \
          --partition NONE:SIZE:GROUP --image N=...
   ```

3. Responder `yes` a la exportacion sparse para obtener tambien
   `repacked_super_sparse_rw.img`.
4. Resultado en `/data/local/Super_Image/FILES/SUPER/`. Se flashea con
   `fastboot flash super <imagen>`.

### Nota sobre el intento anterior

Primero se reconstruyo el super conservando **exactamente** el espacio libre
stock de cada particion (`super_alloc.img`, MD5 `f2169e...`). Era fiel a los
datos reales, pero `vendor_a` tenia solo 2,1 MB libres y el asignador ext4 no
podia reservar ni un bloque (`ENOSPC`), incluso despues de `resize2fs` a todo
el tamano de la particion. Por eso se paso a distribuir los 4130 MB segun la
necesidad de cada particion.

## 3. Tabla de espacio final

Valores reales del stock, MB introducidos en la opcion 6 y resultado verificado
re-extrayendo las particiones del `repacked_super_rw.img` terminado.

| Particion | Uso stock | MB introducidos | Objetivo | Tamano verificado | Usado | Libre verificado | Libre stock |
|---|---:|---:|---:|---:|---:|---:|---:|
| `odm_a` | 2 | 62 | 64 | 63,8 MB | 1,8 MB | **62,0 MB** | 0 |
| `product_a` | 442 | 1558 | 2000 | 1982,7 MB | 447,6 MB | **1535,2 MB** | 1133 |
| `system_a` | 946 | 654 | 1600 | 1598,2 MB | 953,2 MB | **644,9 MB** | 91 |
| `system_dlkm_a` | 0,3 | 63 | 64 | 63,3 MB | 0,3 MB | **63,0 MB** | 0 |
| `system_ext_a` | 417 | 383 | 800 | 800,4 MB | 441,1 MB | **359,3 MB** | 87 |
| `vendor_a` | 684 | 516 | 1200 | 1199,7 MB | 684,0 MB | **515,7 MB** | 2 |
| `vendor_dlkm_a` | 45 | 211 | 256 | 255,5 MB | 44,6 MB | **210,9 MB** | 0 |

Total introducido: **3447 MB** de 4130 disponibles (queda ~683 MB de reserva).

Imagen final flasheada:

```
/dev/shm/repacked_super_v2.img   (copia local del repacked_super_rw.img del dispositivo)
MD5 861988df9dd0baa9ffa5dba393a5359f
```

`lpdump` de esa imagen:

```
Metadata version: 10.0
Header flags: none
Attributes: none            (las 7 particiones)
Maximum size: 6253191168 bytes
```

Advertencia: se perdio el flag `virtual_ab_device` del stock y la metadata
paso de 10.2 a 10.0 (el `lpmake` incluido en el tool es mas viejo). El arranque
del slot `_a` funciona; OTA/virtual A/B podria verse afectado.

### Resultado funcional

* `/vendor` monta `ro` por defecto, se remonta con
  `mount -o rw,remount /vendor` y acepta escritura (515 MB libres).
* Archivo `XUN-VENDOR-RW-OK-20261129` escrito en `/vendor`, reiniciado y
  releido correctamente.
* `/product` con 1,4 GB libres; archivo `XUN-PERSIST-OK-20261129` tambien
  sobrevivio al reinicio.

El fstab **no se cambio a `rw`**: se mantiene `ro,barrier=1,discard` y la
escritura se habilita solo con el remontaje, gracias al atributo `none`.

## 4. DFE: archivos que modifica y criterios

Codigo: `zonik/s_i/SUPER_BIN/super_image.sh` opcion 5, y funcion
`patch_fstab()` en `META-INF/zbin/core:1674`.

### Seleccion de archivos

```sh
vendor="$EXTRACT_DIR/vendor.img"       # dispositivos A-only
vendor_a="$EXTRACT_DIR/vendor_a.img"   # dispositivos A/B (nuestro caso)

if [ -f "$vendor" ]; then
    SEARCH_DIR="$EXTRACT_DIR_MOUNT/vendor/etc"
elif [ -f "$vendor_a" ]; then
    SEARCH_DIR="$EXTRACT_DIR_MOUNT/vendor_a/etc"
fi

find "$SEARCH_DIR" -type f -name 'fstab*' | while read -r fstab_file; do
```

Criterio: **todos los archivos regulares de `vendor_a/etc` (o `vendor/etc`)
cuyo nombre empieza por `fstab`**. No filtra por contenido ni por cual usara
`init`. En este dispositivo son:

```
/vendor/etc/fstab.default
/vendor/etc/fstab.emmc
```

Ambos se parchean. **No toca** los fstab de `vendor_boot`, `boot`, `init_boot`
ni `system`.

### Transformaciones por archivo

1. `eval patch_fstab $(read_file $fstab) $fstab_file`, con `fstab.txt`:

   ```
   userdata
   fileencryption ""
   keydirectory ""
   encryptable ""
   metadata_encryption ""
   forceencrypt ""
   ```

   `patch_fstab` solo procesa lineas que contienen `userdata`, separa el campo
   de opciones por comas y reemplaza cada token `clave=valor` coincidente por
   vacio. **No toca el flag `ro`**.

2. `remove ,inlinecrypt ,quota ,wrappedkey $fstab_file` sobre todo el archivo.
3. `add_lines_string "#Super_Image-Tool" $fstab_file` anade el marcador al final.

La opcion 5 tambien hace `fallocate +10 MB` sobre `vendor_a.img` **en cada
iteracion del bucle sobre todas las imagenes** (bug: crece ~70 MB con 7
imagenes), y al final pasa `e2fsck -fy` a todas las imagenes.

La opcion 4 (`Fix Overlay RW`) solo hace `remove -a "overlay"`, es decir borra
lineas completas que empiezan con `overlay`. Este fstab no tiene lines
`overlay`, asi que en este dispositivo no hace nada.

### Aplicacion directa por adb

Como las particiones ya son remontables RW, se aplico el mismo procedimiento
sobre los archivos vivos (no sobre las imagenes extraidas):

* Script: `/data/local/tmp/dfe_live.sh` (push por adb, ejecutado con `su`).
* `mount -o rw,remount /vendor`.
* Backup de los originales: `/data/local/tmp/fstab-backup/`.
* `sed` sobre ambos fstab: quita `fileencryption`, `keydirectory`,
  `encryptable`, `metadata_encryption`, `forceencrypt` de la linea de
  `userdata`; quita `,inlinecrypt`, `,quota`, `,wrappedkey`; anade `#Super_Image-Tool`.
* `sync` y `adb reboot recovery`.

Linea resultante:

```
/dev/block/bootdevice/by-name/userdata /data f2fs
  noatime,nosuid,nodev,discard,reserve_root=32768,resgid=1065,fsync_mode=nobarrier
  latemount,wait,check,formattable,reservedsize=128M,,,,checkpoint=fs
```

Requisito: hacer `wipe data` para que `userdata` se recree sin cifrado.

## 5. Soporte f2fs del kernel y del initramfs

El kernel 7.3.5-xun tiene f2fs **compilado dentro**, no como modulo:

```
build/config/xun.config:19:CONFIG_F2FS_FS=y
build/work/kernel-out/.config:11019:CONFIG_F2FS_FS=y
```

Confirmado ademas en `System.map` (`f2fs_fill_super`, `f2fs_init_fs_context`).

Pero el initramfs de `build/tapas-bringup/initramfs/init` asumia ext4:

```sh
mount -t ext4 -o rw,noatime "$root" /p91root
```

y `ext4_label()` solo aceptaba el magic `53ef`. Se parcheo para soportar
ambos formatos:

* ext4: magic `53ef` en byte 1080, label en 1144.
* f2fs: magic `1020f5f2` (`0xF2F52010`) en byte 1024, volume name UTF-16LE en
  1148.
* Nueva `fs_type()` devuelve `ext4` o `f2fs`; se usa en el sondeo del menu, en
  `/p91root` y en el montaje directo de root.

Ademas se cambio la ubicacion de las distros. El "wipe data" de recovery
formatea `/data` pero conserva `/data/media`, asi que las rootfs se buscan en:

```
/media/Linux/<distro>/rootfs
```

* El menú añade un escaneo especifico de `/media/Linux` (también acepta
  `/media/linux`) que detecta `<distro>/rootfs` por `etc/os-release` y
  `sbin/init` o `lib/systemd/systemd`.
* `find_root()` usa `ROOTSUBDIR=/media/Linux/Ubuntu/rootfs` por defecto.
  Se elimino la ruta antigua `/Ubuntu/rootfs`, porque esa particion ya no se
  formatea.
* La particion ext4 de la microSD con Alpine sigue detectandose por el escaneo
  generico de particiones.

Patch persistente: `build/patches/initramfs-xun-media-f2fs.patch`, aplicado
desde `build/build-xun.sh`.

Verificado con una imagen ext4 real (`vendor_v2.img` -> `ext4`, label `vendor`)
y una imagen f2fs de prueba con label `Linux` (`f2fs-test.img` -> `f2fs`,
label `Linux`). El `/init` extraido del `initramfs_data.cpio` del kernel
recompilado contiene `fs_type()` y las 4 referencias a `media/Linux`.

Boot reconstruido (aun no flasheado):

```
build/out/boot-xun-media.img
MD5 b125d0640d7ccf239aee9b9f523cf8af
```

Se flashea en `boot_b` con `build/deploy-boot.sh out/boot-xun-media.img`, que
guarda el boot anterior en `out/boot-xun.prev.img`.
