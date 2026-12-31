#!/usr/bin/env python3
"""Generate a watertight binary STL for Tilt Physics v2.1 Etap 0 blooming calibration.

Default geometry: 45 x 45 x 16.0 mm solid block (457 layers @ 35 um) with:
  - 1.0 mm scraper bevel on the bottom (Z = 0..1.0 mm, strictly inside L1..29 below L50 = 1.75 mm)
  - Small 45 deg V-notch band markers (zero overhang, 0.6 mm deep, +/-0.5 mm in Z) ONLY on the
    front-left corner (X in [0..4.0 mm] of the -Y face) at band boundaries L50/131/211/291/371.
  - Smooth vertical walls everywhere else for clean side-light blooming inspection.

Usage:
  python3 tools/gen_blooming_test.py [--out out/blooming_test/blooming_cal_45x45x16mm.stl]
                                     [--width 45.0] [--height 16.0] [--layer-um 35.0]
"""

import argparse
import os
import struct
from collections import Counter

BAND_LAYERS = (50, 131, 211, 291, 371)
BEVEL_MM = 1.0
NOTCH_DEPTH_MM = 0.6
NOTCH_HALF_Z_MM = 0.5
NOTCH_FLAT_X_MM = 4.0
QUANT_SCALE = 10000  # 1e-4 mm integer grid for manifold check


def build_z_profile(height_mm: float, layer_mm: float):
    """Return sorted unique (z, inset, notch_d) tuples along the block height."""
    band_zs = [layer * layer_mm for layer in BAND_LAYERS]
    events = {0.0: (BEVEL_MM, 0.0), BEVEL_MM: (0.0, 0.0), height_mm: (0.0, 0.0)}

    valid_bands = []
    for layer, bz in zip(BAND_LAYERS, band_zs):
        z_lo = bz - NOTCH_HALF_Z_MM
        z_hi = bz + NOTCH_HALF_Z_MM
        if z_lo <= BEVEL_MM + 1e-4 or z_hi >= height_mm - 1e-4:
            continue
        valid_bands.append((layer, bz))
        events[round(z_lo, 6)] = (0.0, 0.0)
        events[round(bz, 6)] = (0.0, NOTCH_DEPTH_MM)
        events[round(z_hi, 6)] = (0.0, 0.0)

    profile = [(z, ins, nd) for z, (ins, nd) in sorted(events.items())]
    return profile, valid_bands


def ring_vertices(width_mm: float, z: float, inset: float, notch_d: float):
    """6-vertex CCW ring (viewed from +Z) with non-degenerate quads at every Z slice."""
    x_right = NOTCH_FLAT_X_MM + NOTCH_DEPTH_MM  # 4.6 mm fixed outer corner of notch transition
    return [
        (inset, inset + notch_d, z),                  # v0: front-left corner
        (NOTCH_FLAT_X_MM, inset + notch_d, z),        # v1: end of notch flat
        (x_right, inset, z),                          # v2: outer corner of 45 deg notch exit
        (width_mm - inset, inset, z),                 # v3: front-right corner
        (width_mm - inset, width_mm - inset, z),      # v4: rear-right corner
        (inset, width_mm - inset, z),                 # v5: rear-left corner
    ]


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


def build_triangles(width_mm: float, height_mm: float, layer_mm: float):
    profile, valid_bands = build_z_profile(height_mm, layer_mm)
    rings = [ring_vertices(width_mm, z, ins, nd) for z, ins, nd in profile]
    tris = []

    # Bottom cap (Z = 0, outward normal -Z, CW viewed from +Z), fan from v4
    bot = rings[0]
    for i0, i1, i2 in ((4, 0, 5), (4, 1, 0), (4, 2, 1), (4, 3, 2)):
        tris.append((bot[i0], bot[i1], bot[i2]))

    # Side walls (CCW rings -> outward normals on (a0, a1, b1) and (a0, b1, b0))
    for k in range(len(rings) - 1):
        r0 = rings[k]
        r1 = rings[k + 1]
        n = len(r0)
        for i in range(n):
            j = (i + 1) % n
            tris.append((r0[i], r0[j], r1[j]))
            tris.append((r0[i], r1[j], r1[i]))

    # Top cap (Z = H, outward normal +Z, CCW viewed from +Z), fan from v4
    top = rings[-1]
    for i0, i1, i2 in ((4, 5, 0), (4, 0, 1), (4, 1, 2), (4, 2, 3)):
        tris.append((top[i0], top[i1], top[i2]))

    return tris, valid_bands


def qpt(p):
    return (round(p[0] * QUANT_SCALE), round(p[1] * QUANT_SCALE), round(p[2] * QUANT_SCALE))


def verify_mesh(tris, width_mm: float, height_mm: float):
    edge_counts = Counter()
    vol6 = 0.0
    xs, ys, zs = [], [], []
    normals = []

    for p0, p1, p2 in tris:
        n = unit_normal(p0, p1, p2)
        normals.append(n)
        vol6 += dot(p0, cross(p1, p2))
        q0, q1, q2 = qpt(p0), qpt(p1), qpt(p2)
        edge_counts[(q0, q1)] += 1
        edge_counts[(q1, q2)] += 1
        edge_counts[(q2, q0)] += 1
        for p in (p0, p1, p2):
            xs.append(p[0])
            ys.append(p[1])
            zs.append(p[2])

    for (a, b), count in edge_counts.items():
        if count != 1:
            raise RuntimeError(f"Non-manifold directed edge {(a, b)} count={count}")
        if edge_counts.get((b, a), 0) != 1:
            raise RuntimeError(f"Open or mismatched opposite edge for {(a, b)}")

    vol_mm3 = vol6 / 6.0
    vol_cm3 = vol_mm3 / 1000.0
    expected_cm3 = (width_mm * width_mm * height_mm) / 1000.0
    if vol_cm3 <= 0.0 or vol_cm3 < expected_cm3 * 0.90 or vol_cm3 > expected_cm3 * 1.01:
        raise RuntimeError(f"Unexpected signed volume: {vol_cm3:.3f} cm^3 (expected ~{expected_cm3:.3f})")

    bbox = (min(xs), min(ys), min(zs), max(xs), max(ys), max(zs))
    return normals, vol_cm3, bbox


def write_binary_stl(path: str, tris, normals, header_text: str):
    parent = os.path.dirname(path)
    if parent:
        os.makedirs(parent, exist_ok=True)
    hdr = header_text.encode("ascii", "replace")[:80].ljust(80, b"\x00")
    with open(path, "wb") as f:
        f.write(hdr)
        f.write(struct.pack("<I", len(tris)))
        for (p0, p1, p2), n in zip(tris, normals):
            f.write(
                struct.pack(
                    "<12fH",
                    n[0], n[1], n[2],
                    p0[0], p0[1], p0[2],
                    p1[0], p1[1], p1[2],
                    p2[0], p2[1], p2[2],
                    0,
                )
            )


def main():
    ap = argparse.ArgumentParser(description="Generate blooming threshold calibration STL (5-band 45x45x16 mm block).")
    ap.add_argument("--out", default="out/blooming_test/blooming_cal_45x45x16mm.stl", help="Output binary STL path")
    ap.add_argument("--width", type=float, default=45.0, help="Square footprint width/depth in mm (default: 45.0)")
    ap.add_argument("--height", type=float, default=16.0, help="Total block height in mm (default: 16.0)")
    ap.add_argument("--layer-um", type=float, default=35.0, help="Target layer height in um (default: 35.0)")
    args = ap.parse_args()

    if args.width < 12.0:
        raise SystemExit("width must be >= 12.0 mm")
    if args.height < 4.0:
        raise SystemExit("height must be >= 4.0 mm")
    if args.layer_um <= 0.0:
        raise SystemExit("layer-um must be > 0")

    layer_mm = args.layer_um / 1000.0
    tris, valid_bands = build_triangles(args.width, args.height, layer_mm)
    normals, vol_cm3, bbox = verify_mesh(tris, args.width, args.height)
    header = f"CFW Blooming Cal {args.width:.1f}x{args.width:.1f}x{args.height:.1f}mm {args.layer_um:.0f}um"
    write_binary_stl(args.out, tris, normals, header)

    total_layers = int(round(args.height / layer_mm))
    band_str = ", ".join(f"L{layer}={bz:.3f}mm" for layer, bz in valid_bands)
    print(f"wrote: {args.out}")
    print(f"triangles: {len(tris)}  bytes: {84 + 50 * len(tris)}  manifold=OK")
    print(f"bbox: X[{bbox[0]:.3f}..{bbox[3]:.3f}] Y[{bbox[1]:.3f}..{bbox[4]:.3f}] Z[{bbox[2]:.3f}..{bbox[5]:.3f}] mm")
    print(f"volume: {vol_cm3:.3f} cm^3  layers@{args.layer_um:.0f}um: ~{total_layers}")
    print(f"band notches (front-left -Y corner): {band_str}")


if __name__ == "__main__":
    main()
