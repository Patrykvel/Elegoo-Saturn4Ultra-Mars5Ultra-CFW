# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.20` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, `HAS_HEATER=0`, FPGA UV `hw_id=4`)
**Project plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs:** [`docs/printers/README.md`](docs/printers/README.md)

## Supported Targets (6/6 Complete)
- `s4u12k_revB` (`V1.5.4B`, `3ds006s`, `11520×5120`, FPGA UV `hw_id=4`, no heater) — **active test build** (`VARIANT=normal`)
- `s4u12k_revA` (`V1.5.3`, `3ds006`, `11520×5120`, SoC UV `hw_id=0`, no heater) — supported
- `s4u16k_revA` (`V1.5.9`, `3dbs009`, `15120×6230`, SoC UV `hw_id=0`, heater) — supported
- `s4u16k_revB` (`V1.5.7B`, `3dbs009s`, `15120×6230`, FPGA UV `hw_id=4`, heater) — supported
- `m5u_revA` (`V1.4.3`, `3ds006`, `8520×4320`, SoC UV `hw_id=0`, no heater) — supported (`203/203` sigs, cross-built)
- `m5u_revB` (`V1.5.1B`, `3ds006s`, `8520×4320`, FPGA UV `hw_id=4`, no heater) — supported (`203/203` sigs, cross-built)

## Recently Completed *(keep last 3–5; full history in git log)*
- **RELEASE V1.30 — Modular WebGUI, Tabbed Dark Multi-Accent Dashboard, 4 Hz Live/Per-Layer Force Chart & Reliability Fixes:** Split `index.html` into `mods/src/www/` + `tools/build_www.py` (wired into `tools/build_mod.sh`); redesigned dashboard with 4 tabs (`Overview` / `Print Tuning` / `Files & Exposure` / `System`), Elegoo-style SVG favicon, Concepts3D-inspired multi-accent palette, universal persistent `Hide/Show` (`sgFolded`/`sgClosed`) + drag-and-drop card reordering (`sgOrder`), `380 px` Force chart with `Live` ↔ `Per Layer (g + cm²)`, `Wait Zoom (±150 g)` + `DW ±grad` band, `+g/-g` gradient fill, layer boundary labels (`L10…`), live closed-loop pills (`Area`, `Dynamic Lift`, `Dynamic Tilt`), `Pause`, `DL limit`, `DW settled`, clock-step auto-reset, and heater-less right-axis cleanup; upgraded `libsgtap.so` to `4 Hz` (`250 ms`) `live.json` with exact `25 ms` per-sample `phase`/`layer` tags and fixed `uint64_t` timestamp underflow in `sgweb.c`; added `docs/chart_preview.html` and updated `README.md` with 4 high-res PNG UI screenshots. Built & published `v1.30` across all 6 targets.
- **Live Chart 40 Hz Overlap (`LIVE_N=80`), Post-Print Fan Restart Fix, Wait Guard Removal & Dynamic Lift UI Cleanup (`sgweb.c`, `sglog.c`, `sgfan.c`, `sgwait.c`, `index.html`):** Expanded `LIVE_N` to `80` (`~2 s` at 40 Hz, `buf[16384]`) on CS1237 targets so fast lift peaks never drop samples on the dashboard chart; tracked `last layer` / `print complete` / `rtm_machine_status_unregister` in `sglog.c` so `sgfan.c` never restarts the UV fan during `chitu`'s ~36 s post-print cloud-report timeout; removed the redundant `150 ms` `W_GUARD_US` delay in `sgwait.c` (since OLS + `rms_rate` already rejects motor-stop vibration); and removed the duplicate `#dlon` toggle row completely from `index.html`.
- **CS1237 Glitch Filter, Global Dynamic Wait Priority, Layer-0 Resin Profile, Quiet Tilt Boot Persistence & 69-Field Profile Parser (`sglog.c`, `sgwait.c`, `sgexpo.c`, `sgtilt.c`, `index.html`):** Upgraded CS1237 filter to 2-stage ramp-aware 10-sample (`250 ms`) hold-off + 1-sample (`25 ms`) recursive `median3`; made Dynamic Wait `Max wait` override both slicer and Resin Profile wait times when active; fixed `rp_track()` (`rp.prev_layer >= 0`) for Layer-0 `.goo` resin profile matching; guarded `qt_tick()` with `csvdir_ready()` + `fsync()` so `QUIETTILT` persists across power cycles; and added 69-field Variant B support to `snapParse()` in `index.html`. Verified across all 6 `AA=1` ARM `glibc 2.28` builds.
- **5-Step Strain-Gauge & Build-Plate Calibration Wizard + First-Run GUI Prompt:**
  - 5-step wizard (`index.html`, `sgwebd.tcl`, `sgweb.c`, `sgpeel.c`, `sgtilt.c`) persisting `sglog/PLATE` and `sglog/K`, deriving `peak_min = clamp(0.27 × plate_g, 80, 800)` with first-run prompt and `POST /api/calskip`.
- **Mars 5 Ultra (Rev A `V1.4.3` & Rev B `V1.5.1B`) Port, `SG_*` Capability Abstraction & `docs/printers/` Suite:**
  - Abstracted all hardware differences behind `SG_*` macros in `sgaddr.h`, added `m5u_revA` & `m5u_revB` (`1,312/1,312` sig words across 6 binaries), and created `docs/printers/*.md`.

## Known Gaps
- **Mars 5 Ultra (`m5u_revA` / `m5u_revB`):** First live print check pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. **Live Printer Test (`s4u12k_revB`):** Upload updated `libsgtap.so` + `index.html` (or build WebGUI update bundle) and verify the new tabbed dashboard, 4 Hz chart, and `Per Layer` view on the printer.
2. **Mars 5 Ultra Test Images:** Build full `ChituUpgrade.bin` / `cfw_update_m5u_*.tar.gz` bundles when a physical Mars 5 Ultra unit is ready for testing.
