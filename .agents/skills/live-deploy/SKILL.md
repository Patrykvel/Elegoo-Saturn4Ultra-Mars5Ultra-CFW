---
name: live-deploy
description: Rebuild changed WebGUI (gz-stub), Tcl, sgcam, or libsgtap.so artifacts and atomically live-deploy over telnet to the test printer (192.168.1.42, s4u12k_revB).
---

# Live Deploy to Test Printer (`s4u12k_revB`)

Deploy changed files (`www` as `app.gz.bin` + stub, `sgwebd.tcl`, `sgcam`, `libsgtap.so`, shell scripts, or `VERSION`) to `192.168.1.42` (`s4u12k_revB`, `V1.5.4B`) before a release build or push.

## Primary Path: `tools/deploy_live.py`

Auto-detects git changes, rebuilds only affected artifacts (quiet on success), connects once, checks `/customer/mod/TARGET`, skips files matching remote MD5, backs up replaced files, uploads `.new`, verifies MD5 before atomic `mv` + `sync`, unpacks `app.gz.bin` to `/tmp/sgweb/index.html`, and restarts `sgwebd`/`sgcam`:

```bash
TPW=<pw> python3 tools/deploy_live.py                 # auto-detect git changes & deploy
TPW=<pw> python3 tools/deploy_live.py www sgwebd.tcl  # explicit targets (www, sgtap, sgcam, tcl, all)
python3 tools/deploy_live.py --build-only             # local rebuild + MD5 (sandboxed)
python3 tools/deploy_live.py --dry-run                # show plan only
TPW=<pw> python3 tools/deploy_live.py --bg            # detached watcher (--status / --stop)
```

- Run `--build-only` locally; run live deploy outside the sandbox (LAN telnet).
- Password comes from `TPW`, optional `~/.config/s4u-cfw/deploy.env` (`chmod 600`), or prompt — never store it in the repo.
- **WebGUI packaging (`app.gz.bin` + stub):** raw `mods/customer/mod/www/index.html` (~1.5 MB) exceeds `/customer` free space on `s4u12k_revB`. `deploy_live.py` runs `tools/minify_www.py --gz-stub` into `build/www/`, deploys the tiny stub `index.html` **first** to free flash, uploads `app.gz.bin` (~323 KB), checks that `/customer/mod/sgwebd.tcl` supports `app.gz.bin`, and unpacks `app.gz.bin` atomically to `/tmp/sgweb/index.html` (58 MB tmpfs).
- **Deploying during a print:** WebGUI-only deploys (`index.html` + `app.gz.bin`, listed in `SAFE_PRINT_REMOTES`) are **allowed automatically while printing** (no `sgwebd` restart or `chitu` impact). All other files (`libsgtap.so`, `sgwebd.tcl`, `sgcam`, `hook.sh`, etc.) remain blocked during an active print unless `--allow-printing` is explicitly passed.

## Hard Rules

- **Explicit user approval** is required before touching the live printer. Never prompt/ask unasked whether to deploy (`AGENTS.md` #6).
- **Never store `TPW`** in any file, script, log, or commit.
- **`libsgtap.so` requires a full physical POWER CYCLE** (turn off at switch, wait a few seconds, turn back on). Do **not** soft-reboot (false strain-gauge error).
- BusyBox on the printer has no `timeout`, no `pkill`, no `stat`, and `tar -C` applies globally.
- Local builds use `python3`, `arm-linux-gnueabihf-gcc`, host `gcc`, and `node` (all installed). Never run `tools/build_mod.sh` during live iteration.

## Manual Fallback (`tools/tsh.py`, outside sandbox)

Only if `deploy_live.py` cannot be used (never upload raw `mods/customer/mod/www/index.html` directly to `/customer`):

1. **Rebuild only changed files:**
   - WebGUI: `python3 tools/build_www.py && python3 tools/minify_www.py --gz-stub mods/customer/mod/www/index.html build/www && md5sum build/www/index.html build/www/app.gz.bin`
   - `libsgtap.so`: `WORK=work/s4u12k_v154B AA=1 tools/build_sgtap.sh && md5sum build/sgtap/libsgtap.stripped.so` (~3 s, 0 warnings, glibc 2.28)
   - `sgcam`: `WORK=work/s4u12k_v154B tools/build_sgcam.sh && md5sum build/sgcam/sgcam.stripped`
   - `sgwebd.tcl`: needs no build.
2. **Verify target & back up:** confirm `cat /customer/mod/TARGET` is `s4u12k_revB`; copy replaced files into `/media/mmcblk0p2/sglog/live_backup_<YYYYMMDD>/` (`cp -n`).
3. **Upload `.new`, check MD5, atomic swap:**
   - `build/www/index.html` → `/customer/mod/www/index.html` (deploy **first** to free flash), then `build/www/app.gz.bin` → `/customer/mod/www/app.gz.bin`
   - `sgwebd.tcl` → `/customer/mod/sgwebd.tcl`
   - `build/sgcam/sgcam.stripped` → `/customer/mod/sgcam` (`chmod 755`)
   - `build/sgtap/libsgtap.stripped.so` → `/customer/mod/libsgtap.so` (`chmod 755`)
   - `TPW=<pw> TPUT=local=/remote.new python3 tools/tsh.py 192.168.1.42 'md5sum /remote.new'` → verify MD5 → `mv /remote.new /remote && sync`.
4. **Activate & verify:**
   - WebGUI: `mkdir -p /tmp/sgweb && gzip -dc /customer/mod/www/app.gz.bin > /tmp/sgweb/index.html.tmp && mv /tmp/sgweb/index.html.tmp /tmp/sgweb/index.html` (reloads open browsers automatically or on refresh).
   - `sgwebd.tcl` / `sgcam`: respawn via `hook.sh` after killing their PID.
   - `libsgtap.so`: requires a full physical power cycle. Verify `/tmp/sgweb/live.json` updates cleanly; roll back from `live_backup_<YYYYMMDD>/` or `touch /customer/mod/<module>_disable` if needed.
