# Investigación: distro tipo Arch/CachyOS para el xun (aarch64)

Fecha: 2026-11-21. Rama de trabajo: `xun-bringup-fixes` (no se ha tocado).

## 1. Contexto

Queremos completar la "triada systemd" (Ubuntu=dpkg, Fedora=rpm, Arch=pacman)
con una derivada de Arch que funcione bien en aarch64 y tenga repos al día.

### Descartadas

| Distro | Motivo |
|---|---|
| Manjaro ARM | Repos aarch64 muy retrasados |
| CachyOS | No tiene soporte aarch64 (issue #506 abierto; esperan a Arch oficial) |
| Artix | No es systemd (OpenRC/runit) y solo x86_64 |
| Arch Linux ARM (ALARM) | Solo tarball sin escritorio; repos irregulares |
| Archboot / Archiso genérico | ISO de instalación, no raw con sistema instalado |

### La base elegida: Arch Linux Ports

- Web: https://ports.archlinux.page/aarch64/
- Repos **drzee.net** (ARMv8.2+): `core`, `extra`, `forge` — bien mantenidos,
  construidos en infraestructura cloud ARMv8.2 (sin cross-compilación).
- Nuestro SM6225 (Cortex-A78/A55) es **ARMv8.2** → compatible.
- Bootstrap tarball: `https://arch-linux-repo.drzee.net/arch/tarballs/os/aarch64/`
- ISO instalador genérico: `https://codeberg.org/ironrobin/archiso-aarch64/releases/latest`
- No oficial (sin RFC), pero es lo más mantenido que hay hoy.

## 2. Fuentes open source de CachyOS (GPL-3.0)

| Fuente | Contenido |
|---|---|
| `CachyOS/CachyOS-Live-ISO` → `archiso/packages_desktop.x86_64` | ~200 paquetes del ISO desktop |
| `CachyOS/install-scripts` → `netinstall.yaml` | Perfiles por subgroups (CachyOS, X-system, Network, audio, power, KDE/XFCE/GNOME…) |
| `CachyOS/CachyOS-PKGBUILDS` → `pacman/pacman.conf` | Config base de pacman |
| `CachyOS/CachyOS-PKGBUILDS` → `pacman/PKGBUILD` | `arch=('x86_64' 'aarch64')` — ya declara aarch64 |

**Importante**: la magia de CachyOS son optimizaciones x86 (x86-64-v3/v4/znver4,
PGO/LTO/BOLT, kernel EEVDF). Eso NO aplica a aarch64. Lo aprovechable es:
- La selección de paquetes (qué lleva un escritorio KDE funcional).
- La filosofía de configuración: mirrorlists, keyring, `pacman.conf`, hooks.
- Algunos PKGBUILDs ya con aarch64.

**Descartar de su lista**: `linux-cachyos*`, `cachyos-*`, `nvidia*`, `*-ucode`,
`r8168-dkms`, `broadcom-wl-dkms`, `lib32-*`, `zfs`, `bcachefs-tools`.

## 3. Verificación de disponibilidad en aarch64 (hecha)

Se descargaron las bases de datos de los repos drzee.net a
`/tmp/opencode/archports/` y se extrajeron los nombres reales (`%NAME%`):

| Repo | Paquetes |
|---|---|
| core | 267 |
| extra | 15.179 |
| forge | 24 |
| **Total únicos** | **15.470** |

### Comparación con la lista de CachyOS desktop

| Conjunto | Paquetes | Disponibles | Fallan |
|---|---|---|---|
| Lista desktop CachyOS (filtrada) | 91 | **90** | 1 (`cachy-chroot`) |
| Paquetes clave adicionales (KDE/Wayland/audio) | 39 | **36** | 3 (`neofetch`, `paru`, `plasma-wayland-session`) |
| **GPU / Freedreno (AÑADIDO 2026-11-22)** | 11 | **11** | 0 |
| **Total** | 141 | **137** | 4 |

Nota GPU: se detectó que faltaba `mesa` en la lista filtrada inicial (sí estaba en la
lista original de CachyOS). Se verificaron y añadieron estos paquetes de
renderizado/aceleración para el Adreno 610 (freedreno) del xun:
`mesa`, `mesa-utils`, `mesa-demos`, `libdrm`, `libglvnd`, `linux-firmware-qcom`,
`vulkan-freedreno`, `vulkan-icd-loader`, `vulkan-mesa-implicit-layers`,
`egl-wayland`, `egl-gbm`. Todos disponibles en aarch64 (drzee.net).

Contexto: en Deepin se confirmó que freedreno renderiza con GPU (FD610, OpenGL
Mesa 24.3 'Accelerated: yes'), pero la pila X11+DDE se siente lenta. Para Arch se
planea **KDE Plasma en Wayland** con Mesa reciente, que fue justo lo que dio
mejor fluidez en Fedora.

Alternativas para los 4 que faltan:
- `cachy-chroot` → propio de CachyOS, descartar
- `neofetch` → cosmético, descartar (o `fastfetch`)
- `paru` → AUR helper; usar `yay` o prescindir
- `plasma-wayland-session` → en Plasma 6 Wayland viene en `plasma-workspace`

Disponibles y críticos confirmados: `plasma-desktop`, `plasma-workspace`, `sddm`,
`konsole`, `pipewire`, `wireplumber`, `alsa-ucm-conf`, `linux-firmware`,
`networkmanager`, `openssh`, `base-devel`, `btrfs-progs`, `zram-generator`.

**Nota firmware**: los firmwares/topology de xun NO vienen en `linux-firmware`.
Reutilizar los de `build/fedora-extras/` (UCM2 + `SM6225-Xun-tplg.bin`).

## 4. Plan pendiente (fase A) — no ejecutado

Crear en el repo `build/arch-extras/`:

```
build/arch-extras/
  packages.xun-aarch64      # 126 paquetes verificados + extras
  pacman.conf               # repos drzee.net + IgnorePkg kernel/firmware/UCM
  mirrorlist                # servidor drzee.net (ARMv8.2+)
  setup.sh                  # instala la lista en un rootfs dado
  firmware/ + ucm2 + touch  # reutiliza build/fedora-extras
docs/ARCH.md                # documentación del bring-up
```

Flujo de instalación previsto:
1. Descargar bootstrap tarball de drzee.net y extraer en `p91/Linux/Arch/rootfs`.
2. Configurar `pacman.conf` con repos drzee.net +
   `IgnorePkg = linux* linux-firmware alsa-ucm-conf`
   (equivalente al `exclude` que ya le pusimos a dnf en Fedora).
3. `pacman -Syu` + instalar la lista filtrada (KDE Plasma, PipeWire/WirePlumber,
   NetworkManager, openssh…).
4. Aplicar extras: UCM2, topology, regla táctil `99-xun-touch.rules`, usuario
   `gustavo`, power-key→suspend, hostname.
5. Arranque desde el menú (ya detecta profundidad 3 → `Linux/Arch/rootfs`).

## 5. Estado actual del proyecto (para no perder el hilo)

### Commits en `xun-bringup-fixes` (sin push)

- `466ebb5` xun: make the power key suspend on Fedora KDE
- `fff9d0f` xun: add Fedora KDE bring-up extras and depth-3 boot menu
- `502f481` xun: build btrfs into the kernel
- `9ba01eb` xun: install FT8203 touch calibration on Ubuntu rootfs
- `982d88b` xun: fix boot menu init path for subdir rootfs
- `7fb5491` xun: initramfs boot menu - select rootfs with volume keys + power

### Sistemas funcionando en la tablet

| Sistema | Rootfs | Estado |
|---|---|---|
| Android | slot A | intacto |
| Ubuntu 26.10 GNOME | `/Ubuntu/rootfs` | audio/touch/snapd/ssh OK |
| Fedora 45 KDE | `/Linux/Fedora/rootfs` | audio/touch/WiFi/SSH OK, kexec en kernel, power→suspend |
| Alpine | SD p3 | OK |

### Detalles técnicos clave

- **boot_b** flasheado: `boot-xun.img` sha `a6afad6…` (kernel btrfs + menú profundidad 3).
  Backup pre-depth3: `/tmp/opencode/backups/boot_b-pre-depth3.img`.
- **Menú**: volumen mueve, power selecciona; timeout 20 s → Ubuntu.
  Detecta rootfs hasta 3 subniveles con guardia `/etc/os-release`.
- **Fedora**: IP cambia por DHCP (fue .14, luego .5, luego .7). SSH `gustavo`/`astronema`.
- **Fedora dnf congelado**: `/etc/dnf/dnf.conf` con
  `exclude=alsa-ucm-conf* *-firmware linux-firmware* kernel* …`
- **Suspensión**: s2idle funciona (`PM: suspend entry (s2idle)` → `exit` en dmesg).
  No hay S3 ni hibernación (`CanHibernate: na`).

## 6. Temas investigados y descartados

### Renegade Project (UEFI en Qualcomm)

NO es un emulador UEFI dentro del kernel: es firmware EDK2 real que se disfraza
de kernel Linux (magic header + DTB) para que `abl` lo cargue y arrancar Windows ARM.
No hay puerto para SM6225 (solo 835/845/855/865/888/778G y RK3588). Inviable.

### "Emulador UEFI en kernel"

- `MultiArchUefiPkg` (Intel) y `X86EmulatorPkg`: ejecutan drivers EFI x86_64 en
  AArch64 desde dentro de EDK2. Intel archivó el proyecto en 2025.
- RFC "[RFCv2 0/9] UEFI emulator for kexec" (Pingfan Liu, Red Hat, 2024):
  **rechazado**; Ard Biesheuvel se opone a código privilegiado en el kernel.
- `kexec_uefi` (rhkdump): emulación mínima solo para arrancar kernels PE/UKI,
  no sustituye a EDK2.

### kexec desde initramfs (bootmenu en caliente)

- kernel tiene `CONFIG_KEXEC=y`, `KEXEC_FILE=y`, `CRASH_DUMP=y` ✓
- `kexec-tools 2.0.32` instalado en Fedora ✓
- `/sys/firmware/fdt` copiable ✓
- **Pero**: el `boot-xun.img` es un shim (descriptor en `0x1000`, DTB en
  `0x2000`, Image en `0x200000`), no un kernel normal. Haría falta separar piezas.
- Riesgo: kexec no reinicia periféricos (remoteproc/SMMU/display) → puede colgar.
- Decisión: **futuro lejano**, no ahora.

## 7. Próximo paso inmediato

El usuario encontró otra distro interesante y la va a descargar.
Cuando la tenga: revisar formato (raw/ISO/tarball), si es aarch64, si trae
escritorio y si sus repos están al día; luego decidir entre esa opción o
seguir con el plan de Arch Linux Ports documentado arriba.
