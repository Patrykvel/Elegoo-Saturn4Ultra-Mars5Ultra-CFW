#!/usr/bin/env python3
"""Add the OrbitOS logo and name under the stock logo of the boot animation (BOOTMARK=1 tools/build_mod.sh, default off).

Usage: boot_mark.py <customer dir> [target]     changes the target's boot animation PNGs in place
  m5u_*    -> resources/image/3001.png .. 3036.png (36 frames, Mars 5 Ultra)
  s4u12k_* -> resources/image/2801.png .. 2836.png (36 frames, Saturn 4 Ultra 12K)
  s4u16k_* -> resources/image/2801.png .. 2851.png (51 frames, Saturn 4 Ultra 16K)

The stock app draws these full-screen frames while it starts. They are read from the user's own unpacked
firmware; the repo only holds our logo and label (mods/src/bootmark/orbitos.png). The still picture before
the animation is in the LOGO partition and stays stock. Every frame is checked before the first one is written:
an unknown size or format, or anything but black where the mark goes, stops the build with nothing changed.
Standard library only.
"""
import os
import struct
import sys
import zlib

FRAMES = range(3001, 3037)
TARGET_FRAMES = {
    "m5u": range(3001, 3037),
    "s4u12k": range(2801, 2837),
    "s4u16k": range(2801, 2852),
}
SIZE = (480, 800)
POS = (106, 414)      # top left corner of the mark: centered between model text (y<=390) and the spinner (y>=531)
MAX_BG = 16           # brightest stock pixel accepted under the mark (black background)
MARK = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "mods", "src", "bootmark", "orbitos.png")


def read_png(path):
    """8-bit RGB / RGBA, not interlaced -> (width, height, bytes per pixel, bytearray of pixels)."""
    with open(path, "rb") as f:
        b = f.read()
    if b[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path}: not a PNG file")
    pos, idat, head = 8, b"", None
    while pos + 12 <= len(b):
        n, kind = struct.unpack_from(">I4s", b, pos)
        data = b[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            head = struct.unpack(">IIBBBBB", data)
        elif kind == b"IDAT":
            idat += data
        pos += 12 + n
    if head is None or head[2] != 8 or head[3] not in (2, 6) or head[6] != 0:
        raise ValueError(f"{path}: expected 8-bit RGB or RGBA, not interlaced")
    w, h, bpp = head[0], head[1], 3 if head[3] == 2 else 4
    raw, stride = zlib.decompress(idat), w * bpp
    if len(raw) != h * (stride + 1):
        raise ValueError(f"{path}: damaged image data")
    out, prev = bytearray(), bytes(stride)
    for y in range(h):
        kind, row = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        if kind == 1:
            for i in range(bpp, stride):
                row[i] = (row[i] + row[i - bpp]) & 255
        elif kind == 2:
            row = bytearray((x + u) & 255 for x, u in zip(row, prev))
        elif kind == 3:
            for i in range(stride):
                row[i] = (row[i] + (((row[i - bpp] if i >= bpp else 0) + prev[i]) >> 1)) & 255
        elif kind == 4:
            for i in range(stride):
                a, c = (row[i - bpp], prev[i - bpp]) if i >= bpp else (0, 0)
                u = prev[i]
                pa, pb, pc = abs(u - c), abs(a - c), abs(a + u - 2 * c)
                row[i] = (row[i] + (a if pa <= pb and pa <= pc else u if pb <= pc else c)) & 255
        elif kind:
            raise ValueError(f"{path}: unknown row filter {kind}")
        out += row
        prev = row
    return w, h, bpp, out


def png_rgb(w, h, px):
    """RGB without row filters: smaller than the stock files, which matters on /customer."""
    raw = b"".join(b"\0" + px[y * w * 3:(y + 1) * w * 3] for y in range(h))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def add_mark(path, mark):
    mw, mh, _, mpx = mark
    w, h, bpp, px = read_png(path)
    if (w, h) != SIZE:
        raise ValueError(f"{path}: {w}x{h}, expected {SIZE[0]}x{SIZE[1]}")
    if bpp == 4:
        if px[3::4].count(255) != w * h:
            raise ValueError(f"{path}: transparent pixels, not a known boot frame")
        rgb = bytearray(w * h * 3)
        for c in range(3):
            rgb[c::3] = px[c::4]
        px = rgb
    for y in range(mh):
        o = ((POS[1] + y) * w + POS[0]) * 3
        if max(px[o:o + mw * 3]) > MAX_BG:
            raise ValueError(f"{path}: the place for the mark is not empty (already added, or another layout)")
        for x in range(mw):
            m = (y * mw + x) * 4
            a = mpx[m + 3]
            for c in range(3):
                i = o + x * 3 + c
                px[i] = (mpx[m + c] * a + px[i] * (255 - a) + 127) // 255
    return png_rgb(w, h, px)


def frames_for_target(target):
    if not target:
        return FRAMES
    for prefix, rng in TARGET_FRAMES.items():
        if target == prefix or target.startswith(prefix + "_"):
            return rng
    raise ValueError(f"unsupported target {target!r} (expected m5u_*, s4u12k_*, or s4u16k_*)")


def main(argv):
    if len(argv) not in (2, 3):
        print(__doc__, file=sys.stderr)
        return 2
    target = argv[2] if len(argv) == 3 else None
    try:
        frames = frames_for_target(target)
        paths = [os.path.join(argv[1], "resources", "image", f"{n}.png") for n in frames]
        mark = read_png(MARK)
        if mark[2] != 4:
            raise ValueError(f"{MARK}: expected RGBA")
        new = [add_mark(p, mark) for p in paths]
    except (OSError, ValueError, zlib.error) as e:
        print(f"boot_mark: {e}; nothing changed", file=sys.stderr)
        return 1
    old = sum(os.path.getsize(p) for p in paths)
    for p, data in zip(paths, new):
        with open(p, "wb") as f:
            f.write(data)
    print(f"boot mark ({target or 'default'}): {len(paths)} frames, {old} -> {sum(map(len, new))} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
