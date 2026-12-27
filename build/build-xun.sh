#!/bin/bash
# Build the xun bring-up kernel: mainline v7.2.1 + the SM6225 support
# patches from stable-sm6225, our DTS and the M84 panel drivers.
set -eu
ROOT=$(cd "$(dirname "$0")" && pwd)
SRC=$ROOT/src/linux-7.3.5
WORK=$ROOT/work
OUT=$ROOT/out
KO=$WORK/kernel-out
DTS_DIR=arch/arm64/boot/dts/qcom
PATCHES=$ROOT/src/patches

mkdir -p "$WORK" "$OUT"

[ -d "$SRC" ] || {
	echo "kernel tree $SRC missing: run ./fetch-sources.sh first" >&2
	exit 1
}
[ -d "$ROOT/tapas-bringup" ] || {
	echo "tapas bring-up tree missing: run ./fetch-sources.sh first" >&2
	exit 1
}
[ -f "$ROOT/tapas-images/boot-tapas-safe.img" ] || {
	echo "boot-tapas-safe.img missing: run ./fetch-sources.sh first" >&2
	exit 1
}

# --- patches -------------------------------------------------------------
# All SM6225 + xun changes are consolidated in one unified diff of vanilla
# 7.3.5 vs our complete tree. Verified clean with `patch -p1 --dry-run`.
if [ ! -e "$WORK/.patched" ]; then
	echo "applying xun-all-changes.patch (SM6225 + xun, for 7.3.5)"
	patch -d "$SRC" -p1 -s <"$ROOT/patches/xun-all-changes.patch" || {
		echo "xun-all-changes.patch did not apply cleanly" >&2
		exit 1
	}
	touch "$WORK/.patched"
fi

# The stock bkl-bl@11 has no vddpos/vddneg supplies, so the mainline
# ktz8866 driver would defer forever. Make both supplies optional.
if ! grep -q 'get_enable_optional(&client->dev, "vddpos")' \
	"$SRC/drivers/video/backlight/ktz8866.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/ktz8866-optional-regulators.patch" || {
		echo "ktz8866 optional-regulators patch did not apply cleanly" >&2
		exit 1
	}
fi

# Stock never toggles BL_EN: bkl_brightness_set only writes the brightness
# registers (verified live; see /home/deck/luz/BACKLIGHT_RE.md). Drop the
# mainline enable/disable state machine so zero behaves like Android.
if ! grep -q 'stock bkl_brightness_set' "$SRC/drivers/video/backlight/ktz8866.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/ktz8866-stock-bl_en.patch" || {
		echo "ktz8866 stock-bl_en patch did not apply cleanly" >&2
		exit 1
	}
fi

# The rear GC08A3 needs the camx power-up order (VANA -> VIO -> MCLK ->
# DVDD) or the chip ID read times out; see the chromatix powerSetting.
if ! grep -q 'camx power sequence for xun' "$SRC/drivers/media/i2c/gc08a3.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/gc08a3-xun-power-sequence.patch" || {
		echo "gc08a3 xun power sequence patch did not apply cleanly" >&2
		exit 1
	}
fi

# The GC08A3 also needs SCL clock stretching on the CCI (vendor custom
# I2C mode 6 = the only one with hw-scl-stretch-en=1 in the stock FDT).
if ! grep -q 'scl_stretch_en = 1' "$SRC/drivers/i2c/busses/i2c-qcom-cci.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/cci-v2-fastplus-stretch.patch" || {
		echo "cci v2 fastplus stretch patch did not apply cleanly" >&2
		exit 1
	}
fi

# The camnoc AXI branches must be parented on gcc_camss_axi_clk_src; at
# 0 Hz with no parent the BRANCH_HALT never clears (streamon -110).
if ! sed -n '/static struct clk_branch gcc_camss_rt_axi_clk/,/^};/p' "$SRC/drivers/clk/qcom/gcc-sm6225.c" | grep -q 'gcc_camss_axi_clk_src'; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/gcc-sm6225-camnoc-parent.patch" || {
		echo "gcc sm6225 camnoc parent patch did not apply cleanly" >&2
		exit 1
	}
fi

# gpll10 needs cal_l (Xiaomi khaje programs it) or the PLL never reports
# PCAL_DONE: "gpll10 failed to enable!" breaks all CAMSS streams.
if ! grep -q 'cal_l = 0x44' "$SRC/drivers/clk/qcom/gcc-sm6225.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/gcc-sm6225-gpll10-cal_l.patch" || {
		echo "gcc sm6225 gpll10 cal_l patch did not apply cleanly" >&2
		exit 1
	}
fi

# The tfe RCGs need the vendor ops (clk_rcg2_ops + safe config) or the vfe0
# branch halt poll times out (-110) in camss_enable_clocks.
if ! grep -q 'vendor khaje uses clk_rcg2_ops' "$SRC/drivers/clk/qcom/gcc-sm6225.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/gcc-sm6225-tfe0-rcg-ops.patch" || true
fi
# Vendor always-on camera AHB bits at probe.
if ! grep -q '0x2b06c' "$SRC/drivers/clk/qcom/gcc-sm6225.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/gcc-sm6225-alwayson-camera.patch" || true
fi
# The tfe pixel RCGs must not depend on gpll10 (no CX voting in mainline):
# keep TCXO + gpll0 steps only (192/240/300 MHz).
if ! grep -q 'the tfe RCGs only feed gpll10' "$SRC/drivers/clk/qcom/gcc-sm6225.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/gcc-sm6225-tfe-nopll10.patch" || {
		echo "gcc sm6225 tfe no-pll10 patch did not apply cleanly" >&2
		exit 1
	}
fi
# CSIPHY rates per the stock clock plan (192 MHz timer for settle calc).
if ! grep -q 'stock csiphy0 clock rates' "$SRC/drivers/media/platform/qcom/camss/camss.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/camss-csiphy-rates-xun.patch" || {
		echo "camss csiphy rates patch did not apply cleanly" >&2
		exit 1
	}
fi
# xun's CSIPHY is v1.2.1; the upstream lane_regs_qcm2290 table is for a
# different PHY revision (v2.0.1) and writes different values, so no MIPI
# traffic ever reaches CSID.  Transcribe the stock vendor table.
if ! grep -q 'xun CSIPHY v1.2.1 2PH register table' "$SRC/drivers/media/platform/qcom/camss/camss-csiphy-3ph-1-0.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/csiphy-v1_2_1-xun-lane-regs.patch" || {
		echo "csiphy v1.2.1 xun lane regs patch did not apply cleanly" >&2
		exit 1
	}
fi
# Board MCLK is 19.2 MHz (stock chromatix); the 24 MHz upstream default
# breaks the sensor PLL timing and no frames ever arrive.
if ! grep -q '19200000)' "$SRC/drivers/media/i2c/gc08a3.c" || \
   ! grep -q '19200000)' "$SRC/drivers/media/i2c/gc05a2.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/gc08a3-mclk-19.2.patch" || {
		echo "gc08a3 mclk patch did not apply cleanly" >&2
		exit 1
	}
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/gc05a2-mclk-19.2.patch" || {
		echo "gc05a2 mclk patch did not apply cleanly" >&2
		exit 1
	}
fi
# xun GC08A3 needs the stock chromatix init sequence (different register map).
if ! grep -q 'gc08a3_xun_init' "$SRC/drivers/media/i2c/gc08a3.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/gc08a3-xun-init.patch" || {
		echo "gc08a3 xun init patch did not apply cleanly" >&2
		exit 1
	}
	cp "$ROOT/kernel-extra/gc08a3-xun-init-table.inc" "$SRC/drivers/media/i2c/"
	cp "$ROOT/kernel-extra/gc08a3-xun-mode-table.inc" "$SRC/drivers/media/i2c/"
fi

# xun's 3.5 mm jack is reported as SND_JACK_LINEOUT (WCD MBHC) when a
# 3-pole plug is inserted; the generic jack pin only watches HEADPHONE,
# so UCM never enables the Headphones device.
if ! grep -q 'SND_JACK_HEADPHONE | SND_JACK_LINEOUT' \
	"$SRC/sound/soc/qcom/common.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/qcom-common-jack-lineout.patch" || {
		echo "qcom-common jack-lineout patch did not apply cleanly" >&2
		exit 1
	}
fi

# Venus on AR50_LITE (sm6225/xun): the gcc_vcodec0 GDSC needs
# HW_CTRL_TRIGGER or the video core never leaves reset. This hunk is not
# included in xun-all-changes.patch, so re-apply it on a fresh tree.
if ! grep -q HW_CTRL_TRIGGER "$SRC/drivers/clk/qcom/gcc-sm6225.c"; then
	patch -d "$SRC" -p1 -s <"$ROOT/patches/gcc-sm6225-hw-ctrl-trigger.patch" || {
		echo "ERROR: failed to apply gcc-sm6225-hw-ctrl-trigger.patch" >&2
		exit 1
	}
fi

# Venus VA-API contract: larger CAPTURE pools and error timestamps.
# Both are already in the Iris driver; keep the Venus equivalents idempotent.
if ! grep -q 'max_num_buffers = 64' "$SRC/drivers/media/platform/qcom/venus/vdec.c" ||
   ! grep -q 'V4L2_CID_MIN_BUFFERS_FOR_CAPTURE, 1, 64' "$SRC/drivers/media/platform/qcom/venus/vdec_ctrls.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/venus-larger-capture-pool.patch" || {
		echo "ERROR: failed to apply venus-larger-capture-pool.patch" >&2
		exit 1
	}
fi
if grep -q 'vb->timestamp = 0;' "$SRC/drivers/media/platform/qcom/venus/vdec.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/venus-preserve-error-timestamps.patch" || {
		echo "ERROR: failed to apply venus-preserve-error-timestamps.patch" >&2
		exit 1
	}
fi

# Powering off has to tell the PMIC PON to shut down; otherwise releasing
# PS_HOLD resets the SoC and a shutdown comes back up as a reboot.
if ! grep -q qcom_pon_power_off_prepare "$SRC/drivers/power/reset/qcom-pon.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/qcom-pon-poweroff.patch" || {
		echo "qcom-pon poweroff patch did not apply cleanly" >&2
		exit 1
	}
fi
# The TCSR PS_HOLD register is write protected; the secure monitor has to
# release it, so ask it to before falling back to the direct write.
if ! grep -q qcom_deassert_ps_hold "$SRC/drivers/power/reset/msm-poweroff.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/msm-poweroff-scm.patch" || {
		echo "msm-poweroff SCM patch did not apply cleanly" >&2
		exit 1
	}
fi
# The QCA Bluetooth controller does not answer the HCI init commands once the
# in-band sleep protocol is enabled, so keep it off.
if ! grep -q 'in-band sleep protocol off' "$SRC/drivers/bluetooth/hci_qca.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/qca-no-ibs.patch" || {
		echo "QCA no-IBS patch did not apply cleanly" >&2
		exit 1
	}
fi
# The HI556 is only matched through ACPI upstream; the xun front camera is
# described in the device tree, and the driver has to identify it at probe.
if ! grep -q hi556_of_match "$SRC/drivers/media/i2c/hi556.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/hi556-dt.patch" || {
		echo "HI556 DT patch did not apply cleanly" >&2
		exit 1
	}
fi

# The BQ2589X is a BQ25890-compatible charger with part number 4.
if ! grep -q 'BQ2589X reports part number 4' "$SRC/drivers/power/supply/bq25890_charger.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/bq2589x-id.patch" || {
		echo "BQ2589X patch did not apply cleanly" >&2
		exit 1
	}
fi
# The BQ2589X needs the Quick Charge handshake enabled explicitly and the
# input limit raised for the 9 V fast-charge source.
if ! grep -q 'BQ2589X_FAST_CHARGE_IINLIM_UA' "$SRC/drivers/power/supply/bq25890_charger.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/bq2589x-quickcharge.patch" || {
		echo "BQ2589X fast-charge patch did not apply cleanly" >&2
		exit 1
	}
fi
# The WUSB3801 driver publishes the CC current so the charger can use 5 V/3 A
# with a PD-only supply, and its VBUS regulator is optional on this board.
if ! grep -q 'wusb3801_psy' "$SRC/drivers/usb/typec/wusb3801.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/wusb3801-typec-psy.patch" || {
		echo "WUSB3801 Type-C patch did not apply cleanly" >&2
		exit 1
	}
fi
# s2idle resume stalled 23-135 s on "xHC error in resume, USBSTS 0x401,
# Reinit" -> "PM: failed to resume async: error -110". dwc3 powers off the
# core on system suspend without telling xhci-plat, so xhci_resume() tried
# to restore a dead controller. Signal power_lost so xHCI resets cleanly.
if ! grep -q 'xhci_power_lost' "$SRC/drivers/usb/dwc3/core.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/usb-dwc3-xhci-power-lost.patch" || {
		echo "dwc3 xhci power_lost patch did not apply cleanly" >&2
		exit 1
	}
fi

# --- board files ---------------------------------------------------------
cp "$ROOT/kernel-dts/sm6225-xiaomi-xun.dts" "$SRC/$DTS_DIR/"

# Build the Qualcomm shared-memory UIO driver used by the stock modem/RMTFS
# protocol. The upstream tree has only qcom,rmtfs-mem.
mkdir -p "$SRC/drivers/uio/msm_sharedmem"
cp "$ROOT/kernel-extra/uio/msm_sharedmem/msm_sharedmem.c" "$SRC/drivers/uio/msm_sharedmem/"
cp "$ROOT/kernel-extra/uio/msm_sharedmem/Makefile" "$SRC/drivers/uio/msm_sharedmem/"
cp "$ROOT/kernel-extra/uio/Kconfig.msm_sharedmem" "$SRC/drivers/uio/"
grep -q 'UIO_MSM_SHAREDMEM' "$SRC/drivers/uio/Makefile" ||
	echo 'obj-$(CONFIG_UIO_MSM_SHAREDMEM) += msm_sharedmem/' >> "$SRC/drivers/uio/Makefile"
python3 - "$SRC/drivers/uio/Kconfig" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
if 'Kconfig.msm_sharedmem' not in s:
    pos = s.rfind('endif')
    if pos < 0:
        raise SystemExit('UIO Kconfig endif not found')
    s = s[:pos] + 'source "drivers/uio/Kconfig.msm_sharedmem"\n\n' + s[pos:]
    open(p, 'w').write(s)
PY

# YASK's downstream sharedmem driver relies on the Qualcomm secure-buffer
# provider.  The mainline qcom_scm_assign_mem() API is not equivalent on this
# SM6225 firmware, so keep the provider and HYP assignment API in-tree.
cp "$ROOT/kernel-extra/secure-buffer/secure_buffer.c" "$SRC/drivers/soc/qcom/"
cp "$ROOT/kernel-extra/secure-buffer/trace_secure_buffer.h" "$SRC/drivers/soc/qcom/"
cp "$ROOT/kernel-extra/secure-buffer/secure_buffer.h" "$SRC/include/soc/qcom/"
grep -q 'QCOM_SECURE_BUFFER' "$SRC/drivers/soc/qcom/Makefile" || \
	echo 'obj-$(CONFIG_QCOM_SECURE_BUFFER) += secure_buffer.o' >> "$SRC/drivers/soc/qcom/Makefile"
grep -q 'config QCOM_SECURE_BUFFER' "$SRC/drivers/soc/qcom/Kconfig" || \
	cat >> "$SRC/drivers/soc/qcom/Kconfig" <<'EOF'

config QCOM_SECURE_BUFFER
	tristate "Qualcomm secure buffer HYP assignment"
	depends on QCOM_SCM
	default n
EOF

# The 7.2.1 tree contains the SM6225 DISPCC implementation, but its Makefile
# entry is commented out even when CONFIG_SM_DISPCC_6225=y.  Enable it for
# xun so the display clock controller is actually built into the kernel.
grep -q '^obj-\$(CONFIG_SM_DISPCC_6225) += dispcc-sm6225.o' \
	"$SRC/drivers/clk/qcom/Makefile" ||
	sed -i 's|^#obj-\$(CONFIG_SM_DISPCC_6225) += dispcc-sm6225.o$|obj-\$(CONFIG_SM_DISPCC_6225) += dispcc-sm6225.o|' \
	"$SRC/drivers/clk/qcom/Makefile"

# The SM6225 DISPCC source omits its reset map. Add the MDSS core BCR reset
# that msm-mdss requests from the device tree.
python3 - "$SRC/drivers/clk/qcom/dispcc-sm6225.c" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
if '#include "reset.h"' not in s:
    s = s.replace('#include "gdsc.h"', '#include "gdsc.h"\n#include "reset.h"', 1)
if 'disp_cc_sm6225_resets' not in s:
    needle = '''static struct gdsc *disp_cc_sm6225_gdscs[] = {
	[MDSS_GDSC] = &mdss_gdsc,
};
'''
    replacement = needle + '''
static const struct qcom_reset_map disp_cc_sm6225_resets[] = {
	[0] = { 0x1000 }, /* MDSS core BCR */
};
'''
    if needle not in s:
	    raise SystemExit("DISPCC gdsc block not found")
    s = s.replace(needle, replacement, 1)
    old = '''	.gdscs = disp_cc_sm6225_gdscs,
	.num_gdscs = ARRAY_SIZE(disp_cc_sm6225_gdscs),
};'''
    new = '''	.gdscs = disp_cc_sm6225_gdscs,
	.num_gdscs = ARRAY_SIZE(disp_cc_sm6225_gdscs),
	.resets = disp_cc_sm6225_resets,
	.num_resets = ARRAY_SIZE(disp_cc_sm6225_resets),
};'''
    if old not in s:
	    raise SystemExit("DISPCC descriptor block not found")
    s = s.replace(old, new, 1)
open(p, 'w').write(s)
PY
cp "$ROOT"/kernel-panel/panel-xiaomi-m84-*.c "$SRC/drivers/gpu/drm/panel/"

PANEL=$SRC/drivers/gpu/drm/panel
if ! grep -q 'PANEL_XIAOMI_M84_35_03_0B' "$PANEL/Kconfig"; then
	cat >"$WORK/panel-kconfig" <<'EOF'

config DRM_PANEL_XIAOMI_M84_35_03_0B
	tristate "Xiaomi M84 35 03 0b (1200x1920) panel"
	depends on DRM && DRM_MIPI_DSI
	depends on BACKLIGHT_CLASS_DEVICE
	help
	  Say Y here if you want to enable support for the Xiaomi M84 35 03 0b
	  panel found in the Redmi Pad SE (xun).

config DRM_PANEL_XIAOMI_M84_36_02_0A
	tristate "Xiaomi M84 36 02 0a (1200x1920) panel"
	depends on DRM && DRM_MIPI_DSI
	depends on BACKLIGHT_CLASS_DEVICE
	help
	  Say Y here if you want to enable support for the Xiaomi M84 36 02 0a
	  panel found in the Redmi Pad SE (xun).

config DRM_PANEL_XIAOMI_M84_42_03_0C
	tristate "Xiaomi M84 42 03 0c (1200x1920) panel"
	depends on DRM && DRM_MIPI_DSI
	depends on BACKLIGHT_CLASS_DEVICE
	help
	  Say Y here if you want to enable support for the Xiaomi M84 42 03 0c
	  panel found in the Redmi Pad SE (xun).
EOF
	python3 - "$PANEL/Kconfig" "$WORK/panel-kconfig" <<'PY'
import sys
kconfig, extra = sys.argv[1], open(sys.argv[2]).read()
text = open(kconfig).read()
idx = text.rfind("endmenu")
open(kconfig, "w").write(text[:idx] + extra + text[idx:])
PY
fi
for p in 35-03-0b 36-02-0a 42-03-0c; do
	sym=$(echo "$p" | tr 'a-z-' 'A-Z_')
	grep -q "panel-xiaomi-m84-$p" "$PANEL/Makefile" ||
		echo "obj-\$(CONFIG_DRM_PANEL_XIAOMI_M84_$sym) += panel-xiaomi-m84-$p.o" >>"$PANEL/Makefile"
done

# --- SH366101 fuel gauge ---------------------------------------------------
cp "$ROOT"/kernel-battery/*.c "$SRC/drivers/power/supply/"
PS=$SRC/drivers/power/supply
if ! grep -q 'SH366101' "$PS/Kconfig"; then
	cat >"$WORK/sh366101-kconfig" <<'EOF2'

config SH366101
	tristate "SinoWealth SH366101 battery fuel gauge"
	depends on I2C
	help
	  Say Y here to enable the SH366101 SBS battery fuel gauge used in the
	  Redmi Pad SE.

EOF2
	python3 - "$PS/Kconfig" "$WORK/sh366101-kconfig" <<'PY'
import sys
kconfig, extra = sys.argv[1], open(sys.argv[2]).read()
text = open(kconfig).read()
idx = text.rfind("endif")
open(kconfig, "w").write(text[:idx] + extra + text[idx:])
PY
fi
grep -q 'sh366101' "$PS/Makefile" ||
	echo 'obj-$(CONFIG_SH366101)	+= sh366101.o' >>"$PS/Makefile"

# --- FS1815 speaker amplifiers --------------------------------------------
cp "$ROOT"/kernel-audio/*.c "$SRC/sound/soc/codecs/"
SC=$SRC/sound/soc/codecs
if ! grep -q 'SND_SOC_FS1815' "$SC/Kconfig"; then
	cat >"$WORK/fs1815-kconfig" <<'EOF2'

config SND_SOC_FS1815
	tristate "Foursemi FS1815 speaker amplifier"
	depends on I2C
	help
	  Say Y here to enable the Foursemi FS1815 speaker amplifier of the
	  Redmi Pad SE. The driver initialises the amplifier from the board
	  preset and leaves it running behind the WCD937x AUX output.

EOF2
	python3 - "$SC/Kconfig" "$WORK/fs1815-kconfig" <<'PY'
import sys
kconfig, extra = sys.argv[1], open(sys.argv[2]).read()
text = open(kconfig).read()
idx = text.rfind("endif")
open(kconfig, "w").write(text[:idx] + extra + text[idx:])
PY
fi
grep -q 'snd-soc-fs1815' "$SC/Makefile" ||
	printf 'snd-soc-fs1815-objs := fs1815.o\nobj-$(CONFIG_SND_SOC_FS1815) += snd-soc-fs1815.o\n' >>"$SC/Makefile"

# --- FT8203 SPI touchscreen ----------------------------------------------
cp "$ROOT"/kernel-touch/*.c "$SRC/drivers/input/touchscreen/"
TS=$SRC/drivers/input/touchscreen
# xun: never put the FT8203 into gesture/low-power mode when the panel blanks
# during screen-off standby; the chip must stay awake so touch survives.
if ! grep -q 'do not put the FT8203 into gesture' "$TS/ft8203-spi.c"; then
	patch -d "$SRC" -p1 -s -N <"$ROOT/patches/ft8203-no-gesture-sleep.patch" || {
		echo "ft8203 no-gesture patch did not apply cleanly" >&2
		exit 1
	}
fi
if ! grep -q 'TOUCHSCREEN_FT8203' "$TS/Kconfig"; then
	cat >"$WORK/ft8203-kconfig" <<'EOF2'

config TOUCHSCREEN_FT8203
	tristate "FocalTech FT8203 SPI touchscreen"
	depends on SPI
	help
	  Say Y here if you want to enable support for the FocalTech FT8203
	  touchscreen controller connected over SPI (Redmi Pad SE).

EOF2
	python3 - "$TS/Kconfig" "$WORK/ft8203-kconfig" <<'PY'
import sys
kconfig, extra = sys.argv[1], open(sys.argv[2]).read()
text = open(kconfig).read()
idx = text.rfind("endif")
open(kconfig, "w").write(text[:idx] + extra + text[idx:])
PY
fi
grep -q 'ft8203-spi' "$TS/Makefile" ||
	echo 'obj-$(CONFIG_TOUCHSCREEN_FT8203)	+= ft8203-spi.o' >>"$TS/Makefile"

grep -q 'sm6225-xiaomi-xun.dtb' "$SRC/$DTS_DIR/Makefile" ||
	echo 'dtb-$(CONFIG_ARCH_QCOM) += sm6225-xiaomi-xun.dtb' >>"$SRC/$DTS_DIR/Makefile"

# --- initramfs ------------------------------------------------------------
# xun: teach the bring-up init to mount the rootfs directly from the SD's
# ext4 partition (p3) instead of a loopback image on exFAT. tapas-bringup is
# fetched by fetch-sources.sh, so the change is kept as a patch here.
if ! grep -q droidspaces-root "$ROOT/tapas-bringup/initramfs/init" 2>/dev/null; then
	patch -d "$ROOT/tapas-bringup" -p1 -s <"$ROOT/patches/initramfs-xun-p3.patch" || {
		echo "ERROR: failed to apply initramfs-xun-p3.patch" >&2
		exit 1
	}
fi
if ! grep -q wifi-init.sh "$ROOT/tapas-bringup/initramfs/init" 2>/dev/null; then
	patch -d "$ROOT/tapas-bringup" -p1 -s <"$ROOT/patches/initramfs-xun-wifi.patch" || {
		echo "ERROR: failed to apply initramfs-xun-wifi.patch" >&2
		exit 1
	}
fi
if ! grep -q '/sd/rootfs.img' "$ROOT/tapas-bringup/initramfs/init" 2>/dev/null; then
	patch -d "$ROOT/tapas-bringup" -p1 -s <"$ROOT/patches/initramfs-xun-ubuntu-img.patch" || {
		echo "ERROR: failed to apply initramfs-xun-ubuntu-img.patch" >&2
		exit 1
	}
fi
# The boot-menu patch later rewrites this to /media/Linux/<distro>/rootfs,
# so accept either spelling (e0f3f6a migrated the path but not this guard).
if ! grep -q 'Ubuntu/rootfs' "$ROOT/tapas-bringup/initramfs/init" 2>/dev/null; then
	patch -d "$ROOT/tapas-bringup" -p1 -s <"$ROOT/patches/initramfs-xun-p91-ubuntu-dir.patch" || {
		echo "ERROR: failed to apply initramfs-xun-p91-ubuntu-dir.patch" >&2
		exit 1
	}
fi
if ! grep -q 'boot menu: enumerating' "$ROOT/tapas-bringup/initramfs/init" 2>/dev/null; then
	patch -d "$ROOT/tapas-bringup" -p1 -s <"$ROOT/patches/initramfs-xun-bootmenu.patch" || {
		echo "ERROR: failed to apply initramfs-xun-bootmenu.patch" >&2
		exit 1
	}
fi
if ! grep -q 'no configfs/gadget' "$ROOT/tapas-bringup/initramfs/init" 2>/dev/null; then
	patch -d "$ROOT/tapas-bringup" -p1 -s <"$ROOT/patches/initramfs-xun-host-only.patch" || {
		echo "ERROR: failed to apply initramfs-xun-host-only.patch" >&2
		exit 1
	}
fi
# xun: mount p91/rootfs from either ext4 or f2fs, and scan distros under
# /media/Linux (survives Android's wipe data).
if ! grep -q 'fs_type()' "$ROOT/tapas-bringup/initramfs/init" 2>/dev/null; then
	patch -d "$ROOT/tapas-bringup" -p1 -s <"$ROOT/patches/initramfs-xun-media-f2fs.patch" || {
		echo "ERROR: failed to apply initramfs-xun-media-f2fs.patch" >&2
		exit 1
	}
fi
BUSYBOX=$ROOT/tools/bin/busybox.static
cat >"$WORK/initramfs.list" <<EOF
dir /bin 755 0 0
file /bin/busybox $BUSYBOX 755 0 0
file /init $ROOT/tapas-bringup/initramfs/init 755 0 0
dir /dev 755 0 0
nod /dev/console 600 0 0 c 5 1
EOF
# The ADSP probes before the rootfs is mounted, so its firmware has to travel
# in the initramfs (compressed inside the kernel image).
FWROOT=$ROOT/firmware/qcom/sm6225/xiaomi/xun
if [ -d "$FWROOT" ]; then
	cat >>"$WORK/initramfs.list" <<'EOF3'
dir /lib 755 0 0
dir /lib/firmware 755 0 0
dir /lib/firmware/qcom 755 0 0
dir /lib/firmware/qcom/sm6225 755 0 0
dir /lib/firmware/qcom/sm6225/xiaomi 755 0 0
dir /lib/firmware/qcom/sm6225/xiaomi/xun 755 0 0
EOF3
	for f in "$FWROOT"/adsp.*; do
		[ -f "$f" ] || continue
		echo "file /lib/firmware/qcom/sm6225/xiaomi/xun/${f##*/} $f 644 0 0" >>"$WORK/initramfs.list"
	done
	# the AudioReach topology is loaded when the card probes, also early
	if [ -f "$ROOT/firmware/qcom/sm4250/SM6225-Xun-tplg.bin" ]; then
		echo 'dir /lib/firmware/qcom/sm4250 755 0 0' >>"$WORK/initramfs.list"
		echo "file /lib/firmware/qcom/sm4250/SM6225-Xun-tplg.bin $ROOT/firmware/qcom/sm4250/SM6225-Xun-tplg.bin 644 0 0" >>"$WORK/initramfs.list"
	fi
fi

# FS1815 smart-amplifier preset container (fs1815 driver, speaker presets)
if [ -f "$ROOT/kernel-audio/fs1815.fsm" ]; then
	echo 'dir /lib/firmware 755 0 0' >>"$WORK/initramfs.list"
	echo "file /lib/firmware/fs1815.fsm $ROOT/kernel-audio/fs1815.fsm 644 0 0" >>"$WORK/initramfs.list"
fi

# ath10k host firmware/board table for WCN3990.  The board table is generated
# from the stock bdwlan.* files during the firmware audit and is copied into
# the initramfs so ath10k can probe before the rootfs is fully online.
ATHROOT="$ROOT/firmware/ath10k/WCN3990/hw1.0/xiaomi-xun"
if [ -d "$ATHROOT" ]; then
	cat >>"$WORK/initramfs.list" <<'EOF4'
dir /lib/firmware/ath10k 755 0 0
dir /lib/firmware/ath10k/WCN3990 755 0 0
dir /lib/firmware/ath10k/WCN3990/hw1.0 755 0 0
dir /lib/firmware/ath10k/WCN3990/hw1.0/xiaomi-xun 755 0 0
EOF4
	for f in board.bin board-2.bin firmware-5.bin; do
		[ -f "$ATHROOT/$f" ] || continue
		echo "file /lib/firmware/ath10k/WCN3990/hw1.0/xiaomi-xun/$f $ATHROOT/$f 644 0 0" >>"$WORK/initramfs.list"
		echo "file /lib/firmware/ath10k/WCN3990/hw1.0/$f $ATHROOT/$f 644 0 0" >>"$WORK/initramfs.list"
	done
fi

# xun: bring wlan0 up from the initramfs.  ath10k (WCN3990) needs the modem
# DSP, which loads wlanmdsp.mbn through rmtfs/tqftpserv.  Stage the modem
# firmware and the two musl daemons in the initramfs so /init can start them
# before switch_root; any distro can then claim the already-created wlan0.
WIFIBIN=$ROOT/initramfs-wifi
if [ -x "$WIFIBIN/rmtfs" ] && [ -x "$WIFIBIN/tqftpserv" ]; then
	cat >>"$WORK/initramfs.list" <<EOF_WIFI
dir /lib 755 0 0
dir /usr 755 0 0
dir /usr/bin 755 0 0
dir /usr/lib 755 0 0
dir /var 755 0 0
dir /var/lib 755 0 0
dir /var/lib/tqftpserv 755 0 0
dir /var/lib/tqftpserv/readwrite 755 0 0
file /lib/ld-musl-aarch64.so.1 $WIFIBIN/ld-musl-aarch64.so.1 755 0 0
file /lib/libc.musl-aarch64.so.1 $WIFIBIN/libc.musl-aarch64.so.1 755 0 0
file /usr/lib/libqrtr.so.1 $WIFIBIN/libqrtr.so.1 755 0 0
file /usr/lib/liblzma.so.5 $WIFIBIN/liblzma.so.5 755 0 0
file /usr/lib/libzstd.so.1 $WIFIBIN/libzstd.so.1 755 0 0
file /usr/bin/rmtfs $WIFIBIN/rmtfs 755 0 0
file /usr/bin/tqftpserv $WIFIBIN/tqftpserv 755 0 0
file /wifi-init.sh $WIFIBIN/wifi-init.sh 755 0 0
EOF_WIFI
	for f in "$FWROOT"/modem.mdt "$FWROOT"/modem.b* "$FWROOT"/wlanmdsp.mbn "$FWROOT"/bdwlan.*; do
		[ -f "$f" ] || continue
		echo "file /lib/firmware/qcom/sm6225/xiaomi/xun/${f##*/} $f 644 0 0" >>"$WORK/initramfs.list"
	done
	# xun boot menu key reader (Volume Up/Down + Power)
	if [ -x "$ROOT/initramfs-keymenu/xun-keymenu" ]; then
		echo "file /usr/bin/xun-keymenu $ROOT/initramfs-keymenu/xun-keymenu 755 0 0" >>"$WORK/initramfs.list"
	fi
	# The FT8203 touch firmware is also built into the kernel (CONFIG_EXTRA_FIRMWARE),
	# but stage it here too so request_firmware resolves it from the initramfs.
	for f in "$ROOT/firmware"/focaltech_ts_fw_*_ft8203.bin; do
		[ -f "$f" ] || continue
		echo "file /lib/firmware/${f##*/} $f 644 0 0" >>"$WORK/initramfs.list"
	done
fi

# Qualcomm Venus video firmware. Keep it in the kernel initramfs because the
# codec may probe before Alpine's root filesystem is mounted.
VENUSROOT="$ROOT/firmware/qcom/sm6225/xiaomi/xun"
if [ -f "$VENUSROOT/venus.mbn" ]; then
	# The qcom-venus driver requests qcom/venus-6.0/venus.mbn on xun
	# (the sm6225 Venus firmware generation), so stage it there.
	cat >>"$WORK/initramfs.list" <<'EOF5'
dir /lib/firmware/qcom 755 0 0
dir /lib/firmware/qcom/venus-6.0 755 0 0
EOF5
	echo "file /lib/firmware/qcom/venus-6.0/venus.mbn $VENUSROOT/venus.mbn 644 0 0" >>"$WORK/initramfs.list"
fi

# --- config --------------------------------------------------------------
mkdir -p "$KO"
[ -f "$KO/.config" ] || cp "$ROOT"/tapas-bringup/config/base.config "$KO/.config"
# The fragment is merged on every build so edits to it take effect; the
# fragment names the firmware directory of this checkout.
sed "s|@BUILD_DIR@|$ROOT|" "$ROOT"/config/xun.config >"$WORK/xun-fragment.config"
cat "$ROOT"/tapas-bringup/config/tapas.config "$WORK/xun-fragment.config" >"$WORK/xun.config"
echo "CONFIG_INITRAMFS_SOURCE=\"$WORK/initramfs.list\"" >>"$WORK/xun.config"
"$SRC/scripts/kconfig/merge_config.sh" -m -O "$KO" "$KO/.config" "$WORK/xun.config"
make -C "$SRC" O="$KO" ARCH=arm64 LLVM=1 olddefconfig
grep -v '^#' "$WORK/xun.config" | grep . | while IFS= read -r opt; do
	grep -qxF "$opt" "$KO/.config" || echo "warning: not applied: $opt" >&2
done

# --- build ---------------------------------------------------------------
make -C "$SRC" O="$KO" ARCH=arm64 LLVM=1 -j"$(nproc)" Image qcom/sm6225-xiaomi-xun.dtb
ls -l "$KO/arch/arm64/boot/Image" "$KO/$DTS_DIR/sm6225-xiaomi-xun.dtb"

# Omarchy aarch64 patches (from omacom/omarchy-pkgs, 7.3.6 -> our 7.3.5).
# Applied in the project's order; each has a guard so re-runs are safe.
if ! grep -q 'video_stop_subdevices' "$SRC/drivers/media/platform/qcom/camss/camss-video.c"; then
	for p in omarchy-2123-media-qcom-camss-unwind-failed-stream-starts.patch \
	         omarchy-2145-drm-msm-dpu-Reassert-core-clock-rate-on-runtime-resu.patch \
	         omarchy-2208-i2c-qcom-cci-Reset-the-controller-when-it-resumes.patch \
	         omarchy-2209-i2c-qcom-cci-Suspend-the-controller-50-ms-after-the-last-transfer.patch \
	         omarchy-0110-bore-7.0.1.patch \
	         omarchy-0130-sched-detach-tasks.patch \
	         omarchy-0140-sched-always-inline.patch \
	         omarchy-0146-sched-fair-revert-default-cgroup-mode-concur.patch \
	         omarchy-0147-sched-fair-reweight-current-task-at-enqueue.patch \
	         omarchy-0149-sched-cache-ignore-non-fair-current-in-alb-break-llc.patch \
	         omarchy-0150-adios-3.3.0r2.patch \
	         omarchy-0151-sched-eevdf-fix-vprot-across-reweighting.patch \
	         omarchy-0152-sched-fair-reweight-current-task-only-for-a-common-cgroup.patch \
	         omarchy-0153-sched-fair-reweight-current-task-at-dequeue-and-weight-change.patch \
	         omarchy-0154-sched-fair-limit-positive-lag-of-delayed-wakeup.patch; do
		patch -d "$SRC" -p1 -s -N <"$ROOT/patches/$p" || {
			echo "omarchy patch $p did not apply cleanly" >&2
			exit 1
		}
	done
fi

# --- boot image v4 -------------------------------------------------------
# Use the original tapas shim payload. It is the known-good ABL handoff path;
# xun-specific kernel/DTB/initramfs content is packed after this shim.
if [ ! -f "$WORK/shim.bin" ]; then
	python3 - "$ROOT/tapas-images/boot-tapas-safe.img" "$WORK/shim.bin" <<'EOF'
import struct, sys
img = open(sys.argv[1], "rb").read()
ksize = struct.unpack_from("<I", img, 8)[0]
payload = img[4096:4096 + ksize]
open(sys.argv[2], "wb").write(payload[:0x1000])
EOF
fi
: >"$WORK/empty-list"
(cd "$WORK" && find empty -type f >/dev/null 2>&1 || true)
mkdir -p "$WORK/empty"
(cd "$WORK/empty" && find . | cpio -o -H newc -R 0:0 --quiet | gzip -9n) >"$WORK/empty.cpio.gz"
python3 "$ROOT/tapas-bringup/scripts/pack-shim.py" "$WORK/shim.bin" \
	"$KO/$DTS_DIR/sm6225-xiaomi-xun.dtb" "$KO/arch/arm64/boot/Image" "$WORK/shim-xun.bin"
python3 "$ROOT/tapas-bringup/scripts/mkbootimg.py" --header_version 4 \
	--kernel "$WORK/shim-xun.bin" --ramdisk "$WORK/empty.cpio.gz" \
	--os_version 13.0.0 --os_patch_level 2026-10 \
	--cmdline "mem_sleep_default=s2idle" --output "$OUT/boot-xun.img" | tail -1
ls -l "$OUT/boot-xun.img"
