# LUMEN Format (`v1.0`) Implementation Plan

**Status:** Planned (future milestone)  
**Target Baseline:** CFW `V1.5.3+` (all 6 targets: Saturn 4 Ultra 16K Rev A/B, Saturn 4 Ultra 12K Rev A/B, Mars 5 Ultra Rev A/B)  
**Format Specification:** [LUMEN v1.0](https://openresin.org/specs/lumen/) (Open Resin Alliance, MIT license)  
**Reference & Conformance Corpus:** `Open-Resin-Alliance/LumenFormat` (`v1.0`, `test-vectors/`)

---

## 1. Goal & Architectural Decision

Bring full-fledged, spec-compliant **`.lumen`** print support (including headless USB printing without a browser, touchscreen thumbnails, `LROV` per-layer overrides, `PROF` resin profile import, and full compatibility with Dynamic Tilt, Dynamic Wait, Live Layer Preview, Multi-Exposure, and EFC) to all 6 supported Elegoo targets **without reverse-engineering or binary-patching `chitu`'s closed-source file parser** and **without touching `ChituFPGA.bin` or requiring a USB reflash** for existing CFW users.

### Chosen Architecture: Hybrid `CFWLUM` Proxy + On-the-Fly SPI Injection (Option 2)

```text
  [model.lumen on /media/mmcblk0p3 or /media/sd*]   (small, zstd + ZDIC compressed)
          │
          ├─(1) Fast header-only pass (<0.5 s, HEAD+META+LROV+PREV+LTBL)
          │     by `sglumen --proxy` (triggered on upload or USB mount watcher)
          ▼
  [model.lumen.goo]  (~200–500 KB proxy: PREV thumbnail + resolved layer timings
                      + `CFWLUM` tag in 0x0c..0x43 + 1-run black dummy layers)
          │
          ├─(2) User taps Print on Touchscreen, WebGUI, or SDCP
          │     `chitu` runs leveling, Z/tilt motion, timing, pause/resume, UI progress
          │     `sglog.c` detects `CFWLUM` tag -> arms `sglumen_rt`
          ▼
  [Out-of-process `sglumen` streaming worker]
          │  • Keeps 1 sequential ZSTD_DStream open on current LAYR chunk
          │  • Pre-decodes layer N+1 during layer N exposure/peel (~3–6 s idle CPU)
          │  • Streams REE runs -> FPGA half-row RLE directly (no full-frame bitmap)
          │  • Writes ready layer RLE to `/tmp/sgweb/lumen_next.rle` (tmpfs)
          ▼
  [libsgtap.so -> `sgspi.c` / `sgdisp.c`]
          │  • Replaces dummy SPI layer stream with real FPGA RLE via `dsp_stream_raw()`
          │  • Feeds upstream of `sglayer.c` (Live Preview + Geometry Gate),
          │    `sgmx.c` (Multi-Exposure), and `sgefc.c` (EFC)
          ▼
  [Lattice LIFCL-17 FPGA -> Exposure LCD]  (stock ChituFPGA.bin untouched)
```

### Why Option 2 over Full `chitu` Parser RE (Option 1) or Browser-Only Conversion (Option 3)

| Approach | File size on Wi-Fi / eMMC | Headless USB + Touchscreen | `chitu` RE risk (6 targets) | Estimated effort |
|---|---|---|---|---|
| **Option 1:** Native `chitu` parser hooks | Small `.lumen` | Yes | Very high (UI/SDCP/parser/`file_info` across 6 binaries) | ~3–5 weeks |
| **Option 2 (Chosen):** `CFWLUM` proxy + `sglumen` + SPI injection | Small `.lumen` (+ ~0.4 MB proxy) | **Yes** (background USB watcher) | **Zero new `chitu` addresses** (reuses `sglog`/`sgspi`/`sgdisp`) | **~1 week** |
| **Option 3:** Browser `.lumen` → `.goo` on upload | Large `.goo` | No (requires browser) | Zero | ~2–3 days |

> **Reusability note:** 100% of the LUMEN codec (`sglumen`, `zstddeclib`, REE → FPGA RLE, validation, `PROF` / `LROV` handling, conformance tests) is identical between Option 2 and Option 1. Starting with Option 2 delivers working 6-target support quickly without discarding any work if native `chitu` file-list hooking is ever revisited.

---

## 2. Platform Constraints & Resource Budgets

All components must obey the hard CFW constraints from [`docs/ARCHITECTURE.md`](../ARCHITECTURE.md), [`docs/live_system.txt`](../live_system.txt), and [`docs/printers/README.md`](../printers/README.md):

* **SoC & RAM:** SigmaStar SSC011A (dual-core Cortex-A7), **116 MB RAM (~74 MB free)**, no swap.
  * Never allocate a full raster frame (16K 8-bit frame = `15120 × 6230 = 94.2 MB` → instant OOM). All REE → FPGA RLE conversion must operate **run-to-run / scanline-by-scanline** in O(row) memory.
  * Cap zstd streaming decompression window via `ZSTD_DCtx_setParameter(dctx, ZSTD_d_windowLogMax, 23)` (**8 MB max window**, tunable up to 16 MB only if free RAM permits). Total worker RSS budget: **≤ 12 MB**.
* **Flash (`/customer`):** Only **~828 KB free** measured live on `s4u12k_revB` (~435 KB OTA headroom after `app.gz.bin`).
  * Use Meta's official single-file decode-only **`zstddeclib.c`** compiled with `-Os -DZSTD_LEGACY_SUPPORT=0` (single-threaded, no compressor, no legacy codecs): expected **~45–70 KB** ARMv7 binary (**~30–40 KB** compressed on UBIFS).
  * If `/customer` headroom ever tightens further, `sglumen` can alternatively be staged in `/media/mmcblk0p2/sglog/` (510 MB exFAT) and copied to `/tmp/` (58 MB tmpfs, `+x`) at boot — consuming 0 KB on `/customer`.
* **Toolchain & glibc 2.28:** Cross-compile via `arm-linux-gnueabihf-gcc` (`-std=gnu11 -U_TIME_BITS -U_FILE_OFFSET_BITS`, 32-bit `time_t`/`off_t`, `-Wl,-z,defs`). **Never** use `strtol`, `strtoull`, `atoi`, `sscanf`, `scanf` (triggers missing `__isoc23_*` symbols). Use `open64`/`lseek64`/`fstat64` where files may exceed 2 GB.
* **Target Portability:** Geometry and SPI framing must derive solely from `SG_*` capability macros in `sgaddr.h` (`SG_LCD_W`, `SG_LCD_H`, `SG_RLE_MAXRUN`, `SG_SPI_RAW_STREAM`, `SG_STREAM_MIRX`, `SG_STREAM_MIRY`), never model `#ifdef`s.
* **Safety & Kill Switch:** Dedicated kill switch `/customer/mod/sglumen_disable`. Out-of-process `sglumen` worker ensures any malformed `.lumen` file or OOM kills only the worker — never `chitu`.

---

## 3. Specification Coverage Matrix (`LUMEN v1.0`)

| Spec Section / Chunk | Handling in CFW | Notes |
|---|---|---|
| **§3** File Header (`LUMN`), Chunk Directory, Trailer (`LEND` + `CRC-32C`) | **Full** | Validate magic, version (`1`), retired flag bits (`0,2,4` → reject), unknown bits (`5..31` → ignore), `total_uncompressed_size`, and `CRC-32C` (Castagnoli). |
| **§4.1 `HEAD`** | **Full** | Verify `display_width_px` / `display_height_px` against `SG_LCD_W` / `SG_LCD_H` (reject mismatch cleanly). |
| **§4.2 `META`** | **Full** | Parse required + optional JSON timing, motion, wait, PWM, and `vat_temperature_c` (16K `SG_HAS_HEATER=1`). |
| **§4.3 `PROF`** | **Full** | Extract and expose for one-click import into CFW Resin Profiles (`mods/src/www/` + `sgwebd.tcl`). |
| **§4.4 `AUTH`** | **Reject on printer / Optional WebGUI pre-decrypt** | Argon2id memory cost can exceed printer RAM; reject `ENCRYPTED` flag on-printer with a clear error message, and optionally support password unlock client-side in WebGUI before upload. |
| **§4.5 `LROV`** | **Full (REQUIRED by spec)** | Resolve per-layer sparse JSON deltas after §8 bottom/transition blending and write exact per-layer parameters into the `.lumen.goo` proxy. |
| **§4.6 `PREV`** | **Full** | Decode PNG preview (tiny `lodepng` / `stb_image` decode-only or minimal PNG decoder) → RGB565 thumbnail embedded in `.lumen.goo` for touchscreen + raw PNG served directly in WebGUI. |
| **§4.7 `LTBL`** | **Full** | Stride by `entry_size` (28 B in v1); map each layer to `(layr_chunk_idx, offset, data_size, first_lrov)`. |
| **§4.8 `ZDIC`** | **Full** | Validate `dict_size <= 112640` and `dict_id` matching `LAYR` frames; load into `ZSTD_DDict`. |
| **§4.9 `LAYR`** | **Full (streaming)** | Stream-decompress active `LAYR` frame via `ZSTD_decompressStream` using `ZSTD_DDict` when `dict_id != 0`. |
| **§4.10 `LHAS`** | **Full (optional verify)** | Optional SHA-256 Merkle root / per-layer integrity check during pre-flight verification. |
| **§4.11 `VOXL`** | **Skip cleanly** | Embedded source scene ignored during printing; preserved untouched in `.lumen` on disk. |
| **§4.12 `EXTD`** | **Spec-compliant** | Ignore non-critical extensions; reject files with unimplemented critical extensions. |
| **§5.2–5.7 REE Encoding** | **Full (all 4 modes)** | Support protobuf varints, significance planes, Binary (`0x00`), Grayscale (`0x01`), Split (`0x02`), and Attached (`0x03`) modes. |
| **§5.8 `cure_curve`** | **Fallback to `META`** | Experimental; per spec, omit/ignore and use standard exposure times from `META`/`LROV`. |
| **§7 `MULTI_SECTOR`** | **Reject if >1 sector** | Single-vat printers: accept `sector 0` only; reject files with `MULTI_SECTOR` carrying additional sectors (per §7.2). |

---

## 4. Detailed Component Design

### 4.1 Pure-C LUMEN Core & Standalone Helper (`mods/src/sgtap/sglumen/`)

Split the codec into host-testable C headers + a small ARM binary `sglumen`:

* `sglumen_crc.h`: Table-driven `CRC-32C` (Castagnoli, `0x82F63B78`) and minimal SHA-256 (for `LHAS`).
* `sglumen_json.h`: Zero-dependency, glibc-2.28-safe JSON tokenizer/extractor for `META`, `PROF`, and `LROV` (no `strtod`/`strtol`/`sscanf`).
* `sglumen_ree.h`: Streaming REE decoder for tags `0x00` (Binary), `0x01` (Grayscale), `0x02` (Split), and `0x03` (Attached) emitting `(gray_u8, run_len_u32)` tuples directly into a callback sink.
* `sglumen_rle.h`: Run-to-run converter from REE `(gray, run)` stream → printer half-row FPGA RLE (reusing exact packing rules from [`mods/src/sgtap/sgmxmask.h`](../../mods/src/sgtap/sgmxmask.h) and [`docs/exposure_lcd_pipeline.txt`](../exposure_lcd_pipeline.txt): `MXM_HALFROWS`, `MXM_HALFPX`, `SG_RLE_MAXRUN`, 8-bit → 7-bit gray scaling `g * 124 / 127` / target encoding, and raster-to-stream orientation).
* `sglumen_goo.h`: Minimal `.goo` V3.0 proxy writer embedding:
  * `CFWLUM` tag + 8-hex-char content fingerprint in `0x0c..0x43` (`Software Info` + `Software Version`),
  * companion `.lumen` lookup rule (strip trailing `.goo` from `<path>.lumen.goo` to locate `<path>.lumen` on the exact same directory/mount — works identically on `/media/mmcblk0p3/` and `/media/sd*/`!),
  * RGB565 big/little thumbnail converted from `PREV` PNG,
  * per-layer `GOO` layer definitions resolved via LUMEN §8 (bottom/transition ramp + `LROV`), each with a minimal black placeholder payload.
* `sglumen.c` (compiled to `/customer/mod/sglumen` using `zstddeclib.c`):
  * `sglumen validate <file.lumen>` — fast structural + semantic check (prints JSON summary + errors).
  * `sglumen inspect <file.lumen>` — outputs `HEAD`, `META`, `PROF`, layer count, estimated zstd window, and `PREV` availability as JSON (for `sgwebd.tcl` / WebGUI).
  * `sglumen prev <file.lumen> <out.png>` — extracts raw `PREV` PNG without decoding layers.
  * `sglumen proxy <file.lumen> [out.lumen.goo]` — generates the compact `.lumen.goo` proxy atomically (`<out>.tmp` + `rename` + `sync`).
  * `sglumen serve <file.lumen> <sock_or_fifo>` — long-lived per-print worker process: accepts `LAYER <n> <out_rle_path>` commands, keeps one `ZSTD_DStream` + `ZSTD_DDict` open across sequential layers, writes ready FPGA RLE atomically (`<out>.tmp` → `<out>`), and exits cleanly on `QUIT` or parent EOF.

### 4.2 Runtime Hook & Pre-Decode Pipeline (`libsgtap.so`)

New module `mods/src/sgtap/sglumen_rt.c` (`#include`d in `sgtap.c` under `SGTAP_AA`, stand-in stub in `sgnoaa.c`):

1. **Detection (`sglog.c`):** When `chitu` opens a `.goo` file for printing, check `mxm_is_goo_v3()` + `"CFWLUM "` prefix in `0x0c..0x43` (same pattern as `sgmx_on_print_file()` / `sgefc_on_print_file()`). Verify matching `<stem>.lumen` exists and its fingerprint matches the proxy header.
2. **Worker Lifecycle:** Spawn `/customer/mod/sglumen serve <path.lumen>` (fork/vfork-safe, spawned from the writer tick — never directly inside `open()`/`fopen()` hooks). Immediately request pre-decode of **Layer 0** into `/tmp/sgweb/lumen_next.rle` during homing/leveling.
3. **Zero-Latency Pre-Decode Loop:**
   * When layer `N` begins exposing (or as soon as layer `N` has been injected into the FPGA), asynchronously ask the worker to pre-decode layer `N+1` into `/tmp/sgweb/lumen_next.rle`.
   * Because exposure + tilt peel + Z retract takes **3–10+ seconds** of mostly idle CPU on Cortex-A7, layer `N+1` is already decoded and waiting in tmpfs well before `chitu` starts sending layer `N+1`.
4. **SPI Injection & CFW Module Ordering (`sgtap.c` / `sgdisp.c` / `sgspi.c`):**
   * When `chitu` sends the tiny dummy layer burst for layer `N` (which finishes in a few ms because the proxy layer is 1 black run), intercept the completion of that burst (before UV exposure starts, while `chitu` enters the wait-before-cure window) and push `/tmp/sgweb/lumen_cur.rle` to the FPGA using `dsp_lock(1)` + `dsp_stream_raw(..., reset=1)` + `dsp_lock(0)`.
   * **Critical ordering:** Feed the injected FPGA RLE buffer into `sglayer_capture()`, `sgmx_capture()`, and `sgefc_capture()` (or expose a clean `sglumen_feed_downstream(buf, len)` helper) so that:
     * **Live Layer Preview** (`/tmp/sgweb/layer.pgm`) shows the real LUMEN layer,
     * **Dynamic Tilt / Peel Geometry Gate** (`cm2`, `ymin`, `ymax`, `chord_mm`, `mono`) computes real metrics,
     * **Multi-Exposure (`sgmx.c`)** and **Elephant Foot Compensation (`sgefc.c`)** operate on the real LUMEN layer transparently.
   * **Fail-safe:** If the worker fails or times out decoding layer `N`, log a clear error, abort/pause safely (never expose stale layer `N-1` or blank silently without flagging an alert in `live.json`).
5. **Pause / Resume / Power-Loss Recovery:**
   * On any non-sequential layer jump `N` (e.g. resume at layer 420), `sglumen serve` looks up layer `420` in `LTBL`, opens that single `LAYR` chunk, and stream-skips only the preceding layers within that 32–64 layer frame (<1 s).

### 4.3 Headless USB & Local Auto-Discovery Watcher

No browser required for USB printing:

* Lightweight background loop (integrated into `sgwebd.tcl` periodic timer or a tiny script launched from `mods/customer/mod/hook.sh`, sleeping 2 s when idle with near-zero CPU):
  * Watches `/proc/mounts` (or `/media/sd*` mount state) and `/media/mmcblk0p3/`.
  * When a new `*.lumen` file appears without a matching up-to-date `*.lumen.goo` (checked by mtime/size), runs `sglumen proxy` automatically (~0.2–0.5 s/file).
  * **Read-only USB fallback:** If creating `<usb>/foo.lumen.goo` fails with `EROFS`, write the proxy to `/media/mmcblk0p3/_usb_foo.lumen.goo` (embedding the full source path) and clean up stale `_usb_*.lumen.goo` proxies on unmount.
  * **Orphan cleanup:** Deleting a `.lumen` file (from WebGUI or via USB) automatically cleans up its orphaned `.lumen.goo` proxy when detected.

### 4.4 WebGUI, `sgcam.c` & `sgwebd.tcl` Integration

* **`mods/src/sgtap/sgcam.c`:** Extend `POST /upload` allowed extensions (`is_allowed_ext`) to accept `.lumen` alongside `.ctb` and `.goo` (retaining 64-bit `>2 GB` chunked upload support).
* **`mods/customer/mod/sgwebd.tcl`:**
  * After `.lumen` upload completes, automatically invoke `sglumen proxy` so the file is immediately printable from both WebGUI and touchscreen.
  * New endpoints:
    * `GET /api/lumen/inspect?path=...` — returns parsed `HEAD`/`META`/`PROF`/validation JSON.
    * `GET /api/lumen/prev?path=...` — streams crisp raw PNG preview directly from `PREV` chunk.
    * `POST /api/lumen/import_prof` — converts a `.lumen` `PROF` JSON payload into a saved CFW Resin Profile (layer height `µm`, normal/bottom exposure, PWM, and `vat_temperature_c` on 16K).
* **`mods/src/www/`:**
  * Follow [`GUI_STYLE.md`](../../GUI_STYLE.md) and `00_design_system.css` tokens (no ad-hoc colors or components).
  * Files / Library tab: accept `.lumen` in drag-and-drop & file picker; deduplicate paired `foo.lumen` + `foo.lumen.goo` into a single card with a `LUMEN` badge, crisp `PREV` PNG thumbnail, and an **Import Profile** button whenever `PROF` is present.
  * Client-side pre-flight check (JS header sniff of first few KB before upload): immediately warn on `MULTI_SECTOR` (>1 sector), `AUTH` encrypted files, or mismatched LCD resolution (`display_width_px × display_height_px != printer LCD`).
  * Tooltips: add `#sgtip` entries in `FEATURE_TIPS` (`mods/src/www/js/11_cards_ux.js`).

---

## 5. Phased Implementation Roadmap

### Phase 0 — Feasibility & Footprint Spike *(0.5 day)*
- [ ] Download `zstddeclib.c` (BSD/GPLv2 dual-licensed single-file decompressor from `facebook/zstd`) and cross-compile a minimal ARMv7 test binary with `arm-linux-gnueabihf-gcc -Os -std=gnu11 -U_TIME_BITS -U_FILE_OFFSET_BITS` linked against glibc 2.28 (`work/s4u12k_v154B/fs/rootfs/lib`).
- [ ] Verify exact stripped binary size, UBIFS compressed footprint, and zero forbidden `GLIBC_>2.28` / `__isoc23_*` symbols.
- [ ] Pull official `Open-Resin-Alliance/LumenFormat` `v1.0` `test-vectors/` locally (git-ignored under `build/lumen_vectors/`) as ground-truth conformance tests.

### Phase 1 — Pure-C LUMEN Decoder & Host Conformance Tests *(1–1.5 days)*
- [ ] Implement `sglumen_crc.h`, `sglumen_json.h`, `sglumen_ree.h`, `sglumen_rle.h`, and `sglumen.c` (`validate`, `inspect`, `prev`, `decode-layer`).
- [ ] Build host test suite `sglumentest` (added to `.agents/skills/host-tests/` and `tools/release.sh` pre-release checks):
  - Pass all valid & invalid structural/semantic cases in `LumenFormat/test-vectors/`.
  - Verify all 4 REE encodings (`Binary`, `Grayscale`, `Split 0x02`, `Attached 0x03`) round-trip pixel-identically to reference decoded masks.
  - Verify `LROV` sparse overrides + §8 bottom/transition blending match spec rules.
  - Verify REE → FPGA half-row RLE output matches `sgmxmask.h` / `sglayer.c` geometry across all 3 LCD resolutions (`15120×6230`, `11520×5120`, `8520×4320`).
  - Benchmark peak RSS and per-layer decode time on a synthetic 12K/16K AA print (verify RSS ≤ 12 MB).

### Phase 2 — `.lumen.goo` Proxy Writer & `CFWLUM` Runtime Injection *(1–1.5 days)*
- [ ] Implement `sglumen_goo.h` (`sglumen proxy`): PNG `PREV` → RGB565 thumbnail, `CFWLUM` header tag, resolved per-layer timings/waits/PWM, minimal black dummy layer stream.
- [ ] Implement `mods/src/sgtap/sglumen_rt.c` + wire `CFWLUM` detection in `sglog.c`, SPI injection in `sgtap.c` / `sgdisp.c`, and downstream feed into `sglayer.c` / `sgmx.c` / `sgefc.c`.
- [ ] Add `/customer/mod/sglumen_disable` kill switch and `lumen` status block in `live.json` (`sgweb.c`).
- [ ] Test on owner's printer (`192.168.1.42`, `s4u12k_revB`) using `DRYRUN` + `FPGADUMP`:
  - Capture actual SPI FPGA frames (`fpga_img_*.bin`) and verify pixel-exact orientation, X/Y parity, and gray levels against the source `.lumen` layers.
  - Verify Live Layer Preview (`/tmp/sgweb/layer.pgm`), Dynamic Tilt Geometry Gate (`cm2`, `ymin`, `ymax`, `chord_mm`), and pre-decode timing overlap (zero added inter-layer delay).

### Phase 3 — Headless USB Watcher & WebGUI / `PROF` Integration *(1–2 days)*
- [ ] Add headless USB/local watcher in `sgwebd.tcl` / `hook.sh` (auto-proxy on mount, read-only USB fallback, orphan cleanup).
- [ ] Allow `.lumen` uploads in `sgcam.c` (`POST /upload`) and add `/api/lumen/*` endpoints in `sgwebd.tcl`.
- [ ] Update WebGUI (`mods/src/www/`): `.lumen` upload + client-side pre-flight check, paired file deduplication, raw PNG `PREV` preview, one-click `PROF` → Resin Profile import, and `#sgtip` documentation.
- [ ] Run `python3 tools/build_www.py` (`node --check`) and `python3 tools/audit_gui.py --strict`.

### Phase 4 — Multi-Target Verification & Live Print Validation *(1 day)*
- [ ] Live print test on `s4u12k_revB` (both from WebGUI upload and headless USB stick via touchscreen): verify normal print, pause/resume, `LROV` per-layer timing transitions, EFC + Dynamic Tilt interoperability, and clean RAM release post-print.
- [ ] Cross-compile `AA=1` across all 6 targets (`s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B`) and verify `tools/analysis/check_addrs.py`, `cfw_update.sh` free-space budget on `/customer`, and `sglumentest`.
- [ ] Document in [`docs/ARCHITECTURE.md`](../ARCHITECTURE.md) and update [`STATUS.md`](../../STATUS.md).

---

## 6. Risk Register & Mitigations

| Risk | Mitigation |
|---|---|
| **High zstd `windowLog` (>8–16 MB) causing OOM on 116 MB RAM** | Enforce `ZSTD_d_windowLogMax` cap in `sglumen`; inspect frame window during `validate`/`proxy` and reject oversized windows upfront with an actionable message (suggesting smaller block/window or WebGUI fallback). |
| **SPI race between `chitu` dummy layer send and `sglumen_rt` frame injection** | Reuse `dsp_lock()` (`DSP_MUTEX`) and `dsp_stream_raw()` — the exact synchronization primitives already proven in `sgmx.c` and `sgefc.c` across both `SG_SPI_RAW_STREAM=0` (16K `0x3c`) and `SG_SPI_RAW_STREAM=1` (12K/M5U `0xfe`). |
| **`/customer` free space tight on `s4u12k_revB` (~828 KB free)** | Keep `sglumen` decode-only (`zstddeclib.c`, `-Os`, stripped, ~30–40 KB on UBIFS) and verify `cfw_update.sh` `need_kb` margin before release; keep `/media/mmcblk0p2/sglog/` → `/tmp/` staging as fallback if needed. |
| **USB touchscreen list not immediately showing newly generated `.lumen.goo`** | Generate proxy in <0.5 s upon mount detection; cache proxy alongside `.lumen` on the USB stick so subsequent insertions are instant. |
| **LCD orientation / mirror mismatch between 16K, 12K, and Mars 5 Ultra** | Derive raster-to-stream mapping strictly from `SG_STREAM_MIRX`/`SG_STREAM_MIRY` and verified GOO raster order ([`docs/exposure_lcd_pipeline.txt`](../exposure_lcd_pipeline.txt)), validated via asymmetric 6-zone `DRYRUN` + `FPGADUMP` test. |
| **Encrypted (`AUTH`) or multi-sector (`MULTI_SECTOR`) `.lumen` files** | Reject cleanly with explicit status/error per LUMEN §7.2 & §11 rather than printing incorrect or blank layers; optional future browser-side decryption in WebGUI for password-protected `AUTH` files. |
