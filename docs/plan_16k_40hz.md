# Action Plan: 40 Hz Strain-Gauge Sampling on Saturn 4 Ultra 16K & Algorithm Unification

## Project Goal

Increase the effective strain-gauge sampling rate on the **Saturn 4 Ultra 16K** (`s4u16k_revA` and `s4u16k_revB`) from the stock **~5 Hz** (~197 ms period) to **~40 Hz** (~25 ms period), unifying **Dynamic Tilt**, **Dynamic Lift**, **Dynamic Wait**, and the **Live Force Chart** across the entire fleet alongside the **Saturn 4 Ultra 12K** and **Mars 5 Ultra** (which read the CS1237 ADC directly at 40 Hz).

---

## Current State (Established RE Facts)

From [strain_gauge_board_fw.txt](strain_gauge_board_fw.txt) and [strain_gauge_protocol.txt](strain_gauge_protocol.txt):

* **16K Hardware Architecture:** External **STM32G0** MCU board (Cortex-M0+, bare-metal / no RTOS) connected over `/dev/ttyS1` (`115200 8N1`). The board uses the exact same **CS1237** 24-bit ADC as the 12K/M5U (bit-banged on `PA7=SCLK`, `PA6=DOUT/DRDY`).
* **MCU Firmware Update Mechanism:** On **every boot**, `chitu` (`ymodem.c` @ `0x7ea80`) transmits `/customer/resources/upgrade_cbd_app_lcd_strain_gauge_1.1.0.bin` over YMODEM (`16,296 B`: `0x800 B` header + `0x37a8 B` application linked at `0x08004000`). Header bytes `0x10..0x1f` are a plain **MD5** of the payload. After receiving block 1 (the header), the bootloader (`0x08000000–0x08003fff`) replies with `CAN` (`0x18 0x18`) if it considers the firmware already up to date.
* **Why Stock Sampling Is Limited to ~5 Hz:**
  1. `ReadSample()` (`0x08004ab8`) calls `WriteConfig(0x0C)` **before every single sample** (`SPEED_SEL=00` → **10 Hz**, `PGA=128`, `CH=A`). Writing the config register restarts the CS1237 conversion, blocking the main loop for **2× DRDY ≈ 190–195 ms** per reading.
  2. The sampler (`0x08004ae0`) enforces an additional `>= 101 ms` throttle (`cmp r0, #0x63` @ `0x08004af2`), capping the rate at ~10 Hz even if ADC speed is raised.
  3. `chitu` adds ~20 ms of its own overhead between receiving a reply and sending the next `01 03 43 2b` poll request.

---

## Phased Roadmap (5 Phases with Safety Gates)

```mermaid
flowchart TD
    F0["Phase 0: Read-only RE of chitu & STM32G0"] --> G0{"Can chitu safely handle 40 Hz?"}
    G0 -- "Needs adjustment" --> F0B["Plan optional chitu poll-delay / buffer patch"]
    G0 -- "Yes" --> F1["Phase 1: Runtime 40 Hz in libsgtap.so + WebGUI diagnostics"]
    F0B --> F1
    F1 --> F2["Phase 2: Build STM32G0 FW patch (0x1C + continuous Read)"]
    F2 --> G1{"Gate 1: Safe upgrade & stock downgrade test (1 test unit)"}
    G1 -- "Bootloader blocks downgrade" --> STOP["STOP: Investigate header version rule before wider testing"]
    G1 -- "Upgrade & downgrade OK" --> F3["Phase 3: Live tests (noise, calibrate, level, real print)"]
    F3 --> F4["Phase 4: Opt-in CFW rollout & user self-verification"]
```

### Phase 0 — Pre-Implementation Analysis (COMPLETED — Read-Only)
Static analysis of `work/s4u16k_v159` (`s4u16k_revA`) and `work/s4u16k_v157B` (`s4u16k_revB`) resolved the key pre-flight unknowns:

1. **MCU Binary Identity (`Rev A == Rev B`):** `upgrade_cbd_app_lcd_strain_gauge_1.1.0.bin` is **100% bit-for-bit identical** across both 16K revisions (`SHA-256: f94253937372e12c502331b7300ccc9abeb58d82dcb47618a55a82d4d1964150`). A single STM32G0 patch covers both targets.
2. **Stock UART Command Handler (`0x080045a4`):** Strictly handles **only** the 4-byte frame `01 03 <CRC16>` (return cached reading). All other bytes are discarded one by one — there are **no hidden debug or flash-dump commands** in the stock STM32G0 app.
3. **Bootloader Settings Block (`0x08003800`) & Boot-Confirm Flag:** At startup (`main` @ `0x08004536..0x08004560`), the STM32G0 app reads a 32-byte block from flash at **`0x08003800`** (the last 2 KB page of the bootloader region). It matches the first 32 bytes of the `.bin` header:
   * Bytes `4..6` (`01 01 05`) are printed as `app version:%d.%d.%d`.
   * **Byte `8`** acts as a **boot-confirmed flag**: if `byte[8] == 0`, `main()` sets `byte[8] = 1` and writes the 32-byte block back to `0x08003800` (`0x08004c2c`). This strongly indicates the bootloader clears `byte[8]` during flashing and checks it on boot to confirm the new image started cleanly.
4. **Minimal 40 Hz Patch Footprint:** `ReadSample()` (`0x08004ab8`) is simply `WriteConfig(0x0C); Read();` and the sampler (`0x08004af2`) checks `cmp r0, #99` (`0x63`). Calling `WriteConfig(0x1C)` once during init (`0x08004ad8`), NOP-ing `bl WriteConfig` in `0x08004ab8`, and changing `cmp r0, #99` → `#0` is a tiny, surgical patch.
5. **`chitu` `/dev/ttyS1` Polling Loop (`0x80d50` & `0x7e7d4`) — Crucial Timing Finding:**
   * There is only one caller (`0x80d64`) of the UART request/reply helper (`0x7e7d4`).
   * `chitu` contains **three hardcoded `usleep(10000)` (10 ms) delays**:
     * `0x80d50`: **10 ms** before every poll request,
     * `0x7ea1c`: **10 ms** after every valid reply,
     * `0x7e930`: **an extra 10 ms** whenever the 9-byte reply arrives split across two `read()` calls (e.g., `"01"` + 8 bytes).
   * **Impact:** `chitu` will **never flood the UART or spike CPU** (guaranteed `>= 20 ms` sleep per cycle). However, if replies keep splitting into two `read()` calls, the total sleep becomes `30 ms` (`10 + 10 + 10 ms`), which can miss every second `25 ms` CS1237 DRDY and drop effective rate to **~20–30 Hz**. If observed in testing, `0x7e930` and `0x7ea1c` can be cleanly patched in `chitu` (e.g., `10000 → 1000 µs`).

#### Eliminating Guesswork with Diagnostic Firmware
* **Linux-side (`libsgtap.so`, zero risk):** Add an automatic boot-time YMODEM transcript logger (first ~15 s of `/dev/ttyS1` traffic → `/media/mmcblk0p2/sglog/ymodem_boot.log` with ms timestamps and decoded `SOH`/`STX`/`ACK`/`NAK`/`CAN` states). This removes all guesswork about what the bootloader accepted or rejected on boot.
* **STM32G0-side (after first successful flash):** A diagnostic STM32G0 build keeping 100% stock `01 03` compatibility plus a small extra UART command (e.g., `01 04 <offset>` to read back `0x08000000–0x08003fff` and `0x08003800`, plus ADC sample/timeout counters) can dump the bootloader over `/dev/ttyS1` without opening the printer — permanently eliminating all uncertainty about version checks, erase order, and downgrade rules.

---

### Phase 1 — Unify `libsgtap.so` & Add Diagnostics (Safe to Deploy First!)
> [!IMPORTANT]
> **Key Architectural Rule:** Do not tie sample-rate logic to the compile-time `SG_GAUGE_CS1237` macro! A 16K printer **always** uses `/dev/ttyS1` (`SG_GAUGE_CS1237 = 0`), yet at runtime it may operate at either **5 Hz (stock MCU)** or **40 Hz (patched MCU)**. All algorithms must auto-detect the actual sample rate at runtime.

C and WebGUI changes:
* **[sglog.c](../mods/src/sgtap/sglog.c):**
  * Unify `HIST` to `16384` across all 6 targets (+192 KB RAM — negligible, holds ~6.8 min at 40 Hz or ~54 min at 5 Hz).
  * Expand the `gp_dt_us` learning range in `sglog_on_write()` from `150000..260000 µs` to `10000..300000 µs`.
  * Add a lightweight runtime rate estimator (e.g., 2 s sliding window):
    * `gauge_hz` — total valid frames received per second,
    * `gauge_uniq_hz` — rate of frames where `raw` **actually changed** (critical to detect stale cache duplicates from the MCU!),
    * `gauge_dt_med_ms` / `gauge_dt_max_ms` — median and max inter-frame interval,
    * `gauge_sd_g` — idle noise standard deviation in grams.
  * Add optional single-sample ADC glitch detection/counting (`|delta| > 200000`) on the UART path as well, without distorting clean readings.
* **[sgweb.c](../mods/src/sgtap/sgweb.c):**
  * Unify `LIVE_N` to `80` for all targets (`buf[16384]` is already shared) or emit samples from the last `2 s` (capped at `80`).
  * Expose `"gauge":{"hz":...,"uhz":...,"dt_ms":...,"sd_g":...,"nrise":...,"crc_bad":...}` in `live.json`.
* **[sgpeel.c](../mods/src/sgtap/sgpeel.c) & [sgtilt.c](../mods/src/sgtap/sgtilt.c):**
  * Replace the compile-time `SP_DL_NRISE` macro inside the detector with a runtime field in `struct sp_det` (e.g., `d->nrise = (hz >= 20.0) ? 4 : 2`), keeping the default fallback for standalone host tests (`sgpeeltest.c`).
  * Increase the local sample batch in `sg_hist_since(&sp.pos0, raw, 16)` (from `8` to `16`).
  * **Gauge Sync (`gsync`):** Auto-bypass phase delay when `hz >= 20 Hz` (at 25 ms spacing, phase alignment adds no value and could introduce unnecessary jitter).
* **[sgwait.c](../mods/src/sgtap/sgwait.c):**
  * OLS `settle_grad()` is timestamp-based and works out of the box at 40 Hz, **but** `rms_rate` behavior must be validated (2× higher per-sample RMS noise at 40 Hz slightly raises the idle `rms_rate` floor).

---

### Phase 2 — STM32G0 Strain-Gauge Board Firmware Patch Design
Merely changing `0x0C -> 0x1C` and lowering the `0x63` throttle is **not enough** to achieve true 40 Hz!

| STM32G0 Patch Option | How It Works | Expected Rate | RMS Noise | Assessment |
|---|---|---:|---:|---|
| **A. Only `0x0C → 0x1C` + `cmp #0x63 → #0x00`** | Still calls `WriteConfig` before every sample (sinc3 restart = 2× DRDY ≈ 50 ms) | ~14–18 Hz | ~0.7 g | Too slow; wastes half the bandwidth |
| **B. `0x0C → 0x2C` (640 Hz)** | 2× DRDY at 640 Hz (~3 ms), no MCU averaging | ~40–50 Hz | **~2.5–3.5 g (8×)** | Too noisy for Dynamic Wait |
| **C. (Recommended) `WriteConfig(0x1C)` once at init + continuous `Read()`** | `ReadSample()` calls `Read()` only (blocks on DRDY every 25 ms); `WriteConfig(0x1C)` runs at init and only on DRDY timeout; throttle removed or `~10 ms` | **Exact 40 Hz (25 ms)** | **~0.6–0.8 g (matches 12K/M5U)** | **Optimal — 1:1 parity with `cs1237.ko` on 12K/M5U** |

Build a deterministic patcher script (e.g., `tools/patch_gauge_fw.py`) that:
1. Verifies the SHA-256 of the stock `upgrade_cbd_app_lcd_strain_gauge_1.1.0.bin`.
2. Applies the Option C Cortex-M0+ binary patch.
3. Updates the header version/date field (per the bootloader rule established in Gate 1) and recomputes the **MD5** at header bytes `0x10..0x1f`.

---

### Phase 3 — Controlled Hardware Validation (1 Test 16K Unit)

> [!CAUTION]
> **Risk of bricking the strain-gauge board!** The STM32G0 bootloader (`0x08000000–0x08003fff`) is not dumped or analyzed. The first flash must only be performed by an informed tester who accepts the risk (ideally with physical access to the board / ST-Link or a spare gauge module).

Test sequence (safest first):
1. **No-Op Test (Bootloader Accept & Downgrade Rule):**
   * Modify 1 harmless byte (e.g., a NOP or version string) + recompute MD5 **without bumping the header version** → check `log1`/`log2` to see whether the bootloader accepts or rejects (`CAN`).
   * If rejected → bump the header version (e.g., `1.1.5 → 1.1.6`) → confirm acceptance.
   * **Immediate downgrade test:** Restore the original stock file and power-cycle. Verify whether the bootloader flashes stock back! *(Critical gate: if downgrade is rejected after a version bump, returning to stock via normal USB update won't re-flash the MCU — we would need a dedicated `stock_5hz_restore` image with a higher version number.)*
2. **Option C (40 Hz) Test:**
   * Deploy the patched 40 Hz MCU image and perform a full **power cycle**.
   * Verify in WebGUI / logs: `hz`, `uhz` (unique samples), `dt_ms`, `sd_g`, `crc_bad`.
   * Run a full dry-run print startup sequence (no resin): `calibrate` → `probe` → `level` → `foreign matter guard` (gentle manual resistance) → `wait` → `tilt`.
3. **Real Print with Full Logging:**
   * Collect `peel_log.csv` + session CSV and compare against 12K baselines (focusing on `Dynamic Wait` stability at ~2× RMS noise, `Dynamic Tilt` peak sharpness, and zero false `foreign_matter_guard` trips).

---

### Phase 4 — Safe CFW Rollout
* **Opt-in (OFF by default)** in initial releases (e.g., behind an experimental toggle or separate update step until confirmed on both Rev A and Rev B units).
* Preserve the stock file backup (e.g., `/customer/resources/upgrade_cbd_app_lcd_strain_gauge_1.1.0.bin.stock`) and provide a clear 5 Hz rollback path.
* Update documentation: [saturn_4_ultra_16k.md](printers/saturn_4_ultra_16k.md), [strain_gauge_board_fw.txt](strain_gauge_board_fw.txt), and [README.md](printers/README.md).

---

## Key Problems & Risk Matrix

| # | Problem / Risk | Impact | Mitigation |
|---|---|---|---|
| 1 | **STM32G0 bootloader rejects downgrade** (requires `ver > current`) | Restoring stock CFW leaves the gauge board stuck on 40 Hz FW | Test MD5-only change first (no version bump); if version bump is required, ship a `stock_5hz_compat` binary with a higher version number |
| 2 | **Bootloader erases app flash before verifying MD5** | Transfer error or bad header leaves empty app (board bricked if bootloader doesn't stay in YMODEM mode) | Never flash unverified images; script must validate exact size (`16,296 B`), reset vector, and MD5 before deployment |
| 3 | **Polling mismatch `chitu` ↔ STM32G0** (e.g., `chitu` polls every 20 ms = 50 Hz while ADC runs at 40 Hz = 25 ms) | Every ~5th reply is a cached duplicate; skews `reb_hold` counts and artificially lowers variance | Track `Poll Hz` and `Unique Hz` separately; deduplicate or time-gate `nrise` in `sgpeel.c` / `sglog.c` |
| 4 | **`chitu` polls too fast** (no `usleep` after reply) | Hundreds of polls/s, CPU spike, `hist[]` overflow | Mandatory audit of the `/dev/ttyS1` loop in `chitu` (Phase 0) before touching MCU FW |
| 5 | **Higher CS1237 noise at 40 Hz** (~0.6–0.8 g vs ~0.3–0.4 g at 10 Hz) | `rms_rate` in `Dynamic Wait` rises ~2×; very tight `GRAD` (e.g., `1.0–1.5 g`) could extend waits | Validate `settle_grad()` on real 16K 40 Hz logs; confirm default `GRAD` (`2.5 g` should have ample margin) |
| 6 | **Sample-count assumptions in `chitu`** (calibrate / leveling) | Truncated calibration or overly sensitive `probe` / `foreign_matter_guard` | Check in Phase 0 disassembly and verify during dry-run (Phase 3) |
| 7 | **Rev A vs Rev B differences on 16K** | Different gauge board firmware or UART behavior | Verify MCU binary checksums on both `s4u16k_revA` and `s4u16k_revB` |

---

## How Any CFW User / Tester Can Verify 40 Hz Mode

So that users installing the CFW **never need telnet or manual log parsing**, implement 3 verification layers:

### 1. Live Status Badge in WebGUI (Instant Visual Check)
In **System → Diagnostics & Services** (plus a subtle indicator in the Force chart footer):
* **Sampling mode badge:**
  * 🟢 `Gauge: 40 Hz (25.1 ms)` — when `hz >= 25` and `uhz >= 25` and `crc_bad == 0`
  * 🟡 `Gauge: 5 Hz Stock (197 ms)` — when `hz < 10` (MCU still running stock FW)
  * 🔴 `Gauge: Cache Dup / Unstable` — when `hz >= 25` but `uhz < 15` (false 40 Hz — fast polling, slow ADC!) or `crc_bad` is climbing
* Live readouts: `Poll Hz`, `Unique Hz`, `Noise SD (g)`, `CRC err`, `NRISE (active)`.

### 2. One-Click "Test Gauge (5 s)" Button with Copyable Report
In **System → Diagnostics & Services**, a button runs a 5-second idle measurement from `live.json` (plus parses recent YMODEM boot lines from `log1`/`log2` via `sgwebd.tcl`) and outputs a ready-to-paste report:

```text
=== Strain Gauge 40 Hz Diagnostic ===
Target:       s4u16k_revA (CFW V1.36)
YMODEM boot:  OK (flashed 16/16 blocks) / CAN (up to date)
Poll rate:    40.2 Hz (dt med: 24.9 ms, p90: 25.4 ms, max: 31.2 ms)
Unique rate:  39.8 Hz (duplicates: 1.0%)
Idle noise:   0.64 g RMS (k=100.33)
CRC errors:   0
Peel NRISE:   4 samples (~100 ms, unified 40 Hz mode)
Verdict:      PASS — 40 Hz active
```

### 3. Quick Chart "Tap Test" + CSV Session Metadata
* **Visual check:** Lightly tap the build plate and click `Pause` on the Live chart — at 40 Hz points appear every `25 ms` (smooth impact/ringing curve), whereas at 5 Hz points are `200 ms` apart (coarse staircase).
* **Print logs:** Record `gauge_hz`, `gauge_uhz`, and `nrise` in each print's `.txt` metadata file and emit a single startup summary line from `sgtap`, making remote log analysis effortless.

---

## Recommended First Step

Start with **Phase 0** (pure, risk-free read-only RE without touching any printer): compare `upgrade_cbd_app_lcd_strain_gauge_1.1.0.bin` across `work/s4u16k_v159` and `work/s4u16k_v157B`, and disassemble the `/dev/ttyS1` polling loop in `chitu`. This will definitively answer whether the STM32G0 patch alone is sufficient or if a minor `chitu` poll-timing adjustment is also required.
