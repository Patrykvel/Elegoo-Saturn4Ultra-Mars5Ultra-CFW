#!/usr/bin/env python3
"""Host unit tests for tools/boot_mark.py (synthetic frames, no printer files)."""
import os
import struct
import sys
import tempfile
import unittest
import zlib
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import boot_mark as bm  # noqa: E402

W, H = bm.SIZE


def rgba_png(px, w, h, row_filter=0):
    """Encode with one row filter, so that the decoder is tested against an independent encoder."""
    rows, st = [], w * 4
    for y in range(h):
        r = px[y * st:(y + 1) * st]
        if not row_filter:
            rows.append(b"\0" + r)
            continue
        up = px[(y - 1) * st:y * st] if y else bytes(st)
        o = bytearray()
        for i in range(st):
            a, c = (r[i - 4], up[i - 4]) if i > 3 else (0, 0)
            p = a + up[i] - c
            paeth = min((abs(p - a), 0, a), (abs(p - up[i]), 1, up[i]), (abs(p - c), 2, c))[2]
            o.append((r[i] - (0, a, up[i], (a + up[i]) // 2, paeth)[row_filter]) & 255)
        rows.append(bytes([row_filter]) + bytes(o))

    def ch(k, d):
        return struct.pack(">I", len(d)) + k + d + struct.pack(">I", zlib.crc32(k + d))
    return (b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
            + ch(b"IDAT", zlib.compress(b"".join(rows))) + ch(b"IEND", b""))


class BootMark(unittest.TestCase):
    def setUp(self):
        p = mock.patch.object(bm, "FRAMES", (3001, 3002, 3036))     # three frames keep the test short
        p.start()
        self.addCleanup(p.stop)
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.root = t.name
        self.img = os.path.join(t.name, "resources", "image")
        os.makedirs(self.img)
        self.px = bytearray(b"\0\0\0\xff" * (W * H))
        self.px[0:4] = b"\x0a\x14\x1e\xff"          # a pixel outside the mark must survive
        frame = rgba_png(self.px, W, H)
        for n in bm.FRAMES:
            self.write(n, frame)
        for p in (mock.patch("sys.stderr"), mock.patch("sys.stdout")):
            p.start()
            self.addCleanup(p.stop)

    def path(self, n):
        return os.path.join(self.img, f"{n}.png")

    def write(self, n, data):
        with open(self.path(n), "wb") as f:
            f.write(data)

    def read(self, n):
        with open(self.path(n), "rb") as f:
            return f.read()

    def refused(self):
        before = [self.read(n) for n in bm.FRAMES if os.path.exists(self.path(n))]
        self.assertEqual(bm.main(["x", self.root]), 1)
        self.assertEqual(before, [self.read(n) for n in bm.FRAMES if os.path.exists(self.path(n))])

    def test_row_filters(self):
        px = bytes((i * 37 + i // 28 * 11) & 255 for i in range(7 * 5 * 4))
        for k in range(5):
            self.write(1, rgba_png(px, 7, 5, k))
            self.assertEqual(bm.read_png(self.path(1)), (7, 5, 4, px), k)

    def test_mark_added_only_in_its_place(self):
        self.assertEqual(bm.main(["x", self.root]), 0)
        mw, mh, _, _ = bm.read_png(bm.MARK)
        for n in (3001, 3036):
            w, h, bpp, px = bm.read_png(self.path(n))
            self.assertEqual((w, h, bpp), (W, H, 3))
            self.assertEqual(px[:3], b"\x0a\x14\x1e")
            lit = [i // 3 for i, v in enumerate(px) if v and i > 2]
            self.assertTrue(lit)
            self.assertTrue(all(bm.POS[0] <= i % W < bm.POS[0] + mw and bm.POS[1] <= i // W < bm.POS[1] + mh for i in lit))

    def test_second_run_refused(self):
        self.assertEqual(bm.main(["x", self.root]), 0)
        self.refused()

    def test_bad_last_frame_changes_nothing(self):
        self.write(3036, rgba_png(bytes(4 * 4 * 4), 4, 4))
        self.refused()
        self.write(3036, b"not a png")
        self.refused()
        os.remove(self.path(3036))
        self.refused()

    def test_target_ranges(self):
        self.assertEqual(bm.frames_for_target("m5u_revB"), range(3001, 3037))
        self.assertEqual(bm.frames_for_target("s4u12k_revB"), range(2801, 2837))
        self.assertEqual(bm.frames_for_target("s4u16k_revA"), range(2801, 2852))
        self.assertEqual(bm.frames_for_target("s4u16k_revB"), range(2801, 2852))
        with self.assertRaises(ValueError):
            bm.frames_for_target("unknown_revX")


if __name__ == "__main__":
    unittest.main()
