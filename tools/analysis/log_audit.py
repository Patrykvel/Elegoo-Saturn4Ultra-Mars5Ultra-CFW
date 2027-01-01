#!/usr/bin/env python3
"""
log_audit.py - Automatic, token-efficient print log analyzer for Saturn 4 Ultra / Mars 5 Ultra CFW.

Supports:
  - Telemetry Studio merged session CSV / CSV.GZ (timeline + peel_* columns)
  - Standalone peel_log.csv / *.peel.csv(.gz)
  - Multi-file comparison (pass 2+ files for side-by-side summary)

Usage:
  python3 tools/analysis/log_audit.py <log1.csv[.gz]> [log2.csv[.gz] ...]
  python3 tools/analysis/log_audit.py --sim [--preset 0|1|2] <log1.csv[.gz]> [...]
  python3 tools/analysis/log_audit.py --html report.html [--sim] <log.csv[.gz]>
  python3 tools/analysis/log_audit.py --json [--sim] <log.csv>
  python3 tools/analysis/log_audit.py --layers 1:60 <log.csv>
"""
import argparse
import csv
import gzip
import html as html_lib
import json
import math
import os
import statistics
import sys
from collections import Counter

WAIT_BIN_MS = 100.0  # sgwait.c: 35 bins at fixed 100 ms/bin
CURVE_BIN_DEG = 3.5  # sgcurve.h: 40 bins at fixed 3.5 deg/bin (0..140 deg)
PRESET_NAMES = {0: "Delicate", 1: "Balanced", 2: "Tough"}
STRESS_G = {0: 260.0, 1: 400.0, 2: 540.0}
BASE_R1 = {0: 50.0, 1: 80.0, 2: 100.0}
RAFT_R1 = {0: 24.0, 1: 30.0, 2: 36.0}
WIN_BASE = {0: 14.0, 1: 11.0, 2: 9.0}


def clamp(v, lo, hi):
    return lo if v < lo else (hi if v > hi else v)


def open_text(path):
    if path.endswith(".gz"):
        return gzip.open(path, "rt", encoding="utf-8", errors="replace", newline="")
    return open(path, "r", encoding="utf-8", errors="replace", newline="")


def fnum(v, default=None):
    if v is None or v == "":
        return default
    try:
        return float(v)
    except ValueError:
        return default


def inum(v, default=None):
    if v is None or v == "":
        return default
    try:
        return int(float(v))
    except ValueError:
        return default


def med(xs, default=0.0):
    return statistics.median(xs) if xs else default


def pct(xs, p, default=0.0):
    if not xs:
        return default
    s = sorted(xs)
    k = (len(s) - 1) * (p / 100.0)
    lo = int(math.floor(k))
    hi = min(len(s) - 1, lo + 1)
    return s[lo] + (s[hi] - s[lo]) * (k - lo)


def fmt_ranges(nums, max_items=6):
    if not nums:
        return "-"
    s = sorted(set(nums))
    ranges = []
    a = b = s[0]
    for x in s[1:]:
        if x == b + 1:
            b = x
        else:
            ranges.append(f"{a}" if a == b else f"{a}-{b}")
            a = b = x
    ranges.append(f"{a}" if a == b else f"{a}-{b}")
    if len(ranges) > max_items:
        return ", ".join(ranges[:max_items]) + f" (+{len(ranges) - max_items} more)"
    return ", ".join(ranges)


def parse_wait_bins(raw):
    if not raw:
        return None
    sep = ":" if ":" in raw else ";"
    bins = []
    for tok in raw.split(sep):
        tok = tok.strip()
        if not tok:
            continue
        try:
            bins.append(int(tok))
        except ValueError:
            return None
    return bins if bins else None


def analyze_wait_bins(bins):
    """Extract speed-invariant relaxation metrics from 100 ms/bin wait waveform."""
    if not bins or len(bins) < 3:
        return None
    pk = max(bins)
    if pk < 40:
        return None
    pi = bins.index(pk)
    tail = bins[pi:]
    if len(tail) < 2:
        return None
    half_target = pk * 0.5
    thalf_ms = None
    for i in range(1, len(tail)):
        if tail[i] <= half_target:
            prev_v = tail[i - 1]
            cur_v = tail[i]
            frac = (prev_v - half_target) / max(1.0, (prev_v - cur_v))
            thalf_ms = ((i - 1) + max(0.0, min(1.0, frac))) * WAIT_BIN_MS
            break
    censored = False
    if thalf_ms is None:
        thalf_ms = (len(tail) - 1) * WAIT_BIN_MS
        censored = True
    # Sustained hold at +500..700 ms (matches sgwait.c squish_hold_g window)
    if len(tail) > 5:
        hold_slice = tail[5:8]
        hold_g = sum(hold_slice) / len(hold_slice)
        r500 = hold_g / pk if pk > 0 else None
    else:
        hold_g = None
        r500 = None
    # Pure viscous drainage tail starting at +0.3 s (skips 0..0.3 s mechanical/inertial spike)
    t_tail_ms = None
    t_tail_censored = False
    r_1s_05s = None
    if len(tail) > 4 and tail[3] >= 15:
        v0 = tail[3]
        ht = v0 * 0.5
        for i in range(4, len(tail)):
            if tail[i] <= ht:
                pv, cv = tail[i - 1], tail[i]
                denom = pv - cv
                frac = max(0.0, min(1.0, (pv - ht) / denom)) if denom > 0.0 else 0.0
                t_tail_ms = ((i - 4) + frac) * WAIT_BIN_MS
                break
        if t_tail_ms is None:
            t_tail_ms = (len(tail) - 4) * WAIT_BIN_MS
            t_tail_censored = True
    elif len(tail) > 3 and pk >= 250 and tail[3] < 15 and (len(tail) <= 4 or tail[4] < 10):
        # Strong initial squish that drained completely within 0.3 s -> genuinely thin/fast
        t_tail_ms = 0.0
    if len(tail) > 10 and tail[5] >= 30:
        r_1s_05s = tail[10] / tail[5]
    # Integrated impulse over first 1.5 s after peak (g*s)
    area_gs = sum(max(0, v) for v in tail[:15]) * (WAIT_BIN_MS / 1000.0)
    return {
        "pk": pk,
        "nbins": len(bins),
        "thalf_ms": thalf_ms,
        "t_tail_ms": t_tail_ms,
        "t_tail_censored": t_tail_censored,
        "r_1s_05s": r_1s_05s,
        "censored": censored,
        "hold_g": hold_g,
        "r500": r500,
        "tail_g": tail[-1],
        "tail_ratio": tail[-1] / pk,
        "area_gs": area_gs,
    }


def find_sibling_pair(path):
    """If path is a printer session .csv(.gz) or .peel.csv(.gz), find its companion file if present."""
    for ext in (".peel.csv.gz", ".peel.csv"):
        if path.endswith(ext):
            base = path[: -len(ext)]
            for s_ext in (".csv.gz", ".csv"):
                cand = base + s_ext
                if os.path.isfile(cand):
                    return cand, path
            return None, path
    for ext in (".csv.gz", ".csv"):
        if path.endswith(ext):
            base = path[: -len(ext)]
            for p_ext in (".peel.csv.gz", ".peel.csv"):
                cand = base + p_ext
                if os.path.isfile(cand):
                    return path, cand
            return path, None
    return path, None


def _ingest_csv(path, layers, meta):
    with open_text(path) as f:
        r = csv.reader(f)
        try:
            cols = next(r)
        except StopIteration:
            return
        idx = {c.strip(): i for i, c in enumerate(cols)}
        is_session = "time_utc" in idx and "phase" in idx
        has_peel_pfx = "peel_layer" in idx
        if is_session and has_peel_pfx:
            meta["format"] = "merged_session"
        elif is_session:
            meta["format"] = "session+peel" if meta["format"] == "peel_log" else "session_csv"
        else:
            meta["format"] = "session+peel" if meta["format"] in ("session_csv", "merged_session") else "peel_log"
        pfx = "peel_" if has_peel_pfx else ("" if not is_session else None)

        def get(row, name):
            i = idx.get(name)
            return row[i] if i is not None and i < len(row) else ""

        first_row = next(r, None)
        if first_row is None:
            return
        if is_session and first_row and ("Wall-clock" in first_row[0] or "Seconds since" in (first_row[1] if len(first_row) > 1 else "")):
            meta["header_info"] = first_row[0]
            rows_iter = r
        else:
            def _chain():
                yield first_row
                for x in r:
                    yield x
            rows_iter = _chain()

        t_min = None
        t_max = None
        prev_g = None
        for row in rows_iter:
            if not row:
                continue
            meta["rows"] += 1
            if is_session:
                ts = fnum(get(row, "t_s"))
                if ts is not None:
                    if t_min is None:
                        t_min = ts
                    t_max = ts
                ph = get(row, "phase")
                if ph:
                    meta["phases"][ph] += 1
                hon = get(row, "heat_on")
                if hon in ("0", "1"):
                    meta["heat_total_rows"] += 1
                    if hon == "1":
                        meta["heat_on_rows"] += 1
                gv = fnum(get(row, "g"))
                if gv is not None:
                    if prev_g is not None and abs(gv - prev_g) > 15000.0:
                        meta["g_glitches"] += 1
                    prev_g = gv

            lay = inum(get(row, "layer"))
            # chitu's session counter is zero-based. The detector and the
            # optional peel_layer in a merged export are already one-based.
            if is_session and lay is not None:
                lay += 1
            if lay is None and pfx is not None:
                lay = inum(get(row, pfx + "layer"))
            if lay is None:
                continue
            d = layers.setdefault(lay, {"layer": lay})

            if is_session:
                tc = fnum(get(row, "tank_c"))
                if tc is not None:
                    d["tank_c"] = tc
                ws = fnum(get(row, "wait_s"))
                if ws is not None:
                    d["wait_s"] = ws
                    we = get(row, "wait_end")
                    if we:
                        d["wait_end"] = we
                        meta["wait_ends"][we] += 1
                zm = fnum(get(row, "z_ret_mm"))
                if zm is not None:
                    d["z_mm"] = zm
                zs = fnum(get(row, "z_step_um"))
                if zs is not None:
                    d["step_um"] = zs
                for k in ("rel_v1", "rel_v2", "ret_v1", "ret_v2", "dl_f", "dl_peak_g", "expo_used", "cpu"):
                    v = fnum(get(row, k))
                    if v is not None:
                        # The logger may flush a completed release during the
                        # next wait. Only the motion result belongs to N-1.
                        dst = d
                        if lay > 1 and ph in ("wait", "layer", "exposure", "rest") and k in (
                            "rel_v1", "rel_v2", "dl_f", "dl_peak_g"
                        ):
                            dst = layers.setdefault(lay - 1, {"layer": lay - 1})
                        dst[k] = v
                if get(row, "heat_on") == "1":
                    d["heat_on"] = 1

            if pfx is not None:
                pl = inum(get(row, pfx + "layer"))
                if pl is not None:
                    pd = layers.setdefault(pl, {"layer": pl})
                    for k in (
                        "active", "shortened", "kind", "peak_g", "peak_deg", "reb_end",
                        "sep_deg", "geom_deg", "gate_deg", "stop_deg", "saved_deg",
                        "cm2", "ymin", "ymax", "zones", "chord_mm", "mono", "start_ds", "t_ms",
                        "max_isl_cm2", "isl_cnt", "max_isl_ymax", "max_cav_cm2", "tot_cav_cm2", "cav_cnt",
                        "suction", "squish_g", "det_st", "peak_band_cm2", "new_area_cm2",
                        "lim_eff", "auto_flags", "work_gdeg", "shape_r", "chatter_g",
                        "wait_peaks", "curve_flags", "cfg_on", "cfg_base", "cfg_reb", "cfg_pmin",
                        "s2_cmd_ds", "s2_deg", "snap_fired", "snap_cmd_ds", "snap_deg",
                        "brake_deg", "repull_g", "pull_guard", "visc_idx", "visc_tail_ms"
                    ):
                        v = fnum(get(row, pfx + k))
                        if v is not None:
                            pd[k] = v
                    wb = parse_wait_bins(get(row, pfx + "wait_bins"))
                    if wb:
                        pd["wait_bins"] = wb
                        pd["wb_stats"] = analyze_wait_bins(wb)
                    cb = parse_wait_bins(get(row, pfx + "curve_bins"))
                    if cb:
                        pd["curve_bins"] = cb
                    tr = get(row, pfx + "tilt_reason")
                    if tr:
                        pd["tilt_reason"] = tr
                    pr = get(row, pfx + "printer")
                    if pr and not meta["header_info"]:
                        meta["header_info"] = pr

        if t_min is not None and t_max is not None:
            meta["duration_s"] = max(meta["duration_s"], max(0.0, t_max - t_min))


def load_log(path):
    layers = {}
    meta = {
        "file": os.path.basename(path),
        "path": path,
        "format": "unknown",
        "header_info": "",
        "rows": 0,
        "duration_s": 0.0,
        "heat_on_rows": 0,
        "heat_total_rows": 0,
        "wait_ends": Counter(),
        "phases": Counter(),
        "g_glitches": 0,
    }
    sess_path, peel_path = find_sibling_pair(path)
    if sess_path:
        _ingest_csv(sess_path, layers, meta)
    if peel_path and peel_path != sess_path:
        _ingest_csv(peel_path, layers, meta)

    ordered = [layers[k] for k in sorted(layers) if k >= 1]
    # Infer Z if missing (peel_log.csv has no z_ret_mm) using 50 um default estimate
    has_z = any("z_mm" in d for d in ordered)
    meta["has_z"] = has_z
    steps = [d["step_um"] for d in ordered if d.get("step_um", 0) > 0 and d["layer"] > 2]
    meta["step_um"] = med(steps, 0.0)
    if not has_z:
        for d in ordered:
            d["z_est_mm"] = d["layer"] * 0.05
    return meta, ordered


def z_of(d):
    return d.get("z_mm", d.get("z_est_mm", 0.0))


def classify_viscosity(t_tail_ms, r500, sq_hold_per_cm2, wait_s):
    """Heuristic viscosity index & label using inertial-free viscous tail (t_tail from +0.3s)."""
    parts = []
    if t_tail_ms is not None:
        # Standard resin body: t_tail ~150-350ms; viscous: 450-800ms; heavy/cold: >900ms
        v_t = max(0.5, min(3.0, 0.55 + t_tail_ms / 420.0))
        parts.append((v_t, 0.45))
    if r500 is not None:
        v_r = max(0.5, min(3.0, 0.55 + r500 / 0.30))
        parts.append((v_r, 0.25))
    if wait_s is not None and wait_s > 0.2:
        v_w = max(0.5, min(3.0, 0.60 + wait_s / 5.0))
        parts.append((v_w, 0.20))
    if sq_hold_per_cm2 is not None:
        v_s = max(0.5, min(3.0, 0.55 + sq_hold_per_cm2 / 80.0))
        parts.append((v_s, 0.10))
    if not parts:
        return None, "unknown"
    wsum = sum(w for _, w in parts)
    idx = sum(v * w for v, w in parts) / wsum
    if idx < 0.80:
        lbl = "Thin"
    elif idx < 1.30:
        lbl = "Normal"
    elif idx < 1.75:
        lbl = "Viscous"
    else:
        lbl = "Heavy/Cold"
    return idx, lbl


def summarize_bucket(name, sub):
    if not sub:
        return None
    tc = [d["tank_c"] for d in sub if "tank_c" in d]
    cm2 = [d["cm2"] for d in sub if "cm2" in d]
    isl = [d["max_isl_cm2"] for d in sub if "max_isl_cm2" in d]
    ch = [d["chord_mm"] for d in sub if "chord_mm" in d]
    sq = [d["squish_g"] for d in sub if d.get("squish_g", 0) > 0]
    ws = [d["wait_s"] for d in sub if "wait_s" in d]
    rv2 = [d["ret_v2"] for d in sub if "ret_v2" in d]
    pk = [d["peak_g"] for d in sub if "peak_g" in d]
    sep = [d["sep_deg"] for d in sub if d.get("sep_deg", 0) > 0]

    thalfs, ttails, r500s, holds, sq_isl, hold_isl = [], [], [], [], [], []
    for d in sub:
        if int(d.get("suction", 0)) >= 2:
            continue
        wb = d.get("wb_stats")
        if wb:
            thalfs.append(wb["thalf_ms"])
            if wb["t_tail_ms"] is not None:
                ttails.append(wb["t_tail_ms"])
            if wb["r500"] is not None:
                r500s.append(wb["r500"])
            if wb["hold_g"] is not None:
                holds.append(wb["hold_g"])
                if d.get("max_isl_cm2", 0) >= 0.5:
                    hold_isl.append(wb["hold_g"] / d["max_isl_cm2"])
        if d.get("max_isl_cm2", 0) >= 0.5 and d.get("squish_g", 0) > 0:
            sq_isl.append(d["squish_g"] / d["max_isl_cm2"])

    wmax = sum(1 for d in sub if d.get("wait_end") == "max")
    suc2 = sum(1 for d in sub if int(d.get("suction", 0)) == 2)
    visc_slow = sum(1 for d in sub if int(d.get("auto_flags", 0)) & 32)
    return {
        "name": name,
        "n": len(sub),
        "z0": z_of(sub[0]),
        "z1": z_of(sub[-1]),
        "t_med": med(tc, None),
        "cm2": med(cm2),
        "isl": med(isl),
        "chord": med(ch),
        "sq_med": med(sq),
        "sq_p90": pct(sq, 90),
        "sq_isl": med(sq_isl, None),
        "hold_g": med(holds, None),
        "hold_isl": med(hold_isl, None),
        "thalf_ms": med(thalfs, None),
        "t_tail_ms": med(ttails, None),
        "r500": med(r500s, None),
        "wait_med": med(ws, None),
        "wmax": wmax,
        "rv2": med(rv2, None),
        "pk_med": med(pk),
        "sep_med": med(sep),
        "suc2": suc2,
        "visc_slow": visc_slow,
    }


def analyze_session(meta, layers):
    if not layers:
        return {"meta": meta, "empty": True}

    temps = [d["tank_c"] for d in layers if "tank_c" in d]
    peaks = [d["peak_g"] for d in layers if "peak_g" in d]
    squishes = [d["squish_g"] for d in layers if d.get("squish_g", 0) > 0]
    waits = [d["wait_s"] for d in layers if "wait_s" in d]
    seps = [d["sep_deg"] for d in layers if d.get("sep_deg", 0) > 0]
    saved = [d["saved_deg"] for d in layers if d.get("shortened", 0) > 0]
    reasons = Counter(d["tilt_reason"] for d in layers if "tilt_reason" in d)

    # Anomalies
    anomalies = []
    for label, key, mask in (("SECOND_PULL_GUARD", "pull_guard", 1),
                             ("SHAPE_SHIFT", "curve_flags", 4), ("WORK_DROP", "curve_flags", 2)):
        hits = [d["layer"] for d in layers if int(d.get(key, 0)) & mask]
        if hits:
            anomalies.append(f"{label}: {len(hits)} layers (L {fmt_ranges(hits)})")
    wmax_layers = [d["layer"] for d in layers if d.get("wait_end") == "max"]
    if wmax_layers:
        anomalies.append(f"WAIT_MAX: {len(wmax_layers)} layers hit Max Wait (L {fmt_ranges(wmax_layers)})")

    hi_sq_layers = [d["layer"] for d in layers if d.get("squish_g", 0) >= 3500]
    if hi_sq_layers:
        max_sq_d = max(layers, key=lambda d: d.get("squish_g", 0))
        rv2_at = max_sq_d.get("ret_v2")
        rv_txt = f", rv2={rv2_at:.0f} deg/s" if rv2_at is not None else ""
        anomalies.append(
            f"HIGH_SQUISH>=3500g: {len(hi_sq_layers)} layers (L {fmt_ranges(hi_sq_layers)}), "
            f"max={max_sq_d['squish_g']:.0f}g at L{max_sq_d['layer']} (Z={z_of(max_sq_d):.1f}mm{rv_txt})"
        )

    # Fast Return S2 at low Z (< 5 mm) with big squish
    lowz_fast = [
        d["layer"] for d in layers
        if z_of(d) < 5.0 and d["layer"] > 10 and d.get("ret_v2", 0) >= 55 and d.get("squish_g", 0) >= 3000
    ]
    if lowz_fast:
        anomalies.append(
            f"LOW_Z_FAST_RETURN: {len(lowz_fast)} layers at Z<5mm had rv2>=55 deg/s & squish>=3000g (L {fmt_ranges(lowz_fast)})"
        )

    suc2_layers = [d["layer"] for d in layers if int(d.get("suction", 0)) == 2]
    if suc2_layers:
        anomalies.append(f"SUCTION_CUP: {len(suc2_layers)} layers (L {fmt_ranges(suc2_layers)})")

    det_layers = [d["layer"] for d in layers if int(d.get("det_st", 0)) > 0]
    if det_layers:
        anomalies.append(f"DETACH_ALERT: {len(det_layers)} layers (L {fmt_ranges(det_layers)})")

    if meta["step_um"] > 0:
        z_bad = [
            d["layer"] for d in layers
            if d["layer"] > 2 and "step_um" in d and abs(d["step_um"] - meta["step_um"]) > 5.0
        ]
        if z_bad:
            anomalies.append(f"Z_STEP_DRIFT(>5um): {len(z_bad)} layers (L {fmt_ranges(z_bad)})")

    if meta["g_glitches"] > 0:
        anomalies.append(f"SENSOR_GLITCH(|dg|>15kg): {meta['g_glitches']} events")

    if temps and (temps[0] - temps[-1]) >= 2.0 and meta["heat_on_rows"] == 0:
        anomalies.append(
            f"RESIN_COOLED: vat dropped {temps[0]:.1f}C -> {temps[-1]:.1f}C (dT={temps[-1]-temps[0]:+.1f}C, heater OFF)"
        )

    # Z-band buckets
    bands_def = [
        ("Raft L1-15", lambda d: d["layer"] <= 15),
        ("LowZ <2mm", lambda d: d["layer"] > 15 and z_of(d) < 2.0),
        ("LowZ 2-5mm", lambda d: d["layer"] > 15 and 2.0 <= z_of(d) < 5.0),
        ("MidZ 5-15mm", lambda d: 5.0 <= z_of(d) < 15.0),
        ("Body 15-40mm", lambda d: 15.0 <= z_of(d) < 40.0),
        ("High 40-80mm", lambda d: 40.0 <= z_of(d) < 80.0),
        ("Top >=80mm", lambda d: z_of(d) >= 80.0),
    ]
    buckets = []
    for bname, pred in bands_def:
        b = summarize_bucket(bname, [d for d in layers if pred(d)])
        if b:
            buckets.append(b)

    # Clean body viscosity profile (Z >= 5 mm, suction < 2, isl >= 0.5 cm2, measurable squish >= 200g)
    clean_body = [
        d for d in layers
        if z_of(d) >= 5.0 and int(d.get("suction", 0)) < 2
        and d.get("max_isl_cm2", 0) >= 0.5 and d.get("squish_g", 0) >= 200
        and d.get("wb_stats") and d["wb_stats"]["t_tail_ms"] is not None
    ]
    early_lowz = [
        d for d in layers
        if d["layer"] <= 50 and d.get("wb_stats") and d.get("squish_g", 0) >= 500
    ]

    visc_summary = {}
    if clean_body:
        tt = med([d["wb_stats"]["t_tail_ms"] for d in clean_body if d["wb_stats"]["t_tail_ms"] is not None], None)
        th = med([d["wb_stats"]["thalf_ms"] for d in clean_body])
        r5 = med([d["wb_stats"]["r500"] for d in clean_body if d["wb_stats"]["r500"] is not None], None)
        h_isl = med([d["wb_stats"]["hold_g"] / d["max_isl_cm2"] for d in clean_body if d["wb_stats"]["hold_g"] is not None], None)
        ws_b = med([d["wait_s"] for d in clean_body if "wait_s" in d], None)
        v_idx, v_lbl = classify_viscosity(tt, r5, h_isl, ws_b)
        visc_summary["body"] = {
            "n": len(clean_body),
            "thalf_ms": th,
            "t_tail_ms": tt,
            "r500": r5,
            "hold_isl": h_isl,
            "wait_s": ws_b,
            "index": v_idx,
            "label": v_lbl,
        }
        # Split first third vs last third of clean body to detect warming/cooling trend
        if len(clean_body) >= 30:
            k = len(clean_body) // 3
            s1, s2 = clean_body[:k], clean_body[-k:]
            v1, _ = classify_viscosity(
                med([d["wb_stats"]["t_tail_ms"] for d in s1 if d["wb_stats"]["t_tail_ms"] is not None], None),
                med([d["wb_stats"]["r500"] for d in s1 if d["wb_stats"]["r500"] is not None], None),
                med([d["wb_stats"]["hold_g"] / d["max_isl_cm2"] for d in s1 if d["wb_stats"]["hold_g"] is not None], None),
                med([d["wait_s"] for d in s1 if "wait_s" in d], None),
            )
            v2, _ = classify_viscosity(
                med([d["wb_stats"]["t_tail_ms"] for d in s2 if d["wb_stats"]["t_tail_ms"] is not None], None),
                med([d["wb_stats"]["r500"] for d in s2 if d["wb_stats"]["r500"] is not None], None),
                med([d["wb_stats"]["hold_g"] / d["max_isl_cm2"] for d in s2 if d["wb_stats"]["hold_g"] is not None], None),
                med([d["wait_s"] for d in s2 if "wait_s" in d], None),
            )
            t1 = med([d["tank_c"] for d in s1 if "tank_c" in d], None)
            t2 = med([d["tank_c"] for d in s2 if "tank_c" in d], None)
            visc_summary["trend"] = {
                "early_idx": v1,
                "late_idx": v2,
                "delta": (v2 - v1) if (v1 is not None and v2 is not None) else 0.0,
                "t_early": t1,
                "t_late": t2,
            }
    if early_lowz:
        visc_summary["early_lowz"] = {
            "n": len(early_lowz),
            "thalf_ms": med([d["wb_stats"]["thalf_ms"] for d in early_lowz]),
            "t_tail_ms": med([d["wb_stats"]["t_tail_ms"] for d in early_lowz if d["wb_stats"]["t_tail_ms"] is not None], None),
            "r500": med([d["wb_stats"]["r500"] for d in early_lowz if d["wb_stats"]["r500"] is not None], None),
            "sq_p90": pct([d["squish_g"] for d in early_lowz], 90),
        }

    return {
        "meta": meta,
        "layers_n": len(layers),
        "layer_min": layers[0]["layer"],
        "layer_max": layers[-1]["layer"],
        "z_max": z_of(layers[-1]),
        "temp": {
            "start": temps[0],
            "min": min(temps),
            "med": med(temps),
            "max": max(temps),
            "end": temps[-1],
        } if temps else None,
        "peel": {
            "peak_med": med(peaks),
            "peak_p95": pct(peaks, 95),
            "peak_max": max(peaks) if peaks else 0.0,
            "sep_med": med(seps),
            "shortened_pct": 100.0 * sum(1 for d in layers if d.get("shortened", 0) > 0) / len(layers),
            "saved_med": med(saved),
            "reasons": dict(reasons.most_common(6)),
        },
        "wait": {
            "med": med(waits, None),
            "p90": pct(waits, 90, None),
            "max": max(waits) if waits else None,
            "ends": dict(meta["wait_ends"]),
        },
        "squish": {
            "med": med(squishes),
            "p90": pct(squishes, 90),
            "max": max(squishes) if squishes else 0.0,
        },
        "anomalies": anomalies,
        "buckets": buckets,
        "viscosity": visc_summary,
    }


def simulate_v2(meta, layers, preset=1):
    """Simulate Full Auto Physics v2 against logged Full Auto v1 / actual run."""
    if not layers:
        return None
    preset = preset if preset in STRESS_G else 1
    stress_g = STRESS_G[preset]
    base_r1 = BASE_R1[preset]
    raft_r1 = RAFT_R1[preset]
    win_base = WIN_BASE[preset]

    hdr = (meta.get("header_info") or "").lower()
    is_m5u = ("m5u" in hdr) or ("mars" in hdr)
    is_16k = ("16k" in hdr) or ("s4u16k" in hdr) or ("3dbs009" in hdr)
    lim_max = 5000.0 if is_m5u else 8000.0
    pmins = [d["cfg_pmin"] for d in layers if d.get("cfg_pmin") is not None and d["cfg_pmin"] > 0]
    pmin = med(pmins) if pmins else (100.0 if is_16k else (180.0 if is_m5u else 350.0))

    raft_done = False
    raft_peak_cm2 = 0.0
    raft_low_run = 0
    cm2_win = []
    neck_min = None
    active_neck_min = None
    min_f_neck = 1.0
    visc_ema = 1.0
    visc_seen = False
    dl_f = 1.0
    ref_v1 = None
    ref_stress = None

    v1_old_body, v1_v2_body = [], []
    stop_old_s, stop_v2_s = [], []
    pinned_old = 0
    pinned_v2 = 0
    total_saved_s = 0.0
    total_old_motion_s = 0.0
    aw_layers = 0
    guard_layers = 0
    suction_v2_viol = 0

    for d in layers:
        lay = d["layer"]
        z_mm = z_of(d)
        cm2 = float(d.get("cm2", 0.0) or 0.0)
        pb = float(d.get("peak_band_cm2", 0.0) or 0.0)
        peak_g = float(d.get("peak_g", 0.0) or 0.0)
        new_area = float(d.get("new_area_cm2", 0.0) or 0.0)
        chatter = float(d.get("chatter_g", 0.0) or 0.0)
        suction = int(d.get("suction", 0) or 0)
        zones = int(d.get("zones", 0) or 0)
        ymax = float(d.get("ymax", 0.0) or 0.0)
        sep_old = float(d.get("sep_deg", 0.0) or 0.0)
        gate_old = float(d.get("gate_deg", 0.0) or 0.0)
        stop_old = float(d.get("stop_deg", 0.0) or 0.0)
        if stop_old <= 0.0:
            stop_old = 140.0
        sep_eff_old = sep_old if sep_old > 0.0 else min(stop_old, 20.0)
        v1_old = float(d.get("rel_v1") or d.get("start_ds") or base_r1)
        rv2_old = float(d.get("ret_v2") or 80.0)

        # Raft exit detection (matches sgauto_update_raft in sgauto.h)
        if not raft_done:
            if cm2 > raft_peak_cm2:
                raft_peak_cm2 = cm2
            if lay > 12 and raft_peak_cm2 >= 2.0 and cm2 < 0.5 * raft_peak_cm2 and z_mm >= 1.2:
                raft_low_run += 1
            else:
                raft_low_run = 0
            if raft_low_run >= 3 or (z_mm >= 2.2 and lay > 12) or lay > 40:
                raft_done = True
                dl_f = 0.70
                ref_v1 = None
                ref_stress = None

        # Post-raft running minimum support neck (3-layer median, floor 0.4 cm2)
        if raft_done and cm2 >= 0.25:
            cm2_win.append(cm2)
            if len(cm2_win) > 3:
                cm2_win.pop(0)
            if len(cm2_win) == 3:
                m3 = statistics.median(cm2_win)
                neck_min = m3 if neck_min is None else min(neck_min, m3)
        eff_neck = max(neck_min, 0.4) if neck_min is not None else max(cm2, 0.4)
        neck_ratio = (cm2 / eff_neck) if (raft_done and neck_min is not None and cm2 > eff_neck) else 1.0
        f_neck = clamp(1.0 - 0.08 * max(0.0, neck_ratio - 2.0), 0.55, 1.0)
        if neck_ratio > 1.5 and neck_min is not None:
            active_neck_min = neck_min if active_neck_min is None else min(active_neck_min, neck_min)
            min_f_neck = min(min_f_neck, f_neck)

        # Viscosity EMA (vetoed during suction cup)
        if suction < 2:
            wb = d.get("wb_stats")
            v_inst, _ = classify_viscosity(
                wb["t_tail_ms"] if wb else None,
                wb["r500"] if wb else None,
                None,
                d.get("wait_s"),
            )
            if v_inst is not None:
                if not visc_seen:
                    visc_ema = v_inst
                    visc_seen = True
                else:
                    visc_ema = 0.85 * visc_ema + 0.15 * v_inst

        # Linear force limit: full cm2 up to 6 cm2 (single front), then 0.75 slope above 6 cm2
        if cm2 <= 0.05:
            eff = 0.0
        else:
            eff = max(pb, min(cm2, 6.0) + 0.75 * max(0.0, cm2 - 6.0))
        lim_min = max(400.0, pmin + stress_g * 3.5)
        lim_v2 = clamp(pmin + stress_g * eff * f_neck, lim_min, lim_max)

        # Feed-forward Release V1
        chatter_hi = chatter >= max(90.0, 0.12 * peak_g)
        if not raft_done:
            r1_ff = raft_r1
        else:
            v_scale = clamp(1.0 - (visc_ema - 1.35) * 0.22, 0.72, 1.0) if visc_ema > 1.35 else 1.0
            r1_ff = base_r1 * v_scale
            if suction == 2:
                r1_ff = min(r1_ff, 20.0)
            if new_area >= 1.5 or chatter_hi:
                r1_ff = min(r1_ff, 24.0)
            if neck_ratio >= 3.5:
                r1_ff = min(r1_ff, max(22.0, base_r1 * f_neck))

        v1_v2 = clamp(r1_ff * dl_f, 10.0, r1_ff)
        if suction == 2 and v1_old > 0.0:
            v1_v2 = min(v1_v2, v1_old)
            if v1_v2 > v1_old + 1e-6:
                suction_v2_viol += 1

        # Estimated peak force under v1_v2 (weak power-law speed dependence)
        spd_ratio = max(0.05, v1_v2 / max(v1_old, 10.0))
        peak_est = peak_g * (spd_ratio ** 0.14) if peak_g > 0.0 else 0.0
        cur_stress = max(0.0, peak_est - pmin) / max(eff, 1.0) if peak_est > 0.0 else 0.0

        # Anti-windup for static adhesion floor (stress-normalized, anchored immediately post-raft)
        aw_active = False
        static_floor = 10.0
        clean_aw = suction < 2 and new_area < 1.5 and not chatter_hi and eff >= 0.5
        if raft_done and clean_aw and peak_est > 0.0:
            if ref_v1 is None or dl_f >= 0.85:
                ref_v1 = v1_v2 if ref_v1 is None else (0.7 * ref_v1 + 0.3 * v1_v2)
                ref_stress = cur_stress if ref_stress is None else (0.7 * ref_stress + 0.3 * cur_stress)
            if peak_est > lim_v2 and ref_v1 > 0.0 and ref_stress > 10.0:
                spd_drop = (ref_v1 - v1_v2) / ref_v1
                str_drop = (ref_stress - cur_stress) / ref_stress
                if spd_drop >= 0.25 and str_drop < 0.12:
                    static_floor = max(22.0, 0.40 * base_r1)
                    aw_active = True
                    aw_layers += 1

        # Update dl_f for next layer
        if raft_done:
            if peak_est > lim_v2 and peak_est > 0.0:
                step = clamp(0.88 * lim_v2 / peak_est, 0.45, 0.90)
                min_dl = min(1.0, static_floor / max(r1_ff, 10.0))
                dl_f = max(min_dl, dl_f * step)
            elif peak_est < (0.95 if dl_f < 0.70 else 0.82) * lim_v2:
                dl_f = min(1.0, dl_f * 1.08)

        # Long-part vfast guard (zones==1, ymax>=0.75) using F(theta) curve_bins
        sep_v2 = sep_eff_old
        cb = d.get("curve_bins")
        if zones == 1 and ymax >= 0.75 and cb:
            cb_max = max(cb)
            if cb_max > 0:
                pbi = cb.index(cb_max)
                thr = 0.40 * cb_max
                deg_40 = None
                for bi in range(pbi + 1, len(cb)):
                    if cb[bi] < thr:
                        deg_40 = (bi + 0.5) * CURVE_BIN_DEG
                        break
                if deg_40 is None:
                    deg_40 = max(sep_eff_old, len(cb) * CURVE_BIN_DEG)
                if deg_40 > sep_v2 + 0.5:
                    guard_layers += 1
                sep_v2 = max(sep_v2, deg_40)

        # Braking lead compensation (eliminates ~+22 deg TMC5130 overshoot)
        if not raft_done:
            stop_v2 = 140.0
        elif gate_old > 0.0:
            stop_v2 = min(140.0, min(134.0, max(gate_old, sep_v2 + win_base)) + 1.5)
        else:
            stop_v2 = stop_old

        # Cycle motion time delta (Return ret_ang 50 deg -> 30 deg)
        def _t_rel(sep_a, stop_a, v1_s):
            return min(sep_a, stop_a) / max(v1_s, 10.0) + max(0.0, stop_a - sep_a) / 50.0

        def _t_ret(stop_a, ret_ang, rv2_s):
            return max(0.0, stop_a - ret_ang) / 136.0 + min(stop_a, ret_ang) / max(rv2_s, 14.0)

        t_old = _t_rel(sep_eff_old, stop_old, v1_old) + _t_ret(stop_old, 50.0, rv2_old)
        t_new = _t_rel(sep_v2, stop_v2, v1_v2) + _t_ret(stop_v2, 30.0, rv2_old)
        dt_s = t_old - t_new
        total_old_motion_s += t_old
        total_saved_s += dt_s

        if raft_done:
            v1_old_body.append(v1_old)
            v1_v2_body.append(v1_v2)
            if v1_old <= 12.0:
                pinned_old += 1
            if v1_v2 <= 12.0:
                pinned_v2 += 1
            if gate_old > 0.0 or d.get("shortened", 0) > 0:
                stop_old_s.append(stop_old)
                stop_v2_s.append(stop_v2)

        d["sim"] = {
            "raft": not raft_done,
            "lim_v2": round(lim_v2, 1),
            "eff_cm2": round(eff, 2),
            "neck_cm2": round(eff_neck, 2),
            "neck_ratio": round(neck_ratio, 2),
            "f_neck": round(f_neck, 3),
            "r1_ff": round(r1_ff, 1),
            "v1_old": round(v1_old, 1),
            "v1_v2": round(v1_v2, 1),
            "dl_f": round(dl_f, 3),
            "peak_est": round(peak_est, 1),
            "sep_v2": round(sep_v2, 1),
            "stop_v2": round(stop_v2, 1),
            "dt_s": round(dt_s, 3),
            "aw": aw_active,
            "visc": round(visc_ema, 2),
        }

    base_s = meta["duration_s"] if meta.get("duration_s", 0.0) > 0.0 else total_old_motion_s
    saved_pct = (100.0 * total_saved_s / base_s) if base_s > 0.0 else 0.0
    saved_pct_basis = "job" if meta.get("duration_s", 0.0) > 0.0 else "tilt"
    return {
        "preset": preset,
        "preset_name": PRESET_NAMES[preset],
        "pmin": round(pmin, 1),
        "lim_max": round(lim_max, 0),
        "stress_g": round(stress_g, 0),
        "v1_old_med": round(med(v1_old_body), 1),
        "v1_v2_med": round(med(v1_v2_body), 1),
        "pinned_old": pinned_old,
        "pinned_v2": pinned_v2,
        "body_n": len(v1_old_body),
        "stop_old_med": round(med(stop_old_s), 1) if stop_old_s else None,
        "stop_v2_med": round(med(stop_v2_s), 1) if stop_v2_s else None,
        "saved_min": round(total_saved_s / 60.0, 1),
        "saved_pct": round(saved_pct, 1),
        "saved_pct_basis": saved_pct_basis,
        "neck_min_cm2": round(neck_min, 2) if neck_min is not None else None,
        "active_neck_min": round(active_neck_min, 2) if active_neck_min is not None else None,
        "min_f_neck": round(min_f_neck, 2),
        "aw_layers": aw_layers,
        "guard_layers": guard_layers,
        "suction_v2_viol": suction_v2_viol,
    }


def _downsample_indices(n, max_pts):
    if n <= max_pts:
        return list(range(n))
    return sorted({int(round(i * (n - 1) / (max_pts - 1))) for i in range(max_pts)})


def build_html_report(rep, layers, out_path):
    """Generate a self-contained interactive 2D + 3D <canvas> HTML audit report."""
    sim_s = rep.get("sim")
    if sim_s is None:
        sim_s = simulate_v2(rep["meta"], layers, preset=1)
        rep["sim"] = sim_s

    idxs_2d = _downsample_indices(len(layers), 260)
    series = []
    for i in idxs_2d:
        d = layers[i]
        sm = d.get("sim", {})
        series.append({
            "l": d["layer"],
            "z": round(z_of(d), 2),
            "cm2": round(float(d.get("cm2", 0.0) or 0.0), 2),
            "pk": round(float(d.get("peak_g", 0.0) or 0.0), 0),
            "l1": round(float(d.get("lim_eff", 0.0) or 0.0), 0),
            "l2": round(float(sm.get("lim_v2", 0.0) or 0.0), 0),
            "v1": round(float(sm.get("v1_old", d.get("rel_v1") or d.get("start_ds") or 0.0) or 0.0), 1),
            "v2": round(float(sm.get("v1_v2", 0.0) or 0.0), 1),
            "sep": round(float(d.get("sep_deg", 0.0) or 0.0), 1),
            "sep2": round(float(sm.get("sep_v2", 0.0) or 0.0), 1),
            "gt": round(float(d.get("gate_deg", 0.0) or 0.0), 1),
            "st1": round(float(d.get("stop_deg", 0.0) or 0.0), 1),
            "st2": round(float(sm.get("stop_v2", 0.0) or 0.0), 1),
            "nk": round(float(sm.get("neck_cm2", 0.0) or 0.0), 2),
            "fn": round(float(sm.get("f_neck", 1.0) or 1.0), 2),
            "sq": round(float(d.get("squish_g", 0.0) or 0.0), 0),
            "ws": round(float(d.get("wait_s", 0.0) or 0.0), 1) if "wait_s" in d else None,
            "tc": round(float(d["tank_c"]), 1) if "tank_c" in d else None,
            "suc": int(d.get("suction", 0) or 0),
            "aw": 1 if sm.get("aw") else 0,
            "sh": 1 if d.get("shortened", 0) else 0,
        })

    # 3D waterfall slices (up to 72 evenly spaced layers with bins)
    rel_src = [d for d in layers if d.get("curve_bins")]
    wait_src = [d for d in layers if d.get("wait_bins")]
    rel_slices = [
        {
            "l": rel_src[i]["layer"],
            "z": round(z_of(rel_src[i]), 1),
            "pk": round(float(rel_src[i].get("peak_g", 0.0) or 0.0), 0),
            "v1": round(float(rel_src[i].get("rel_v1") or rel_src[i].get("start_ds") or 0.0), 0),
            "st": round(float(rel_src[i].get("stop_deg", 0.0) or 0.0), 1),
            "cm2": round(float(rel_src[i].get("cm2", 0.0) or 0.0), 1),
            "b": rel_src[i]["curve_bins"][:40],
        }
        for i in _downsample_indices(len(rel_src), 72)
    ]
    wait_slices = [
        {
            "l": wait_src[i]["layer"],
            "z": round(z_of(wait_src[i]), 1),
            "sq": round(float(wait_src[i].get("squish_g", 0.0) or 0.0), 0),
            "ws": round(float(wait_src[i].get("wait_s", 0.0) or 0.0), 1),
            "tt": round(float(wait_src[i]["wb_stats"]["t_tail_ms"]), 0) if (wait_src[i].get("wb_stats") and wait_src[i]["wb_stats"]["t_tail_ms"] is not None) else None,
            "cm2": round(float(wait_src[i].get("cm2", 0.0) or 0.0), 1),
            "b": wait_src[i]["wait_bins"][:35],
        }
        for i in _downsample_indices(len(wait_src), 72)
    ]

    m = rep["meta"]
    t = rep.get("temp")
    vb = rep.get("viscosity", {}).get("body")
    payload = {
        "file": m["file"],
        "target": m.get("header_info") or "-",
        "layers_n": rep["layers_n"],
        "z_max": round(rep["z_max"], 1),
        "dur_h": round(m["duration_s"] / 3600.0, 2) if m.get("duration_s") else None,
        "temp": f"{t['start']:.1f}°C → {t['end']:.1f}°C" if t else "n/a",
        "visc": f"{vb['label']} ({vb['index']:.2f}×, t_tail {vb['t_tail_ms']:.0f} ms)" if (vb and vb.get("t_tail_ms") is not None) else "n/a",
        "sim": sim_s,
        "series": series,
        "rel3d": rel_slices,
        "wait3d": wait_slices,
        "anomalies": rep.get("anomalies", []),
        "buckets": rep.get("buckets", []),
    }
    data_json = json.dumps(payload, separators=(",", ":")).replace("</", "<\\/")

    title_esc = html_lib.escape(m["file"])
    html_doc = f"""<!doctype html>
<html lang="en" data-theme="dark">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>CFW Log Audit — {title_esc}</title>
<style>
  :root[data-theme="dark"] {{
    --bg:#0d1117; --card:#151b23; --card2:#1c2430; --bd:#2a3441;
    --fg:#e6edf3; --mut:#8b949e; --grid:#232c38;
    --cyan:#38bdf8; --green:#34d399; --amber:#f59e0b; --red:#f87171;
    --purple:#a78bfa; --blue:#60a5fa; --orange:#fb923c;
  }}
  :root[data-theme="light"] {{
    --bg:#f4efe6; --card:#fbf8f3; --card2:#eee7db; --bd:#d5c9b6;
    --fg:#1f1a14; --mut:#6d6253; --grid:#e0d6c5;
    --cyan:#0284c7; --green:#059669; --amber:#b45309; --red:#dc2626;
    --purple:#6d28d9; --blue:#2563eb; --orange:#c2410c;
  }}
  * {{ box-sizing:border-box; }}
  body {{ margin:0; padding:14px 16px 24px; background:var(--bg); color:var(--fg); font:13px/1.42 system-ui,-apple-system,Segoe UI,Roboto,sans-serif; }}
  header {{ display:flex; flex-wrap:wrap; align-items:center; justify-content:space-between; gap:10px; margin-bottom:10px; }}
  h1 {{ margin:0; font-size:16px; font-weight:650; letter-spacing:-0.01em; }}
  .sub {{ color:var(--mut); font-size:11.5px; margin-top:2px; }}
  .controls {{ display:flex; gap:6px; flex-wrap:wrap; }}
  button {{ background:var(--card2); color:var(--fg); border:1px solid var(--bd); border-radius:7px; padding:5px 10px; font-size:11.5px; cursor:pointer; font-weight:550; }}
  button.active {{ background:var(--cyan); color:#07131d; border-color:var(--cyan); }}
  .kpis {{ display:grid; grid-template-columns:repeat(auto-fit,minmax(135px,1fr)); gap:8px; margin-bottom:12px; }}
  .kpi {{ background:var(--card); border:1px solid var(--bd); border-radius:9px; padding:8px 10px; }}
  .kpi .k {{ color:var(--mut); font-size:10.5px; text-transform:uppercase; letter-spacing:.04em; }}
  .kpi .v {{ font-size:14.5px; font-weight:650; margin-top:2px; }}
  .kpi .s {{ color:var(--mut); font-size:10.5px; margin-top:1px; }}
  .card {{ background:var(--card); border:1px solid var(--bd); border-radius:10px; padding:10px 12px; margin-bottom:11px; }}
  .chd {{ display:flex; justify-content:space-between; align-items:center; flex-wrap:wrap; gap:6px; margin-bottom:6px; }}
  .ct {{ font-size:12.5px; font-weight:650; }}
  .leg {{ display:flex; flex-wrap:wrap; gap:10px; font-size:11px; color:var(--mut); }}
  .leg i {{ display:inline-block; width:10px; height:3px; border-radius:2px; vertical-align:middle; margin-right:4px; }}
  canvas {{ display:block; width:100%; border-radius:6px; background:var(--bg); }}
  #c3d {{ height:310px; cursor:grab; }}
  #c3d:active {{ cursor:grabbing; }}
  .c2d {{ height:180px; cursor:crosshair; }}
  .tip {{ position:fixed; pointer-events:none; background:rgba(13,17,23,.94); color:#e6edf3; border:1px solid #38bdf8; border-radius:7px; padding:7px 9px; font-size:11px; line-height:1.45; display:none; z-index:20; max-width:290px; white-space:pre-line; }}
  :root[data-theme="light"] .tip {{ background:rgba(31,26,20,.93); color:#fbf8f3; }}
  .grid2 {{ display:grid; grid-template-columns:1.1fr 1.6fr; gap:11px; }}
  @media (max-width:900px) {{ .grid2 {{ grid-template-columns:1fr; }} }}
  table {{ width:100%; border-collapse:collapse; font-size:11px; }}
  th, td {{ padding:4px 6px; border-bottom:1px solid var(--bd); text-align:right; }}
  th:first-child, td:first-child {{ text-align:left; }}
  th {{ color:var(--mut); font-weight:600; }}
  ul.al {{ margin:4px 0 0; padding-left:16px; font-size:11.5px; }}
  ul.al li {{ margin:3px 0; }}
  .ok {{ color:var(--green); }}
  .warn {{ color:var(--amber); }}
  .bad {{ color:var(--red); }}
</style>
</head>
<body>
<header>
  <div>
    <h1>Tilt Physics v2 Audit — {title_esc}</h1>
    <div class="sub" id="hdrSub"></div>
  </div>
  <div class="controls">
    <button id="btnTheme">Light / Dark</button>
  </div>
</header>

<section class="kpis" id="kpiStrip"></section>

<section class="card">
  <div class="chd">
    <span class="ct">3D Force Waterfall — <span id="w3Title">Release F(θ, Layer)</span></span>
    <div class="controls">
      <button id="btnRel3d" class="active">Release F(θ)</button>
      <button id="btnWait3d">Wait F(t)</button>
      <button id="btnReset3d">Reset</button>
    </div>
  </div>
  <canvas id="c3d"></canvas>
  <div class="sub" style="margin-top:4px">Drag to orbit · scroll to zoom · hover slice for exact layer readout</div>
</section>

<section class="card">
  <div class="chd">
    <span class="ct">1. Peel Force, Dynamic Limit &amp; Release V1 (v1 vs Physics v2)</span>
    <div class="leg">
      <span><i style="background:var(--fg)"></i>Peak g</span>
      <span><i style="background:var(--amber);border-top:1px dashed var(--amber)"></i>lim_eff v1</span>
      <span><i style="background:var(--cyan)"></i>lim_v2</span>
      <span><i style="background:var(--orange)"></i>V1 old (°/s)</span>
      <span><i style="background:var(--green)"></i>V1 v2 (°/s)</span>
      <span><i style="background:var(--red);opacity:.4;height:8px"></i>v1 pinned ≤12°/s</span>
    </div>
  </div>
  <canvas id="c1" class="c2d"></canvas>
</section>

<section class="card">
  <div class="chd">
    <span class="ct">2. Tilt Angles &amp; TMC5130 Braking Overshoot</span>
    <div class="leg">
      <span><i style="background:var(--cyan)"></i>Sep°</span>
      <span><i style="background:var(--amber)"></i>Gate°</span>
      <span><i style="background:var(--red)"></i>Stop° v1 (actual)</span>
      <span><i style="background:var(--green)"></i>Stop° v2 (lead-comp)</span>
      <span><i style="background:var(--red);opacity:.28;height:8px"></i>Eliminated overshoot</span>
    </div>
  </div>
  <canvas id="c2" class="c2d"></canvas>
</section>

<section class="card">
  <div class="chd">
    <span class="ct">3. Geometry, Support Neck, Squish &amp; Wait</span>
    <div class="leg">
      <span><i style="background:var(--blue)"></i>Area cm²</span>
      <span><i style="background:var(--green)"></i>support_neck cm²</span>
      <span><i style="background:var(--orange)"></i>Squish g</span>
      <span><i style="background:var(--purple)"></i>Wait s</span>
    </div>
  </div>
  <canvas id="c3" class="c2d"></canvas>
</section>

<div class="grid2">
  <section class="card">
    <div class="ct" style="margin-bottom:4px">Alerts</div>
    <div id="alertsBox"></div>
  </section>
  <section class="card" style="overflow-x:auto">
    <div class="ct" style="margin-bottom:4px">Z-Bands Summary</div>
    <div id="bandsBox"></div>
  </section>
</div>

<div class="tip" id="tip"></div>
<script>
const D = {data_json};
const $ = id => document.getElementById(id);
const css = v => getComputedStyle(document.documentElement).getPropertyValue(v).trim();
const tip = $('tip');

function showTip(ev, text) {{
  tip.textContent = text;
  tip.style.display = 'block';
  const x = Math.min(window.innerWidth - tip.offsetWidth - 12, ev.clientX + 14);
  const y = Math.max(8, Math.min(window.innerHeight - tip.offsetHeight - 12, ev.clientY - 10));
  tip.style.left = x + 'px';
  tip.style.top = y + 'px';
}}
function hideTip() {{ tip.style.display = 'none'; }}

const sm = D.sim;
$('hdrSub').textContent = `${{D.target}} · ${{D.layers_n}} layers · Zmax ${{D.z_max}} mm · Preset: ${{sm.preset_name}} (${{sm.stress_g}} g/cm², pmin ${{sm.pmin}} g, cap ${{sm.lim_max}} g)`;
const kpis = [
  ['Duration / Temp', D.dur_h ? `${{D.dur_h}} h` : 'n/a', D.temp],
  ['Viscosity (tail)', D.visc, sm.active_neck_min !== null ? `Support neck min: ${{sm.active_neck_min}} cm² (f=${{sm.min_f_neck.toFixed(2)}})` : 'Support neck: no widening >1.5×'],
  ['Release V1 med', `${{sm.v1_old_med}} → ${{sm.v1_v2_med}} °/s`, sm.v1_v2_med > sm.v1_old_med ? 'Unpinned body speed' : 'Protected / unchanged'],
  ['Pinned ≤12°/s', `${{sm.pinned_old}} → ${{sm.pinned_v2}}`, `of ${{sm.body_n}} body layers · AW=${{sm.aw_layers}}`],
  ['Stop° median', sm.stop_old_med !== null ? `${{sm.stop_old_med}}° → ${{sm.stop_v2_med}}°` : 'n/a', 'TMC5130 +22° lead comp'],
  ['Est. Time Delta', `${{sm.saved_min >= 0 ? '-' : '+'}}${{Math.abs(sm.saved_min).toFixed(1)}} min`, `${{sm.saved_pct >= 0 ? '-' : '+'}}${{Math.abs(sm.saved_pct).toFixed(1)}}% of ${{sm.saved_pct_basis}}`],
];
$('kpiStrip').innerHTML = kpis.map(([k,v,s]) => `<div class="kpi"><div class="k">${{k}}</div><div class="v">${{v}}</div><div class="s">${{s}}</div></div>`).join('');

$('alertsBox').innerHTML = D.anomalies.length
  ? `<ul class="al">${{D.anomalies.map(a => `<li class="warn">${{a.replace(/</g,'&lt;')}}</li>`).join('')}}</ul>`
  : `<div class="ok" style="font-size:12px">No anomalies detected.</div>`;

$('bandsBox').innerHTML = `<table><thead><tr><th>Band</th><th>n</th><th>T°C</th><th>cm²</th><th>rv2</th><th>sq_g</th><th>tTail</th><th>wait</th><th>pk_g</th><th>suc</th></tr></thead><tbody>` +
  D.buckets.map(b => `<tr><td>${{b.name}}</td><td>${{b.n}}</td><td>${{b.t_med==null?'-':b.t_med.toFixed(1)}}</td><td>${{b.cm2.toFixed(1)}}</td><td>${{b.rv2==null?'-':b.rv2.toFixed(0)}}</td><td>${{b.sq_med.toFixed(0)}}</td><td>${{b.t_tail_ms==null?'-':b.t_tail_ms.toFixed(0)}}</td><td>${{b.wait_med==null?'-':b.wait_med.toFixed(1)}}</td><td>${{b.pk_med.toFixed(0)}}</td><td>${{b.suc2}}</td></tr>`).join('') + `</tbody></table>`;

function setupCanvas(cv) {{
  const dpr = window.devicePixelRatio || 1;
  const r = cv.getBoundingClientRect();
  cv.width = Math.max(300, Math.round(r.width * dpr));
  cv.height = Math.max(140, Math.round(r.height * dpr));
  const ctx = cv.getContext('2d');
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  return {{ ctx, w: r.width, h: r.height }};
}}

// ---- 3D Waterfall ----
let w3Mode = D.rel3d.length ? 'rel' : 'wait';
let yaw = -0.62, pitch = 0.56, zoom = 1.0, dragging = false, lx = 0, ly = 0, hitPts = [];

function sync3dButtons() {{
  $('btnRel3d').classList.toggle('active', w3Mode === 'rel');
  $('btnWait3d').classList.toggle('active', w3Mode === 'wait');
  $('w3Title').textContent = w3Mode === 'rel' ? 'Release F(θ, Layer)' : 'Wait F(t, Layer)';
}}
$('btnRel3d').onclick = () => {{ w3Mode = 'rel'; sync3dButtons(); draw3d(); }};
$('btnWait3d').onclick = () => {{ w3Mode = 'wait'; sync3dButtons(); draw3d(); }};
$('btnReset3d').onclick = () => {{ yaw = -0.62; pitch = 0.56; zoom = 1.0; draw3d(); }};
sync3dButtons();

function draw3d() {{
  const {{ ctx, w, h }} = setupCanvas($('c3d'));
  ctx.clearRect(0, 0, w, h);
  hitPts = [];
  const data = w3Mode === 'rel' ? D.rel3d : D.wait3d;
  if (!data.length) {{
    ctx.fillStyle = css('--mut');
    ctx.font = '13px system-ui';
    ctx.textAlign = 'center';
    ctx.fillText(w3Mode === 'rel' ? 'No curve_bins logged in this file — try Wait F(t) or a newer .peel.csv log.' : 'No wait_bins logged in this file — try Release F(θ) (needs wait_bins firmware).', w/2, h/2);
    return;
  }}
  const nb = w3Mode === 'rel' ? 40 : 35;
  const maxF = Math.max(500, ...data.flatMap(s => s.b.map(v => Math.max(0, v))));
  const sc = Math.min(w * 0.42, h * 0.48) * zoom;
  const cx = w * 0.5, cy = h * 0.62;
  const cyaw = Math.cos(yaw), syaw = Math.sin(yaw);
  const cp = Math.cos(pitch), sp = Math.sin(pitch);

  function proj(x, y, z) {{
    // x: bin [-1..1], y: layer [-1..1], z: force [0..1]
    const rx = x * cyaw - y * syaw;
    const ry = x * syaw + y * cyaw;
    const px = cx + rx * sc * 1.15;
    const py = cy + (ry * sp - z * cp * 1.15) * sc * 0.85;
    return [px, py, ry];
  }}

  // Base frame & grid
  ctx.strokeStyle = css('--grid');
  ctx.lineWidth = 1;
  for (let i = 0; i <= 4; i++) {{
    const t = -1 + i * 0.5;
    let a = proj(t, -1, 0), b = proj(t, 1, 0);
    ctx.beginPath(); ctx.moveTo(a[0], a[1]); ctx.lineTo(b[0], b[1]); ctx.stroke();
    a = proj(-1, t, 0); b = proj(1, t, 0);
    ctx.beginPath(); ctx.moveTo(a[0], a[1]); ctx.lineTo(b[0], b[1]); ctx.stroke();
  }}
  // Vertical force axis
  const z0 = proj(-1, -1, 0), z1 = proj(-1, -1, 1);
  ctx.strokeStyle = css('--bd');
  ctx.beginPath(); ctx.moveTo(z0[0], z0[1]); ctx.lineTo(z1[0], z1[1]); ctx.stroke();

  // Order back-to-front by camera depth
  const order = data.map((s, idx) => {{
    const yn = data.length > 1 ? -1 + 2 * idx / (data.length - 1) : 0;
    return {{ s, idx, yn, depth: proj(0, yn, 0)[2] }};
  }}).sort((a, b) => a.depth - b.depth);

  const bgFill = css('--bg');
  for (const {{ s, idx, yn }} of order) {{
    const t = data.length > 1 ? idx / (data.length - 1) : 0;
    const hue = w3Mode === 'rel' ? (198 - t * 145) : (265 - t * 185);
    const col = `hsl(${{hue.toFixed(0)}}, 82%, 58%)`;
    const pts = [];
    for (let bi = 0; bi < s.b.length; bi++) {{
      const xn = nb > 1 ? -1 + 2 * bi / (nb - 1) : 0;
      const zn = Math.max(0, s.b[bi]) / maxF;
      pts.push(proj(xn, yn, zn));
    }}
    if (pts.length < 2) continue;
    const pStart = proj(-1, yn, 0), pEnd = proj(-1 + 2 * (pts.length - 1) / (nb - 1), yn, 0);
    ctx.beginPath();
    ctx.moveTo(pStart[0], pStart[1]);
    for (const p of pts) ctx.lineTo(p[0], p[1]);
    ctx.lineTo(pEnd[0], pEnd[1]);
    ctx.closePath();
    ctx.globalAlpha = 0.72;
    ctx.fillStyle = bgFill;
    ctx.fill();
    ctx.globalAlpha = 0.92;
    ctx.strokeStyle = col;
    ctx.lineWidth = 1.45;
    ctx.beginPath();
    pts.forEach((p, i) => i ? ctx.lineTo(p[0], p[1]) : ctx.moveTo(p[0], p[1]));
    ctx.stroke();
    ctx.globalAlpha = 1;
    const mid = pts[Math.floor(pts.length * 0.35)];
    hitPts.push({{ x: mid[0], y: mid[1], s }});
  }}

  // Axis labels placed safely inside canvas margins
  ctx.fillStyle = css('--mut');
  ctx.font = '11px system-ui';
  const lbl = (txt, p, align='center') => {{ ctx.textAlign = align; ctx.fillText(txt, clampPx(p[0], 42, w - 42), clampPx(p[1], 14, h - 8)); }};
  const clampPx = (v, lo, hi) => Math.max(lo, Math.min(hi, v));
  lbl(w3Mode === 'rel' ? '0°' : '0 s', proj(-0.90, -1.10, 0), 'left');
  lbl(w3Mode === 'rel' ? '140°' : '3.5 s', proj(1, -1, 0), 'right');
  lbl(`L${{data[0].l}}`, proj(-1.12, -0.80, 0));
  lbl(`L${{data[data.length-1].l}}`, proj(1.05, 1, 0));
  lbl(`${{(maxF/1000).toFixed(1)}} kg`, z1, 'left');
}}

const c3d = $('c3d');
c3d.addEventListener('pointerdown', e => {{ dragging = true; lx = e.clientX; ly = e.clientY; c3d.setPointerCapture(e.pointerId); }});
c3d.addEventListener('pointerup', () => {{ dragging = false; }});
c3d.addEventListener('pointermove', e => {{
  if (dragging) {{
    yaw += (e.clientX - lx) * 0.008;
    pitch = Math.max(0.18, Math.min(1.25, pitch + (e.clientY - ly) * 0.008));
    lx = e.clientX; ly = e.clientY;
    draw3d();
    hideTip();
    return;
  }}
  const r = c3d.getBoundingClientRect();
  const mx = e.clientX - r.left, my = e.clientY - r.top;
  let best = null, bd = 22;
  for (const hp of hitPts) {{
    const d = Math.hypot(hp.x - mx, hp.y - my);
    if (d < bd) {{ bd = d; best = hp.s; }}
  }}
  if (best) {{
    const t = w3Mode === 'rel'
      ? `Layer ${{best.l}} (Z=${{best.z}} mm)\nPeak: ${{best.pk}} g · Area: ${{best.cm2}} cm²\nV1: ${{best.v1}} °/s · Stop: ${{best.st}}°`
      : `Layer ${{best.l}} (Z=${{best.z}} mm)\nSquish: ${{best.sq}} g · Wait: ${{best.ws}} s\nt_tail: ${{best.tt==null?'-':best.tt+' ms'}} · Area: ${{best.cm2}} cm²`;
    showTip(e, t);
  }} else hideTip();
}});
c3d.addEventListener('pointerleave', hideTip);
c3d.addEventListener('wheel', e => {{ e.preventDefault(); zoom = Math.max(0.65, Math.min(1.85, zoom * (e.deltaY > 0 ? 0.92 : 1.08))); draw3d(); }}, {{ passive: false }});

// ---- 2D Synchronized Charts ----
let hoverIdx = -1;
const S = D.series;

function drawAxes(ctx, w, h, pad, yMaxL, yFmtL, yMaxR, yFmtR) {{
  const pw = w - pad.l - pad.r, ph = h - pad.t - pad.b;
  ctx.strokeStyle = css('--grid');
  ctx.fillStyle = css('--mut');
  ctx.font = '10px system-ui';
  ctx.lineWidth = 1;
  for (let i = 0; i <= 4; i++) {{
    const y = pad.t + ph * (1 - i / 4);
    ctx.beginPath(); ctx.moveTo(pad.l, y); ctx.lineTo(w - pad.r, y); ctx.stroke();
    ctx.textAlign = 'right';
    ctx.fillText(yFmtL(yMaxL * i / 4), pad.l - 5, y + 3);
    if (yMaxR) {{
      ctx.textAlign = 'left';
      ctx.fillText(yFmtR(yMaxR * i / 4), w - pad.r + 5, y + 3);
    }}
  }}
  if (S.length > 1) {{
    ctx.textAlign = 'center';
    for (let i = 0; i <= 5; i++) {{
      const k = Math.round(i * (S.length - 1) / 5);
      const x = pad.l + pw * k / (S.length - 1);
      ctx.fillText(`L${{S[k].l}}`, x, h - 6);
    }}
  }}
  if (hoverIdx >= 0 && S.length > 1) {{
    const hx = pad.l + pw * hoverIdx / (S.length - 1);
    ctx.strokeStyle = css('--cyan');
    ctx.globalAlpha = 0.6;
    ctx.beginPath(); ctx.moveTo(hx, pad.t); ctx.lineTo(hx, h - pad.b); ctx.stroke();
    ctx.globalAlpha = 1;
  }}
}}

function line(ctx, pad, pw, ph, key, yMax, color, width=1.6, dash=[]) {{
  ctx.strokeStyle = color;
  ctx.lineWidth = width;
  ctx.setLineDash(dash);
  ctx.beginPath();
  let started = false;
  for (let i = 0; i < S.length; i++) {{
    const v = S[i][key];
    if (v === null || v === undefined) continue;
    const x = pad.l + pw * (S.length > 1 ? i / (S.length - 1) : 0);
    const y = pad.t + ph * (1 - Math.max(0, Math.min(yMax, v)) / yMax);
    if (!started) {{ ctx.moveTo(x, y); started = true; }} else ctx.lineTo(x, y);
  }}
  ctx.stroke();
  ctx.setLineDash([]);
}}

function draw2d() {{
  const pad = {{ l: 48, r: 44, t: 10, b: 20 }};
  // Chart 1: Peel Force + Limits + V1
  {{
    const {{ ctx, w, h }} = setupCanvas($('c1'));
    const pw = w - pad.l - pad.r, ph = h - pad.t - pad.b;
    const maxF = Math.max(1500, ...S.map(d => Math.max(d.pk, d.l1, d.l2))) * 1.08;
    const maxV = Math.max(100, ...S.map(d => Math.max(d.v1, d.v2))) * 1.1;
    // Pinned highlight bands
    ctx.fillStyle = css('--red');
    ctx.globalAlpha = 0.12;
    const bw = pw / Math.max(1, S.length);
    S.forEach((d, i) => {{ if (d.v1 <= 12) ctx.fillRect(pad.l + pw * i / Math.max(1, S.length - 1) - bw/2, pad.t, bw + 0.5, ph); }});
    ctx.globalAlpha = 1;
    drawAxes(ctx, w, h, pad, maxF, v => `${{(v/1000).toFixed(1)}}k`, maxV, v => `${{v.toFixed(0)}}°/s`);
    line(ctx, pad, pw, ph, 'pk', maxF, css('--fg'), 1.3);
    line(ctx, pad, pw, ph, 'l1', maxF, css('--amber'), 1.3, [4,3]);
    line(ctx, pad, pw, ph, 'l2', maxF, css('--cyan'), 1.7);
    line(ctx, pad, pw, ph, 'v1', maxV, css('--orange'), 1.4);
    line(ctx, pad, pw, ph, 'v2', maxV, css('--green'), 1.7);
  }}
  // Chart 2: Angles & Overshoot
  {{
    const {{ ctx, w, h }} = setupCanvas($('c2'));
    const pw = w - pad.l - pad.r, ph = h - pad.t - pad.b;
    const maxA = 145;
    drawAxes(ctx, w, h, pad, maxA, v => `${{v.toFixed(0)}}°`, null, null);
    // Shaded overshoot band (stop1 - stop2)
    ctx.fillStyle = css('--red');
    ctx.globalAlpha = 0.17;
    ctx.beginPath();
    S.forEach((d, i) => {{
      const x = pad.l + pw * (S.length > 1 ? i / (S.length - 1) : 0);
      const y = pad.t + ph * (1 - Math.min(maxA, Math.max(d.st1, d.st2)) / maxA);
      i ? ctx.lineTo(x, y) : ctx.moveTo(x, y);
    }});
    for (let i = S.length - 1; i >= 0; i--) {{
      const d = S[i];
      const x = pad.l + pw * (S.length > 1 ? i / (S.length - 1) : 0);
      const y = pad.t + ph * (1 - Math.min(maxA, Math.min(d.st1, d.st2)) / maxA);
      ctx.lineTo(x, y);
    }}
    ctx.closePath();
    ctx.fill();
    ctx.globalAlpha = 1;
    line(ctx, pad, pw, ph, 'sep', maxA, css('--cyan'), 1.4);
    line(ctx, pad, pw, ph, 'gt', maxA, css('--amber'), 1.2, [4,3]);
    line(ctx, pad, pw, ph, 'st1', maxA, css('--red'), 1.6);
    line(ctx, pad, pw, ph, 'st2', maxA, css('--green'), 1.7);
  }}
  // Chart 3: Area, Neck, Squish, Wait
  {{
    const {{ ctx, w, h }} = setupCanvas($('c3'));
    const pw = w - pad.l - pad.r, ph = h - pad.t - pad.b;
    const maxA = Math.max(5, ...S.map(d => Math.max(d.cm2, d.nk))) * 1.15;
    const maxSq = Math.max(1000, ...S.map(d => d.sq)) * 1.1;
    const maxW = Math.max(5, ...S.map(d => d.ws || 0)) * 1.15;
    drawAxes(ctx, w, h, pad, maxA, v => `${{v.toFixed(0)}}cm²`, maxSq, v => `${{(v/1000).toFixed(1)}}kg`);
    line(ctx, pad, pw, ph, 'cm2', maxA, css('--blue'), 1.6);
    line(ctx, pad, pw, ph, 'nk', maxA, css('--green'), 1.4, [4,3]);
    line(ctx, pad, pw, ph, 'sq', maxSq, css('--orange'), 1.3);
    if (S.some(d => d.ws !== null)) line(ctx, pad, pw, ph, 'ws', maxW, css('--purple'), 1.3);
  }}
}}

['c1','c2','c3'].forEach(id => {{
  const cv = $(id);
  cv.addEventListener('pointermove', e => {{
    const r = cv.getBoundingClientRect();
    const padL = 48, padR = 44;
    const f = Math.max(0, Math.min(1, (e.clientX - r.left - padL) / Math.max(1, r.width - padL - padR)));
    hoverIdx = Math.round(f * (S.length - 1));
    const d = S[hoverIdx];
    if (d) {{
      showTip(e,
        `L${{d.l}} · Z=${{d.z}} mm · T=${{d.tc==null?'-':d.tc+'°C'}}${{d.suc===2?' · SUCTION':''}}${{d.aw?' · AW':''}}\n` +
        `Peak: ${{d.pk}} g | lim: ${{d.l1}} → ${{d.l2}} g\n` +
        `V1: ${{d.v1}} → ${{d.v2}} °/s | Area: ${{d.cm2}} cm² (neck ${{d.nk}}, f=${{d.fn}})\n` +
        `Sep: ${{d.sep}}° (v2 ${{d.sep2}}°) | Gate: ${{d.gt}}° | Stop: ${{d.st1}}° → ${{d.st2}}°\n` +
        `Squish: ${{d.sq}} g | Wait: ${{d.ws==null?'-':d.ws+' s'}}`
      );
    }}
    draw2d();
  }});
  cv.addEventListener('pointerleave', () => {{ hoverIdx = -1; hideTip(); draw2d(); }});
}});

$('btnTheme').onclick = () => {{
  const r = document.documentElement;
  r.setAttribute('data-theme', r.getAttribute('data-theme') === 'dark' ? 'light' : 'dark');
  draw3d(); draw2d();
}};
window.addEventListener('resize', () => {{ draw3d(); draw2d(); }});
draw3d();
draw2d();
</script>
</body>
</html>
"""
    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    with open(out_path, "w", encoding="utf-8") as f:
        f.write(html_doc)
    return out_path


def fmt_opt(v, fmt="{:.1f}", dash="-"):
    return dash if v is None else fmt.format(v)


def print_report(rep):
    m = rep["meta"]
    if rep.get("empty"):
        print(f"=== {m['file']}: empty or no layer rows ===")
        return
    dur_h = m["duration_s"] / 3600.0
    dur_txt = f"{dur_h:.2f}h" if m["duration_s"] > 0 else "n/a"
    step_txt = f"{m['step_um']:.0f}um" if m["step_um"] > 0 else ("~50um est" if not m["has_z"] else "n/a")
    print(f"=== LOG AUDIT: {m['file']} ({m['format']}, {m['rows']} rows) ===")
    if m["header_info"]:
        print(f"Target : {m['header_info']}")
    print(
        f"Job    : L{rep['layer_min']}..{rep['layer_max']} ({rep['layers_n']} layers, Zmax={rep['z_max']:.1f}mm, "
        f"step={step_txt}, dur={dur_txt})"
    )
    if rep["temp"]:
        t = rep["temp"]
        h_pct = (100.0 * m["heat_on_rows"] / m["heat_total_rows"]) if m["heat_total_rows"] else 0.0
        print(
            f"Thermal: {t['start']:.1f}C -> {t['end']:.1f}C (min {t['min']:.1f}C, med {t['med']:.1f}C, max {t['max']:.1f}C) | "
            f"heater ON {h_pct:.1f}% ({m['heat_on_rows']} rows)"
        )
    p = rep["peel"]
    w = rep["wait"]
    sq = rep["squish"]
    w_txt = f"med={w['med']:.1f}s p90={w['p90']:.1f}s max={w['max']:.1f}s {w['ends']}" if w["med"] is not None else "n/a"
    print(f"Wait   : {w_txt}")
    print(
        f"Peel   : peak med={p['peak_med']:.0f}g p95={p['peak_p95']:.0f}g max={p['peak_max']:.0f}g | "
        f"Sep={p['sep_med']:.1f}deg | short={p['shortened_pct']:.0f}% (saved {p['saved_med']:.0f}deg)"
    )
    if p["reasons"]:
        r_str = ", ".join(f"{k}:{v}" for k, v in p["reasons"].items())
        print(f"Reasons: {r_str}")
    print(f"Squish : med={sq['med']:.0f}g p90={sq['p90']:.0f}g max={sq['max']:.0f}g")

    v = rep["viscosity"]
    if v:
        print("Viscosity (100ms wait_bins):")
        if "early_lowz" in v:
            e = v["early_lowz"]
            print(
                f"  Early (L<=50, n={e['n']}): t_tail={fmt_opt(e['t_tail_ms'],'{:.0f}ms')} | t½={e['thalf_ms']:.0f}ms | "
                f"hold/pk(+0.5s)={fmt_opt(e['r500'],'{:.2f}')} | squish_p90={e['sq_p90']:.0f}g"
            )
        if "body" in v:
            b = v["body"]
            print(
                f"  Clean Body (Z>=5mm, no suction, n={b['n']}): index={b['index']:.2f}x [{b['label']}] | "
                f"t_tail={fmt_opt(b['t_tail_ms'],'{:.0f}ms')} | hold/pk={fmt_opt(b['r500'],'{:.2f}')} | hold/isl={fmt_opt(b['hold_isl'],'{:.0f}g/cm2')} | wait={fmt_opt(b['wait_s'], '{:.1f}s')}"
            )
        if "trend" in v:
            tr = v["trend"]
            tt = f" (T: {tr['t_early']:.1f}C -> {tr['t_late']:.1f}C)" if tr["t_early"] is not None and tr["t_late"] is not None else ""
            direction = "thickening" if tr["delta"] > 0.08 else ("thinning" if tr["delta"] < -0.08 else "steady")
            print(f"  Trend  : {tr['early_idx']:.2f}x -> {tr['late_idx']:.2f}x ({tr['delta']:+.2f}, {direction}){tt}")

    print("Alerts :")
    if rep["anomalies"]:
        for a in rep["anomalies"]:
            print(f"  [!] {a}")
    else:
        print("  [OK] No anomalies detected.")

    print("Z-Bands:")
    print(
        f"  {'Band':13s} {'n':>4s} {'T(C)':>5s} {'cm2':>5s} {'isl':>5s} {'chrd':>4s} "
        f"{'rv2':>3s} {'sq_g':>5s} {'hld/i':>5s} {'tTail':>5s} {'r500':>4s} {'wait':>5s} {'wMax':>4s} {'pk_g':>5s} {'suc':>3s} {'vSlw':>4s}"
    )
    for b in rep["buckets"]:
        print(
            f"  {b['name']:13s} {b['n']:4d} {fmt_opt(b['t_med'],'{:5.1f}'):>5s} {b['cm2']:5.1f} {b['isl']:5.1f} {b['chord']:4.1f} "
            f"{fmt_opt(b['rv2'],'{:3.0f}'):>3s} {b['sq_med']:5.0f} {fmt_opt(b['hold_isl'],'{:5.0f}'):>5s} "
            f"{fmt_opt(b['t_tail_ms'],'{:5.0f}'):>5s} {fmt_opt(b['r500'],'{:4.2f}'):>4s} {fmt_opt(b['wait_med'],'{:5.1f}'):>5s} "
            f"{b['wmax']:4d} {b['pk_med']:5.0f} {b['suc2']:3d} {b['visc_slow']:4d}"
        )

    sim = rep.get("sim")
    if sim:
        st_txt = f"{sim['stop_old_med']:.1f}° -> {sim['stop_v2_med']:.1f}°" if sim["stop_old_med"] is not None else "n/a"
        nk_txt = f"{sim['active_neck_min']:.2f}cm2(f={sim['min_f_neck']:.2f})" if sim["active_neck_min"] is not None else "-"
        print(f"Simulation (Full Auto v1 -> Physics v2, {sim['preset_name']} {sim['stress_g']:.0f}g/cm2, pmin={sim['pmin']:.0f}g, cap={sim['lim_max']:.0f}g):")
        print(
            f"  V1 med={sim['v1_old_med']:.1f} -> {sim['v1_v2_med']:.1f} deg/s | "
            f"pinned<=12={sim['pinned_old']} -> {sim['pinned_v2']}/{sim['body_n']} (AW={sim['aw_layers']}) | "
            f"stop={st_txt}"
        )
        print(
            f"  neck_min={nk_txt} | vfast_guard={sim['guard_layers']} | "
            f"time_delta={-sim['saved_min']:+.1f} min ({-sim['saved_pct']:+.1f}% of {sim['saved_pct_basis']}) | "
            f"suction_viol={sim['suction_v2_viol']}"
        )


def print_layers_slice(layers, spec):
    a, b = (int(x) for x in spec.split(":"))
    print(f"Layers {a}..{b}:")
    print("  lay   z_mm  T_C   cm2   isl chrd rv2  sq_g  t½ms r500  wait  wEnd  pk_g  sep aflg suc reason")
    for d in layers:
        if a <= d["layer"] <= b:
            wb = d.get("wb_stats")
            print(
                f"  {d['layer']:4d} {z_of(d):5.1f} {fmt_opt(d.get('tank_c'),'{:4.1f}'):>4s} "
                f"{d.get('cm2',0):5.1f} {d.get('max_isl_cm2',0):5.1f} {d.get('chord_mm',0):4.1f} "
                f"{fmt_opt(d.get('ret_v2'),'{:3.0f}'):>3s} {d.get('squish_g',0):5.0f} "
                f"{fmt_opt(wb['thalf_ms'] if wb else None,'{:5.0f}'):>5s} {fmt_opt(wb['r500'] if wb else None,'{:4.2f}'):>4s} "
                f"{fmt_opt(d.get('wait_s'),'{:5.1f}'):>5s} {d.get('wait_end','-'):>5s} "
                f"{d.get('peak_g',0):5.0f} {d.get('sep_deg',0):4.0f} {int(d.get('auto_flags',0)):4d} "
                f"{int(d.get('suction',0)):3d} {d.get('tilt_reason','-')}"
            )
            if "s2_cmd_ds" in d:
                print("       " + " ".join(f"{key}={d.get(key, '-')}" for key in (
                    "rel_v2", "s2_cmd_ds", "s2_deg", "snap_fired", "snap_cmd_ds",
                    "snap_deg", "brake_deg", "repull_g", "pull_guard")))


def main():
    ap = argparse.ArgumentParser(description="Automatic print log analyzer for Saturn 4 Ultra / Mars 5 Ultra CFW.")
    ap.add_argument("files", nargs="+", help="One or more CSV / CSV.GZ print logs")
    ap.add_argument("--json", action="store_true", help="Output structured JSON")
    ap.add_argument("--layers", help="Inspect exact layer slice START:END (e.g. 1:40)")
    ap.add_argument("--sim", action="store_true", help="Simulate Full Auto v1 -> Physics v2")
    ap.add_argument("--preset", type=int, choices=(0, 1, 2), default=1, help="Physics v2 preset: 0=Delicate, 1=Balanced, 2=Tough")
    ap.add_argument("--html", help="Write self-contained 2D/3D HTML audit report (file path or directory)")
    args = ap.parse_args()

    reports = []
    for path in args.files:
        meta, layers = load_log(path)
        rep = analyze_session(meta, layers)
        if (args.sim or args.html) and not rep.get("empty"):
            rep["sim"] = simulate_v2(meta, layers, preset=args.preset)
        reports.append((rep, layers))

    if args.html:
        is_dir = os.path.isdir(args.html) or args.html.endswith(os.sep)
        for idx, (rep, layers) in enumerate(reports):
            if rep.get("empty"):
                continue
            stem = os.path.basename(rep["meta"]["file"])
            for ext in (".peel.csv.gz", ".peel.csv", ".csv.gz", ".csv"):
                if stem.endswith(ext):
                    stem = stem[: -len(ext)]
                    break
            if is_dir:
                out_p = os.path.join(args.html, f"{stem}_audit.html")
            elif len(reports) == 1:
                out_p = args.html
            else:
                root, ext = os.path.splitext(args.html)
                out_p = f"{root}_{stem}{ext or '.html'}"
            build_html_report(rep, layers, out_p)
            print(f"[HTML] wrote {out_p}")

    if args.json:
        print(json.dumps([r for r, _ in reports], indent=2))
        return

    for i, (rep, layers) in enumerate(reports):
        if i > 0:
            print()
        print_report(rep)
        if args.layers:
            print()
            print_layers_slice(layers, args.layers)

    if len(reports) > 1:
        print("\n=== COMPARISON ===")
        if args.sim:
            print(f"  {'File':30s} {'Lay':>5s} {'Temp':>11s} {'V1 v1->v2':>11s} {'Pin':>9s} {'Stop':>11s} {'Neck':>10s} {'dTime':>8s} {'Al':>2s}")
            for rep, _ in reports:
                if rep.get("empty"):
                    continue
                t = rep["temp"]
                t_s = f"{t['start']:.1f}->{t['end']:.1f}C" if t else "-"
                sm = rep.get("sim") or {}
                v1_s = f"{sm.get('v1_old_med',0):.0f}->{sm.get('v1_v2_med',0):.0f}"
                pin_s = f"{sm.get('pinned_old',0)}->{sm.get('pinned_v2',0)}"
                st_s = f"{sm['stop_old_med']:.0f}->{sm['stop_v2_med']:.0f}" if sm.get("stop_old_med") is not None else "-"
                nk_s = f"{sm['active_neck_min']:.1f}({sm['min_f_neck']:.2f})" if sm.get("active_neck_min") is not None else "-"
                dt_s = f"{-sm.get('saved_min',0):+.1f}m"
                print(
                    f"  {rep['meta']['file'][:30]:30s} {rep['layers_n']:5d} {t_s:>11s} {v1_s:>11s} "
                    f"{pin_s:>9s} {st_s:>11s} {nk_s:>10s} {dt_s:>8s} {len(rep['anomalies']):2d}"
                )
        else:
            print(f"  {'File':34s} {'Lay':>5s} {'Temp':>11s} {'SqP90':>6s} {'Wait':>5s} {'tTail':>5s} {'r500':>4s} {'Visc':>11s} {'Alerts':>6s}")
            for rep, _ in reports:
                if rep.get("empty"):
                    continue
                t = rep["temp"]
                t_s = f"{t['start']:.1f}->{t['end']:.1f}C" if t else "-"
                vb = rep["viscosity"].get("body")
                ve = rep["viscosity"].get("early_lowz")
                tt = vb["t_tail_ms"] if vb else (ve["t_tail_ms"] if ve else None)
                r5 = vb["r500"] if vb else (ve["r500"] if ve else None)
                vs = f"{vb['index']:.2f}x {vb['label'][:5]}" if vb else "-"
                print(
                    f"  {rep['meta']['file'][:34]:34s} {rep['layers_n']:5d} {t_s:>11s} {rep['squish']['p90']:5.0f}g "
                    f"{fmt_opt(rep['wait']['med'],'{:4.1f}s'):>5s} {fmt_opt(tt,'{:5.0f}'):>5s} {fmt_opt(r5,'{:4.2f}'):>4s} "
                    f"{vs:>11s} {len(rep['anomalies']):6d}"
                )


if __name__ == "__main__":
    main()
