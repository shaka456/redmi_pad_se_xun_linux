# Rebase test: xun-all-changes.patch (7.2.1) onto stable 7.3.5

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

Upgrading the xun kernel from 7.2.1 to 7.3.5 is **feasible with moderate effort**:
- 231 files apply automatically.
- 5 files / 8 hunks need manual rebasing (3 are debug/TEMP workarounds that could
  simply be dropped; 2 — `ubwc_config.c` and possibly the runtime-PM holds —
  need a real port to the renamed 7.3.5 APIs).
- Recommend doing the rebase on a branch, then rebuilding the boot image and
  re-testing audio (especially the TEMP-HOLD suspend workaround) and display (UBWC).

Note: kernel.org 7.2 series is EOL (7.2.15); stable is 7.3.5, mainline 7.4-rc3.
