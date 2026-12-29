# Experimental partial exposure on normal layers

Branch feat/anti-warp-integration continues the feat/anti-warp prototype from main dfc378b. Full Auto Tilt has separate
uncommitted sources. Keep its installed library, settings and telemetry intact.

1. Benchmark two complementary checkerboard masks on host and in RAM on an
   idle 12K Rev B. Compare 0.5, 1 and 1.5 mm cells. Validate every pixel,
   grayscale, half-row boundaries, phase shift, malformed input and size limits.
2. Before integration, reconcile the actual Full Auto Tilt revision. Preserve
   original full-layer geometry for motion. After XY, before UV, preflight
   all frames and transport padding within the available memory and wait
   budget. Skip bottom, transition, calibration and MX. Default off.
   Reject oversized frames before changing the display. Never expose a
   partial result on failure. Reuse EFC swap guards, UV readback and pause
   on failed transfer, unexpected duty or interruption.
3. With the vat removed and owner present, verify UV-off DRYRUN first.
   Measure SPI times, all expected frames, unchanged Z/tilt between passes,
   one peel, pause/cancel and telemetry. CPU times exclude transport.
4. Only after those checks, compare identical flat coupons with and without
   masking, fixed resin, orientation and post-cure. Record bow, seam marks,
   strength and total time. Compare two passes against three disjoint passes.

## One printer shared by multiple worktrees

- Full Auto Tilt owns the installed firmware during these tests. Keep each
  checkout's build directory private. Only the unpacked stock target is
  shared here via work/s4u12k_v154B. Use git worktree list, git status
  and git rev-parse --short HEAD before selecting the deploy checkout.
- A branch switch on the host leaves the printer unchanged. Deploying
  libsgtap.so replaces the entire library, including motion features.
  Compare the local stripped MD5 and the installed file after a full
  power cycle. Check Tcl and WebGUI separately when they also change.
  MD5 identifies the artifact, a commit alone cannot identify dirty builds.
- Keep this experiment standalone in /tmp. Do not deploy the library built
  here over Full Auto Tilt. For joint tests first save a reproducible Full
  Auto Tilt revision and integrate both changes into one coherent build.
  Preserve the previous set for rollback and follow the live-deploy checklist.

## Benchmark protocol

Run the host command from sgawtest.c and build the optional standalone ARM
test with AW_TEST=1 WORK=work/s4u12k_v154B AA=1 tools/build_sgtap.sh.
On the idle target, run the verified temporary binary at low priority with
/customer/resources/exposure_test_image[012].bin as arguments. Allow 155 s
for the telnet command. Require the final exit status as well as each case.
The verifier decodes each half-row independently and checks both masks
against plate coordinates. clock() measures CPU time for mask generation
only. A solid layer stresses the grid but complex AA can be larger.

## 2026-12-28 · Initial checkerboard baseline

Host EFC, XY and checkerboard tests passed, including ASan/UBSan on the
checkerboard test. ARM AA=1 build passed. Standalone test passed all seven
cases on the idle printer. Installed Full Auto Tilt library MD5 matched
976f43bb90b7b25a7b0dfc995cad96e6 after power cycle and after testing.

| Input | Cell (mm) | Bytes A / B | CPU ms A / B |
|---|---:|---:|---:|
| Solid | 0.5 | 4556800 / 4556800 | 291.7 / 289.3 |
| Solid | 1 | 2242560 / 2242560 | 136.0 / 140.9 |
| Solid | 1.5 | 1505280 / 1505280 | 94.7 / 94.1 |
| Grayscale, shifted | 1 | 2228538 / 2228538 | 141.0 / 142.2 |
| Stock 0 | 1 | 1706005 / 1706960 | 110.5 / 108.1 |
| Stock 1 | 1 | 1398450 / 1398466 | 85.4 / 86.2 |
| Stock 2 | 1 | 2242388 / 2242388 | 142.2 / 142.1 |

Start transport trials at 1 mm (53 × 42 px). No SPI, UV, motion or print
test yet. No inference about warpage or finished layer timing.

## Three-pass prototype and idle LCD trial

[Jan Mrázek's experiment](https://blog.honzamrazek.cz/2022/06/preventing-warping-of-resin-printed-pieces-alternative-way-of-fighting-resin-shrinkage/)
used a full final exposure. His [script](https://github.com/yaqwsx/UVToolsScripts/blob/main/ScriptPreventResinShrinkage.cs)
uses circles and diagonal lines and can request 0.1 mm travel. Results from
that experiment cannot be assigned to this variant.

The prototype uses rectangular cores, orthogonal bridges and disjoint fill.
One gray sample is assigned to exactly one pass. Optional previous-layer
coverage defers new areas to fill without changing their AA values. Nonblack
is only a coverage heuristic, not evidence of mechanical support. Retain the
previous complete transformed geometry, never a partial mask. Invalidate
history on skipped or discontinuous layers, job changes, resume and XY changes.
For the first physical trial use a fixed grid, then test shifted phases.
Measure bow after removal, after post-cure and at 24 h and 14 days.

The host test with --export in an empty directory creates three synthetic
60 × 40 mm coupon files. At 19 × 24 µm, pitch 16 × 13 px is 304 × 312 µm
and the core is 11 × 9 px (209 × 216 µm). Payloads were 1372800, 1761402
and 882674 bytes. A solid full-screen layer at this pitch exceeds the 5 MiB
per-frame budget. Preflight every pass and retain a consistent pitch for the
job. Do not silently change the grid between layers.

On idle 12K Rev B, the installed Full Auto Tilt lcdseq command at 0% UV
completed all three verified files with two swaps. Observed window 4.24 s
including polling and 0.603 / 0.607 / 0.605 s holds. The log calls these
holds "UV on" even at zero. Sampled pwm0 and uv stayed zero, LCD and fan
returned off. Temporary files removed. This validates transport completion,
not optical output, live print sequencing, resin performance or SPI-only time.
For future dwell use a minimum dark interval counting transfer time towards
the interval. Verify interruption and UV guards before considering resin.

Final AA=1 ARM test passed synthetic and all three stock inputs, including
a separate previous-layer/AA check. Without history, CPU totals were 166.8 ms
for the fine coupon, 493.8 ms for three solid 1 mm passes and 193.3 ms for
two solid 1 mm passes. History-enabled timing is still unmeasured. Host
ASan/UBSan passed. Final export matched all three LCD test files by MD5.

## Whole-layer size check

aw_preflight in sgawalg.h uses the encoder in counting mode before any
output is produced. It validates both inputs, checks each pass against the
same reusable buffer and returns an empty plan on failure. The total image
transfer includes 4096-byte padding for raw SPI or packet prefixes and tail
blocks for framed SPI. It excludes reset commands, retries and time overhead.
The 12K solid 53 × 42 px case requires 4459520 bytes at peak. A buffer one
byte smaller fails on the bridge stage and invalidates the first stage too.

## Passive print measurement and full-frame transport

The optional sgaw_probe startup marker enables diagnostics in the AA EFC
worker. Normal layers only, no MX, calibration, active XY or EFC processing.
It pins the completed capture while reusing the EFC output buffer. It checks
the layer, job, wait state and capture sequence at pass boundaries. An image
that arrived before the worker observed the layer may be skipped. These
tags are for diagnostics only. They cannot establish frame identity for UV.
A zero-second wait can yield no sample. Capture is limited to 4 MiB.
The probe does not alter the wait, change images, control UV or suppress
normal printing. It cannot be used to make a print UV-free.

The fixed 1 mm three-pass test uses no previous-layer history. live.json
aw_probe reports layer (1-based), result (0 none, 1 complete, 2 invalid or
oversized, 3 interrupted), ms (elapsed preparation time), bytes (estimated
image transfer), and per-job ok/rejected/interrupted counts. Unobserved
layers do not increment these counters. The new library was not installed.

12K Rev B standalone CPU rehearsal including size checks and all three
encodes measured 902.8 ms full plate and 145.2 ms on the 60 × 40 mm
coupon, both at 1 mm pitch. Host tests also simulated cancellation at each
boundary. An independent host harness checked capture pin release, stale
tags, in-progress capture, UV-active rejection and invalid data.

Export a synthetic full frame using sgawtest --export-solid in an empty
directory. The installed Full Auto Tilt lcdseq at UV 0% completed all three
verified masks (9416704 padded bytes). Polling window 6.94 s includes
1.810 s of holds, scheduling, file reads and command latency. During a
second sequence, lcdoff requested while loading the bridge image left
stage holds at 0.603 / 0 / 0 seconds. Both trials ended with LCD and fan off,
sampled pwm0 zero. Temporary files removed. No optical or active print test.
Do not infer immediate SPI cancellation or a guaranteed timing bound.

## Streaming SPI active engine and full live deploy (2026-12-28)

Added `aw_split_stream()` and single-pass `aw_preflight()` (with per-stage
`lit[]` pixel counts and `cap == 0` streaming mode) in `sgawalg.h`, fixed
`sgawprobe.c` burst flushing/stale-tag handling, implemented active Anti-Warp in
`sgaw.c` (default OFF, `<csvdir>/ANTIWARP`, `aw on|off|set`, optional 4 MiB
previous-layer history, XY composition, `DRYRUN` UV-0 handling, fail-safe UV-off
and pause on transfer/PWM errors, `16 MiB` pass / `32 MiB` total safety caps),
and wired `sgefc.c`, `sgwait.c` (`sgefc_need_prearm`), `sgweb.c`, `sgnoaa.c`, and
`sgwebd.tcl`.

Verified:
- Host ASan/UBSan (`12K`) + `O2` (`16K`, `12K`, `M5U`) `sgawtest` passed, incl.
  empty/overhang-only, streaming byte-for-byte identity at 4K/2K chunks,
  mid-stream/`max_bytes` aborts, and `300 µm` `>5 MiB` streaming.
- Host `sgefctest`, `sgxytest`, `tools/test_diag_redaction.py`, and
  `tools/build_www.py --check` passed.
- ARM `s4u12k_revB` `AA=0` and `AW_TEST=1 AA=1` built with zero warnings and
  clean glibc 2.28 symbols.
- Idle `12K Rev B` standalone ARM benchmark (`sgawtest`, UV 0%, no motors):
  - 1 mm 3-pass rehearsal: **802.7 ms** full plate, **121.7 ms** 60×40 mm coupon.
  - 300 µm solid streaming (`14,745,600 B` bridge, 3600×4 KiB chunks):
    **972.5 ms** preflight + **852.0 ms** stream (`29,986,816 B` transfer).
  - 1 mm 3-pass with previous-layer history: **1066.7 ms** solid
    (`334.4 + 732.3 ms`), **188.2 ms** coupon (`52.3 + 136.0 ms`).
  - All 3 stock images (`exposure_test_image[012].bin`): PASS, CLEAN.

Backed up prior printer files to `/media/mmcblk0p2/sglog/live_backup_20261228_pre_aw`
and deployed all worktree artifacts via `python3 tools/deploy_live.py all`
(`sgwebd` pid 1604, `sgcam` pid 1722, `/tmp/sgweb/index.html` 1,051,120 B,
`/customer` 504 KB free). Remote MD5s verified:
- `libsgtap.so`: `c1ef378d133cf1ef12c08df0944433f9`
- `sgwebd.tcl`: `c1415967a2ab9a644c898f3ea2619d14`
- `sgcam`: `12899e2f2e53ea5cd9f5370b947ee8bf`
- `app.gz.bin`: `a06e8bd16fb933ed3c46c7b5cacf8baa`
- `index.html` stub: `bb516807846598b6b983c4ff4ec6a461`
- `cfw_update.sh`: `e11f9095b150497b1b44a87445f5378e`
- `gauge_mode.sh`: `5fc655bd8e35cd09ee59d9d5d112a947`

Full physical power cycle required to load the new `libsgtap.so` (do NOT soft reboot).

## Live UV-off DRYRUN results on `s4u12k_revB` (2026-12-28)

Printer power cycled cleanly (`libsgtap.so` MD5 `c1ef378d133cf1ef12c08df0944433f9`,
`aw.avail: 1`, default `on: 0`). Two vat/plate-less UV-off `DRYRUN` prints ran
with EFC (`on: 1`, mode 0, layers 1–14) + Anti-Warp (3 stages, `phase=1`,
`dwell=1000 ms`, `prev=1`, `from=0`):

| Print | Pitch (µm) | EFC OK | AW OK / skip / fail | Last layer (`ms` / `tx_ms` / `bytes`) | Pass times `t[]` (s) | `dry` cuts |
|---|---:|---:|---:|---|---|---:|
| `Siraya_Tech_Test_Model_2021_v5.goo` | 1000 | 14/14 | **41 / 0 / 0** | L55: 32 ms / 567 ms / 1,519,616 B | `[1.85, 1.85, 1.85]` | 69 |
| `testowanie_dynamicznej_wanny.goo` | 300 | 14/14 | **21 / 0 / 0** | L35: 101 ms / 1,212 ms / 3,035,136 B | `[1.85, 1.85, 1.85]` | 118 |

- `pwm0` stayed `0` across all sampled checks; `dry_cuts` did not increment on
  passes 2 & 3 thanks to the `if (dry_on) dsp_uvpwm(0)` guard.
- Full unmodified layer geometry preserved in `limg` (`14.66 cm²`, `5.45%`,
  12 islands, 6 cavities on L32 of `testowanie_dynamicznej_wanny.goo`).
- Single peel per layer (~10–11 s full cycle) observed in `peel_log.csv`.
- Alerts (`probe`, `level`, `detach`, `sensor`) were expected without vat/plate.
- After testing: `DRYRUN` cleared (`dry:[0,118]`) and `aw off` verified (`on:0`).

## Calibration Zone / Anti-Warp

Settings uses the existing aw commands. Apply stores parameters independently
of enablement. Switching on applies pending edits. Printing locks the controls.
Calibration downloads a single STL with three 100 × 15 mm strips of thickness
1, 1.5 and 2 mm. Slice once with supports and use the same file for two jobs.
Change only Anti-Warp between prints. Record maximum gap on glass after
drying, after final cure, at 24 hours and at 7 days. The two jobs compare
the complete workflow, including additional dark time. Resin results pending.
