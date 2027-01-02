# Custom Print Loop (CPL), Lookahead & Z-Control

> **Polish version:** [`docs/custom_print_loop_PL.md`](custom_print_loop_PL.md)  
> **Architectural plan:** [`docs/plans/plan_custom_print_loop_PL.md`](plans/plan_custom_print_loop_PL.md)  
> **Status:** Implemented & verified on **6/6 targets (`SG_HAS_CPL = 1`, 1,534/1,534 sig words)** and validated on real-resin prints (`s4u12k_revB`).  
> **Default state:** **CPL** opt-in (`<csvdir>/CPL`); **Z-motion modes (`Closed-Loop Z-Squish` + `Hybrid Z-Lift`) stay code/CLI-only (`<csvdir>/ZCTRL`, hidden from WebGUI, OFF by default)** pending further testing. When `cpl off`, printer behavior is 100% identical to stock/classic `libsgtap.so`.

---

## 1. Why Custom Print Loop? (Problem → Solution)

Before CPL, `libsgtap.so` controlled printing from **side-channel polling threads** racing against stock `chitu`'s internal state machine:
- `sgwait.c` polled `P + W_STATE == 2` at **20 Hz** (up to 50 ms jitter/latency) and overwrote `P + W_WAIT` in RAM to shorten waits.
- `sgmx.c`, `sgefc.c`, `sgaw.c`, and `sglumen_rt.c` polled `P + E_FLAG == 1` every 10 ms and extended/zeroed `P + SG_PO_EXPO` mid-exposure to prevent `chitu` from turning UV off during multi-pass frame swaps.
- `sgtilt.c` redirected `T_PROFPTR` from Fast (`S2`) to Normal (`T_PROF`) so custom tilt speeds applied in Fast mode.
- `sgzlift.c` overwrote `P + ZL_LIFTP` / `P + ZL_LSPD` to alter Z lift height/speed.
- Geometry was only known passively from `/dev/spidev0.0` once layer `N` was already being sent to the LCD.

**Custom Print Loop** replaces those side-channel races with **direct, synchronous control inside `chitu`'s own print-loop FSM** — without rewriting `chitu` and **without patching `.text` code**:
- Stock touchscreen UI, SDCP v3 (`:3030`), Wi-Fi, homing, leveling, foreign-matter guard, Power-Loss checkpoint (`save_print_state`), and async next-layer decoding stay 100% stock.
- All Tilt Physics v2.1/v2.2, Dynamic Wait, EFC, Anti-Warp, and Multi-Exposure algorithms remain mathematically identical — only the **execution transport** becomes deterministic.

---

## 2. Mechanism: Zero-`.text`-Patch RAM FSM Hijack

`chitu` embeds its 13 print-loop `fsm_state_t` descriptors in heap memory inside print object `P = *(uint32_t *)SG_PPTR`. Each slot holds an aligned 32-bit writable function pointer (`+0x04`):

| Slot in `P` | State | Handler ptr offset | Stock handler (`s4u12k_revB`) | CPL role |
|---|---|---|---|---|
| `P + 0x4c` | `PROBE` | `P + 0x50` (`SG_FSM_PROBE_OFF`) | `0x73f70` | Dev-only Dry-Run bypass (`cpl dryskip 1` + `DRYRUN`) |
| `P + 0x5c` | `LEVEL` | `P + 0x60` (`SG_FSM_LEVEL_OFF`) | `0x73e08` | Dev-only Dry-Run bypass (`cpl dryskip 1` + `DRYRUN`) |
| `P + 0x8c` | `STAGE1` | `P + 0x90` (`SG_FSM_S1_OFF`) | `0x76198` | Optional 40 Hz Closed-Loop Z-Squish (`zctrl`) |
| `P + 0x9c` | `STAGE2` | `P + 0xa0` (`SG_FSM_S2_OFF`) | `0x770c0` | 40+ Hz Dynamic Wait + native 1/N-pass LCD & UV |
| `P + 0xac` | `STAGE3` | `P + 0xb0` (`SG_FSM_S3_OFF`) | `0x730ac` | Direct Tilt Peel + parallel/sequential Hybrid Z-Lift |

**Why RAM pointer swap instead of `.text` patching:**
- Zero `mprotect`, zero instruction rewriting, zero icache flush.
- Every hook verifies `cpl_sig_target[]` (237/237 words on `s4u12k_revB` via `tools/analysis/check_addrs.py`) and checks exact stock pointer equality before installing.
- Instant 1-line fallback to stock (`return orig(fsm, msg)`) for calibration modes (`emode != -1`), unsupported 2-stage Z-Lift layers, `PAUSE`/`STOP`, or any error.
- Clean live unhook (`cpl off`) only when `STAGE1`/`STAGE2`/`STAGE3` are idle/done (never mid-WAIT, mid-EXPO, mid-DWELL, or mid-peel).

---

## 3. What We Changed and Why (Component Breakdown)

| Area | Files | What changed | Why |
|---|---|---|---|
| **8-layer Lookahead** | `sglookahead.h`, `sglookahead_rt.c`, `sglookaheadtest.c` | Streaming pre-scanner (`.goo`, `.lumen` single/`MULTI_SECTOR`, `.ctb` v2/v3/v4 + XOR; clean SPI fallback for `.ctb` v5 AES `0x12fd0019` and SDK v5 `0x12fd0107`) into a 16-layer ring (`N..N+8`) with 2.5D features (`new_area_cm2`, `raft_exit_layer`, `SGLA_F_NECK_AHEAD`, `SGLA_F_OVERHANG_AHEAD`, `SGLA_F_CAV_PERSIST`). | Lets Tilt Physics, Dynamic Wait, and Hybrid Z-Lift anticipate raft exit, support necks, overhangs, and persistent suction cavities layers in advance instead of reacting after the spike. Auto-fuse (`la_mismatch_n < 3`) falls back to SPI on any mismatch. |
| **40+ Hz Dynamic Wait** | `sgwait.c`, `sgcpl.c`, `sgtap.c` | Added `sgwait_cpl_begin/step/finish()` called directly from `STAGE2` ticks under outermost `wc_lock` (re-initialized in `atfork_child()`); extracted `wait_tl_on_start()` so timelapse keeps working with `cpl on`; guarded `wait_thread()` and `P + W_WAIT` writes with `!sgcpl_is_active()`. | Removes up to 50 ms 20 Hz polling lag and eliminates `P + W_WAIT` memory overwrites while keeping 100% of existing Dynamic Wait, Resin Profile, Tare (`WT`), Squish Viscosity Index, and timelapse behavior. |
| **Native Multi-Pass LCD+UV** | `sgcpl_fsm.h`, `sgcpl.c`, `sgmx.c`, `sgefc.c`, `sgtap.c` | Deterministic `STAGE2` FSM (`CPL_S2_WAIT -> CPL_S2_EXPO <-> CPL_S2_DWELL -> CPL_S2_DONE`) with `plan_layer` refresh on `WAIT -> EXPO` (waits for `efc_swapping == 0` + 50 ms grace when `Wait=0`), `t_on` measured *after* `stream_pass`, `sgcpl_uv_dark()` keeping `SG_PO_FLAG = 1` across intermediate passes/dwell, `cpl_swap_tid` self-write filter in `sgtap.c` `write()`, and `!sgcpl_is_active()` guards in `sgmx.c`/`sgefc.c`. | Eliminates 10 ms polling races and mid-exposure `P + SG_PO_EXPO` hacks for `.lumen MULTI_SECTOR` (`mp=1`), Multi-Exposure 4/6/8-zone (`mp=2`), Anti-Warp 2/3-pass with dark `dwell_ms` (`mp=3`), and EFC 2-Stage (`mp=4`). SPI swap duration no longer shortens exposure, and keeping `SG_PO_FLAG=1` between passes prevents false mid-layer timelapse snapshots. |
| **Native `STAGE3` Hybrid Z-Lift Delegation** | `sgcpl.c`, `sgtilt.c`, `sgaddr.h` | `cpl_stage3_hook` arms Hybrid Z-Lift natively via `P + ZL_LIFTP` / `P + ZL_LSPD` (when `zctrl` Hybrid is enabled and triggered) and delegates execution to stock `STAGE3` (`orig(fsm, msg)`) + `t_ops[3]` 100 Hz Tilt Physics, while mirroring stock `P + SG_PO_S3_SUB` into `cpl_st.s3_phase` and gating 16K vat heating via real `SG_AXIS_IDLE(0)` inside `sgcpl_z_motion_active()`. | Keeps Normal (`tmode=1`) and Fast (`tmode=0`) peel behavior and stock `0x7ad68` peel recording identical with zero duplicated motion FSM, preserves 16K 144 W PSU heater interlock during `STAGE3` Z-Lift, and reports truthful `cpl.s3` telemetry. |
| **40 Hz Closed-Loop Z-Squish** | `sgzctrl.h`, `sgcpl.c`, `sgzctrltest.c` | Opt-in (`zctrl`, default OFF) force-capped descent (`FAST -> CLOSED <-> HOLD -> SETTLE -> DONE`) in `STAGE1`. Stops competing stock Z move at `ENTER`, waits for Tilt Return (`SG_AXIS_IDLE(1) && zc_tilt_is_zero()`), polls real `SG_AXIS_IDLE(0)`, recovers with slow downward move to `z_tgt` on fallback, and triggers SDCP Pause + alert on `SGZC_ABORT_FORCE`. | Prevents hydraulic pressure spikes and blooming on viscous resins while enforcing 7 non-overridable hardware safety invariants (LCD glass floor, `SG_Z_MAX_MM - 2 mm` ceiling, Z↔Tilt interlock, `1500 g` / `SG_MS_FOREIGN` cap, 500 ms gauge watchdog, homed/armed check, top-to-bottom backlash rule). |
| **Dev-Only Dry-Run `PROBE`/`LEVEL` Bypass** | `sgcpl.c`, `sgaddr.h`, `sgwebd.tcl` | `cpl_probe_hook` and `cpl_level_hook` transition directly to `STAGE1` (`P + 0x8c`) via `SG_FSM_TRANS` when `cpl on`, `cpl dryskip 1`, and `DRYRUN` are all active. Compiled out when `SG_RELEASE_BUILD` is defined. | Saves 30–60 s per dry-run iteration without risking real resin prints (triple-gated + absent in release builds). |

### Important Implementation Nuances (Actual Code vs Early Draft Plan)
1. **End-of-exposure handoff (`CPL_ACT_HANDOFF_STOCK_END`):** Mid-exposure multi-pass never touches `P + SG_PO_EXPO`. Only once **all passes are complete** (UV already off) does `cpl_stage2_hook` set `HF(P + SG_PO_EXPO) = 0.0f` and return `orig(fsm, msg)` so stock `STAGE2` executes its exact elapsed-time accounting, Power-Loss checkpoint (`0x639cc`), and `STAGE3` transition. In `STAGE3`, `cpl_stage3_hook` writes Hybrid Z-Lift targets natively into `P + ZL_LIFTP` / `P + ZL_LSPD` (skipping layers with slicer 2-stage `ZL_LSPD2 > 0`) and returns `orig(fsm, msg)` so stock runs `layer++`, `PAUSING`, last-layer `STOPPING`, and `0x7ad68` peel recording directly.
2. **Reuse of 100 Hz Tilt Physics (`t_ops[3]`):** Because `cpl_stage3_hook` delegates execution to stock `STAGE3` (which commands axis 1 through `t_ops[3]`), the entire 100 Hz Smart Peel / Dynamic Braking / Full Auto / `peel_log.csv` engine runs identically with zero code duplication; `cpl_st.s3_phase` mirrors `P + SG_PO_S3_SUB` on every `CPL_EV_TICK`, and `sgcpl_z_motion_active()` checks live `SG_AXIS_IDLE(0)` during active `STAGE3`.
3. **16K LCD commit command:** `cpl_h_lcd_commit()` uses `SG_LCD_COMMIT_CMD` (`8u` on raw-stream 12K/M5U; must be verified as `0x29` when porting 16K in Stage 4).

---

## 4. Safety Guards & Kill Switches

- **UV safety:**
  - Single cleanup path (`sgcpl_safe_uv_off`) on `STOP`, `EXIT`, overheat (`>= 65.0 °C`), and SPI swap failure.
  - `cpl_h_uv_off()` verifies `dsp_uv_duty_now() == 0` and forces `dsp_uvpwm(0)` if non-zero.
  - `cpl_h_uv_on()` records `cpl_uv_duty0` on pass 0 and cuts UV + raises alert `cpl_pwm_mismatch` if a subsequent pass returns a different PWM duty.
- **Motion & Z safety:**
  - `STAGE3` 30 s move watchdog (`CPL_S3_MOVE_TIMEOUT_MS`) in `CPL_S3_PEEL` and `CPL_S3_LIFT`.
  - Z-Squish requires `>= 20 Hz` strain gauge (5 Hz UART cleanly falls back to stock), enforces `min(1500 g, SG_MS_FOREIGN)` cap with SDCP Pause + alert, and guarantees downward recovery to `z_tgt` on non-force fallback.
- **Kill switches (touch file and reboot):**
  - `/customer/mod/sgcpl_disable` — disables CPL completely (`live.json` `"cpl":null`).
  - `/customer/mod/sgzctrl_disable` — disables Z-Squish and Hybrid Z-Lift while keeping CPL available.
  - `/customer/mod/sgla_disable` — disables file lookahead (reverts to passive SPI `sglayer.c`).

---

## 5. Commands & Telemetry

### Commands (`/api/cmd` in `sgwebd.tcl` → `sgweb.c`)
- `cpl on` | `cpl off` | `cpl status` — enable/disable/inspect CPL (persisted in `<csvdir>/CPL`).
- `cpl dryskip 0|1` — dev-only `PROBE`/`LEVEL` bypass (active only with `DRYRUN`; rejected in `SG_RELEASE_BUILD`).
- `zctrl off` | `zctrl status` | `zctrl SQUISH HYBRID [FCAP CUSHION HLIFT]` — configure Z-Squish (`0|1`), Hybrid Z-Lift (`0|1`), `fcap` (`200..1200 g`), `cushion` (`0.20..1.50 mm`), `hlift` (`1.0..6.0 mm`), persisted in `<csvdir>/ZCTRL`.

### `live.json` Fields
- `"cpl"`: `{on, hook, ph, s3, mp, l, w_ms, done, pass, peel, fb, ab, err, zc:{ok, sq, hyb, fcap, cush, hlift, ph, done, hyb_n, stops, ab}}`
  - `mp`: `0=stock 1-pass`, `1=.lumen MULTI_SECTOR`, `2=Multi-Exposure`, `3=Anti-Warp`, `4=EFC 2-Stage`
  - `err`: `0=ok`, `1=plan`, `2=stream`, `3=overheat`, `4=stop`, `5=s3_timeout`
- `"la"`: `{src, act, cur, scan, tot, ahead, fl, re, chk, mdcm2, mdym, mis, used}`

---

## 6. Target Support, Real-Resin Validation & Findings

- **Ported targets:** **6/6** (`s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B`, `SG_HAS_CPL = 1`, `1,534/1,534` sig words via `tools/analysis/check_addrs.py`). On 16K, CPL Z-motion also gates vat heating (`sgcpl_z_motion_active()` → `peel_phase`).
- **Host ASan/UBSan tests:** `sgcpltest` (6/6), `sgzctrltest` (5/5), `sgautotest`, `sglookaheadtest` (7/7), `tools/test_diag_redaction.py` (1/1).
- **Real-resin validation (`s4u12k_revB`, 40 Hz):**
  1. **`3DWorkSLACalibrationTest.goo`** (195 layers, `CPL ON`, `zctrl OFF`, `auto:Fast`): `done=195/195`, `la chk=195/195 mdcm2=0.0`, `195/195 settled`, `fb=0, ab=0, err=0`.
  2. **`suction_cup_40x40x12mm.lumen`** (240 layers @ 50 µm, `1.18 h`, `CPL ON`, `Hybrid Z-Lift ON 3.0 mm`, `Z-Squish ON 600 g`, Normal): `done=240/240`, `pass=240`, `peel=230`, `la chk=240/240 mdcm2=0.00 mis=0`, `240/240 settled`, Z-axis precision after 230× Hybrid Lift + 229× Z-Squish: **`p99_err = 0.00 µm`, `max_err = 0.60 µm`**, `stops=0, ab=0, err=0`.
- **Z-motion mode findings (`Hybrid Z-Lift` / `Z-Squish`) — code-only for now:**
  - **No print-time reduction:** although peak squish force dropped significantly (base `7.1 kg → 2.2 kg` / `−69%`, suction walls `~1.0 kg`), Z-Lift + Z-Squish return adds **`~4.5 s/layer`** of extra motion (`~6.1 s/layer` total Z+Tilt vs `~1.5 s/layer` Tilt-only).
  - **Triggers too sensitive for general prints:** current `prev_peel_peak_g >= 3500 g` / `suction == 1` triggers would fire on **84.2% of layers** of a large real print (`DD_Pumpkin_Lychee`: `3,128 / 3,716` layers, `+1h 44m` overhead).
  - **Decision:** core **CPL** (40 Hz Dynamic Wait, native multi-pass, Lookahead 2.5D, `|tdeg| > 2°` UV interlock) is solid, while **Z-Squish & Hybrid Z-Lift need further A/B quality testing and tighter triggers (e.g. `>= 8–9 kg` / persistent cavity only)** — kept **code/CLI-only (`zctrl`) and hidden from WebGUI** for now.
