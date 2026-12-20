---
name: live-deploy
description: Rebuild changed WebGUI, Tcl, or libsgtap.so artifacts and atomically live-deploy over telnet to the test printer (192.168.1.42, s4u12k_revB).
---

# Live Deploy to Test Printer (`s4u12k_revB`)

Deploy changed files (`index.html`, `sgwebd.tcl`, `libsgtap.so`, shell scripts, or `VERSION`) to `192.168.1.42` (`s4u12k_revB`, `V1.5.4B`) before a release build or push.

## Primary Path: `tools/deploy_live.py`

Auto-detects git changes, rebuilds only affected artifacts (quiet on success), connects once, checks `/customer/mod/TARGET`, skips files matching remote MD5, backs up replaced files, uploads `.new`, verifies MD5 before atomic `mv` + `sync`, and restarts `sgwebd`/`sgcam`:

```bash
TPW=<pw> python3 tools/deploy_live.py                 # auto-detect git changes & deploy
TPW=<pw> python3 tools/deploy_live.py www sgwebd.tcl  # explicit targets (www, sgtap, sgcam, tcl, all)
python3 tools/deploy_live.py --build-only             # local rebuild + MD5 (sandboxed)
python3 tools/deploy_live.py --dry-run                # show plan only
TPW=<pw> python3 tools/deploy_live.py --bg            # detached watcher (--status / --stop)
```

- Run `--build-only` locally; run live deploy outside the sandbox (LAN telnet).
- Password comes from `TPW`, optional `~/.config/s4u-cfw/deploy.env` (`chmod 600`), or prompt — never store it in the repo.

## Hard Rules

- **Explicit user approval** is required before touching the live printer.
- **Never store `TPW`** in any file, script, log, or commit.
- **`libsgtap.so` requires a full physical POWER CYCLE** (turn off at switch, wait a few seconds, turn back on). Do **not** soft-reboot (false strain-gauge error).
- BusyBox on the printer has no `timeout`, no `pkill`, no `stat`, and `tar -C` applies globally.
- Local builds use `python3`, `arm-linux-gnueabihf-gcc`, host `gcc`, and `node` (all installed). Never run `tools/build_mod.sh` during live iteration.

## Manual Fallback (`tools/tsh.py`, outside sandbox)

Only if `deploy_live.py` cannot be used:

1. **Rebuild only changed files:** `python3 tools/build_www.py && md5sum mods/customer/mod/www/index.html` (~0.2 s) and/or `WORK=work/s4u12k_v154B AA=1 tools/build_sgtap.sh && md5sum build/sgtap/libsgtap.stripped.so` (~3 s, 0 warnings, glibc 2.28). `sgwebd.tcl` needs no build.
2. **Verify target & back up:** confirm `cat /customer/mod/TARGET` is `s4u12k_revB`; copy replaced files into `/media/mmcblk0p2/sglog/live_backup_<YYYYMMDD>/` (`cp -n`).
3. **Upload `.new`, check MD5, atomic swap:**
   - `index.html` → `/customer/mod/www/index.html`
   - `sgwebd.tcl` → `/customer/mod/sgwebd.tcl`
   - `build/sgtap/libsgtap.stripped.so` → `/customer/mod/libsgtap.so` (`chmod 755`)
   - `TPW=<pw> TPUT=local=/remote.new python3 tools/tsh.py 192.168.1.42 'md5sum /remote.new'` → verify MD5 → `mv /remote.new /remote && sync`.
4. **Activate & verify:** `index.html` applies on browser reload (`http://192.168.1.42:3030`); `sgwebd.tcl` respawns via `hook.sh` after killing its PID; `libsgtap.so` needs a full power cycle. Verify `/tmp/sgweb/live.json` updates cleanly; roll back from `live_backup_<YYYYMMDD>/` or `touch /customer/mod/<module>_disable` if needed.
