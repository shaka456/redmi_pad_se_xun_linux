# Kernel provenance and complete patch set

## Origin

Our kernel `7.2.1-xun` is built from:

- **Base**: vanilla Linux **7.2.1** tarball from
  `https://mirrors.tuna.tsinghua.edu.cn/kernel/v7.x/linux-7.2.1.tar.xz`
  (the mainline 7.2.1 release, unmodified — from kernel.org mirrors).
- **SM6225 SoC support**: 4 commits from the `stable-sm6225` branch of the
  `sm6225-mainline` project:
  `https://gitlab.postmarketos.org/sm6225-mainline/kernels/linux-v.7.2.1`

  | Commit | Subject |
  |---|---|
  | `650f459d` | Initial SM6225 support commit |
  | `8b6545f7` | Added extended support for sm6225 (DPU/DSI/DSC, GPU, remoteprocs, GENI, WCN3990, PMIC) |
  | `e127de2a` | Added support for spes-sm5602 / sm5602 |
  | `f5a976a8` | Accidentally forgot to include modified files in my latest commit |

  (Later commits `ae725a2c`, `b8463e4b` target newer kernels and do not apply to 7.2.1.)

- **Our xun patches**, applied on top by `build/build-xun.sh`:
  `poweroff`, `wusb3801-typec-psy`, `hi556-dt`, `bq2589x-id`,
  `bq2589x-quickcharge`, panel drivers (M84), `ft8203-spi` touch driver,
  `sh366101` fuel gauge, DTS `sm6225-xiaomi-xun.dts`, and the initramfs patches.

## Complete diff (the deliverable)

`build/patches/xun-all-changes.patch` (8.6 MB) is a full unified diff between:

- the **vanilla 7.2.1** tree (no patches), and
- our **build/src/linux-7.2.1** tree (all 4 SM6225 commits + all xun patches).

It contains **239 changed/added files**, applies cleanly with `patch -p1`
(verified: 0 failures, 0 reversed hunks), and therefore captures **every
single kernel change** needed for the SM6225 / xun in one file.

Reproduce the diff:

```sh
# extract vanilla 7.2.1
mkdir -p /tmp/opencode/linux-7.2.1-clean
tar -xJf build/src/linux-7.2.1.tar.xz -C /tmp/opencode/linux-7.2.1-clean \
    --strip-components=1
# regenerate
diff -Nur /tmp/opencode/linux-7.2.1-clean build/src/linux-7.2.1 \
    > build/patches/xun-all-changes.patch
# verify
cd /tmp/opencode/linux-7.2.1-clean && patch -p1 --dry-run \
    < /path/to/xun-all-changes.patch
```

## What is in the diff at a glance

- `arch/arm64/boot/dts/qcom/`: `sm6225.dtsi`, `sm6225-xiaomi-xun.dts`,
  `sm6225-xiaomi-spesn.dts`, `sm6225-xiaomi-spes-sm5602.dts`
- `drivers/clk/qcom/`: `dispcc-sm6225.c`, `gcc-sm6225.c`, `gpucc-sm6225.c`
- `drivers/gpu/drm/msm/`: DPU 6.10 catalog for sm6225, DSI/DSC changes
- `drivers/gpu/drm/panel/`: Xiaomi M84 panel driver (variant `m84_42_03_0c`)
- `drivers/input/touchscreen/`: FT8203 SPI driver (+ `ft8203-spi.c`)
- `drivers/power/supply/`: bq2589x charger, SH366101 fuel gauge
- `drivers/firmware/qcom/`: SCM poweroff quirk
- `drivers/bluetooth/hci_qca.c`: WCN3990 patches
- `sound/soc/qcom/qdsp6/`: AudioReach / q6apm topology support

## USB: host-only from power-on

`build/config/xun.config` and `build/kernel-dts/sm6225-xiaomi-xun.dts` were
changed to remove the USB gadget (ACM/ECM/RNDIS/mass-storage) entirely:

- `# CONFIG_USB_GADGET is not set`, `CONFIG_USB_DWC3_HOST=y`
- DTS `&usb_dwc3 { dr_mode = "host"; }`

`build/patches/initramfs-xun-host-only.patch` removes the corresponding
configfs/UDC/telnetd setup from the bring-up initramfs (the old code made
`/init` die and the kernel panic when no UDC exists).

## Upstream status (2026-11-22)

kernel.org latest: mainline **7.4-rc3**, stable **7.3.5**; the 7.2 series is
EOL (7.2.15). Updating this port to 7.3/7.4 means re-basing `xun-all-changes.patch`
onto the new mainline and resolving conflicts — out of scope for now.
