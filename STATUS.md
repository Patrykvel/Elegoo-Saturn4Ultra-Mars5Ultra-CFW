# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.5.4` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`docs/plans/project-plan.md`](docs/plans/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,372/1,372 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **OrbitOS Community License 1.0** — new terms after dfc378b, prior GPL grants preserved. README and Pages updated. OEM contact via email or Discord. History and license notices reviewed. Full rights clearance and legal review remain outstanding. Commercial sublicensing requires contributor clearance.
- **Camera Stream Auto-Takeover Across Devices (`sgcam.c`, `06_sys_tilt.js`)** — replaced `409 Conflict` rejection for a second `/cam` viewer with clean handoff (`g_next_cli`): opening the stream on a new device immediately stops the previous viewer (non-blocking chunked EOF `0\r\n\r\n` + RTSP `TEARDOWN` + reconnect) and shows `Switched to another device` on the old device.
- **Automatic 16K 40 Hz Force Sensor Unlock & Launch Notice (`gauge_mode.sh`, `cfw_update.sh`, `sgwebd.tcl`, `build_mod.sh`, `build_release_patches.py`, WebGUI, `test_sgwebd_host.py`)** — baked 40 Hz (`GAUGE40=1`) directly into 16K release patches (hiding the Windows CFW Builder gauge selector via omitted `gauge_variants`), added safe `gauge_mode.sh auto` + `ack` invoked on every WebGUI update (`cfw_update.sh apply`) and `sgwebd.tcl` startup to auto-upgrade untouched stock 5 Hz (`<= v1.1.5`) 16K printers while permanently respecting manual 5 Hz opt-outs (`gauge_keep_5hz`, `v1.1.7+`, `GAUGE_VER`), and added WebGUI 40 Hz launch/welcome annotations noting full sensor speed is unlocked and reversible in *System → Diagnostics & Services*.
- **OrbitOS Rebrand, First-Time Welcome Modal, Per-Card Manual Links & Smooth 1% UV Fan Ramp (`mods/src/www/`, `sgfan.c`, `docs/`, `tools/win_builder/`, `README.md`, `tools/release.sh`)** — branded firmware as **OrbitOS** with new Orbit + Force Pulse SVG/PWA/ICO icon (`docs/orbitos_logo.svg`, `tools/win_builder/icon.ico`), added guided `#welcomedlg` first-time setup popup (inline locked-root password setup without current password, Force Sensor calibration prompt, User Manual link, and System reopen button), replaced all legacy `.qbtn`/`.qnote` toggles with direct per-card `?` manual-chapter links (`#ch-3..22`), and replaced `sgfan.c` `±3%` deadband jumps with `±0.7%` fractional hysteresis + smooth `1% / 1.5 s` slew-rate ramp.

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `828 KB` free measured live (`df -k /customer`); UBIFS already compresses text internally, while `app.gz.bin` (`~189 KB`) → `/tmp/sgweb/index.html` (`58 MB` free tmpfs) drops `cfw_update.sh` `need_kb` from `~853 KB` to `~393 KB` (`~435 KB` headroom).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Live print on `192.168.1.42` after power cycle: verify `640×360` preview, `max_isl_cm2`/`isl_cnt`/`max_isl_ymax`/`chord_mm`/`mono` in `peel_log.csv`, Auto-Slow transitions, Resin Profile `UV %`.
2. Package 6-target release bundles only when explicitly requested.
3. **Rebuild Windows CFW Builder `.exe` (`cfw-builder` release)** after publishing the next signed CFW release (`v1.5.4+`): run `gh workflow run build-windows-app.yml -f patches_release_tag=v<X.Y.Z>` (do **not** rebuild against unsigned `v1.5.3`) so the `.exe` ships with Ed25519 signature verification (`manifest.json.sig` + OTA), versioned `cfw_update_<target>_v<X.Y.Z>.tar.gz` parsing, and locked-root first-visit password instructions.
