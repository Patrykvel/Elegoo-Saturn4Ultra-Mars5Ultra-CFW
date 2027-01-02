# Elegoo Mars 5 Ultra 9K (`m5u_revA` & `m5u_revB`)

Hardware, stock firmware, and binary reference for the **Elegoo Mars 5 Ultra** (7-inch 9K tilt-release printer, both Rev A and Rev B mainboards). See [`README.md`](README.md) for the cross-printer matrix.

---

## 1. Target & Firmware Identification

| Field | `m5u_revA` (Rev A) | `m5u_revB` (Rev B / "Mars 5 Ultra V2") |
|---|---|---|
| **Stock Firmware Version** | `V1.4.3` (`20260415-V18`) | `V1.5.1B` (`20261119-V9`) |
| **`cbd_board_name` (`script.txt`)** | `zhinengpai-3ds006` *(same PCB as S4U 12K Rev A)* | `zhinengpai-3ds006s` *(same PCB as S4U 12K Rev B)* |
| **Compile Flag (`TARGET_CFLAG`)** | `-DSGTAP_TARGET_M5U_REVA` | `-DSGTAP_TARGET_M5U_REVB` |
| **Unpacked `work/` Directory** | `work/m5u_v143` | `work/m5u_v151B` |
| **Stock `ChituUpgrade.bin` Size** | `86,208,536 B` | `86,208,536 B` |
| **Stock `ChituUpgrade.bin` MD5** | `cd77c955050bfbf5a5c3f29394e15695` | `ef430ddac8e5a9c03e068ae242c6985b` |
| **Stock `chitu` SHA-256** | `355c0e9c1c655ac0309c13ce49775f05790ef1708eb1741f557d0e0cf8d5253f` | `1c306a4cd027cfd0ea9d52f1aab5d1936bced3a3daa004af821da1bd1b966000` |
| **Stock `ChituFPGA.bin` MD5** | `ae780ebcb5f54ba43efa61b99dc1fc39` (`567,304 B`) | `5d6966f332c5e1799edaa0b443fe490e` (`567,304 B`) |
| **UV LED PWM Routing** | SoC `pwm0` (`hw_id = 0`, `SG_UV_PWM_FPGA = 0`) | FPGA PWM 0 (`hw_id = 4`, `SG_UV_PWM_FPGA = 1`) |
| **Power-Off Detection** | None | `power_off_detect_routine` present |

> **Important:** Although Mars 5 Ultra uses the exact same `zhinengpai-3ds006` / `zhinengpai-3ds006s` mainboards, kernel modules, and partition layout as Saturn 4 Ultra 12K, **never cross-flash** S4U 12K and Mars 5 Ultra images or Rev A and Rev B images (`tools/targets.py` and `cfw_update.sh` enforce strict `TARGET_ID` separation).

---

## 2. Model-Specific Hardware Traits

* **7-Inch 9K LCD & SPI Display Pipeline (`SG_SPI_RAW_STREAM = 1`):**
  * 7-inch 9K monochrome LCD: **`8520 × 4320 px`** (`18 × 18 µm` isotropic XY), active area **`153.36 × 77.76 mm`** (`119.25 cm²` — ~44% of S4U 12K's area).
  * Verified directly from stock `resources/exposure_test_image0..2.bin` (48-byte `0x12fd011d` header with `w = 0x2148 = 8520`, `h = 0x10e0 = 4320`):
    * Uses the exact same 2-byte `{0xfe, ...}` SPI command protocol and raw 4096-byte stream chunks as Saturn 4 Ultra 12K (`SG_SPI_RAW_STREAM = 1`).
    * RLE layout: **`8640` half-rows** (`4320 × 2`) of **`4260 px`** (`8520 / 2`), max run byte **`125`** (`0x7d`, `SG_RLE_MAXRUN = 125u`).
    * Black half-row (`sgmxmask.h`): **`36 bytes`** (`0x80` + `34 × 125` + `9` = `4260 px`; pure-black stream = `8640 × 36 = 311,040 B` + `256 B` zero pad = `311,296 B`).
* **Direct CS1237 24-Bit ADC Strain Gauge (`SG_GAUGE_CS1237 = 1`):**
  * Identical `/config/modules/4.9.84/cs1237.ko` driver (`/dev/cs1237_device`, 40 Hz, PGA 128, `SG_GAUGE_K_DEFAULT = 400.0` counts/g, 2-stage `220k` hold-off + `25 ms` recursive `median3` bit-shift glitch filter, `NRISE = 4`).
  * **Smaller build-plate buoyancy (`SG_PEEL_PEAKMIN = 180.0 g` default, auto-calibrated via `sglog/PLATE`):** Because the Mars 5 Ultra build plate has ~44% of the S4U 12K footprint, its buoyancy wave during vat tilt is ~130–150 g (vs ~320 g on 12K). `SG_PEEL_PEAKMIN = 180.0 g` provides the uncalibrated default, while running the 5-step Calibration wizard measures the actual build plate mass (`sglog/PLATE`) and sets `peak_min = clamp(0.27 × plate_g, 80, 800)` (~175 g for a ~650 g M5U plate, adapting automatically to Flex Plates).
* **No Built-In Vat Heater (`SG_HAS_HEATER = 0`):**
  * Identical compact `SG_MACH` struct layout to S4U 12K (`"has_heater": 0`). Z-axis **Resin Mixing** (`sgheat.c`, strokes up to `50 mm`) fits comfortably inside the `165 mm` Z travel.
* **Cooling Fan & UV PWM:**
  * Identical `pwm_tbl` routing to S4U 12K:
    * `m5u_revA` (`0x2d63fc`): `(4, 200, 5, 200, 1, 200, 0, 200)` → Fan `ch 2` = SoC `pwm1` (`hw_id = 1`, 25 kHz `sgfan.c` supported), UV `ch 3` = SoC `pwm0` (`hw_id = 0`).
    * `m5u_revB` (`0x2d73fc`): `(7, 200, 5, 200, 1, 200, 4, 200)` → Fan `ch 2` = SoC `pwm1` (`hw_id = 1`, 25 kHz `sgfan.c` supported), UV `ch 3` = FPGA PWM 0 (`hw_id = 4`, read via `SG_DSP_PWM_GET`).
* **Shorter Z Travel & Smaller Vat (`ChituGcode.gcode`):**
  * Z-axis travel (`SG_Z_MAX_MM`): **`165.0 mm`** (vs `220.0 mm` on S4U), `0.000625 mm/step` (`1/1600 mm/step`), Z motor currents `I6 F9 / S18`.
  * Tilt (X) axis: **`140.0°`** total angle, `0.00703125°/step`, `fq6630` / TMC5130 SPI driver, `I6 A9 / B25`, stock speeds `36 °/s` (first `N=50` layers) and `72 °/s` Normal / `144 °/s` Fast after layer `N`.
  * Vat dimensions: **`116 × 173 mm`**, max volume **`420 ml`**, AI camera check height `I208 B = 90.0 mm`, pause/finish relative lift `100.0 mm`.
  * Stock `customer` UBIFS volume: `0x2245000` (`35,934,208 B`, 283 LEBs, `fmt_version = 4`), identical to S4U 12K (~2.4–3.9 MB free within `0x2600000`).

---

## 3. Factory Defaults & Flex Plate (`SG_FX_*`)

Verified from stock `ChituGcode.gcode` (identical in `V1.4.3` and `V1.5.1B`):

| Parameter | G-code | `SG_MACH` Offset | Stock Value | Flex Plate (`+3.0 mm`) |
|---|---|---|---|---|
| Z zero | `I0 A0 Y` | `+0x40` (`float`) | `0.0 mm` | `3.0 mm` |
| Auto-level start / end | `I205 A / B` | `+0x1e8 / +0x1ec` (`float`) | `2.5 / -2.5 mm` | `5.5 / 0.5 mm` |
| Resin detect start / end | `I204 A / B` | `+0x1c8 / +0x1cc` (`float`) | `35.0 / 2.5 mm` | `38.0 / 5.5 mm` |
| Resin line max / min | `I4 X / Y` | `+0x198 / +0x19c` (`float`) | `21.0 / 3.0 mm` | `24.0 / 6.0 mm` |
| Volume reserve | `I204 R` | `+0x1e4` (`float`) | `50.0 ml` | `110.2 ml` (`+3 × 116 × 173 / 1000 = +60.2 ml`) |
| Level / Foreign thresholds | `I205 E / I206 C` | `+0x1f8 / +0x204` (`int32`) | `21000 / 30000` | unchanged |

---

## 4. `chitu` Binary Map (`m5u_revA` & `m5u_revB`)

Elegoo built the Mars 5 Ultra `chitu` binaries from the exact same source tree and page layout (`2,859,596 B` Rev A, `2,863,692 B` Rev B) as Saturn 4 Ultra 12K:

* **`m5u_revA` (`V1.4.3`) vs `s4u12k_revA` (`V1.5.3`):**
  * **100% of `.text`, `.data`, and `.bss` function & global addresses are identical** (`0x0` delta across all 203 verified signature words and globals).
  * Only `.rodata` string offsets differ by `-0x10` (`"ELEGOO MARS 5 Ultra"` vs `"ELEGOO Saturn 4 Ultra"`), placing `PT_LOAD[3]` `gap_file` at **`0x2a6628`** (`SG_U_STUB = 0x2b6628`).
* **`m5u_revB` (`V1.5.1B`) vs `s4u12k_revB` (`V1.5.4B`):**
  * Code below `0x50000` (`SG_Z_MOVE = 0x4f104`, `SG_Z_STOP = 0x4f0a0`, `SG_U_LOOP = 0x18898`, `SG_U_BACK = 0x188a0`): **`0x0` delta**.
  * Code and `.rodata` (`SG_T_OPS_ROM = 0x2065d4`) above `0x50000`: uniform **`-0x80` delta** relative to `s4u12k_revB`.
  * `.data`/`.bss` globals (`SG_PPTR = 0x2e04d8`, `SG_PSTATE = 0x2f7434`, `SG_MACH = 0x394550`, `SG_UI = 0x394930`, `SG_Z_PTR = 0x2eeee4`, `SG_T_PROF = 0x394660`): **`0x0` delta** (identical to `s4u12k_revB`).
  * `PT_LOAD[3]` `gap_file`: **`0x2a66b0`** (`SG_U_STUB = 0x2b66b0`).
* **Print struct `P` offsets:** Identical to S4U 12K (`+0xf8` hdr .. `+0x310` expo start).

---

## 5. Verification Status

* **239 / 239** signature words verified on both `m5u_revA` and `m5u_revB` via `tools/analysis/check_addrs.py` (including `SG_HAS_CPL = 1`).
* `tools/patch_cpu.py` verified on both binaries; `libsgtap.so` cross-compiled cleanly (`AA=1` & `AA=0`, zero warnings, `glibc <= 2.28`) against both stock `rootfs` trees.
* **Production / live-verified:** Active community printing confirmed on physical Mars 5 Ultra hardware (`SG_PEEL_PEAKMIN = 180.0 g` default + 5-step plate-weight calibration and M5U `sq_scale = 0.625`).
