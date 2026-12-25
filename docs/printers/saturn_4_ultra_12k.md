# Elegoo Saturn 4 Ultra 12K (`s4u12k_revA` & `s4u12k_revB`)

Hardware, stock firmware, and binary reference for the **Elegoo Saturn 4 Ultra 12K** (both Rev A and Rev B mainboards). See [`README.md`](README.md) for the cross-printer matrix.

---

## 1. Target & Firmware Identification

| Field | `s4u12k_revA` (Rev A) | `s4u12k_revB` (Rev B — Primary Test Printer) |
|---|---|---|
| **Stock Firmware Version** | `V1.5.3` | `V1.5.4B` |
| **`cbd_board_name` (`script.txt`)** | `zhinengpai-3ds006` | `zhinengpai-3ds006s` |
| **Compile Flag (`TARGET_CFLAG`)** | `-DSGTAP_TARGET_S4U12K_REVA` | `-DSGTAP_TARGET_S4U12K_REVB` |
| **Unpacked `work/` Directory** | `work/s4u12k_v153` | `work/s4u12k_v154B` |
| **Stock `ChituUpgrade.bin` Size** | `86,212,632 B` | `86,212,632 B` |
| **Stock `ChituUpgrade.bin` MD5** | `4d4c681251e0639aa9abee708ccb9b5c` | `aefc7970734a940e05863824bade1987` |
| **Stock `chitu` SHA-256** | `3739edbc588d0cabe34ba29b901ce2fc56b34dec10e51c211d961639363a9c02` | `c4e74ff8cb0ceb3ccdacdde03a910f0b6c349e6c67903ef93185919a237c1629` |
| **UV LED PWM Routing** | SoC `pwm0` (`hw_id = 0`, `SG_UV_PWM_FPGA = 0`) | FPGA PWM 0 (`hw_id = 4`, `SG_UV_PWM_FPGA = 1`) |
| **Power-Off Detection** | None | `power_off_detect_routine` present |

---

## 2. Model-Specific Hardware Traits

* **LCD & SPI Display Pipeline (`SG_SPI_RAW_STREAM = 1`):**
  * 10-inch 12K monochrome LCD: **`11520 × 5120 px`** (`19 × 24 µm` XY), active area **`218.88 × 122.88 mm`** (`268.96 cm²` — largest build-plate area in the fleet).
  * SPI stream format on `/dev/spidev0.0` (channel 0):
    * 2-byte control commands: `{0xfe, 0x00}`, `{0xfe, 0x10}`, `{0xfe, 0x20}`, `{0xfe, 0xfd}` (reset) and `{0xfe, 0x08}` (exposure show).
    * Raw compressed stream chunks (`4096 B` during print, no `0x3c` command byte, no `0x4c` trailer).
    * RLE layout: **`10240` half-rows** (`5120 × 2`) of **`5760 px`** (`11520 / 2`), max run byte **`125`** (`0x7d`, `SG_RLE_MAXRUN = 125u`).
    * Black half-row (`sgmxmask.h`): **`48 bytes`** (`0x80` + `46 × 125` + `9` = `5760 px`).
* **Direct CS1237 24-Bit ADC Strain Gauge (`SG_GAUGE_CS1237 = 1`):**
  * No external `/dev/ttyS1` gauge board. Kernel module `/config/modules/4.9.84/cs1237.ko` bit-bangs the CS1237 ADC over GPIO and exposes **`/dev/cs1237_device`** (`ioctl(fd, 0x40048800, 0x1c0005)` → **40 Hz**, PGA 128).
  * `chitu` reads 4-byte LE signed 24-bit samples, drops single-sample spikes (`|delta| > 200000`), and divides by `100` (load-cell sensitivity ~400 counts/g; `SG_GAUGE_K_DEFAULT = 400.0`, calibrated live at ~408.6 counts/g). `libsgtap.so` taps `read()` passively with a 2-stage CS1237 filter (`220k` ramp-aware 10-sample/`250 ms` hold-off gate + 1-sample `25 ms` recursive `median3`) that rejects GPIO bit-shift and power-down/wakeup sinc3 bursts without clipping fast squeeze/peel ramps.
  * 40 Hz rate uses `NRISE = 4` consecutive rising readings (~100 ms).
  * Because the large `218.88 × 122.88 mm` build plate loses ~300–325 g of resin buoyancy during vat tilt, `SG_PEEL_PEAKMIN = 350.0 g` prevents false separation triggers on empty/tiny layers.
* **No Built-In Vat Heater (`SG_HAS_HEATER = 0`):**
  * No `tank_*` fields in `SG_MACH` (`live.json` reports `"has_heater": 0`). Z-axis **Resin Mixing** (`sgheat.c`) and Flex Plate remain fully functional.
* **Cooling Fan & UV PWM:**
  * Cooling fan is logical PWM channel `2` (`SG_PWM_FAN_CH = 2`, SoC `pwm1` `hw_id = 1`), supporting **25 kHz ultrasonic PWM** (`sgfan.c`, `SG_DSP_PWM_FREQ`).
  * UV lamp is logical PWM channel `3` (`SG_PWM_UV_CH = 3`): SoC `pwm0` (`hw_id = 0`) on Rev A, FPGA PWM 0 (`hw_id = 4`, read via `SG_DSP_PWM_GET`) on Rev B.
* **Mechanics & Storage:**
  * Z-axis travel: **`220.0 mm`** (`1/1600 mm/step`); Tilt (X) stroke: **`140.0°`** (`0.00703125°/step`, `fq6630` / TMC5130 over SPI, Quiet Tilt `PWM_FREQ 1→0` ~31 kHz supported).
  * Vat size: **`143 × 244 mm`** (`750 ml`).
  * Stock `customer` UBIFS volume is `0x2245000` (~35.9 MB, 283 LEBs), leaving ~2.4–3.9 MB free within the `0x2600000` (38 MiB, 305 LEBs) UBI limit.

---

## 3. Factory Defaults & Flex Plate (`SG_FX_*`)

| Parameter | G-code | `SG_MACH` Offset | Stock Value | Flex Plate (`+3.0 mm`) |
|---|---|---|---|---|
| Z zero | `I0 A0 Y` | `+0x40` (`float`) | `0.0 mm` | `3.0 mm` |
| Auto-level start / end | `I205 A / B` | `+0x1e8 / +0x1ec` (`float`) | `3.0 / -3.0 mm` | `6.0 / 0.0 mm` |
| Resin detect start / end | `I204 A / B` | `+0x1c8 / +0x1cc` (`float`) | `45.0 / 2.0 mm` | `48.0 / 5.0 mm` |
| Resin line max / min | `I4 X / Y` | `+0x198 / +0x19c` (`float`) | `25.5 / 4.0 mm` | `28.5 / 7.0 mm` |
| Volume reserve | `I204 R` | `+0x1e4` (`float`) | `100.0 ml` | `204.7 ml` (`+104.7 ml`) |
| Level / Foreign thresholds | `I205 E / I206 C` | `+0x1f8 / +0x204` (`int32`) | `~21000 / ~30000` | unchanged |

---

## 4. `chitu` Binary Map (`Rev A` vs `Rev B`)

* **Print struct `P` (`*(uint32_t *)0x2df4d8` Rev A / `0x2e04d8` Rev B):** `+0xf8` hdr, `+0x100` bot, `+0x104` trans, `+0x210` target Z, `+0x218` layer thickness, `+0x238` UV, `+0x23c` expo ms, `+0x240` light-off, `+0x24c` wait ms, `+0x29c` layer, `+0x2f3` state, `+0x2f4` exposing flag, `+0x300` wait start, `+0x310` expo start.
* **Rev A (`V1.5.3`) → Rev B (`V1.5.4B`) deltas:**
  * Code before `power_off_detect_routine` (`SG_Z_MOVE = 0x4f104`, `SG_Z_STOP = 0x4f0a0`): delta `0x0`.
  * Code after `power_off_detect_routine`: uniform delta **`+0xe8`**.
  * `.data`/`.bss` globals (`SG_PPTR`, `SG_PSTATE`, `SG_MACH`, `SG_UI`, `SG_Z_PTR`, `SG_T_PROF`): uniform delta **`+0x1000`**.
  * `patch_cpu.py` `gap_file`: `0x2a6638` (Rev A, `SG_U_STUB = 0x2b6638`) / `0x2a6788` (Rev B, `SG_U_STUB = 0x2b6788`).

---

## 5. Verification Status & Live Tuning

* **203 / 203** signature words verified per target in `tools/analysis/check_addrs.py`.
* **Live-verified daily driver (`s4u12k_revB`):** All subsystems (Dynamic Wait, Wait Times Testing, Resin Mixing, Multi Exposure, Layer Preview, Quiet Tilt PWM, Smart UV Fan, Dynamic Lift & Dynamic Tilt) tested on physical 12K Rev B hardware.
* **Recommended 12K Dynamic Tilt settings:** `min 45°`, `base 110–140°`, `follow 12°`, `rebound 35%`.
