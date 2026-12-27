---
name: add-target-address
description: Checklist for adding a new printer model, board revision, or stock firmware target (sgaddr.h, targets.py, patch_cpu.py, patch_cs1237.py, check_addrs.py, docs, fleet lists).
---

# Add a New Target (printer / revision / firmware)

Base procedure: `docs/printers/README.md` §4. This skill adds the full touchpoint list and the safety gates. A target is identified by 5 fields and must **never** be cross-flashed (`AGENTS.md` Hard Safety #6).

## 0. Preconditions

- Stock `.bin` is on a native Linux ext4 path (not NTFS): `python3 tools/unpack.py work/<stock>.bin work/<dir> --extract-fs`. Do not commit it (Elegoo file).
- Read `docs/printers/README.md` (capability matrix, Feature Impact Map) and the closest existing profile `docs/printers/<model>.md`.

## 1. Survey Identity and Hardware

Record from `work/<dir>/`: `manifest.json` (`source_md5`, `source_size`), `script.txt` (`#upgrade_bin_version`, `cbd_board_name`), `sha256sum fs/customer/resources/chitu`.
Determine the `SG_*` capabilities:
- Heater present (`SG_HAS_HEATER`), gauge type (`cs1237.ko` in `fs/miservice/modules/4.9.84/` + its MD5 vs `/dev/ttyS1`),
- UV PWM channel (`pwm_tbl`: `hw_id <= 3` SoC vs `>= 4` FPGA `SG_DSP_PWM_GET`),
- LCD resolution (`SG_LCD_W`/`H`), physical active area (`SG_LCD_MM_W`/`H` for non-square pixel math in `sgefcalg.h`/`sgxyalg.h`/`sglayer.c`), stream orientation (`SG_STREAM_MIRX`/`MIRY`), and `exposure_test_image0.bin` header (`+0x08` width/height, `+0x30` RLE max run `SG_RLE_MAXRUN`),
- Z travel, flex plate defaults (`SG_FX_*`), buoyancy floor `SG_PEEL_PEAKMIN` (calibrate from a real print later; mark as unverified until then).

## 2. Find the Addresses

Use the nearest existing target as the template. Locate each patch point in the new `chitu` by matching the **signature words** of the old target (`tools/re/ax.py`, `tools/re/tx.py`; text vaddr `0x10000` = file offset 0, ARM/Thumb xrefs). Offsets relative to `SG_PO_ZT` and similar anchors often carry over. Never guess an address: if a word does not match, the point is not found yet.

## 3. Touchpoints (all of them)

| File | Change |
|---|---|
| `tools/targets.py` | new registry entry (id, label, model, revision, fw_version, board_name, stock_md5, stock_size, chitu_sha256, `has_heater`, `cpu_patch`, `has_aa`, `has_multiexpo`, `cflag`, `lcd_w/h`, `z_max_mm`) |
| `mods/src/sgtap/sgaddr.h` | header comment line, new `#elif defined(SGTAP_TARGET_<ID>)` block with every `SG_*` macro (incl. `SG_LCD_MM_W/H`, `SG_STREAM_MIRX/Y`), offsets, and **all** `*_sig_target[]` tables (`fan`, `dsp`, `e`, `zl`, `w`, `h`, `t`, `tp`, `tr`, `vat`, …) |
| `tools/analysis/check_addrs.py` | `DEFAULT_CASES` entry + `BRANCH_PATTERNS` regex for the new block (mind `#if/#elif/#else` order) |
| `tools/patch_cpu.py` | `chitu` SHA-256 profile for the UI busy-loop patch |
| `tools/patch_cs1237.py` | if target uses `cs1237.ko`, verify its MD5 matches `STOCK_MD5` (`77367f47c927e6d38be9241c798807df`) or add a verified site profile for the IRQ-safe patch |
| `docs/printers/<model>.md`, `docs/printers/README.md` | profile doc, target table row, capability matrix |
| `docs/BUILDING.md`, `docs/stock_checksums.txt`, `docs/ARCHITECTURE.md` | target tables / checksums |
| `AGENTS.md` (Targets line), `README.md`, `docs/plans/project-plan.md` | target lists |
| `.agents/skills/{cfw-feature,live-deploy,release-fleet,build-test-image}/SKILL.md`, `tools/deploy_live.py`, `tools/build_release_patches.py`, `.github/workflows/publish-updates.yml`, `tools/ota_proxy/` | fleet loops, target maps, OTA manifest publishing |

Then run `grep -rIl '<newest_existing_target_id>' . --exclude-dir={work,build,out,.git,backups,node_modules}` and handle every hit that enumerates targets (the list above may be stale).

## 4. Verify (all must pass before any image is built)

1. `python3 tools/analysis/check_addrs.py` → 100 % signature match for the new target **and** no regression on the others.
2. `WORK=work/<dir> AA=1 tools/build_sgtap.sh` and, if `has_aa=0` or `sgnoaa.c` is involved, `AA=0`; zero warnings.
3. `tools/targets.py detect work/<dir>` returns the new id (5-field match).
4. Image build with `tools/build_mod.sh` (outside sandbox) only after the user approves; then verify the `MD5SUMS` on the USB stick before flashing.
5. `m5u_*`-style display name: confirm what `/customer/mod/TARGET` shows.

## 5. First Live Check (owner approval required)

Use `live-deploy`. Start with an observe-only build (`READONLY=1 tools/build_sgtap.sh`), check `live.json` for module `null` states (a failed signature switches a module off silently), then a short real print and `analyze-print-logs`. Record unverified constants in the profile doc and `STATUS.md` Known Gaps.
