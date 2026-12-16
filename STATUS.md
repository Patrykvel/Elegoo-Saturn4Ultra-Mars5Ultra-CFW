# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.3.6` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, `HAS_HEATER=0`, FPGA UV `hw_id=4`)
**Project plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs:** [`docs/printers/README.md`](docs/printers/README.md)

## Supported Targets (6/6 Complete)
- `s4u12k_revB` (`V1.5.4B`, `3ds006s`, `11520×5120`, FPGA UV `hw_id=4`, no heater) — **active test build** (`VARIANT=normal`)
- `s4u12k_revA` (`V1.5.3`, `3ds006`, `11520×5120`, SoC UV `hw_id=0`, no heater) — supported
- `s4u16k_revA` (`V1.5.9`, `3dbs009`, `15120×6230`, SoC UV `hw_id=0`, heater) — supported
- `s4u16k_revB` (`V1.5.7B`, `3dbs009s`, `15120×6230`, FPGA UV `hw_id=4`, heater) — supported
- `m5u_revA` (`V1.4.3`, `3ds006`, `8520×4320`, SoC UV `hw_id=0`, no heater) — supported (`203/203` sigs, cross-built)
- `m5u_revB` (`V1.5.1B`, `3ds006s`, `8520×4320`, FPGA UV `hw_id=4`, no heater) — supported (`203/203` sigs, cross-built)

## Recently Completed *(keep last 3–5; full history in git log)*
- **RELEASE V1.3.6 — `ui_param_ref.bin` & `wlan_entry` Guard, 1-Click Diagnostic Logs Bundle & Opt-in Elegoo Cloud Toggle (`hook.sh`, `machlib.tcl`, `machguard.tcl`, `machwatch.sh`, `sgwebd.tcl`, `mods/src/www/`):**
  - Added `/customer/mod/cloud_enable` flag (default OFF = cloud/OTA blocked), `GET/POST /api/cloud` in `sgwebd.tcl` (live unmount/remount of `/config/hosts` and removal/restoration of `blackhole` routes without reboot), and **Elegoo Cloud (Matrix mobile app)** switch (`#cloudsw`) with OTA warning confirmation in `Diagnostics & Services` (Issue #2).
  - Guarded `/media/mmcblk0p1/ui_param_ref.bin` (`param_read`/`ui_read` CRC-16/KERMIT validation, rolling backups `p1/mg/u*.bin` + `p2/ui/u*.bin`, `wlan_entry` mirror `p1/mg/wlan_last.bin`, `sync` on restore) and added 1-click **Diagnostic logs bundle** (`GET /api/diag` + `Download logs…` button) (Issue #1).
  - Built & published `v1.3.6` WebGUI update bundles (`cfw_update_<target>.tar.gz` + `MD5SUMS`) across all 6 targets.
- **Live Print Verification & Geometry Gate `nopeel` Fix (`sgpeel.c`, `sgpeeltest.c`, `tools/analysis/dl_report.py`, `tools/analysis/peel_report.py`):**
  - Verified live 278-layer `_cfw_calibration.goo` print on `s4u12k_revB`: Multi Exposure (`1.6/1.7 s`), `chord_mm`/`mono`, buoyancy-compensated `cfg_pmin` (`562.3→321.3 g`), Dynamic Lift ramp (`10→70°/s`), and Dynamic Wait (`278/278` settled, `0.70 s` median on islands) all confirmed working.
  - Fixed `sgpeel.c` (`sp_det_start`): when `vis_mode=1`, `zones >= 2`, `mono < 0.15`, and `!auto_slow`, relax `nopeel_deg` to `0.75 * geom_deg` alongside `vfast_gate` (eliminates `+11°` overshoot to `58–60.5°` on low-force `nopeel` layers while preserving `gate_deg`); added `test_multipart_island_nopeel_relaxed` in `sgpeeltest.c` and fixed CSV description-row skipping in `dl_report.py`/`peel_report.py`. Verified `libsgtap.stripped.so` (`193685a4e0e6c43055cea86962940ff0`), `sgwebd.tcl`, and `index.html` match `/customer/mod/` on `192.168.1.42` byte-for-byte.
- **6-Zone Exposure Calibration Studio & Browser STL→`.goo` Slicer (`sgmxmask.h`, `sgmx.c`, `sgdisp.c`, `sgweb.c`, `sgwebd.tcl`, `mods/src/www/js/12_calibration.js`, live-verified on `s4u12k_revB`):**
  - Extended RLE masker (`mxm_build6`/`mxm_content6`/`mxm_plan6`) and Multi Exposure (`mx set6 T1..T6 MIRX MIRY`) from 4 to **6 zones (`3×2`)** with automatic post-job off + **Resin Profile auto-restore** (`mx_prev_rp`), plus on-demand **`lcdclean NZ MASK UV SECS`** selective zone vat-clean.
  - Added full **Calibration** tab (`1/2/3/4/6` tiles with 2 mm margin auto-fit, middle-anchored editable exposure table, client-side binary/ASCII `.stl` scanline slicer + `.goo` disk/printer `/api/pfile` tiler, rounded **Side Nameplate Tab** fused 0.1 mm to the exact contacting edge height with `+0.80 mm` raised top-face text on normal layers, interactive **Spot Clean Zones** selector, and 1-click upload + auto-print); hid redundant standalone `Multi Exposure` sub-tab in `Files & Exposure`.
- **Dynamic Motion 3.0 Geometry & Optical Bundle + Hover Tooltips & CSS Zoom Removal (`sglayer.c`, `sgdl.c`, `sgpeel.c`, `sgtilt.c`, `sgwait.c`, `sgexpo.c`, `sgwebd.tcl`, `mods/src/www/`, live-deployed to `s4u12k_revB`, committed locally):**
  - Crisp `640×360` live layer preview (`imageSmoothingEnabled = false`) + native-resolution area-weighted chord (`w_chord_mm`) & monolith factor (`mono` 0..1) wired into `sgdl.c` (`eff_cm2` feed-forward), `sgpeel.c` (`sp_geom_angle` island speedup + `dl_peak` freeze after `snap_fired`), `sgwait.c` (support-island `min_wait` floor cap), `peel_log.csv`, and WebGUI `Area` pill (`Islands / Mixed / Solid`).
  - Surgical **Auto-Slow on area jump** (`#dlas` toggle, default ON, lowers only `start_ds` with closed-loop `< 55%` early-exit) + **Geometry Gate synergy** (`sgpeel.c`/`sgtilt.c`: guards single-part stop angle on Auto-Slow jump layers, relaxes multi-part support `vfast_gate` to `0.75 × geom_deg` when `mono < 0.15`).
  - Placed `Auto-Slow on area jump` directly under `Dynamic Lift` header and `Geometry gate` + `Snap-off finish` side-by-side under `Dynamic Tilt` header (all instant-apply with parent-mode auto-disable, clean `Tilt Speed` tab). *(live-deployed to `192.168.1.42`, committed locally)*
  - Per-resin **UV Power %** (`30–100%`) column in Resin Profiles (`sgexpo.c` safe `SG_DSP_PWM` lowering across Rev A/B + `sgwebd.tcl` + `#rptab`).
  - Cursor-anchored, hover-persistent dark tooltips (`#sgtip`) across 33 toggleable WebGUI features and removed non-standard `body { zoom: 1.25; }`.
- **CFW Builder V2 (6-Target WebGUI V1.35 Theme) + Mars 5 Ultra Naming & Shadow (`tools/win_builder/`, `tools/build_release_patches.py`, `tools/build_mod.sh`, `mods/src/www/js/01_core.js`):** Redesigned Windows CFW Builder to match V1.35 WebGUI slate-navy palette (+ Dark/Light toggle, custom `icon.ico`, `Supported (6)` modal, `Open WebGUI` shortcut); renamed to `Saturn 4 Ultra & Mars 5 Ultra CFW Builder`; added Mars 5 Ultra `EXPERIMENTAL` banner, WebGUI header/title from `/customer/mod/TARGET`, and `mods/release/shadow_m5u`.
- **RELEASE V1.35 — Full 4-Tab WebGUI Redesign, Mechanical Vat+Cam Diagrams & Dynamic Tilt `Snap-off finish` (`mods/src/www/`, `sgpeel.c`, `sgtilt.c`, `sgwebd.tcl`):** Rebalanced all 4 tabs, added opt-in **Snap-off finish** (`#spsnap`, final `12°` `vfast` burst), and published `v1.35` WebGUI bundles across all 6 targets.
- **RELEASE V1.31 — Plate Control Card in Overview & Layout/Chart Polish (`sgheat.c`, `sgweb.c`, `sgwebd.tcl`, `mods/src/www/`):** Added manual Z-axis Plate Control card (`#platecard`) with `100/10/1/0.1 mm` steps, `Top`, `Floor`, and `Stop`.
- **RELEASE V1.30 — Modular WebGUI, Tabbed Dark Multi-Accent Dashboard, 4 Hz Live/Per-Layer Force Chart & Buoyancy Compensation:** Split `index.html` into `mods/src/www/`, added 4-tab layout, 4 Hz live chart, and submerged-plate buoyancy compensation.

## Known Gaps
- **Mars 5 Ultra (`m5u_revA` / `m5u_revB`):** First live print check pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. **Live Print Verification (`s4u12k_revB`):** Run a real print on `192.168.1.42` after power cycle to verify `640×360` preview, `chord_mm`/`mono` in `peel_log.csv`, Auto-Slow transitions, and Resin Profile `UV %`.
2. **Push & Release (when requested):** Push local commits to `main` and package multi-target WebGUI bundles when ready.
