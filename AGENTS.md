# Instructions for AI Agents (`saturn-4-Ultra-12K-16K-CFW`)

Custom firmware (customer-volume-only mod) for Elegoo Saturn 4 Ultra 16K / 12K and Mars 5 Ultra (Rev A/B = 6 targets). Pieces: `libsgtap.so` (C, `LD_PRELOAD` into stock `chitu`), WebGUI (`mods/src/www/` → `index.html`), `sgwebd.tcl` (Jim Tcl), shell hooks, Python/bash build tools.

## Token & Workflow Rules (Mandatory)

1. **Session handoff:** read [`STATUS.md`](STATUS.md) at session start; update it on every commit / finished task. It is the sole progress tracker (max 80 lines / ~4 KB, one line per milestone, keep last 3–5).
2. **Do not scan `work/`, `build/`, `out/`** unless told. Use `docs/` as the knowledge base: **before any hardware, C or UI feature, check [`docs/printers/README.md`](docs/printers/README.md)** (`SG_*` capability matrix, Feature Impact Map, target table) and `docs/printers/*.md`; `grep` `docs/ARCHITECTURE.md`, `docs/BUILDING.md`, `docs/*.txt` on demand. Update `docs/` with new RE findings. Do not read `docs/manual_src.html` / `user_manual.html` in full.
3. **Never read `mods/customer/mod/www/index.html` in full** (generated file) — edit `mods/src/www/{css,html,js}/`, `grep` for fragments, rebuild with `python3 tools/build_www.py`.
4. **No OpenSpec proposals / change folders / `proposal.md`/`design.md`/`tasks.md`.** The master plan is [`docs/plans/project-plan.md`](docs/plans/project-plan.md) (with detailed feature plans under `docs/plans/`); update it only for high-level roadmap changes, and put session progress in `STATUS.md`.
5. **Releases & update bundles:** on a public release (`vX.Y.Z`), use the one-shot script `tools/release.sh <tag> --build-only` (or `--publish --notes-file <file>` when explicitly asked to publish) — it updates `VERSION`, runs pre-release checks, builds & round-trip verifies all 6 targets into `out/release_<tag>/` (`6× cfw_update_<target>_v<X.Y.Z>.tar.gz`, signed `win_patches.zip` auto-fetched by the Windows CFW Builder, and `MD5SUMS`) with quiet token-saving output, and publishes the GitHub Release. **Always include the version number in WebGUI update archive names (`cfw_update_<target>_v<X.Y.Z>.tar.gz`)**; public releases must be Ed25519-signed (`mods/release/cfw_sign.key`, git-ignored) and ship locked `root:!` release shadows (`tools/mkshadow.sh --lock`). Never upload full `ChituUpgrade.bin` images, and never rebuild `Saturn4Ultra-Mars5Ultra-CFW-Builder.exe` or touch the dedicated `cfw-builder` release unless `tools/win_builder/` itself changed. Use `BUNDLE_ONLY=1 tools/build_mod.sh` only when explicitly asked for `.tar.gz`-only bundles.
6. **Iteration = single target.** For the owner's printer (`192.168.1.42`, `s4u12k_revB`) build **only** `WORK=work/s4u12k_v154B AA=1 tools/build_sgtap.sh`; rebuild only changed artifacts (`python3 tools/build_www.py` for `mods/src/www/`; nothing for `sgwebd.tcl`). **Never ask whether to deploy to the printer or prompt for deploy** — the user has a dedicated deploy button (deploy only if explicitly asked). Never run `build_mod.sh` or other targets during iteration. 6-target `AA=1` cross-build only for a release / explicit multi-target verification (skip `AA=0` unless `sgnoaa.c` or `AA=0`/`MULTIEXPO=0` changed).
7. **Sandbox / tools:** `tools/build_mod.sh` (`fakeroot`), `tools/tsh.py` (LAN telnet), and `git commit`/`push`/`gh` must run outside the sandbox. Host `gcc`, `node`, and `arm-linux-gnueabihf-gcc` are installed. Commit/push/release only when the user asks.
8. **Version & naming:** `mods/customer/mod/VERSION` and the CFW Builder (`tools/build_release_patches.py`, derived from `VERSION`) must match the release being built. Mars 5 Ultra (`m5u_*`) shows `Mars 5 Ultra` (via `/customer/mod/TARGET`) and uses git-ignored `mods/release/shadow_m5u` when `RELEASE=1`.
9. **WebGUI design system:** before editing any tab/card/control read [`GUI_STYLE.md`](GUI_STYLE.md) and `mods/src/www/css/00_design_system.css` (Overview is the Source of Truth; no ad-hoc colors, margins or components without user approval).
10. **Tooltips:** every new WebGUI feature/toggle/setting needs a descriptive `#sgtip` entry in `FEATURE_TIPS` (`mods/src/www/js/11_cards_ux.js`).
11. **Skills (`.agents/skills/`):** load the matching skill before cross-layer, C patch-point, target, test, live-deploy, release, or log-analysis work.
12. **T3 Code thread commit badge:** when working in a T3 Code thread, prefix the thread title with `🔴 ` (`t3_thread_update`, `action: "rename"`) as soon as you leave uncommitted edits in the repo, and switch the prefix to `🟢 ` right after committing them (keep the existing title text).

## Hard Safety Constraints (Never Break)

1. **Customer-volume-only:** only the `customer` UBI volume may be replaced. Never modify CIS, IPL, IPL_CUST, U-Boot, partition layout, U-Boot env layout, kernel (size hard-coded in `bootcmd`) or `rootfs`. Keep `tools/pack.py` protections intact.
2. **USB update is the only entry & recovery path.** Never suggest opening the printer, UART, JTAG or NAND dumps.
3. **Verify MD5 on the USB stick** (U-Boot `crccheck` is a no-op): compare `ChituUpgrade.bin` on the stick with `out/<name>/MD5SUMS` before flashing.
4. **No `fw_setenv`** except `mods/customer/mod/stock_restore.sh` (`EMMCUpgradeEnable` only).
5. **No secrets / Elegoo files in git:** never commit `mods/customer/mod/shadow`, `mods/release/shadow*`, passwords (files, logs, chat), or Elegoo binaries (`work/`, `build/`, `out/`, `backups/`, `Saturn4Ultra_OTA/`, `ChituUpgrade*.bin`, `ChituFPGA.bin`, UI images, manual PDF). Ask the user for the telnet password each session; it goes only into `TPW=` of one command.
6. **Never cross-flash** an image between printers or board revisions (`s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B`; S4U 12K and Mars 5 Ultra share `3ds006`/`3ds006s` PCBs).
7. **Live printer actions need explicit user approval:** say what you will do, back up replaced files to `/media/mmcblk0p2/sglog/live_backup_<YYYYMMDD>/`, upload `<path>.new` via `TPW=<pw> TPUT=local=remote,... python3 tools/tsh.py <ip> '<cmd>'` (network access outside the sandbox), verify `md5sum`, atomic `mv` + `sync`, smallest possible change. After replacing `libsgtap.so` do a full **power cycle** (soft reboot → false strain-gauge error).

## C Library Essentials (`mods/src/sgtap/`)

* Cross-compile only via `tools/build_sgtap.sh` (target glibc **2.28**, `-nostdlib -Wl,-z,defs -U_TIME_BITS -U_FILE_OFFSET_BITS -std=gnu11`, 32-bit `time_t`/`off_t`). **Never** use `strtol`, `strtoull`, `atoi`, `sscanf`, `scanf` (→ `__isoc23_*`, missing in 2.28). Warnings stay at zero.
* Feature modules check only `SG_*` capability macros from `sgaddr.h`, never model `#ifdef`s. Every memory patch point: per-target macro in `sgaddr.h`, `*_sig[]` signature check, kill-switch file `/customer/mod/<module>_disable`; verify with `python3 tools/analysis/check_addrs.py`.
* `chitu` forks/vforks: preload code must be fork/vfork-safe; start threads only from the writer tick.
* Module map, key structs, kill switches, ports and printer facts: [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md). Build/flash/test loop and target unpack commands: [`docs/BUILDING.md`](docs/BUILDING.md).

## Targets (`work/` dirs, git-ignored; auto-detected by `tools/targets.py` from `$WORK`)

`s4u16k_revA` `work/s4u16k_v159` · `s4u16k_revB` `work/s4u16k_v157B` · `s4u12k_revA` `work/s4u12k_v153` · `s4u12k_revB` `work/s4u12k_v154B` *(owner's printer)* · `m5u_revA` `work/m5u_v143` · `m5u_revB` `work/m5u_v151B`. Versions, MD5s and `cbd_board_name`: [`docs/printers/README.md`](docs/printers/README.md). Unpack on native Linux ext4 (not NTFS): `python3 tools/unpack.py work/<x>.bin work/<dir> --extract-fs`; create the password file once with `tools/mkshadow.sh work/s4u12k_v154B`.
