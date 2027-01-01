# Supported Printers & Hardware Abstraction Guide (`docs/printers/`)

This directory is the **single source of truth** for printer-specific hardware differences, firmware checksums, factory machine parameters, and `chitu` binary profiles across all supported Elegoo printers and board revisions.

* Shared algorithms and subsystem designs live in [`docs/ARCHITECTURE.md`](../ARCHITECTURE.md) and `docs/*.txt`.
* Per-model hardware and binary specifics live here:
  * **[`saturn_4_ultra_16k.md`](saturn_4_ultra_16k.md)** — Elegoo Saturn 4 Ultra 16K (`Rev A V1.5.9` & `Rev B V1.5.7B`)
  * **[`saturn_4_ultra_12k.md`](saturn_4_ultra_12k.md)** — Elegoo Saturn 4 Ultra 12K (`Rev A V1.5.3` & `Rev B V1.5.4B`)
  * **[`mars_5_ultra.md`](mars_5_ultra.md)** — Elegoo Mars 5 Ultra 9K (`Rev A V1.4.3` & `Rev B V1.5.1B`)

---

## 1. Registered Firmware & Board Matrix (6 Targets)

`tools/targets.py` enforces a strict **5-field identity match** (`chitu` SHA-256, stock `.bin` MD5, stock `.bin` byte size, `script.txt` `cbd_board_name`, and `#upgrade_bin_version`) before allowing a build.

| `TARGET_ID` | Printer & Revision | Stock FW | `cbd_board_name` | Stock `.bin` Size | Stock `.bin` MD5 | `chitu` SHA-256 | Profile Doc |
|---|---|---|---|---:|---|---|---|
| `s4u16k_revA` | Saturn 4 Ultra 16K Rev A | `V1.5.9` | `zhinengpai-3dbs009` | `80,371,736` | `2fa5c763a49e565b963ec0cf87704762` | `e91bd45a...2333f318` | [16K Doc](saturn_4_ultra_16k.md) |
| `s4u16k_revB` | Saturn 4 Ultra 16K Rev B | `V1.5.7B` | `zhinengpai-3dbs009s` | `80,371,736` | `769c9b1068e9c6d71318a1c49b72208d` | `759ff9fc...7dcf8ea16b` | [16K Doc](saturn_4_ultra_16k.md) |
| `s4u12k_revA` | Saturn 4 Ultra 12K Rev A | `V1.5.3` | `zhinengpai-3ds006` | `86,212,632` | `4d4c681251e0639aa9abee708ccb9b5c` | `3739edbc...363a9c02` | [12K Doc](saturn_4_ultra_12k.md) |
| `s4u12k_revB` | Saturn 4 Ultra 12K Rev B | `V1.5.4B` | `zhinengpai-3ds006s` | `86,212,632` | `aefc7970734a940e05863824bade1987` | `c4e74ff8...185919a237c1629` | [12K Doc](saturn_4_ultra_12k.md) |
| `m5u_revA` | Mars 5 Ultra Rev A | `V1.4.3` | `zhinengpai-3ds006` | `86,208,536` | `cd77c955050bfbf5a5c3f29394e15695` | `355c0e9c...0cf8d5253f` | [M5U Doc](mars_5_ultra.md) |
| `m5u_revB` | Mars 5 Ultra Rev B | `V1.5.1B` | `zhinengpai-3ds006s` | `86,208,536` | `ef430ddac8e5a9c03e068ae242c6985b` | `1c306a4c...d1b966000` | [M5U Doc](mars_5_ultra.md) |

> **Safety Rule — Never Cross-Flash!**
> * Notice that **Saturn 4 Ultra 12K** and **Mars 5 Ultra** share the exact same physical mainboards (`zhinengpai-3ds006` on Rev A and `zhinengpai-3ds006s` on Rev B), but drive completely different LCD panels (`11520×5120` vs `8520×4320`) and Z strokes (`220 mm` vs `165 mm`).
> * Within every printer family, **Rev A** drives UV LED PWM on **SoC `pwm0` (`hw_id=0`)** while **Rev B** drives UV LED PWM on **FPGA PWM 0 (`hw_id=4`)**. Flashing Rev A onto Rev B (or vice versa) leaves the UV lamp dark.

---

## 2. Hardware Capability Matrix (`SG_*` Contract)

**Golden Portability Rule:** Feature modules (`sglayer.c`, `sgmxmask.h`, `sgdisp.c`, `sgspi.c`, `sgmx.c`, `sgpeel.c`, `sgdl.c`, `sgmach.c`, `sgheat.c`, `sgfan.c`, `sgwtest.c`) **must never check printer model names** (`#ifdef SGTAP_12K`, `#ifdef SGTAP_TARGET_...`). Instead, each target profile in [`mods/src/sgtap/sgaddr.h`](../../mods/src/sgtap/sgaddr.h) defines explicit hardware capability macros:

| Capability / Constant | Saturn 4 Ultra 16K (`Rev A` / `Rev B`) | Saturn 4 Ultra 12K (`Rev A` / `Rev B`) | Mars 5 Ultra 9K (`Rev A` / `Rev B`) |
|---|---|---|---|
| **SoC / OS / `glibc`** | SSD202D, Linux 4.9.84, glibc 2.28 | SSD202D, Linux 4.9.84, glibc 2.28 | SSD202D, Linux 4.9.84, glibc 2.28 |
| **Mainboard (`Rev A` / `Rev B`)** | `3dbs009` / `3dbs009s` | `3ds006` / `3ds006s` | `3ds006` / `3ds006s` |
| **`SG_HAS_HEATER`** | `1` (built-in vat heater + `tank_*` struct fields) | `0` (no vat heater; Z-axis Resin Mixing works) | `0` (no vat heater; Z-axis Resin Mixing works) |
| **`SG_GAUGE_CS1237`** | `0` (`/dev/ttyS1` external MCU UART, ~5 Hz stock or optional 40 Hz) | `1` (`/dev/cs1237_device` GPIO ADC, 40 Hz, `NRISE=4`) | `1` (`/dev/cs1237_device` GPIO ADC, 40 Hz, `NRISE=4`) |
| **`SG_UV_PWM_FPGA`** | `0` (Rev A SoC `pwm0`) / `1` (Rev B FPGA PWM0) | `0` (Rev A SoC `pwm0`) / `1` (Rev B FPGA PWM0) | `0` (Rev A SoC `pwm0`) / `1` (Rev B FPGA PWM0) |
| **Cooling Fan PWM** | `SG_PWM_FAN_CH=3` (FPGA SPI ch 1, fixed period) | `SG_PWM_FAN_CH=2` (SoC `pwm1`, 25 kHz capable) | `SG_PWM_FAN_CH=2` (SoC `pwm1`, 25 kHz capable) |
| **`SG_HAS_FORCE_SCREEN`** | `0` | `0` | `0` (Rev A, unverified) / `1` (Rev B: [force view on the 480 × 800 touch screen](../screen_force.txt)) |
| **`SG_SPI_RAW_STREAM`** | `0` (`0x28/2a/2c/29` 4B cmds, `0x3c` pkt, `0x4c` tail) | `1` (`{0xfe,...}` 2B cmds, raw 4096 B chunks) | `1` (`{0xfe,...}` 2B cmds, raw 4096 B chunks) |
| **`SG_STREAM_MIRX` / `SG_STREAM_MIRY`** | `1` / `1` (180° vs front view per `exposure_test_image0.bin`, [GOO pixels retain stream order](../exposure_lcd_pipeline.txt)) | `1` / `1` (180° vs front view, GOO pixels retain stream order in emulation) | `1` / `1` (180° vs front view, GOO pixels retain stream order in emulation) |
| **`SG_LCD_W` × `SG_LCD_H`** | `15120 × 6230` (10" 16K) | `11520 × 5120` (10" 12K) | `8520 × 4320` (7" 9K, 18 µm XY) |
| **`SG_LCD_MM_W` × `SG_LCD_MM_H`** | `211.68 × 118.37 mm` (`250.57 cm²`) | `218.88 × 122.88 mm` (`268.96 cm²`) | `153.36 × 77.76 mm` (`119.25 cm²`) |
| **RLE Half-Rows × Half-Width** | `12460 × 7560 px` | `10240 × 5760 px` | `8640 × 4260 px` |
| **`SG_RLE_MAXRUN` / Black Half-Row** | `72` (`0x48`) → `106 B` (`0x80 + 104×72 + 71`) | `125` (`0x7d`) → `48 B` (`0x80 + 46×125 + 9`) | `125` (`0x7d`) → `36 B` (`0x80 + 34×125 + 9`) |
| **`SG_Z_MAX_MM` / Z Step** | `220.0 mm` (`1/1600 mm/step`) | `220.0 mm` (`1/1600 mm/step`) | `165.0 mm` (`1/1600 mm/step`) |
| **Tilt Motor (`fq6630` / TMC5130)** | `140°` (`0.00703125°/step`) | `140°` (`0.00703125°/step`) | `140°` (`0.00703125°/step`) |
| **`SG_PEEL_PEAKMIN` (Default Buoyancy Floor)** | `100.0 g` (overridden by `0.27 × sglog/PLATE` after 5-step calibration) | `350.0 g` (overridden by `0.27 × sglog/PLATE` after 5-step calibration) | `180.0 g` (overridden by `0.27 × sglog/PLATE` after 5-step calibration) |
| **Vat Dimensions (`W × H`, Max Vol)** | `143 × 244 mm`, `750 ml` | `143 × 244 mm`, `750 ml` | `116 × 173 mm`, `420 ml` |
| **Flex Plate `+3 mm` (`SG_FX_*`)** | `lev 3/-3`, `det 45/3`, `line 32/8`, `res 100→204.7` | `lev 3/-3`, `det 45/2`, `line 25.5/4`, `res 100→204.7` | `lev 2.5/-2.5`, `det 35/2.5`, `line 21/3`, `res 50→110.2` |
| **Stock `customer` UBIFS / Free Space** | `0x1cb3000` (~30.1 MB / ~7.9 MB free in 38 MiB) | `0x2245000` (~35.9 MB / ~2.4–3.9 MB free in 38 MiB) | `0x2245000` (~35.9 MB / ~2.4–3.9 MB free in 38 MiB) |

---

## 3. Feature Impact Map (Checklist When Adding or Modifying Features)

Whenever you implement a new feature or modify an existing subsystem, consult this table to make sure all 3 printer families and both board revisions are handled cleanly:

| Feature / Subsystem | Capabilities & Constraints to Check | Files Involved |
|---|---|---|
| **Layer Preview & Geometry Gate** | Use `SG_LCD_W`, `SG_LCD_H`, `SG_LCD_MM_W`, `SG_LCD_MM_H`, and `SG_SPI_RAW_STREAM` (2-byte `0xfe` vs `0x3c` packet framing). Never hardcode pixel counts or plate area. | `mods/src/sgtap/sglayer.c`, `mods/src/sgtap/sgpeel.c` |
| **Multi Exposure & Display Control** | `sgmxmask.h` auto-derives `MXM_HALFROWS`, `MXM_HALFPX`, `MXM_BLACKLEN` from `SG_LCD_*` and `SG_RLE_MAXRUN`. Frame streaming uses `SG_SPI_RAW_STREAM`; UV PWM readback uses `SG_UV_PWM_FPGA`. | `mods/src/sgtap/sgmxmask.h`, `mods/src/sgtap/sgmx.c`, `mods/src/sgtap/sgdisp.c`, `mods/src/sgtap/sgspi.c` |
| **Dynamic Lift & Dynamic Tilt** | [Trace Full Auto from frame to live signals](../ARCHITECTURE.md#tracing-a-layer-through-full-auto). Check `SG_GAUGE_CS1237` (40 Hz vs 5 Hz sample rate → `NRISE`) and active buoyancy floor (`sg_peel_peakmin()`: `0.27 × sglog/PLATE` from 5-step calibration, falling back to `SG_PEEL_PEAKMIN`). Keep `sgdl.c` & `sgpeel.c` pure C with `#ifndef` defaults for standalone host tests. | `mods/src/sgtap/sgpeel.c`, `mods/src/sgtap/sgdl.c`, `mods/src/sgtap/sgtilt.c`, `mods/src/sgtap/sgweb.c` |
| **Vat Heating & Resin Mixing** | Guard vat heater logic and `tank_*` struct reads with `#if SG_HAS_HEATER`. Keep Z-axis Resin Mixing heights below `SG_Z_MAX_MM` (`165 mm` minimum across fleet). | `mods/src/sgtap/sgheat.c`, `mods/src/sgtap/sgwait.c` |
| **Machine Settings & Flex Plate** | `SG_MACH` omits `tank_*` fields when `SG_HAS_HEATER == 0` (shifting offsets above `0x198` by `-0x2c`). Use `SG_MS_LEVEL`, `SG_MS_FOREIGN`, and `SG_FX_*` macros. | `mods/src/sgtap/sgmach.c`, `mods/src/sgtap/sgwtest.c`, `mods/customer/mod/machlib.tcl` |
| **Smart UV Fan PWM** | `SG_DSP_PWM_FREQ` is non-zero only on boards where cooling fan is on SoC `pwm1` (`3ds006`/`3ds006s`, i.e. 12K & M5U); 16K drives fan over FPGA SPI (`SG_DSP_PWM_FREQ == 0`). | `mods/src/sgtap/sgfan.c` |
| **Web Dashboard & Tcl Helpers** | Read capabilities from `live.json` (`heat.has_heater`, `board`) or `/customer/mod/TARGET` (`TARGET_ID`, `HAS_HEATER`, `LCD_W`, `LCD_H`, `Z_MAX_MM`) — never match printer names in JS/Tcl/shell. | `mods/customer/mod/www/index.html`, `mods/customer/mod/sgwebd.tcl`, `mods/customer/mod/stock_restore.sh`, `mods/customer/mod/cfw_update.sh` |
| **Customer Volume Size Budget** | Keep overlay additions compact: 12K and Mars 5 Ultra stock `customer` volumes leave ~2.4–3.9 MB free inside the 38 MiB (`0x2600000`) UBI limit. | `mods/customer/`, `tools/build_volume.py` |

---

## 4. How to Add a New Printer Model or Firmware Revision

1. **Unpack on Linux/WSL ext4:**
   ```bash
   python3 tools/unpack.py work/<stock>.bin work/<dir> --extract-fs
   ```
2. **Survey hardware & identity:**
   * Record `source_md5` and `source_size` from `work/<dir>/manifest.json`, `#upgrade_bin_version` and `cbd_board_name` from `work/<dir>/script.txt`, and `sha256sum work/<dir>/fs/customer/resources/chitu`.
   * Inspect `ChituGcode.gcode` (Z travel, tilt speed/angle, vat size, `I204`/`I205`/`I4` defaults) and `exposure_test_image0.bin` header (`+0x08`: `uint16_t width, height`; `+0x30`: RLE stream half-row width & max run byte).
   * Check kernel modules in `fs/miservice/modules/4.9.84/` (`cs1237.ko` vs `/dev/ttyS1`), `pwm_tbl` in `chitu` (UV channel `hw_id <= 3` SoC vs `>= 4` FPGA), and heater presence.
3. **Add profiles & verify:**
   * Add a target block with all `SG_*` capability macros and `*_sig_target[]` tables to [`mods/src/sgtap/sgaddr.h`](../../mods/src/sgtap/sgaddr.h).
   * Register the 5-field identity in [`tools/targets.py`](../../tools/targets.py).
   * Add the `chitu` SHA-256 profile to [`tools/patch_cpu.py`](../../tools/patch_cpu.py).
   * Add the target to [`tools/analysis/check_addrs.py`](../../tools/analysis/check_addrs.py) and verify **100% signature match**:
     ```bash
     python3 tools/analysis/check_addrs.py
     ```
   * Cross-compile `libsgtap.so` (`AA=1` and `AA=0`) with zero warnings and build the full image via `tools/build_mod.sh`.
   * Document the new model/revision in `docs/printers/<model>.md` and update the matrix above.
