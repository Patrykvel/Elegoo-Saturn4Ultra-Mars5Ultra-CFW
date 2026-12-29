# Elegoo Saturn 4 Ultra 16K (`s4u16k_revA` & `s4u16k_revB`)

Hardware, stock firmware, and binary reference for the **Elegoo Saturn 4 Ultra 16K** (both Rev A and Rev B mainboards). See [`README.md`](README.md) for the cross-printer matrix.

---

## 1. Target & Firmware Identification

| Field | `s4u16k_revA` (Rev A) | `s4u16k_revB` (Rev B) |
|---|---|---|
| **Stock Firmware Version** | `V1.5.9` | `V1.5.7B` |
| **`cbd_board_name` (`script.txt`)** | `zhinengpai-3dbs009` | `zhinengpai-3dbs009s` |
| **Compile Flag (`TARGET_CFLAG`)** | `-DSGTAP_TARGET_S4U16K_REVA` *(default)* | `-DSGTAP_TARGET_S4U16K_REVB` |
| **Unpacked `work/` Directory** | `work/s4u16k_v159` | `work/s4u16k_v157B` |
| **Stock `ChituUpgrade.bin` Size** | `80,371,736 B` | `80,371,736 B` |
| **Stock `ChituUpgrade.bin` MD5** | `2fa5c763a49e565b963ec0cf87704762` | `769c9b1068e9c6d71318a1c49b72208d` |
| **Stock `chitu` SHA-256** | `e91bd45a4688c3435235214064d36be2c24e02dd6fd56c2532f0ed772333f318` | `759ff9fcc18863d1f7569eacdd034859d0f291390176c89bbc48e17dcf8ea16b` |
| **UV LED PWM Routing** | SoC `pwm0` (`hw_id = 0`, `SG_UV_PWM_FPGA = 0`) | FPGA PWM 0 (`hw_id = 4`, `SG_UV_PWM_FPGA = 1`) |
| **Power-Off Detection** | None | `power_off_detect_routine` present |

---

## 2. Model-Specific Hardware Traits

* **LCD & SPI Display Pipeline (`SG_SPI_RAW_STREAM = 0`):**
  * 10-inch 16K monochrome LCD: **`15120 × 6230 px`**, active area **`211.68 × 118.37 mm`** (`250.57 cm²`).
  * SPI stream format on `/dev/spidev0.0` (channel 0):
    * 4-byte control commands: `{0x28,0,0,0}`, `{0x2a,0,0,0}`, `{0x2c,0,0,0}` (reset/off) and `{0x29,0,0,0}` (exposure show).
    * Compressed layer payload is framed in **`0x3c`-prefixed packets** (`0x3c` + chunk bytes) followed by **`8 × 2048 B` `0x4c` trailer frames**.
    * RLE layout: **`12460` half-rows** (`6230 × 2`) of **`7560 px`** (`15120 / 2`), max run byte **`72`** (`SG_RLE_MAXRUN = 72u`).
    * Black half-row (`sgmxmask.h`): **`106 bytes`** (`0x80` + `104 × 72` + `71` = `7560 px`).
* **Built-In Vat Resin Heater (`SG_HAS_HEATER = 1`):**
  * Only printer family in the fleet with a built-in vat heater (`SG_H_DEV = 0x2fed38`, `SG_H_SETSTATE = 0x8aae0` Rev A / `0x8ac10` Rev B).
  * Supports pre-print vat heating, print temperature maintenance, *Continuous Print Heating* (`sgheat_ctl.h` / `sgwait.c`, 20–45 °C), and Z-axis Resin Mixing (`sgheat.c`).
  * `SG_MACH` includes `tank_*` heater fields, shifting fields above `+0x198` by `+0x2c` compared to heater-less printers (`12K` / `Mars 5 Ultra`).
* **External UART Strain Gauge (`SG_GAUGE_CS1237 = 0`):**
  * External strain-gauge MCU board connected over **`/dev/ttyS1`** (`115200 8N1`, 9-byte frames with CRC-16/KERMIT; ~100 counts/g scale). The stock mode runs at ~5 Hz; the optional IRQ-safe [**40 Hz mode**](../strain_gauge_board_fw.txt) (switched live via `gauge_mode.sh` / WebGUI) uses the same UART path.
  * The peel rebound detector adapts its rising-sample count to the live gauge rate. At ~5 Hz it uses two consecutive rising samples (~400 ms). The default `SG_PEEL_PEAKMIN` is 100.0 g.
  * The 4 Hz WebGUI feed retains up to 80 recent gauge frames and at least the latest 20 when available. At 40 Hz this gives the browser roughly two seconds to catch up after a delayed poll.
* **Cooling Fan & UV PWM:**
  * UV lamp is logical PWM channel `0` (`SG_PWM_UV_CH = 0`): routed to SoC `pwm0` (`hw_id = 0`) on Rev A and FPGA PWM 0 (`hw_id = 4`, read via `SG_DSP_PWM_GET`) on Rev B.
  * Cooling fan is logical PWM channel `3` (`SG_PWM_FAN_CH = 3`), driven via 7-byte `0xfe 0x04 0x01 ...` frames on SPI channel 1 (`SG_DSP_PWM_FREQ = 0`, fixed FPGA PWM period).
* **Mechanics & Storage:**
  * Z-axis travel: **`220.0 mm`** (`1/1600 mm/step`); Tilt (X) stroke: **`140.0°`** (`0.00703125°/step`, `fq6630` / TMC5130 over SPI).
  * Vat size: **`143 × 244 mm`** (`750 ml`).
  * Stock `customer` UBIFS volume is `0x1cb3000` (~30.1 MB), leaving ~7.9 MB free within the `0x2600000` (38 MiB) UBI volume.

---

## 3. Factory Defaults & Flex Plate (`SG_FX_*`)

| Parameter | G-code | `SG_MACH` Offset | Stock Value | Flex Plate (`+3.0 mm`) |
|---|---|---|---|---|
| Z zero | `I0 A0 Y` | `+0x40` (`float`) | `0.0 mm` | `3.0 mm` |
| Auto-level start / end | `I205 A / B` | `+0x214 / +0x218` (`float`) | `3.0 / -3.0 mm` | `6.0 / 0.0 mm` |
| Resin detect start / end | `I204 A / B` | `+0x1f4 / +0x1f8` (`float`) | `45.0 / 3.0 mm` | `48.0 / 6.0 mm` |
| Resin line max / min | `I4 X / Y` | `+0x1c4 / +0x1c8` (`float`) | `32.0 / 8.0 mm` | `35.0 / 11.0 mm` |
| Vat heater pos E / Z | `I215 E / Z` | `+0x2a0 / +0x2a8` (`double`) | `18.0 / 5.0 mm` | `21.0 / 8.0 mm` |
| Volume reserve | `I204 R` | `+0x210` (`float`) | `100.0 ml` | `204.7 ml` (`+104.7 ml`) |
| Level / Foreign thresholds | `I205 E / I206 C` | `+0x224 / +0x230` (`int32`) | `~4000 / ~3000` | unchanged |

---

## 4. `chitu` Binary Map (`Rev A` vs `Rev B`)

* **Print struct `P` (`*(uint32_t *)0x2eb6d8`):** `+0x108` hdr, `+0x110` bot, `+0x114` trans, `+0x220` target Z, `+0x228` layer thickness, `+0x248` UV, `+0x24c` expo ms, `+0x250` light-off, `+0x25c` wait ms, `+0x2ac` layer, `+0x30b` state, `+0x30c` exposing flag, `+0x318` wait start, `+0x338` expo start (`+0x10`..`+0x28` higher than 12K/M5U due to extra fields).
* **Rev A (`V1.5.9`) → Rev B (`V1.5.7B`) deltas:**
  * Code before `power_off_detect_routine` (`SG_Z_MOVE = 0x5361c`, `SG_Z_STOP = 0x535b8`): delta `0x0`.
  * Code after `power_off_detect_routine`: uniform delta **`+0x130`**.
  * `.data`/`.bss` globals (`SG_PPTR = 0x2eb6d8`, `SG_MACH = 0x39fa30`, `SG_UI = 0x39fe78`, `SG_PSTATE = 0x30280c`): identical (`0x0` delta).
  * `patch_cpu.py` `gap_file`: `0x2b14b4` (Rev A, `SG_U_STUB = 0x2c14b4`) / `0x2b164c` (Rev B, `SG_U_STUB = 0x2c164c`).

---

## 5. Verification Status

* **250 / 250** signature words verified per target in `tools/analysis/check_addrs.py`.
* Live-verified on Saturn 4 Ultra 16K hardware (`Rev A` upstream baseline; `Rev B` ported with FPGA UV PWM support).
