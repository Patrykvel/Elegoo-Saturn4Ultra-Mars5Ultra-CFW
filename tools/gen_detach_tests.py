#!/usr/bin/env python3
"""Generate deterministic, FEP-safe Elegoo .goo V3.0 test prints for Detachment Guard calibration.

Generates two ready-to-print .goo files (native LCD resolution, 50 um layers, Resin Profile compatible):
  1. cfw_detach_test_single.goo (150 layers, 7.5 mm, ~12-15 min):
       Single Ø26 mm (5.31 cm^2) cylinder: solid L1..60, 0.50 mm blank gap L61..70, detached L71..150.
  2. cfw_detach_test_multi5.goo (250 layers, 12.5 mm, ~22 min):
       5 cylinders across front/rear zones failing sequentially at L61 (36% lost), L111 (58% lost),
       L161 (76% lost), L206 (85% lost), and L226 (100% lost) to test partial & total detachment.

Usage:
  python3 tools/gen_detach_tests.py [--target s4u12k|s4u16k|m5u] [--out-dir out/detach_tests]
"""

import argparse
import datetime
import math
import os
import struct

TARGETS = {
    "s4u12k": ("Elegoo Saturn 4 Ultra", 11520, 5120, 218.88, 122.88, 220.0),
    "s4u16k": ("Elegoo Saturn 4 Ultra 16K", 15120, 6230, 211.68, 118.37, 220.0),
    "m5u":    ("Elegoo Mars 5 Ultra", 8520, 4320, 153.36, 77.76, 165.0),
}

HDR_SZ = 0x2FB95


def goo_emit_run(out: bytearray, is_white: bool, length: int) -> None:
    tag = 0xC0 if is_white else 0x00
    while length > 0:
        n = min(length, 0x0FFFFFFF)
        if n <= 15:
            out.append(tag | n)
        elif n <= 4095:
            out.append(tag | 0x10 | (n & 0x0F))
            out.append((n >> 4) & 0xFF)
        elif n <= 1048575:
            out.append(tag | 0x20 | (n & 0x0F))
            out.append((n >> 12) & 0xFF)
            out.append((n >> 4) & 0xFF)
        else:
            out.append(tag | 0x30 | (n & 0x0F))
            out.append((n >> 20) & 0xFF)
            out.append((n >> 12) & 0xFF)
            out.append((n >> 4) & 0xFF)
        length -= n


def encode_shapes_rle(lcd_w: int, lcd_h: int, mm_w: float, mm_h: float, shapes: list) -> tuple:
    """Fast O(H) scanline chord RLE encoder for circles (cx, cy, r) or clipped circles (cx, cy, r, xmin, xmax).
    Returns (rle_bytes, checksum_byte, lit_pixels).
    """
    px_x = mm_w / lcd_w
    px_y = mm_h / lcd_h
    rle = bytearray()
    cur_col = 0
    cur_run = 0
    lit_px = 0

    def emit(col: int, n: int) -> None:
        nonlocal cur_col, cur_run
        if n <= 0:
            return
        if col == cur_col:
            cur_run += n
            return
        if cur_run > 0:
            goo_emit_run(rle, cur_col == 1, cur_run)
        cur_col = col
        cur_run = n

    if not shapes:
        emit(0, lcd_w * lcd_h)
        goo_emit_run(rle, False, cur_run)
        chk = (~(sum(rle) & 0xFF)) & 0xFF
        return bytes(rle), chk, 0

    c_info = []
    for sh in shapes:
        cx, cy, rad = sh[0], sh[1], sh[2]
        xclip_lo = sh[3] if len(sh) >= 5 else -1e9
        xclip_hi = sh[4] if len(sh) >= 5 else 1e9
        y0 = max(0, int(math.floor((cy - rad - 0.1) / px_y)))
        y1 = min(lcd_h - 1, int(math.ceil((cy + rad + 0.1) / px_y)))
        c_info.append((cx, cy, rad * rad, y0, y1, xclip_lo, xclip_hi))

    y_min = min(c[3] for c in c_info)
    y_max = max(c[4] for c in c_info)
    if y_min > 0:
        emit(0, y_min * lcd_w)

    for y in range(y_min, y_max + 1):
        ym = (y + 0.5) * px_y
        spans = []
        for cx, cy, r2, y0, y1, xlo, xhi in c_info:
            if y < y0 or y > y1:
                continue
            dy = ym - cy
            rem2 = r2 - dy * dy
            if rem2 <= 0.0:
                continue
            dx = math.sqrt(rem2)
            lo_mm = max(cx - dx, xlo)
            hi_mm = min(cx + dx, xhi)
            if hi_mm <= lo_mm:
                continue
            x0 = max(0, int(math.ceil(lo_mm / px_x - 0.5)))
            x1 = min(lcd_w - 1, int(math.floor(hi_mm / px_x - 0.5)))
            if x1 >= x0:
                spans.append((x0, x1))
        if not spans:
            emit(0, lcd_w)
            continue
        if len(spans) > 1:
            spans.sort()
            merged = [spans[0]]
            for a, b in spans[1:]:
                la, lb = merged[-1]
                if a <= lb + 1:
                    merged[-1] = (la, max(lb, b))
                else:
                    merged.append((a, b))
            spans = merged
        pos = 0
        for a, b in spans:
            if a > pos:
                emit(0, a - pos)
            w = b - a + 1
            emit(1, w)
            lit_px += w
            pos = b + 1
        if pos < lcd_w:
            emit(0, lcd_w - pos)

    if y_max < lcd_h - 1:
        emit(0, (lcd_h - 1 - y_max) * lcd_w)
    if cur_run > 0:
        goo_emit_run(rle, cur_col == 1, cur_run)
    chk = (~(sum(rle) & 0xFF)) & 0xFF
    return bytes(rle), chk, lit_px


def make_rgb565_thumb(w: int, h: int, mm_w: float, mm_h: float, circles: list, colors: list) -> bytes:
    """Render a crisp top-down build-plate preview directly into RGB565 big-endian bytes."""
    bg = ((11 & 0xF8) << 8) | ((14 & 0xFC) << 3) | (20 >> 3)
    border = ((56 & 0xF8) << 8) | ((68 & 0xFC) << 3) | (92 >> 3)
    # Fit build plate proportionally inside w x h with 8% margin
    scale = min((w * 0.88) / mm_w, (h * 0.88) / mm_h)
    ox = (w - mm_w * scale) * 0.5
    oy = (h - mm_h * scale) * 0.5
    px0, px1 = int(ox), int(ox + mm_w * scale)
    py0, py1 = int(oy), int(oy + mm_h * scale)

    rgb565_cols = [(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)) for (r, g, b) in colors]
    out = bytearray(w * h * 2)
    idx = 0
    for y in range(h):
        ym = (y - oy) / scale
        on_plate_y = py0 <= y <= py1
        for x in range(w):
            v = bg
            if on_plate_y and px0 <= x <= px1:
                if x in (px0, px1) or y in (py0, py1):
                    v = border
                else:
                    xm = (x - ox) / scale
                    for ci, (cx, cy, rad) in enumerate(circles):
                        dx = xm - cx
                        dy = ym - cy
                        if dx * dx + dy * dy <= rad * rad:
                            v = rgb565_cols[ci % len(rgb565_cols)]
                            break
            out[idx] = (v >> 8) & 0xFF
            out[idx + 1] = v & 0xFF
            idx += 2
    return bytes(out)


def write_str(buf: bytearray, off: int, max_len: int, s: str) -> None:
    raw = s.encode("ascii", "ignore")[: max_len - 1]
    buf[off : off + len(raw)] = raw


def build_goo(
    out_path: str,
    target_key: str,
    title: str,
    subtitle: str,
    total_layers: int,
    objects: list,
    lh_mm: float = 0.05,
    bot_n: int = 4,
    trans_n: int = 6,
    bot_expo: float = 25.0,
    norm_expo: float = 2.0,
    wait_s: float = 2.0,
    bot_wait_s: float = 4.0,
    uv_pct: int = 100,
) -> dict:
    """Build and verify a .goo V3.0 file.
    objects: list of dicts {name, cx, cy, r, gap_start (1-based), gap_end (1-based), color=(r,g,b)}
    """
    machine, lcd_w, lcd_h, mm_w, mm_h, z_max = TARGETS[target_key]
    pwm = round(uv_pct * 255 / 100)

    all_circles = [(o["cx"], o["cy"], o["r"]) for o in objects]
    all_colors = [o["color"] for o in objects]

    hdr = bytearray(HDR_SZ)
    write_str(hdr, 0, 5, "V3.0")
    hdr[4:12] = bytes([0x07, 0x00, 0x00, 0x00, 0x44, 0x4C, 0x50, 0x00])
    write_str(hdr, 0x0C, 32, title)
    write_str(hdr, 0x2C, 24, subtitle)
    write_str(hdr, 0x44, 24, datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%S.000"))
    write_str(hdr, 0x5C, 32, machine)
    write_str(hdr, 0x7C, 32, machine)
    write_str(hdr, 0x9C, 32, title)
    struct.pack_into(">HHH", hdr, 0xBC, 0, 0, 0)
    hdr[0xC2 : 0xC2 + 116 * 116 * 2] = make_rgb565_thumb(116, 116, mm_w, mm_h, all_circles, all_colors)
    hdr[0x69E2] = 0x0D
    hdr[0x69E3] = 0x0A
    hdr[0x69E4 : 0x69E4 + 290 * 290 * 2] = make_rgb565_thumb(290, 290, mm_w, mm_h, all_circles, all_colors)
    hdr[0x2FAEC] = 0x0D
    hdr[0x2FAED] = 0x0A
    struct.pack_into(">IHH", hdr, 0x2FAEE, total_layers, lcd_w, lcd_h)
    hdr[0x2FAF6] = 0
    hdr[0x2FAF7] = 1
    struct.pack_into(">fffff", hdr, 0x2FAF8, mm_w, mm_h, z_max, lh_mm, norm_expo)
    hdr[0x2FB0C] = 1
    struct.pack_into(">f", hdr, 0x2FB19, bot_wait_s)
    struct.pack_into(">ffI", hdr, 0x2FB25, wait_s, bot_expo, bot_n)
    struct.pack_into(">HH", hdr, 0x2FB71, pwm, pwm)
    est_s = round(bot_n * (bot_expo + bot_wait_s + 3.5) + max(0, total_layers - bot_n) * (norm_expo + wait_s + 3.5))
    struct.pack_into(">I", hdr, 0x2FB76, est_s)
    write_str(hdr, 0x2FB86, 8, "USD")
    struct.pack_into(">I", hdr, 0x2FB8E, HDR_SZ)
    hdr[0x2FB92] = 1
    struct.pack_into(">H", hdr, 0x2FB93, trans_n)

    # Cache encoded RLE per active-object bitmask so generation takes <0.5 s!
    rle_cache = {}
    px_area_cm2 = (mm_w / lcd_w) * (mm_h / lcd_h) / 100.0
    layer_areas = []

    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    with open(out_path, "wb") as f:
        f.write(hdr)
        for l0 in range(total_layers):
            l1 = l0 + 1
            key = []
            active = []
            for i, o in enumerate(objects):
                sup = o.get("supports")
                if sup:
                    # Realistic support tear-off object:
                    #   1..raft_end          : full base raft (cx, cy, r)
                    #   raft_end+1..tip_s-1  : thin support shafts
                    #   tip_s..model_s-1     : fragile neck/tips
                    #   model_s..pre_end     : optional small starter coin (pre_r) before wide flange
                    #   pre_end+1..total     : full wide cross-section (cx, cy, r) — ZERO blank gap!
                    if l1 <= sup["raft_end"]:
                        key.append((i, "raft"))
                        active.append((o["cx"], o["cy"], o["r"]))
                    elif l1 < sup["tip_start"]:
                        key.append((i, "shaft"))
                        for sx, sy in sup["pins"]:
                            active.append((sx, sy, sup["r_shaft"]))
                    elif l1 < sup["model_start"]:
                        key.append((i, "tip"))
                        for sx, sy in sup["pins"]:
                            active.append((sx, sy, sup["r_tip"]))
                    elif sup.get("pre_end") and l1 <= sup["pre_end"]:
                        key.append((i, "pre"))
                        active.append((o["cx"], o["cy"], sup["pre_r"]))
                    else:
                        key.append((i, "full"))
                        active.append((o["cx"], o["cy"], o["r"]))
                elif o["gap_start"] <= l1 <= o["gap_end"]:
                    if o.get("hinge_x"):
                        hx0, hx1 = o["hinge_x"]
                        key.append((i, "h"))
                        active.append((o["cx"], o["cy"], o["r"], hx0, hx1))
                else:
                    key.append((i, "f"))
                    active.append((o["cx"], o["cy"], o["r"]))
            tkey = tuple(key)
            if tkey not in rle_cache:
                rle_cache[tkey] = encode_shapes_rle(lcd_w, lcd_h, mm_w, mm_h, active)
            rle_bytes, chk, lit_px = rle_cache[tkey]
            layer_areas.append(lit_px * px_area_cm2)

            data_size = 1 + len(rle_bytes) + 1
            rec = bytearray(70 + data_size + 2)
            struct.pack_into(">f", rec, 6, l1 * lh_mm)
            if l0 < bot_n:
                lexpo = bot_expo
            elif trans_n > 0 and l0 < bot_n + trans_n:
                lexpo = bot_expo - (bot_expo - norm_expo) * ((l0 - bot_n + 1) / (trans_n + 1))
            else:
                lexpo = norm_expo
            struct.pack_into(">f", rec, 10, lexpo)
            struct.pack_into(">f", rec, 26, wait_s)
            struct.pack_into(">H", rec, 62, pwm)
            rec[64] = 0x0D
            rec[65] = 0x0A
            struct.pack_into(">I", rec, 66, data_size)
            rec[70] = 0x55
            rec[71 : 71 + len(rle_bytes)] = rle_bytes
            rec[71 + len(rle_bytes)] = chk
            rec[72 + len(rle_bytes)] = 0x0D
            rec[73 + len(rle_bytes)] = 0x0A
            f.write(rec)
        f.write(bytes([0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00, 0x44, 0x4C, 0x50, 0x00]))

    return {
        "path": out_path,
        "size": os.path.getsize(out_path),
        "layers": total_layers,
        "unique_masks": len(rle_cache),
        "est_min": est_s / 60.0,
        "max_cm2": max(layer_areas),
        "min_cm2": min(layer_areas),
    }


def main() -> None:
    ap = argparse.ArgumentParser(description="Generate deterministic Detachment Guard test .goo files")
    ap.add_argument("--target", choices=sorted(TARGETS.keys()), default="s4u12k")
    ap.add_argument("--lh-um", type=int, default=35, help="Layer height in micrometers (default: 35)")
    ap.add_argument("--out-dir", default="out/detach_tests")
    args = ap.parse_args()

    lh_mm = args.lh_um / 1000.0
    gap_n = max(10, int(round(0.52 / lh_mm)))  # >= 0.50 mm air gap so UV cure-through never bridges
    _, _, _, mm_w, mm_h, _ = TARGETS[args.target]
    cx, cy = mm_w * 0.5, mm_h * 0.5

    # Test 1: Single centered Ø26 mm (5.31 cm^2) cylinder
    # At 35 um: solid L1..70 (2.45 mm), blank gap L71..85 (0.525 mm), detached L86..170 (5.95 mm)
    s_g0 = max(61, int(round(2.45 / lh_mm)) + 1)
    s_g1 = s_g0 + gap_n - 1
    s_tot = s_g1 + 85
    single_objs = [
        {"name": "Single Ø26", "cx": cx, "cy": cy, "r": 13.0, "gap_start": s_g0, "gap_end": s_g1, "color": (251, 191, 36)},
    ]
    r1 = build_goo(
        os.path.join(args.out_dir, f"cfw_detach_test_single_{args.target}_{args.lh_um}um.goo"),
        args.target,
        f"CFW Detach 1 Single {args.lh_um}um",
        f"1x 26mm fail L{s_g1 + 1}",
        total_layers=s_tot,
        objects=single_objs,
        lh_mm=lh_mm,
    )
    print(f"[1] {r1['path']} ({r1['size']//1024} KB, {r1['layers']}L @ {args.lh_um}um, gap L{s_g0}..{s_g1} -> fail L{s_g1+1}, ~{r1['est_min']:.1f} min, area {r1['min_cm2']:.2f}..{r1['max_cm2']:.2f} cm2)")

    # Test 2: 5 objects across front & rear zones failing sequentially:
    #   0% -> 36% -> 58% -> 76% -> 85% -> 100% detached, with 35 clean layers at EVERY plateau
    #   and rear objects placed at cy=0.78/0.76 (geom_deg ~65 deg) to test rear-loss angle drop,
    #   ending with 100% detachment at Z ~ 10 mm for clean Auto-Pause verification.
    g1 = max(65, int(round(2.42 / lh_mm)) + 1)   # L70 @ 35 um -> fail L85
    g2 = g1 + gap_n + 35                          # L120 -> fail L135
    g3 = g2 + gap_n + 35                          # L170 -> fail L185
    g4 = g3 + gap_n + 35                          # L220 -> fail L235
    g5 = g4 + gap_n + 35                          # L270 -> fail L285 (Z = 10.0 mm)
    m_tot = g5 + gap_n + 55                       # 340L @ 35 um (Z = 11.9 mm)
    sc = 0.72 if args.target == "m5u" else 1.0
    multi_objs = [
        {"name": f"Obj1 Rear-Ctr Ø28 (fail L{g1+gap_n})",  "cx": mm_w * 0.50, "cy": mm_h * 0.78, "r": 14.0 * sc, "gap_start": g1, "gap_end": g1 + gap_n - 1, "color": (239, 68, 68)},
        {"name": f"Obj2 Front-R Ø22 (fail L{g2+gap_n})",   "cx": mm_w * 0.72, "cy": mm_h * 0.26, "r": 11.0 * sc, "gap_start": g2, "gap_end": g2 + gap_n - 1, "color": (249, 115, 22)},
        {"name": f"Obj3 Rear-L Ø20 (fail L{g3+gap_n})",    "cx": mm_w * 0.28, "cy": mm_h * 0.76, "r": 10.0 * sc, "gap_start": g3, "gap_end": g3 + gap_n - 1, "color": (250, 204, 21)},
        {"name": f"Obj4 Center Ø14 (fail L{g4+gap_n})",    "cx": mm_w * 0.50, "cy": mm_h * 0.46, "r": 7.0 * sc,  "gap_start": g4, "gap_end": g4 + gap_n - 1, "color": (56, 189, 248)},
        {"name": f"Obj5 Front-L Ø18 (fail L{g5+gap_n})",   "cx": mm_w * 0.28, "cy": mm_h * 0.26, "r": 9.0 * sc,  "gap_start": g5, "gap_end": g5 + gap_n - 1, "color": (74, 222, 128)},
    ]
    r2 = build_goo(
        os.path.join(args.out_dir, f"cfw_detach_test_multi5_{args.target}_{args.lh_um}um.goo"),
        args.target,
        f"CFW Detach 2 Multi5 {args.lh_um}um",
        f"5x fail L{g1+gap_n}..{g5+gap_n}",
        total_layers=m_tot,
        objects=multi_objs,
        lh_mm=lh_mm,
    )
    print(f"[2] {r2['path']} ({r2['size']//1024} KB, {r2['layers']}L @ {args.lh_um}um, fails L{g1+gap_n}/L{g2+gap_n}/L{g3+gap_n}/L{g4+gap_n}/L{g5+gap_n}, ~{r2['est_min']:.1f} min, area {r2['min_cm2']:.2f}..{r2['max_cm2']:.2f} cm2)")
    for o in multi_objs:
        print(f"    - {o['name']}: gap L{o['gap_start']}..L{o['gap_end']} ({gap_n * lh_mm:.3f} mm)")

    # Test 3: Single Ø26 mm (5.31 cm^2) cylinder with a 4.5 mm single-edge hinge tab during L71..85:
    #   ~88% of the cross-section has a 0.525 mm air gap underneath while ~12% (0.62 cm^2) stays
    #   anchored to the build plate -> deterministic hinged hanging flap ("druk wisi na krawędzi").
    hang_objs = [
        {
            "name": "Hanging Flap Ø26 (hinge 4.5mm)",
            "cx": cx,
            "cy": cy,
            "r": 13.0,
            "gap_start": s_g0,
            "gap_end": s_g1,
            "hinge_x": (cx + 8.5, cx + 13.5),
            "color": (168, 85, 247),
        },
    ]
    r3 = build_goo(
        os.path.join(args.out_dir, f"cfw_detach_test_hanging_{args.target}_{args.lh_um}um.goo"),
        args.target,
        f"CFW Detach 3 Hang {args.lh_um}um",
        f"26mm 88% hang L{s_g1 + 1}",
        total_layers=s_tot,
        objects=hang_objs,
        lh_mm=lh_mm,
    )
    print(f"[3] {r3['path']} ({r3['size']//1024} KB, {r3['layers']}L @ {args.lh_um}um, hinge L{s_g0}..{s_g1} ({r3['min_cm2']:.2f} cm2) -> 88% hanging flap L{s_g1+1}..{s_tot}, ~{r3['est_min']:.1f} min)")

    # Realistic support tear-off tests (ZERO blank gap — fragile 0.25-0.28 mm support tips snap at max cross-section!)
    raft_end = max(12, int(round(0.63 / lh_mm)))       # 18 layers @ 35 um (0.63 mm raft)
    tip_n = max(2, int(round(0.105 / lh_mm)))          # 3 layers @ 35 um (0.105 mm fragile neck)
    sup_model_s = max(70, int(round(3.325 / lh_mm)) + 1)  # L96 @ 35 um (Z = 3.36 mm)
    sup_tip_s = sup_model_s - tip_n                    # L93..95 @ 35 um
    sup_tot = sup_model_s + 65                         # 161 layers @ 35 um

    def make_4pins(px: float, py: float, off: float) -> list:
        return [(px - off, py - off), (px + off, py - off), (px - off, py + off), (px + off, py + off)]

    # Test 4: Single Ø26 mm (5.31 cm^2) tearing directly off 4x Ø0.25 mm support tips at L96 (ZERO blank gap)
    sup1_objs = [
        {
            "name": "SupSnap1 Ø26",
            "cx": cx,
            "cy": cy,
            "r": 13.0,
            "gap_start": 999999,
            "gap_end": 999999,
            "supports": {
                "raft_end": raft_end,
                "tip_start": sup_tip_s,
                "model_start": sup_model_s,
                "r_shaft": 0.40,
                "r_tip": 0.125,
                "pins": make_4pins(cx, cy, 7.0),
            },
            "color": (244, 63, 94),
        },
    ]
    r4 = build_goo(
        os.path.join(args.out_dir, f"cfw_detach_test_sup_snap1_{args.target}_{args.lh_um}um.goo"),
        args.target,
        f"CFW Detach 4 SupSnap1 {args.lh_um}um",
        f"1x 26mm 4pin snap L{sup_model_s}",
        total_layers=sup_tot,
        objects=sup1_objs,
        lh_mm=lh_mm,
    )
    print(f"[4] {r4['path']} ({r4['size']//1024} KB, {r4['layers']}L @ {args.lh_um}um, raft L1..{raft_end}, 4x0.8mm shafts, 0.25mm tips L{sup_tip_s}..{sup_model_s-1} -> snap L{sup_model_s}, ~{r4['est_min']:.1f} min)")

    # Test 5: 2 objects — Obj A healthy Ø20 mm (3.14 cm^2) + Obj B Ø26 mm (5.31 cm^2, 63% area) snapping off
    #   4x Ø0.25 mm support tips at L96 while Obj A keeps printing cleanly!
    sup2_objs = [
        {
            "name": "Healthy Ø20",
            "cx": mm_w * 0.34,
            "cy": cy,
            "r": 10.0 * sc,
            "gap_start": 999999,
            "gap_end": 999999,
            "color": (34, 197, 94),
        },
        {
            "name": "SupSnap Ø26",
            "cx": mm_w * 0.66,
            "cy": cy,
            "r": 13.0 * sc,
            "gap_start": 999999,
            "gap_end": 999999,
            "supports": {
                "raft_end": raft_end,
                "tip_start": sup_tip_s,
                "model_start": sup_model_s,
                "r_shaft": 0.40,
                "r_tip": 0.125,
                "pins": make_4pins(mm_w * 0.66, cy, 7.0 * sc),
            },
            "color": (239, 68, 68),
        },
    ]
    r5 = build_goo(
        os.path.join(args.out_dir, f"cfw_detach_test_sup_snap2_{args.target}_{args.lh_um}um.goo"),
        args.target,
        f"CFW Detach 5 SupSnap2 {args.lh_um}um",
        f"1ok+1snap 63% L{sup_model_s}",
        total_layers=sup_tot + 10,
        objects=sup2_objs,
        lh_mm=lh_mm,
    )
    print(f"[5] {r5['path']} ({r5['size']//1024} KB, {r5['layers']}L @ {args.lh_um}um, Healthy 3.14cm2 + 5.31cm2 4pin snap L{sup_model_s} (63% lost), ~{r5['est_min']:.1f} min)")

    # Test 6: Mid-model support tear-off — 4x Ø0.28 mm tips hold a small Ø12 mm (1.13 cm^2) starter pancake
    #   for 25 layers (L66..90, 0.875 mm tall), then sudden wide Ø30 mm (7.07 cm^2, 6.2x jump) at L91 snaps them!
    mid_model_s = max(50, int(round(2.275 / lh_mm)) + 1)  # L66 @ 35 um
    mid_tip_s = mid_model_s - tip_n                       # L63..65 @ 35 um
    mid_pre_end = mid_model_s + 24                        # L66..90 (25 layers = 0.875 mm pancake)
    mid_tot = mid_pre_end + 75                            # 165 layers @ 35 um
    sup_mid_objs = [
        {
            "name": "SupMid Ø12->Ø30",
            "cx": cx,
            "cy": cy,
            "r": 15.0 * sc,
            "gap_start": 999999,
            "gap_end": 999999,
            "supports": {
                "raft_end": raft_end,
                "tip_start": mid_tip_s,
                "model_start": mid_model_s,
                "pre_r": 6.0 * sc,
                "pre_end": mid_pre_end,
                "r_shaft": 0.45,
                "r_tip": 0.14,
                "pins": make_4pins(cx, cy, 3.6 * sc),
            },
            "color": (245, 158, 11),
        },
    ]
    r6 = build_goo(
        os.path.join(args.out_dir, f"cfw_detach_test_sup_mid_{args.target}_{args.lh_um}um.goo"),
        args.target,
        f"CFW Detach 6 SupMid {args.lh_um}um",
        f"12->30mm snap L{mid_pre_end + 1}",
        total_layers=mid_tot,
        objects=sup_mid_objs,
        lh_mm=lh_mm,
    )
    print(f"[6] {r6['path']} ({r6['size']//1024} KB, {r6['layers']}L @ {args.lh_um}um, 4x0.28mm tips -> Ø12mm L{mid_model_s}..{mid_pre_end} -> Ø30mm (7.07cm2) snap L{mid_pre_end+1}, ~{r6['est_min']:.1f} min)")


if __name__ == "__main__":
    main()
