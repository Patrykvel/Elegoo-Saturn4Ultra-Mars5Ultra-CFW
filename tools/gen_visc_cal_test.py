#!/usr/bin/env python3
"""Generate a watertight binary STL calibration tower for Tilt Physics v2.2.

Purpose:
  Isolate island-area dependence of squeeze-film drainage (t_tail / visc_idx),
  low-Z Stefan build-plate proximity, multi-island vs single-island scaling,
  and small-island peel threshold (M5U SG_PEEL_PEAKMIN = 180 g) in a single
  fast, support-free, zero-suction-cup print (~29.2 ml resin, 50x50x24 mm).

Geometry (centered at X=0, Y=0; bottom at Z=0):
  - Zone 0 (Z =  0.0 ..  5.0 mm): 50.00 x 50.00 mm (25.0 cm2, 1.0 mm 45 deg bottom bevel)
      -> Low-Z Stefan regime (Z < 5 mm), raft/base, low-Z visc_idx cap.
  - Zone 1 (Z =  5.0 ..  9.0 mm): 44.72 x 44.72 mm (20.0 cm2, 1 island)
      -> Clean body handoff at Z=5 mm + large monolith (max_isl_cm2 = 20.0 cm2).
  - Zone 2 (Z =  9.0 .. 13.0 mm): 34.64 x 34.64 mm (12.0 cm2, 1 island)
      -> Medium monolith (max_isl_cm2 = 12.0 cm2) to fit f(A_isl) curvature.
  - Zone 3 (Z = 13.0 .. 17.0 mm): 4 x (14.14 x 14.14 mm) (total 8.0 cm2, max_isl = 2.0 cm2)
      -> 6.36 mm cross-channel; decouples total cm2 (8) from max_isl_cm2 (2).
  - Zone 4 (Z = 17.0 .. 21.0 mm): 1 x (14.14 x 14.14 mm) (total 2.0 cm2, max_isl = 2.0 cm2)
      -> Single small island (2.0 cm2) matching Zone 3 max_isl at 1/4 total area.
  - Zone 5 (Z = 21.0 .. 24.0 mm): 1 x ( 7.07 x  7.07 mm) (total 0.5 cm2, max_isl = 0.5 cm2)
      -> Tiny-island clamp (< 1.0 cm2) & M5U SG_PEEL_PEAKMIN = 180 g boundary.

Usage:
  python3 tools/gen_visc_cal_test.py [--out out/visc_cal_test/visc_cal_tower_v22.stl]
"""

import argparse
import math
import os
import struct
from collections import Counter

QUANT_SCALE = 10000  # 1e-4 mm integer grid for strict 2-manifold check

# Exact dimensions (mm)
W0 = 50.0                     # 25.0 cm2 (Low-Z base)
BEVEL = 1.0                   # 1.0 mm 45 deg bottom scraper bevel
W1 = math.sqrt(2000.0)        # 44.7214 mm -> 20.0 cm2
W2 = math.sqrt(1200.0)        # 34.6410 mm -> 12.0 cm2
P_SIDE = math.sqrt(200.0)     # 14.1421 mm ->  2.0 cm2 per pillar
W5 = math.sqrt(50.0)          #  7.0711 mm ->  0.5 cm2 top tip

Z0_BEVEL = 1.0
Z1 = 5.0
Z2 = 9.0
Z3 = 13.0
Z4 = 17.0
Z5 = 21.0
Z6 = 24.0


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def cross(a, b):
    return (
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0],
    )


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def unit_normal(p0, p1, p2):
    n = cross(sub(p1, p0), sub(p2, p0))
    mag2 = dot(n, n)
    if mag2 <= 1e-18:
        raise ValueError(f"Degenerate triangle: {p0}, {p1}, {p2}")
    mag = mag2 ** 0.5
    return (n[0] / mag, n[1] / mag, n[2] / mag)


def add_quad(tris, p0, p1, p2, p3):
    """Add CCW quad (p0, p1, p2, p3) as two triangles."""
    tris.append((p0, p1, p2))
    tris.append((p0, p2, p3))


def rect_ring(x0, x1, y0, y1, z):
    """4-vertex CCW ring (viewed from +Z)."""
    return [(x0, y0, z), (x1, y0, z), (x1, y1, z), (x0, y1, z)]


def connect_rings(tris, r_bot, r_top):
    """Connect two same-length CCW rings with outward-facing side quads."""
    n = len(r_bot)
    assert len(r_top) == n
    for i in range(n):
        j = (i + 1) % n
        add_quad(tris, r_bot[i], r_bot[j], r_top[j], r_top[i])


def add_annulus_top(tris, r_out, r_in):
    """Cap horizontal +Z annulus between two 4-vertex CCW rings at same Z."""
    for i in range(4):
        j = (i + 1) % 4
        add_quad(tris, r_out[i], r_out[j], r_in[j], r_in[i])


def add_rect_cap_top(tris, x0, x1, y0, y1, z):
    add_quad(tris, (x0, y0, z), (x1, y0, z), (x1, y1, z), (x0, y1, z))


def add_rect_cap_bot(tris, x0, x1, y0, y1, z):
    add_quad(tris, (x0, y0, z), (x0, y1, z), (x1, y1, z), (x1, y0, z))


def grid_outer_ring(xs, ys, z):
    """12-vertex CCW boundary ring of a 3x3 grid (xs[0..3], ys[0..3]) at Z."""
    pts = []
    # Bottom edge: left -> right
    for i in range(3):
        pts.append((xs[i], ys[0], z))
    # Right edge: bottom -> top
    for j in range(3):
        pts.append((xs[3], ys[j], z))
    # Top edge: right -> left
    for i in range(3, 0, -1):
        pts.append((xs[i], ys[3], z))
    # Left edge: top -> bottom
    for j in range(3, 0, -1):
        pts.append((xs[0], ys[j], z))
    return pts


def build_triangles():
    tris = []

    # --- Zone 0: Z = 0..1 (bevel) .. 5 mm (50x50 mm, 25.0 cm2) ---
    h0b = W0 / 2.0 - BEVEL
    h0 = W0 / 2.0
    r_z0 = rect_ring(-h0b, h0b, -h0b, h0b, 0.0)
    r_z0b = rect_ring(-h0, h0, -h0, h0, Z0_BEVEL)
    r_z1_out = rect_ring(-h0, h0, -h0, h0, Z1)

    add_rect_cap_bot(tris, -h0b, h0b, -h0b, h0b, 0.0)
    connect_rings(tris, r_z0, r_z0b)
    connect_rings(tris, r_z0b, r_z1_out)

    # --- Zone 1: Z = 5..9 mm (44.72x44.72 mm, 20.0 cm2) ---
    h1 = W1 / 2.0
    r_z1_in = rect_ring(-h1, h1, -h1, h1, Z1)
    r_z2_out = rect_ring(-h1, h1, -h1, h1, Z2)

    add_annulus_top(tris, r_z1_out, r_z1_in)
    connect_rings(tris, r_z1_in, r_z2_out)

    # --- Zone 2: Z = 9..13 mm (34.64x34.64 mm, 12.0 cm2) ---
    # Use a 12-vertex outer ring on Z2..Z3 so Z3 aligns 1-to-1 with the 3x3 pillar grid.
    h2 = W2 / 2.0
    g = h2 - P_SIDE  # half-width of the central drainage cross-channel (~3.18 mm)
    assert g > 2.0, f"Cross-channel too narrow: {2 * g:.2f} mm"
    xs = (-h2, -g, g, h2)
    ys = (-h2, -g, g, h2)

    r_z2_in_4 = rect_ring(-h2, h2, -h2, h2, Z2)
    # Connect Zone 1 top (4-vert) to Zone 2 base (12-vert) via 4 triangles/quads?
    # Even simpler: subdivide Zone 1 top ring? No — subdivide Zone 2 bottom as 4-vert,
    # and transition 4-vert -> 12-vert? Wait: instead, put the 12-vert ring on Zone 2
    # top AND bottom, and connect r_z2_out (4-vert) to r_z2_in_12 (12-vert) cleanly:
    # Each of the 4 outer edges of r_z2_out connects to the 3 inner segments on that side
    # with 1 quad + 2 corner triangles (fan from outer corners). Zero T-junctions!
    r_z2_in = grid_outer_ring(xs, ys, Z2)
    r_z3_out = grid_outer_ring(xs, ys, Z3)

    # Annulus at Z = Z2 from 4-vertex r_z2_out to 12-vertex r_z2_in:
    # Side k (0..3) has outer corners A=r_z2_out[k], B=r_z2_out[(k+1)%4]
    # and inner vertices I0=r_z2_in[3k], I1=r_z2_in[3k+1], I2=r_z2_in[3k+2], I3=r_z2_in[(3k+3)%12].
    for k in range(4):
        A = r_z2_out[k]
        B = r_z2_out[(k + 1) % 4]
        I0 = r_z2_in[3 * k]
        I1 = r_z2_in[3 * k + 1]
        I2 = r_z2_in[3 * k + 2]
        I3 = r_z2_in[(3 * k + 3) % 12]
        # Triangulate trapezoid (A, B, I3, I2, I1, I0) with +Z normal:
        tris.append((A, B, I3))
        tris.append((A, I3, I2))
        tris.append((A, I2, I1))
        tris.append((A, I1, I0))

    connect_rings(tris, r_z2_in, r_z3_out)

    # --- Zone 2 top cap at Z = 13 mm: cap the 5 cross-channel cells, leave 4 corners open ---
    pillar_cells = {(0, 0), (2, 0), (0, 2), (2, 2)}
    for ix in range(3):
        for iy in range(3):
            if (ix, iy) not in pillar_cells:
                add_rect_cap_top(tris, xs[ix], xs[ix + 1], ys[iy], ys[iy + 1], Z3)

    # --- Zone 3: Z = 13..17 mm (4 pillars x 2.0 cm2 = 8.0 cm2 total, max_isl = 2.0 cm2) ---
    # Pillar (0, 0) continues into Zone 4 (Z = 17..21 mm); the other 3 cap at Z4.
    for ix, iy in sorted(pillar_cells):
        x0, x1 = xs[ix], xs[ix + 1]
        y0, y1 = ys[iy], ys[iy + 1]
        r_bot = rect_ring(x0, x1, y0, y1, Z3)
        if (ix, iy) == (0, 0):
            # Continuous straight wall up to Z5 (Zone 3 + Zone 4)
            r_top = rect_ring(x0, x1, y0, y1, Z5)
            connect_rings(tris, r_bot, r_top)
        else:
            r_top = rect_ring(x0, x1, y0, y1, Z4)
            connect_rings(tris, r_bot, r_top)
            add_rect_cap_top(tris, x0, x1, y0, y1, Z4)

    # --- Zone 5: Z = 21..24 mm (single 7.07x7.07 mm = 0.50 cm2 tip centered on pillar (0,0)) ---
    px0, px1 = xs[0], xs[1]
    py0, py1 = ys[0], ys[1]
    cx = 0.5 * (px0 + px1)
    cy = 0.5 * (py0 + py1)
    h5 = W5 / 2.0

    r_z5_out = rect_ring(px0, px1, py0, py1, Z5)
    r_z5_in = rect_ring(cx - h5, cx + h5, cy - h5, cy + h5, Z5)
    r_z6 = rect_ring(cx - h5, cx + h5, cy - h5, cy + h5, Z6)

    add_annulus_top(tris, r_z5_out, r_z5_in)
    connect_rings(tris, r_z5_in, r_z6)
    add_rect_cap_top(tris, cx - h5, cx + h5, cy - h5, cy + h5, Z6)

    return tris


def qpt(p):
    return (round(p[0] * QUANT_SCALE), round(p[1] * QUANT_SCALE), round(p[2] * QUANT_SCALE))


def verify_mesh(tris):
    dir_edges = Counter()
    undir_edges = Counter()
    vol6 = 0.0
    xs_all, ys_all, zs_all = [], [], []

    for p0, p1, p2 in tris:
        unit_normal(p0, p1, p2)
        vol6 += dot(p0, cross(p1, p2))
        q0, q1, q2 = qpt(p0), qpt(p1), qpt(p2)
        if q0 == q1 or q1 == q2 or q2 == q0:
            raise ValueError(f"Zero-length quantized edge in {(p0, p1, p2)}")
        for a, b in ((q0, q1), (q1, q2), (q2, q0)):
            dir_edges[(a, b)] += 1
            undir_edges[(a, b) if a < b else (b, a)] += 1
        for p in (p0, p1, p2):
            xs_all.append(p[0])
            ys_all.append(p[1])
            zs_all.append(p[2])

    bad_undir = [e for e, c in undir_edges.items() if c != 2]
    if bad_undir:
        raise ValueError(f"Non-manifold mesh: {len(bad_undir)} undirected edges with count != 2")
    bad_dir = [(a, b) for (a, b), c in dir_edges.items() if c != 1 or dir_edges.get((b, a), 0) != 1]
    if bad_dir:
        raise ValueError(f"Inconsistent winding: {len(bad_dir)} directed edges unmatched")

    vol_cm3 = (vol6 / 6.0) / 1000.0
    if vol_cm3 <= 0.0:
        raise ValueError(f"Inverted normals: signed volume = {vol_cm3:.3f} cm3")

    bbox = (
        (min(xs_all), max(xs_all)),
        (min(ys_all), max(ys_all)),
        (min(zs_all), max(zs_all)),
    )
    return vol_cm3, bbox


def write_binary_stl(path, tris, header_text):
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    header = header_text.encode("ascii", errors="replace")[:80].ljust(80, b"\x00")
    with open(path, "wb") as f:
        f.write(header)
        f.write(struct.pack("<I", len(tris)))
        for p0, p1, p2 in tris:
            n = unit_normal(p0, p1, p2)
            f.write(struct.pack("<12fH", *n, *p0, *p1, *p2, 0))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", default="out/visc_cal_test/visc_cal_tower_v22.stl", help="Output binary STL path")
    args = ap.parse_args()

    tris = build_triangles()
    vol_cm3, bbox = verify_mesh(tris)
    write_binary_stl(args.out, tris, "Tilt Physics v2.2 Viscosity & Geometry Calibration Tower (50x50x24mm)")

    dx = bbox[0][1] - bbox[0][0]
    dy = bbox[1][1] - bbox[1][0]
    dz = bbox[2][1] - bbox[2][0]
    gap_mm = W2 - 2.0 * P_SIDE
    print(f"OK: {args.out}")
    print(f"  Triangles : {len(tris)} (strictly 2-manifold, watertight)")
    print(f"  BBox      : {dx:.2f} x {dy:.2f} x {dz:.2f} mm")
    print(f"  Volume    : {vol_cm3:.2f} cm3 (~{vol_cm3:.1f} ml resin)")
    print(f"  Zones     :")
    print(f"    Z =  0.0.. 5.0 mm : 50.00 x 50.00 mm (25.0 cm2, 1 mm bottom bevel)  [Low-Z Stefan]")
    print(f"    Z =  5.0.. 9.0 mm : {W1:5.2f} x {W1:5.2f} mm (20.0 cm2, 1 island)           [Large monolith]")
    print(f"    Z =  9.0..13.0 mm : {W2:5.2f} x {W2:5.2f} mm (12.0 cm2, 1 island)           [Medium monolith]")
    print(f"    Z = 13.0..17.0 mm : 4x {P_SIDE:5.2f} x {P_SIDE:5.2f} mm (8.0 cm2, max_isl 2.0, gap {gap_mm:.2f} mm)")
    print(f"    Z = 17.0..21.0 mm : 1x {P_SIDE:5.2f} x {P_SIDE:5.2f} mm (2.0 cm2, max_isl 2.0)  [Small single]")
    print(f"    Z = 21.0..24.0 mm : 1x {W5:5.2f} x {W5:5.2f} mm (0.5 cm2, max_isl 0.5)  [Tiny / M5U floor]")


if __name__ == "__main__":
    main()
