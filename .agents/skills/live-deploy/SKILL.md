---
name: live-deploy
description: >-
  Rebuild local WebGUI, Tcl, or libsgtap.so artifacts and safely live-deploy them
  over telnet to the owner's test printer (192.168.1.42, s4u12k_revB) with target
  verification, backup, MD5 check, and atomic replacement. Use whenever the user
  asks to deploy, upload, test on the printer, or iterate live on 192.168.1.42.
---

# Live Deploy to Test Printer (`s4u12k_revB`)

Safely deploy changed files (`index.html`, `sgwebd.tcl`, `libsgtap.so`, shell scripts, or `VERSION`) to the owner's test printer (`192.168.1.42`, `s4u12k_revB`, `V1.5.4B`) before any full release build or git push.

## Fast Path (Recommended — Minimal Tokens)

Use [`tools/deploy_live.py`](../../../tools/deploy_live.py) — it auto-detects git changes, rebuilds only affected artifacts (quiet on success, prints warnings/errors only), connects once to `192.168.1.42`, checks `/customer/mod/TARGET`, skips files matching remote MD5, backs up replaced files, uploads `.new`, verifies MD5 before atomic `mv` + `sync`, and restarts `sgwebd`/`sgcam`:

```bash
TPW=<pw> python3 tools/deploy_live.py                 # auto-detect git changes & deploy
TPW=<pw> python3 tools/deploy_live.py www sgwebd.tcl  # explicit targets
python3 tools/deploy_live.py --build-only             # sandboxed local rebuild + MD5
python3 tools/deploy_live.py --dry-run                # show plan only
TPW=<pw> python3 tools/deploy_live.py --bg            # detached watcher (--status / --stop)
```

Password is read from `TPW`, optional `~/.config/s4u-cfw/deploy.env` (`chmod 600`), or interactive prompt — never stored in the repo. Run `--build-only` sandboxed if needed, and run the deploy itself with `BypassSandbox: true`.

## Quick Sandbox & Tooling Cheat-Sheet (`/learn`)

| Step | Command | Sandbox mode | Time |
|---|---|---|---|
| Rebuild WebGUI only | `python3 tools/build_www.py && md5sum mods/customer/mod/www/index.html` | Sandboxed (`BypassSandbox: false`) | ~0.2 s |
| Rebuild `libsgtap.so` only (`s4u12k_revB`) | `WORK=work/s4u12k_v154B AA=1 tools/build_sgtap.sh && md5sum build/sgtap/libsgtap.stripped.so` | Sandboxed (`BypassSandbox: false`) | ~3 s |
| Check signatures (all 6 targets) | `python3 tools/analysis/check_addrs.py` | Sandboxed (`BypassSandbox: false`) | ~1 s |
| Upload / run on `192.168.1.42` | `TPW=<pw> TPUT=... python3 tools/tsh.py 192.168.1.42 '...'` | **`BypassSandbox: true`** (LAN network) | ~2 s |
| Full image build (`tools/build_mod.sh`) | Only for releases — **never** for live iteration | **`BypassSandbox: true`** (`fakeroot` hangs in sandbox!) | ~15 s/target |

- Host environment note: `python3` and `arm-linux-gnueabihf-gcc` are installed; `node` and host `gcc` are not. Do not waste turns trying `node` or host `gcc`.

## Hard Rules

- **Explicit user approval** is required before running any command on the live printer.
- **Never store the telnet password (`TPW`)** in any file, script, log, or commit. Ask the user for it if not provided, and pass it only inline as `TPW=<pw>` to `tools/tsh.py`.
- `tools/tsh.py` needs network access outside the sandbox (`BypassSandbox: true`); run all local build/check steps inside the sandbox first.
- Remember BusyBox limitations on the printer: no `timeout`, no `pkill`, no `stat`, and `tar -C` applies globally.

## Step 1 — Local Rebuild (Sandboxed)

Rebuild only what changed:

- **WebGUI (`mods/src/www/`):**
  ```bash
  python3 tools/build_www.py && md5sum mods/customer/mod/www/index.html
  ```
  `build_www.py` automatically fails if any duplicate HTML `id="..."` exists.
- **Native library (`mods/src/sgtap/`):**
  ```bash
  WORK=work/s4u12k_v154B AA=1 tools/build_sgtap.sh && md5sum build/sgtap/libsgtap.stripped.so
  ```
  Output: `build/sgtap/libsgtap.stripped.so`. Must compile with **0 warnings** and pass the `GLIBC_2.28` symbol check.
- **Tcl / shell (`sgwebd.tcl`, `hook.sh`):** No build step — just compute `md5sum` and upload directly.

## Step 2 — Verify Target & Back Up on Printer

Confirm `/customer/mod/TARGET` is `s4u12k_revB` and back up every file that will be replaced into `/media/mmcblk0p2/sglog/live_backup_<YYYYMMDD>/` (do not overwrite an existing same-day backup without a suffix):

```bash
TPW=<pw> python3 tools/tsh.py 192.168.1.42 'cat /customer/mod/TARGET; B=/media/mmcblk0p2/sglog/live_backup_<YYYYMMDD>; mkdir -p "$B"; cp -n /customer/mod/www/index.html /customer/mod/sgwebd.tcl /customer/mod/libsgtap.so "$B/" 2>/dev/null || true; ls -la "$B"'
```

Abort immediately if `/customer/mod/TARGET` does not match `s4u12k_revB`.

## Step 3 — Upload to `.new`, Verify MD5, Atomic `mv` + `sync`

Map local files to remote `.new` paths via `TPUT`:

| Local path | Remote target |
|---|---|
| `mods/customer/mod/www/index.html` | `/customer/mod/www/index.html` |
| `mods/customer/mod/sgwebd.tcl` | `/customer/mod/sgwebd.tcl` |
| `build/sgtap/libsgtap.stripped.so` | `/customer/mod/libsgtap.so` |
| `mods/customer/mod/VERSION` | `/customer/mod/VERSION` |

1. Upload to `<remote>.new` and print remote `md5sum`:
   ```bash
   TPW=<pw> TPUT=local1=/remote1.new,local2=/remote2.new python3 tools/tsh.py 192.168.1.42 'md5sum /remote1.new /remote2.new'
   ```
2. Compare every remote MD5 against the local MD5 from Step 1. If any mismatch occurs, delete `.new` and stop.
3. Atomically swap and flush:
   ```bash
   TPW=<pw> python3 tools/tsh.py 192.168.1.42 'chmod 755 /customer/mod/libsgtap.so.new 2>/dev/null || true; mv /remote1.new /remote1 && mv /remote2.new /remote2 && sync'
   ```

## Step 4 — Activate & Verify

- **`index.html` only:** Takes effect immediately on browser reload (`http://192.168.1.42:3030`).
- **`sgwebd.tcl`:** Kill the running `sgwebd.tcl` PID (`ps | grep sgwebd`); `hook.sh` respawns it automatically within a few seconds.
- **`libsgtap.so`:** **Requires a full physical POWER CYCLE** (turn off at the switch, wait a few seconds, turn back on). Do **not** use soft `reboot` — it causes a false strain-gauge self-check error.
- Verify after activation:
  - Check `/tmp/sgweb/live.json` updates cleanly and `sgwebd` is listening on `:8080`.
  - If anything misbehaves, restore from `/media/mmcblk0p2/sglog/live_backup_<YYYYMMDD>/` or create a kill switch (`touch /customer/mod/<module>_disable`).
