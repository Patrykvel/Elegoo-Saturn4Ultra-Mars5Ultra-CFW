# Project Plan (`saturn-4-Ultra-12K-16K-CFW`)

Single high-level architecture and roadmap reference for the Elegoo Saturn 4 Ultra (12K/16K) & Mars 5 Ultra custom firmware.
Session-to-session progress, active work, and next steps are tracked exclusively in [`STATUS.md`](../STATUS.md).

---

## 1. Safety & Platform Invariants

- **Customer-volume-only CFW:** Only the `customer` UBI volume may be modified. Never modify CIS, IPL, IPL_CUST, U-Boot, partition layout, kernel, or `rootfs`. No `fw_setenv` outside `mods/customer/mod/stock_restore.sh`.
- **No cross-flashing:** Never flash an image built for one board/firmware revision onto another.
- **Native C (`mods/src/sgtap/`):** Cross-compile with `arm-linux-gnueabihf-gcc` against target glibc 2.28 (32-bit `time_t`/`off_t`, zero warnings, `fork`-safe, no `strtol`/`strtoull`/`atoi`/`sscanf`/`scanf`).
- **Runtime safety:** Every memory-patching module validates fixed `*_sig[]` machine-code words at startup (disabling itself on mismatch) and honors `/customer/mod/<module>_disable` kill switches.
- **Live printer actions:** Require explicit user approval; replacing `libsgtap.so` requires a full power cycle.

---

## 2. Multi-Target Firmware & Capability Architecture (Complete — 6/6 Targets)

The build system (`tools/targets.py` → `tools/build_mod.sh`) strictly verifies 5 identity fields (`chitu` SHA-256, stock image MD5, stock image size, `cbd_board_name`, and `#upgrade_bin_version`) and fails loudly on any mismatch. Per-printer specifications and the Feature Impact Map live in [`docs/printers/README.md`](../docs/printers/README.md):

| Target | Printer & Rev | Stock FW | Board ID | LCD | Z Max | Vat Heater | UV PWM |
|---|---|---|---|---|---|---|---|
| `s4u16k_revA` | Saturn 4 Ultra 16K Rev A | `V1.5.9` | `zhinengpai-3dbs009` | `15120×6230` | `220 mm` | Yes (`HAS_HEATER=1`) | SoC `pwm0` (`hw_id=0`) |
| `s4u16k_revB` | Saturn 4 Ultra 16K Rev B | `V1.5.7B` | `zhinengpai-3dbs009s` | `15120×6230` | `220 mm` | Yes (`HAS_HEATER=1`) | FPGA PWM0 (`hw_id=4`, `SG_DSP_PWM_GET`) |
| `s4u12k_revA` | Saturn 4 Ultra 12K Rev A | `V1.5.3` | `zhinengpai-3ds006` | `11520×5120` | `220 mm` | No (`HAS_HEATER=0`) | SoC `pwm0` (`hw_id=0`) |
| `s4u12k_revB` | Saturn 4 Ultra 12K Rev B | `V1.5.4B` | `zhinengpai-3ds006s` | `11520×5120` | `220 mm` | No (`HAS_HEATER=0`) | FPGA PWM0 (`hw_id=4`, `SG_DSP_PWM_GET`) |
| `m5u_revA` | Mars 5 Ultra Rev A | `V1.4.3` | `zhinengpai-3ds006` | `8520×4320` | `165 mm` | No (`HAS_HEATER=0`) | SoC `pwm0` (`hw_id=0`) |
| `m5u_revB` | Mars 5 Ultra Rev B | `V1.5.1B` | `zhinengpai-3ds006s` | `8520×4320` | `165 mm` | No (`HAS_HEATER=0`) | FPGA PWM0 (`hw_id=4`, `SG_DSP_PWM_GET`) |

- **Capability contract (`SG_*`):** Feature modules never check printer model `#ifdef`s; `mods/src/sgtap/sgaddr.h` defines explicit capabilities (`SG_HAS_HEATER`, `SG_GAUGE_CS1237`, `SG_UV_PWM_FPGA`, `SG_SPI_RAW_STREAM`, `SG_LCD_*`, `SG_RLE_MAXRUN`, `SG_Z_MAX_MM`, `SG_PEEL_PEAKMIN`, `SG_FX_*`).
- **Verification:** `python3 tools/analysis/check_addrs.py` validates 100% of signature words and ramp instructions across all six `chitu` binaries (**1,312/1,312 words**).
- **CPU busy-loop patch (`tools/patch_cpu.py`):** Supports all 6 stock `chitu` SHA-256 hashes (UI sleep, camera scan, UDP poll, low-resin resume).
- **UV PWM monitoring:** Rev B targets (`SG_UV_PWM_FPGA=1`) read live UV duty via `chitu`'s internal PWM getter (`SG_DSP_PWM_GET`) instead of SoC sysfs.
- **CS1237 strain-gauge filtering (`SG_GAUGE_CS1237=1`):** 12K and Mars 5 Ultra targets sample `/dev/cs1237_device` at 40 Hz with a 2-stage ramp-aware glitch filter (10-sample / `250 ms` hold-off + recursive `median3`) and `LIVE_N=80` (`~2 s`) ring overlap in `live.json`.

---

## 3. Unified Tilt Control Architecture

Tilt Control is layered so pure decision math stays host-testable (`-Wall -Wextra -Werror`, zero `libm`, zero `chitu` pointers) and decoupled from hardware SPI execution:

```text
sglayer.c (SPI RLE tap -> preview + cm2, ymin, ymax, zones)
    │
    ▼
sgpeel.c  (Pure C: Geometry Gate + Force Stability + vfast gating)  ◄── sgpeeltest.c
    │
    ▼
sgdl.c    (Pure C: adaptive release start speed per layer)          ◄── sgdltest.c
    │
    ▼
sgtilt.c  (Hardware: fq6630/TMC5130 SPI, VMAX=0 braking, cur_steps sync, SP_FILE, live.json)
    │
    ▼
sgwebd.tcl ◄──► mods/src/www/ -> index.html #tiltcard (Validated API + 4-tab WebGUI)
```

### Subsystems & Precedence
`Kill switch > Slow Layers > Base Layers floor > Geometry Gate (mode-aware) > Force Stability / Dynamic Lift`

1. **Tilt Speed (`tc_*`/`tp_*`):** 1-stage or 2-stage release (`0° → 140°`) and return (`140° → 0°`) speeds (`10–144 °/s`), split at layer `N`.
2. **Slow Layers (`sl_*`):** Per-job layer ranges that enforce a slow profile and suspend active Dynamic Lift / Dynamic Tilt shortening.
3. **Dynamic Lift (`sgdl.c`):** Adapts stage-1 release start speed from peak peel force and accelerates to stage-2 speed (`vfast`) after separation.
4. **Dynamic Tilt (`sgpeel.c` + `sglayer.c`):** Shortens release stroke (`< 140°`) via smooth `fq6630` ramp braking (`VMAX = 0`) and syncs `axis->cur_steps` for a symmetric return.

### Geometry Gate & Unified Peel Detector (Shared by Dynamic Lift & Dynamic Tilt)
- **3-mode `vis_mode`:** `0` = Off (`gate = min_deg`, `vfast_gate = 0`), `1` = Multi-part only (active when `!gm->valid || zones >= 2`), `2` = Always (active on all lit layers).
- **Calibrated `sp_geom_angle(gm, geom_pct)`:** `lever = 1.0 - 0.68 * ymax`, `d_part = (0.08 + 0.18 * clamp(sqrt(cm2 / 60.0), 0, 1)) * (geom_pct / 100.0)` with tunable `geom_pct` (`50–150%`, default `100%`) and no redundant `+ 0.5 * win_deg` padding.
- **Unified Option A separation detector (`sp_det_feed` + `sp_det_angle`):** One single trigger algorithm drives BOTH Dynamic Lift and Dynamic Tilt (`sp_owns_vfast()` is always active when armed). The 5-step build-plate calibration wizard persists `sglog/PLATE` and `sglog/K`, deriving `peak_min = clamp(0.27 × plate_g, 80, 800)` (fallback `SG_PEEL_PEAKMIN` per target). Live submerged-plate buoyancy compensation (`sp_peakmin_with_buoy()`: `eff_peak_min = peak_min + clamp(base_g, 0, 0.75 × peak_min)`) and buoyancy-drain release (`pmin..2×pmin`, `≥20°` past peak, `≥15%` rebound) prevent false trips; `skip_vfast` (`45°` window, `50 °/s` cap) prevents viscous drag spikes from tripping `sec_pull`.
- **Synchronized Lift & Tilt actions:** At `sep_deg`, Dynamic Lift switches to `vfast` (`DLU`); Dynamic Tilt brakes (`VMAX = 0`, `dl.switched = 1`, `dl.target = x`) at `max(gate_deg, sep_deg + follow_deg)` (`win_deg` = `0–40°`, default `12°`), with a buoyancy-proof secondary-pull guard (holds only if `layer_min_g < sep_min_g - 150 g`).
- **Per-layer CSV logger (`peel_log.csv`) & Verified 12K Tuning:** Every layer logs timestamps, `kind`, `peak_g`, `peak_deg`, `reb_end`, `sep_deg`, `geom_deg`, `gate_deg`, `stop_deg`, `saved_deg`, `cm2`, `ymax`, `zones`, `start_ds`, and the exact live config active on that layer to `/media/mmcblk0p2/sglog/peel_log.csv` (rotated to `peel_log_prev.csv` on new job, downloadable from the Dynamic Tilt card). Live-verified optimal settings on 12K Rev B (`min 45°`, `base 110–140°`, `follow 12°`, `rebound 35%`) are established and ready for daily use.
- **Backward compatibility:** `sp_load()` and `sgwebd.tcl` `peel set` accept both legacy 8-field and 9-field configs (`vis_mode` `0..2`, `geom_pct` `50..150`).

---

## 4. Modular WebGUI & Manual Control Architecture

- **Modular build (`mods/src/www/` → `tools/build_www.py`):** CSS, HTML, and JS live in numbered source modules (`mods/src/www/{css,html,js}/` + `template.html`) assembled into the single self-contained `mods/customer/mod/www/index.html` with automatic duplicate-ID checks (`build_www.py --check`, wired into `tools/build_mod.sh`).
- **4-tab dashboard & 4 Hz telemetry:** Organized into `Overview` / `Print Tuning` / `Files & Exposure` / `System` with persistent card hide/show and drag-and-drop ordering, `4 Hz` (`250 ms`) `live.json` with exact per-sample `phase`/`layer` tags, `Live` ↔ `Per Layer` force chart, and capability-gated UI (heater/Wait & Heat controls hidden when `HAS_HEATER=0`).
- **Plate Control Card (`Overview` → `#platecard`, `sgheat.c` / `sgweb.c` / `sgwebd.tcl`):** Manual Z-axis jogging (`100 / 10 / 1 / 0.1 mm`), `Top` (`SG_Z_MAX_MM`), `Floor` (`3 mm` standard / `6 mm` Flex Plate), and immediate `Stop` (`zstop` → `axis_stop(0)`), guarded by idle/homed checks and foreign-matter speed limits (`2.5 mm/s` below `50 mm`, `5 mm/s` above).

---

## 5. Open Roadmap Items

1. **Mars 5 Ultra Live Verification (`m5u_revA` / `m5u_revB`):**
   - First physical print check to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor and `peel_log.csv` tuning on Mars 5 Ultra hardware.
2. **Dynamic Tilt Telemetry (Optional):**
   - Optional per-layer stop-reason codes (`shortened`, `gate`, `base`, `full`, `slow`, `obs`) in `#sphist` and extra CSV columns for offline analysis.
3. **Hybrid Suction Cup Detector & RLE+Gauge Print Intelligence (Backlog):**
   - **Suction Cup Detector:** run parallel scanline Union-Find on unlit (`0`) pixels in `sglayer_cc.h` to detect closed interior cavities not touching LCD borders (`cavity_count`, `max_cavity_cm2`), cross-verified with 40 Hz strain-gauge peel stress (`peak_g / solid_cm2`) and squish decay to ignore vented hollow parts while triggering Auto-Slow / Dynamic Wait protection and Telemetry Studio alerts on real suction cups.
   - **On-Printer Detachment Guard:** move core island-detachment detection (`max_island_cm2 >= 3 cm²` + sustained peel/squish collapse) into `libsgtap.so` with buzzer alert and optional Auto-Pause.
   - **Unsupported Island & Squish Viscosity Diagnostics:** flag newly appearing islands with zero overlap against layer `N-1`, and log `squish_g / max_island_cm2` resin-viscosity index for heaterless 12K/M5U printers.
