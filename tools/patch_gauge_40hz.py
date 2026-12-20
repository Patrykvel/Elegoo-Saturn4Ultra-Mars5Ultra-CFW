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

UART_SEND = 0x080047F8      # HAL_UART_Transmit(&huart1, buf, (uint16_t)len, 10000)
CRC16 = 0x08004B44          # crc16_modbus(buf, len) -> uint16_t in r0
STUB_ADDR = BASE + SIZE     # 0x080077A8 (appended after payload; shifts zero existing bytes)

DEFAULT_40HZ_VERSION = "1.1.6"
DEFAULT_40HZ_DATE = "2026-11-16"
DEFAULT_RECOVER_VERSION = "1.1.7"
DEFAULT_RECOVER_DATE = "2026-11-17"
DEFAULT_DUMPBL_VERSION = "1.1.6"
DEFAULT_DUMPBL_DATE = "2026-12-20"


def _build_dumpbl_stub(stub_addr):
    """Build position-checked Cortex-M0+ Thumb stub for 0xAA 0x04 <chunk> <~chunk> -> 256 B flash dump.

    Replaces 4 bytes at 0x08004602 (cmp r3, #3; bne 0x080046b4) with BL stub_addr.
    - r3 == 0x03: returns immediately to 0x08004606 (100% untouched stock path).
    - sp[0..3] == [0xAA, 0x04, idx (0..63), ~idx]: consumes 4 B, sends:
        [0x55, 0x04, idx, ~idx] + 256 B @ (0x08000000 + (idx << 8)) + CRC16 (LE)
      then jumps to epilogue 0x080046C4.
    - anything else: jumps to 0x080046B4 (stock 1-byte drop).
    """
    code = bytearray()

    def cur():
        return stub_addr + len(code)

    def emit16(val):
        code.extend(struct.pack("<H", val))

    def emit_bl(dst):
        code.extend(_bl(cur(), dst))

    def patch_bcond(pos, cond, target):
        o = (target - (stub_addr + pos + 4)) >> 1
        assert -128 <= o < 128, f"bcond out of range: {o}"
        struct.pack_into("<H", code, pos, 0xD000 | (cond << 8) | (o & 0xFF))

    # Fast path: r3 == 3 -> bx lr (back to 0x08004606, zero registers clobbered)
    emit16(0x2B03)              # cmp r3, #3
    b_not3 = len(code)
    emit16(0xD100)              # bne.n check_dump (patched)
    emit16(0x4770)              # bx lr

    # check_dump: verify [0xAA, 0x04, idx < 64, idx ^ chk == 0xFF]
    check_dump = cur()
    patch_bcond(b_not3, 0x1, check_dump)
    emit16(0x2B04)              # cmp r3, #4
    b_drop1 = len(code)
    emit16(0xD100)              # bne.n drop (patched)
    emit16(0x4668)              # mov r0, sp
    emit16(0x7801)              # ldrb r1, [r0, #0]
    emit16(0x29AA)              # cmp r1, #0xAA
    b_drop2 = len(code)
    emit16(0xD100)              # bne.n drop (patched)
    emit16(0x7881)              # ldrb r1, [r0, #2]   (idx)
    emit16(0x293F)              # cmp r1, #63
    b_drop3 = len(code)
    emit16(0xD800)              # bhi.n drop (patched)
    emit16(0x78C2)              # ldrb r2, [r0, #3]   (chk)
    emit16(0x4051)              # eors r1, r2
    emit16(0x29FF)              # cmp r1, #0xFF
    b_drop4 = len(code)
    emit16(0xD100)              # bne.n drop (patched)

    # Valid dump command: consume 4 bytes from ring buffer (r5->read_idx @ +16)
    emit16(0x692A)              # ldr r2, [r5, #16]
    emit16(0x3204)              # adds r2, #4
    emit16(0x612A)              # str r2, [r5, #16]

    # Save r4, r6, r7, lr? We jump to epilogue 0x080046C4 (add sp,#44; pop {r4-r7,pc}),
    # so save r4-r7 and restore before jumping.
    emit16(0xB4F0)              # push {r4, r5, r6, r7}  (16 bytes; sp[16] is old sp[0])
    emit16(0x4668)              # mov r0, sp
    emit16(0x7C84)              # ldrb r4, [r0, #18]     (old sp[2] = idx)
    emit16(0x7CC5)              # ldrb r5, [r0, #19]     (old sp[3] = ~idx)
    emit16(0xB082)              # sub sp, #8             (temp buffer for 4B hdr & 2B CRC)
    emit16(0x4668)              # mov r0, sp
    emit16(0x2155)              # movs r1, #0x55
    emit16(0x7001)              # strb r1, [r0, #0]
    emit16(0x2104)              # movs r1, #0x04
    emit16(0x7041)              # strb r1, [r0, #1]
    emit16(0x7084)              # strb r4, [r0, #2]
    emit16(0x70C5)              # strb r5, [r0, #3]
    emit16(0x2104)              # movs r1, #4
    emit_bl(UART_SEND)          # uart_send(hdr, 4)

    # r6 = 0x08000000 + (idx << 8)
    emit16(0x2608)              # movs r6, #0x08
    emit16(0x0636)              # lsls r6, r6, #24       (0x08000000)
    emit16(0x0224)              # lsls r4, r4, #8        (idx * 256)
    emit16(0x1936)              # adds r6, r6, r4        (flash addr)
    emit16(0x0030)              # movs r0, r6
    emit16(0x2180)              # movs r1, #128
    emit16(0x0049)              # lsls r1, r1, #1        (256)
    emit_bl(UART_SEND)          # uart_send(flash_addr, 256)

    # CRC16(flash_addr, 256) -> 2 bytes LE
    emit16(0x0030)              # movs r0, r6
    emit16(0x2180)              # movs r1, #128
    emit16(0x0049)              # lsls r1, r1, #1        (256)
    emit_bl(CRC16)              # r0 = crc16
    emit16(0x4669)              # mov r1, sp
    emit16(0x7008)              # strb r0, [r1, #0]
    emit16(0x0A02)              # lsrs r2, r0, #8
    emit16(0x704A)              # strb r2, [r1, #1]
    emit16(0x0008)              # movs r0, r1
    emit16(0x2102)              # movs r1, #2
    emit_bl(UART_SEND)          # uart_send(crc_buf, 2)

    emit16(0xB002)              # add sp, #8
    emit16(0xBCF0)              # pop {r4, r5, r6, r7}
    # Branch to epilogue 0x080046C4 (Thumb bit 1)
    ldr_ep = len(code)
    emit16(0x4800)              # ldr r0, [pc, #imm] (patched)
    emit16(0x4700)              # bx r0

    # drop: branch to 0x080046B4 (Thumb bit 1)
    drop = cur()
    patch_bcond(b_drop1, 0x1, drop)
    patch_bcond(b_drop2, 0x1, drop)
    patch_bcond(b_drop3, 0x8, drop)
    patch_bcond(b_drop4, 0x1, drop)
    ldr_dr = len(code)
    emit16(0x4800)              # ldr r0, [pc, #imm] (patched)
    emit16(0x4700)              # bx r0

    # Word-align literal pool
    if len(code) & 2:
        emit16(0x46C0)          # nop
    lit_ep_addr = cur()
    code.extend(struct.pack("<I", 0x080046C5))
    lit_dr_addr = cur()
    code.extend(struct.pack("<I", 0x080046B5))

    def patch_ldr_lit(pos, target_addr):
        pc_aligned = (stub_addr + pos + 4) & ~3
        diff = target_addr - pc_aligned
        assert diff >= 0 and (diff & 3) == 0 and (diff >> 2) <= 255
        struct.pack_into("<H", code, pos, 0x4800 | (diff >> 2))

    patch_ldr_lit(ldr_ep, lit_ep_addr)
    patch_ldr_lit(ldr_dr, lit_dr_addr)
    return bytes(code)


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


def patch_gauge_bytes(raw_bytes, throttle=19, version=None, date=None, read27=True, header_only=False, dump_bl=False):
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

    if dump_bl:
        patches = [
            (0x08004602, _h(0x2B03, 0xD156), _bl(0x08004602, STUB_ADDR),
             "UART handler hook -> bootloader dump stub (5 Hz stock preserved)"),
        ]
    elif header_only:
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

    if dump_bl:
        stub = _build_dumpbl_stub(STUB_ADDR)
        data.extend(stub)
        new_size = SIZE + len(stub)
        struct.pack_into("<I", data, 0x0C, new_size)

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
    ap.add_argument("--dump-bl", action="store_true", help="keep stock 5 Hz code and add 0xAA 0x04 bootloader dump command")
    a = ap.parse_args()

    try:
        out = patch_gauge_bytes(
            open(a.stock, "rb").read(),
            throttle=a.throttle,
            version=a.version,
            date=a.date,
            read27=not a.no_read27,
            header_only=a.header_only,
            dump_bl=a.dump_bl,
        )
    except ValueError as e:
        sys.exit(f"error: {e}")

    open(a.out, "wb").write(out)
    print(f"written {a.out} ({len(out)} B, md5={hashlib.md5(out).hexdigest()}, hdr_ver={out[4]}.{out[5]}.{out[6]})")


if __name__ == "__main__":
    main()
