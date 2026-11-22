# Rebase: xun-all-changes.patch (7.2.1) onto stable 7.3.5

> **This rebase is DONE** — 7.3.5 is the permanent kernel (see "STATUS" at the
> end of this file and `docs/KERNEL-PROVENANCE.md`). The tables below document
> the initial 7.2.1 → 7.3.5 compatibility test.

Tested 2026-11-22 with `patch -p1 --dry-run` of
`build/patches/xun-all-changes.patch` against vanilla **7.3.5**
(downloaded from `https://mirrors.tuna.tsinghua.edu.cn/kernel/v7.x/linux-7.3.5.tar.xz`).

## Result: 231/239 files clean, 5 files with 8 failed hunks

| Metric | Value |
|---|---|
| Files checked | 239 |
| Files with ≥1 failed hunk | 5 |
| Total failed hunks | 8 |
| Hunks applied with fuzz | 2 |
| Missing files / reversed hunks | 0 |

Most hunks apply with small line offsets (0 to +245 lines) — the 7.2.1 → 7.3.5
changes are mostly context shifts, not conflicting edits.

## The 5 files that need manual rebase

| File | Hunk | Nature |
|---|---|---|
| `drivers/remoteproc/qcom_common.c` | Hunk #1 | Debug `pr_err()` lines in glink subdev setup (non-functional) |
| `drivers/soc/qcom/mdt_loader.c` | Hunk #1 | Debug `dev_info()` line in PAS mem setup (non-functional) |
| `drivers/soc/qcom/ubwc_config.c` | Hunk #1 | Add `{ .compatible = "qcom,sm6225", .data = &sm6115_data }` — **functional**, needs rebase (7.3.5 renamed data structs e.g. `&ubwc_1_0_hbb14` and reordered lines) |
| `sound/soc/codecs/lpass-rx-macro.c` | Hunk #1 | `TEMP-HOLD` `pm_runtime_get_sync()` workaround for idle suspend (temporary) |
| `sound/soc/codecs/lpass-tx-macro.c` | Hunk #1 | Same `TEMP-HOLD` workaround |

None of the failed hunks are in the core SM6225 enablement (DTS, clocks, DPU/DSI/DSC,
GPU, touch, PMIC, charger, fuel gauge, qdsp6 audio topology) — those all applied
cleanly. 7.3.5 does **not** already contain these changes (verified), so the fixes
must be re-applied manually, not dropped.

## Conclusion

## STATUS: REBASE COMPLETED — 7.3.5 is now permanent (commit `fe7aa21`)

The 5 conflicting files were resolved and the port was rebased:

| File | Resolution in the final 7.3.5 patch |
|---|---|
| `arch/arm64/boot/dts/qcom/Makefile` | Added `sm6225-xiaomi-xun.dtb` line at the new end of file |
| `drivers/soc/qcom/ubwc_config.c` | `qcom,sm6225` compatible added using the renamed struct `&ubwc_1_0_hbb14` (was `&sm6115_data` in 7.2.1) |
| `drivers/remoteproc/qcom_common.c` | Debug `pr_err()` hunk **dropped** (non-functional) |
| `drivers/soc/qcom/mdt_loader.c` | Debug `dev_info()` hunk **dropped** (non-functional) |
| `sound/soc/codecs/lpass-{rx,tx,va}-macro.c` | `TEMP-HOLD` hunks **dropped** — 7.3.5 upstream already has the correct `devm_pm_runtime_enable()` + `pm_runtime_resume_and_get()` pattern |
| `drivers/input/touchscreen/ft3418_i2c/include/firmware/fw_sample.h` | Copied into the source tree (the old diff missed this new header; build failed with `file not found` until fixed) |

The regenerated `build/patches/xun-all-changes.patch` is **5.3 MB / 272 files**,
applies to vanilla 7.3.5 with **0 failed hunks, 0 fuzz** (verified with
`patch -p1 --dry-run`), and is applied by `build/build-xun.sh` as the single patch
step. The build script and `fetch-sources.sh` were updated to 7.3.5 (commit
`fe7aa21`), a fresh `boot-xun.img` was built and **flashed to boot_b**, and the
tablet was verified booting `7.3.5-xun` with WiFi, ath10k firmware, initramfs and
USB host mode working.

Note: kernel.org 7.2 series is EOL (7.2.15); stable is 7.3.5, mainline 7.4-rc3.
A future 7.4 move would repeat this same process against the new mainline.
