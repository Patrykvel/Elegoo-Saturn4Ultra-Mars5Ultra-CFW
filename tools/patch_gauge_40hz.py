#!/usr/bin/env python3
"""Patch the Saturn 4 Ultra 16K strain-gauge board firmware
(upgrade_cbd_app_lcd_strain_gauge_1.1.0.bin) for ~40 Hz sampling,
or generate a stock-code recovery image with a higher header version.

Stock behaviour: ReadSample (0x08004ab8) writes CS1237 config 0x0C (10 Hz)
before EVERY read, restarting conversion (~197 ms/sample -> ~5.1 Hz).

40 Hz patch (22 bytes changed in-place, same file size 16296 B, fail-safe to 10 Hz):
  1. ReadSample: remove per-read WriteConfig; only read CS1237.
  2. One-time config helper at 0x08004ac4: WriteConfig(0x1C) = 40 Hz, PGA 128, ch A.
  3. Gauge init wrapper 0x08004ad8: tail-branch to the helper once at boot.
  4. Sampler throttle: cmp r0, #99 -> cmp r0, #19 (follows 25 ms DRDY period).
  5. Optional --read27: 27-clock CS1237 read instead of 46 clocks.

Refuses any input whose MD5 does not match STOCK_MD5 or whose patch sites differ.
"""
import argparse
import hashlib
import struct
import sys

STOCK_MD5 = "b6979fd45a811fac2e7a1e74742c9ef9"
GAUGE_FILENAME = "upgrade_cbd_app_lcd_strain_gauge_1.1.0.bin"
HDR = 0x800                 # header size; the image follows
BASE = 0x08004000           # link address of the image
SIZE = 0x37A8               # image size (header bytes 0x0c-0x0f)

READ = 0x080048B4           # CS1237 read (waits DRDY <= 300 ms)
WRITECFG = 0x08004994       # CS1237 write config (arg = config byte)
INITGPIO = 0x08004AA0       # gauge GPIO init

DEFAULT_40HZ_VERSION = "1.1.6"
DEFAULT_40HZ_DATE = "2026-11-16"
DEFAULT_RECOVER_VERSION = "1.1.7"
DEFAULT_RECOVER_DATE = "2026-11-17"


def _off(addr):
    return HDR + addr - BASE


def _bl(src, dst):
    """Thumb BL (T1) from src to dst, as the 4 bytes stored in flash."""
    o = dst - (src + 4)
    if not -(1 << 24) <= o < (1 << 24) or o & 1:
        raise ValueError("bl out of range")
    s = 1 if o < 0 else 0
    o &= (1 << 25) - 1
    i1, i2 = (o >> 23) & 1, (o >> 22) & 1
    j1, j2 = (1 - i1) ^ s, (1 - i2) ^ s
    hi = 0xF000 | (s << 10) | ((o >> 12) & 0x3FF)
    lo = 0xD000 | (j1 << 13) | (j2 << 11) | ((o >> 1) & 0x7FF)
    return struct.pack("<HH", hi, lo)


def _b16(src, dst):
    """Thumb 16-bit unconditional B (T2)."""
    o = (dst - (src + 4)) >> 1
    if not -1024 <= o < 1024:
        raise ValueError("b out of range")
    return struct.pack("<H", 0xE000 | (o & 0x7FF))


def _h(*vals):
    return b"".join(struct.pack("<H", v) for v in vals)


def patch_gauge_bytes(raw_bytes, throttle=19, version=None, date=None, read27=True, header_only=False):
    """Return patched bytes of the 16K strain-gauge board firmware.

    Raises ValueError if input is not the exact stock file or any patch site mismatches.
    """
    data = bytearray(raw_bytes)
    if hashlib.md5(data).hexdigest() != STOCK_MD5:
        raise ValueError(f"Input is not stock 16K gauge firmware (MD5 {hashlib.md5(data).hexdigest()} != {STOCK_MD5})")
    if len(data) != HDR + SIZE or struct.unpack_from("<I", data, 0x0C)[0] != SIZE:
        raise ValueError("Unexpected gauge firmware size or header length")
    if hashlib.md5(data[HDR:]).digest() != bytes(data[0x10:0x20]):
        raise ValueError("Stock header MD5 field does not match image payload")
    if not 0 <= throttle <= 255:
        raise ValueError("throttle must be 0..255")

    patches = [
        (0x08004AB8,
         _h(0xB510, 0x0004, 0x200C) + _bl(0x08004ABE, WRITECFG) + _bl(0x08004AC2, READ) + _h(0x6020, 0xBD10, 0x0000),
         _h(0xB510, 0x0004) + _bl(0x08004ABC, READ) + _h(0x6020, 0xBD10) + _h(0x201C) + _bl(0x08004AC6, WRITECFG) + _h(0xBD10),
         "ReadSample without config write + one-time 40 Hz config helper"),
        (0x08004ADE, _h(0xBD10), _b16(0x08004ADE, 0x08004AC4),
         "gauge init wrapper -> tail-branch to 40 Hz helper"),
        (0x08004AF2, _h(0x2863), _h(0x2800 | throttle),
         f"sampler throttle 99 -> {throttle} ms"),
    ]
    if read27:
        patches.append((0x0800492E, _h(0x2B14), _h(0x2B01), "read: 27-clock CS1237 read"))

    if bytes(data[_off(0x08004ADA):_off(0x08004ADE)]) != _bl(0x08004ADA, INITGPIO):
        raise ValueError("Init wrapper call to GPIO init not at expected address")

    if header_only:
        if not (version or date):
            raise ValueError("header_only mode requires version and/or date")
        patches = []

    for addr, old, new, what in patches:
        o = _off(addr)
        if len(old) != len(new):
            raise ValueError(f"Internal patch size mismatch at {addr:#x}")
        if bytes(data[o:o + len(old)]) != old:
            raise ValueError(f"Stock bytes differ at {addr:#x} ({what})")
        data[o:o + len(new)] = new

    if version:
        v = [int(x) for x in version.split(".")]
        if len(v) != 3 or not all(0 <= x <= 255 for x in v):
            raise ValueError("version must be A.B.C (0..255)")
        data[4:7] = bytes(v)

    if date:
        if data[0:4] != bytes([0x14, 0x18, 0x01, 0x1A]):
            raise ValueError("Stock date bytes (2024-01-26) not found")
        y, m, d = (int(x) for x in date.split("-"))
        if not (2000 <= y <= 2099 and 1 <= m <= 12 and 1 <= d <= 31):
            raise ValueError("date must be YYYY-MM-DD")
        data[0:4] = bytes([y // 100, y % 100, m, d])

    data[0x10:0x20] = hashlib.md5(data[HDR:]).digest()
    return bytes(data)


def main():
    ap = argparse.ArgumentParser(description="Patch 16K strain-gauge board firmware to 40 Hz or build 5 Hz stock recovery.")
    ap.add_argument("stock")
    ap.add_argument("out")
    ap.add_argument("--throttle", type=int, default=19, help="sampler throttle in ms (default 19)")
    ap.add_argument("--version", help="new header version A.B.C (stock 1.1.5)")
    ap.add_argument("--date", help="new header date YYYY-MM-DD (stock 2024-01-26)")
    ap.add_argument("--no-read27", action="store_true", help="keep 46-clock read instead of 27-clock read")
    ap.add_argument("--header-only", action="store_true", help="keep stock 5 Hz code with newer header version/date for recovery")
    a = ap.parse_args()

    try:
        out = patch_gauge_bytes(
            open(a.stock, "rb").read(),
            throttle=a.throttle,
            version=a.version,
            date=a.date,
            read27=not a.no_read27,
            header_only=a.header_only,
        )
    except ValueError as e:
        sys.exit(f"error: {e}")

    open(a.out, "wb").write(out)
    print(f"written {a.out} ({len(out)} B, md5={hashlib.md5(out).hexdigest()}, hdr_ver={out[4]}.{out[5]}.{out[6]})")


if __name__ == "__main__":
    main()
