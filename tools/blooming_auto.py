#!/usr/bin/env python3
"""Automate the 5-band Etap 0 blooming threshold calibration print over key-only SSH.

Watches /tmp/sgweb/live.json on the printer (via `ssh s4u12k`), switches tiltauto to Manual,
and steps Dynamic Wait settle thresholds through the 5 calibration bands matching
tools/gen_blooming_test.py (45x45x16 mm block @ 35 um):

  L1..49   : 5 g/s  (initial reference / bottom layers + bevel)
  L50..130 : 5 g/s  (band 1: ideal reference, zero blooming)
  L131..210: 15 g/s (band 2)
  L211..290: 30 g/s (band 3)
  L291..370: 60 g/s (band 4: Per window 30 g / 0.5 s @ 40 Hz -> 60 g/s)
  L371+    : DW OFF (band 5: 0 s reference with clear blooming)

Uses the exact atomic `/tmp/sgweb/cmd.<id>` IPC queue processed by libsgtap (sgweb.c).
Restores original tiltauto / manadv / wait settings when the print ends or on Ctrl+C.

Usage:
  python3 tools/blooming_auto.py --dry-run --once     # read-only snapshot & plan preview
  python3 tools/blooming_auto.py                      # live run (blocks until print finishes)
  python3 tools/blooming_auto.py --host s4u12k --poll 0.5 --no-restore
"""

import argparse
import json
import shlex
import subprocess
import sys
import time
from typing import Dict, List, Optional, Tuple

BANDS: List[Tuple[int, str, int, int, float]] = [
    # (start_layer_1based, label, dw_on, rate_mode_dwr, grad_value)
    (1,   "L1-49 base/ref (5 g/s)",       1, 1,  5.0),
    (50,  "L50-130 band 1 (5 g/s)",       1, 1,  5.0),
    (131, "L131-210 band 2 (15 g/s)",     1, 1, 15.0),
    (211, "L211-290 band 3 (30 g/s)",     1, 1, 30.0),
    (291, "L291-370 band 4 (60 g/s)",     1, 0, 30.0),  # 30 g / 0.5 s = 60 g/s
    (371, "L371+ band 5 (DW OFF)",        0, 0, 30.0),
]

MIN_WAIT_S = 0.5
WIN_S = 0.5
MAX_WAIT_S = 45.0


def ssh_run(host: str, remote_cmd: str, timeout: float = 10.0) -> str:
    res = subprocess.run(
        ["ssh", "-o", "BatchMode=yes", "-o", "ConnectTimeout=5", host, remote_cmd],
        capture_output=True,
        text=True,
        timeout=timeout,
    )
    if res.returncode != 0:
        raise RuntimeError(f"ssh failed ({res.returncode}): {res.stderr.strip()}")
    return res.stdout


def fetch_live(host: str) -> dict:
    out = ssh_run(host, "cat /tmp/sgweb/live.json")
    return json.loads(out)


def send_cmd(host: str, cmd: str, dry_run: bool) -> None:
    ts = time.strftime("%H:%M:%S")
    if dry_run:
        print(f"[{ts}] DRY-RUN cmd: {cmd}")
        return
    cid = f"bloom_{int(time.time() * 1000)}"
    q_cmd = shlex.quote(cmd + "\n")
    remote = (
        f"printf '%s' {q_cmd} > /tmp/sgweb/.{cid}.tmp && "
        f"mv /tmp/sgweb/.{cid}.tmp /tmp/sgweb/cmd.{cid}"
    )
    ssh_run(host, remote)
    print(f"[{ts}] SENT: {cmd}", flush=True)


def fetch_tiltauto(host: str) -> Tuple[int, int, int]:
    try:
        out = ssh_run(host, "cat /media/mmcblk0p2/sglog/TILTAUTO 2>/dev/null || echo '0 1 0'").strip()
        parts = out.split()
        on = int(parts[0]) if len(parts) > 0 else 0
        pre = int(parts[1]) if len(parts) > 1 else 1
        stress = int(parts[2]) if len(parts) > 2 else 0
        return (1 if on else 0, max(0, min(2, pre)), stress)
    except Exception:
        return (0, 1, 0)


def extract_snapshot(live: dict, tiltauto: Tuple[int, int, int]) -> dict:
    w = live.get("wait") or {}
    man = live.get("man") or {}
    return {
        "tiltauto": tiltauto,
        "wait": (
            int(bool(w.get("dw", 0))),
            int(bool(w.get("wh", 0))),
            float(w.get("grad", 3.0)),
            float(w.get("win", 0.5)),
            float(w.get("min", 0.5)),
            int(bool(w.get("db", 1))),
            int(bool(w.get("wt", 0))),
            float(w.get("maxw", 45.0)),
        ),
        "manadv": (
            int(bool(man.get("ra", 1))),
            int(man.get("rr", 4)),
            int(bool(man.get("dwr", 0))),
            int(bool(man.get("dwa", 1))),
            int(bool(man.get("dws", 1))),
            int(man.get("rsq", 3500)),
            int(bool(man.get("dlsm", 1))),
            int(man.get("dlst", 400)),
            int(bool(man.get("dln", 1))),
            int(bool(man.get("dlaw", 1))),
            int(man.get("dlm", 10)),
            int(man.get("dlr", 8)),
        ),
    }


def fmt_tiltauto(t: Tuple[int, int, int]) -> str:
    return f"tiltauto {t[0]} {t[1]} {t[2]}"


def fmt_wait(w: Tuple[int, int, float, float, float, int, int, float]) -> str:
    return f"wait {w[0]} {w[1]} {w[2]:.2f} {w[3]:.2f} {w[4]:.2f} {w[5]} {w[6]} {w[7]:.1f}"


def fmt_manadv(m: Tuple[int, ...]) -> str:
    return "manadv " + " ".join(str(x) for x in m)


def band_for_layer(layer1: int) -> Tuple[int, str, int, int, float]:
    chosen = BANDS[0]
    for b in BANDS:
        if layer1 >= b[0]:
            chosen = b
    return chosen


def apply_band(host: str, snap: dict, band: Tuple[int, str, int, int, float], dry_run: bool) -> None:
    _start, label, dw_on, dwr, grad = band
    _dw, wh, _g, _win, _min, _db, wt, _maxw = snap["wait"]
    m = list(snap["manadv"])
    m[2] = dwr  # dwr: 1 = Rate (g/s), 0 = Per window (g)
    m[3] = 1    # dwa: auto window (0.5 s @ 40 Hz)
    m[4] = 0    # dws: area-scaled threshold OFF for clean ~20 cm^2 measurement
    print(f"--> Switching to {label}", flush=True)
    send_cmd(host, fmt_manadv(tuple(m)), dry_run)
    send_cmd(host, fmt_wait((dw_on, wh, grad, WIN_S, MIN_WAIT_S, 1, wt, MAX_WAIT_S)), dry_run)


def restore_snapshot(host: str, snap: dict, dry_run: bool) -> None:
    print("--> Restoring original printer settings...", flush=True)
    send_cmd(host, fmt_manadv(snap["manadv"]), dry_run)
    send_cmd(host, fmt_wait(snap["wait"]), dry_run)
    send_cmd(host, fmt_tiltauto(snap["tiltauto"]), dry_run)


def main() -> int:
    ap = argparse.ArgumentParser(description="Automate 5-band blooming calibration print over SSH.")
    ap.add_argument("--host", default="s4u12k", help="SSH host alias or user@ip (default: s4u12k)")
    ap.add_argument("--poll", type=float, default=0.75, help="Poll interval in seconds (default: 0.75)")
    ap.add_argument("--dry-run", action="store_true", help="Print commands without sending them")
    ap.add_argument("--once", action="store_true", help="Read live state, print plan, and exit")
    ap.add_argument("--no-restore", action="store_true", help="Do not restore original settings on exit")
    args = ap.parse_args()

    live = fetch_live(args.host)
    ta_orig = fetch_tiltauto(args.host)
    snap = extract_snapshot(live, ta_orig)
    job = live.get("job") or {}
    gauge = live.get("gauge") or {}
    print(f"Connected to {args.host} (gauge={gauge.get('hz')} Hz, active={bool(job.get('active'))}, layer={job.get('layer')})")
    print(f"Original tiltauto: {fmt_tiltauto(snap['tiltauto'])}")
    print(f"Original manadv  : {fmt_manadv(snap['manadv'])}")
    print(f"Original wait    : {fmt_wait(snap['wait'])}")

    if args.once:
        print("\nPlanned band commands:")
        for b in BANDS:
            apply_band(args.host, snap, b, dry_run=True)
        return 0

    switched_to_manual = False
    active_band_start: Optional[int] = None
    saw_print = bool(job.get("active"))

    try:
        # Prepare Manual mode and band 1 before waiting for layers
        send_cmd(args.host, fmt_tiltauto((0, snap["tiltauto"][1], snap["tiltauto"][2])), args.dry_run)
        switched_to_manual = True
        apply_band(args.host, snap, BANDS[0], args.dry_run)
        active_band_start = BANDS[0][0]

        if not saw_print:
            print("Waiting for print to start... (press Ctrl+C to abort & restore)", flush=True)

        while True:
            time.sleep(max(0.25, args.poll))
            live = fetch_live(args.host)
            job = live.get("job") or {}
            active = bool(job.get("active"))
            layer0 = int(job.get("layer", -1))
            layer1 = layer0 + 1 if layer0 >= 0 else 0

            if active and not saw_print:
                saw_print = True
                print(f"[{time.strftime('%H:%M:%S')}] Print started: {job.get('csv') or '(active)'}", flush=True)
            elif not active and saw_print:
                print(f"[{time.strftime('%H:%M:%S')}] Print finished.", flush=True)
                break
            elif not active:
                continue

            if layer1 >= 1:
                b = band_for_layer(layer1)
                if b[0] != active_band_start:
                    apply_band(args.host, snap, b, args.dry_run)
                    active_band_start = b[0]

    except KeyboardInterrupt:
        print("\nInterrupted by user.", flush=True)
    finally:
        if switched_to_manual and not args.no_restore:
            try:
                restore_snapshot(args.host, snap, args.dry_run)
            except Exception as exc:
                print(f"WARNING: failed to restore settings: {exc}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
