#!/usr/bin/env python3
"""Patch stock SigmaStar cs1237.ko to mask IRQs around each 5 us SCLK HIGH pulse.

Why: stock cs1237_irq() runs in a preemptible threaded IRQ (SMP PREEMPT) with zero
IRQ/preemption protection around MDrv_GPIO_Set_High(sclk) -> udelay(5) -> MDrv_GPIO_Set_Low(sclk).
If any Linux IRQ (Wi-Fi, SPI DMA, timer) preempts >100 us while SCLK is HIGH, the CS1237
enters power-down mode and emits bit-shifted / sinc3-settling glitch bursts.

Patch: appends a 40-byte Thumb-2 helper cs1237_sclk_pulse() at the end of .text (0x7b8)
that wraps MDrv_GPIO_Set_High + udelay + MDrv_GPIO_Set_Low in `mrs r8, cpsr; cpsid i; ...;
msr cpsr_c, r8` (~6 us IRQ mask per bit), and replaces the 26-bit loop pulse (0x4de..0x4ef)
and 27th pulse (0x508..0x51b) with PC-relative `bl 0x7b8` calls.

Verified identical stock MD5 across s4u12k_revA/B and m5u_revA/B:
  77367f47c927e6d38be9241c798807df
"""
import hashlib
import struct
import sys

STOCK_MD5 = "77367f47c927e6d38be9241c798807df"

# Exact expected stock bytes at patch sites (sanity guard)
EXP_4DA = bytes.fromhex("20796d00fff7feffe08e08b1bb6898472079fff7feff")
EXP_506 = bytes.fromhex("2079fff7feffe08e10b1214b9b6898472079fff7feff")


def enc_thm_bl(pc_addr: int, target_addr: int) -> bytes:
    """Encode a 32-bit Thumb-2 BL instruction (ARMv7-M/A)."""
    off = target_addr - (pc_addr + 4)
    assert -16777216 <= off <= 16777214 and (off & 1) == 0, f"BL out of range: {off}"
    s = (off >> 24) & 1
    i1 = (off >> 23) & 1
    i2 = (off >> 22) & 1
    j1 = (~(i1 ^ s)) & 1
    j2 = (~(i2 ^ s)) & 1
    imm10 = (off >> 12) & 0x3FF
    imm11 = (off >> 1) & 0x7FF
    hw1 = 0xF000 | (s << 10) | imm10
    hw2 = 0xD000 | (j1 << 13) | (1 << 12) | (j2 << 11) | imm11
    return struct.pack("<HH", hw1, hw2)


def build_helper() -> bytes:
    """40-byte Thumb-2 helper at .text + 0x7b8:
      +0x00: e92d 4100  push.w  {r8, lr}
      +0x04: f3ef 8800  mrs     r8, CPSR
      +0x08: b672       cpsid   i
      +0x0a: 7920       ldrb    r0, [r4, #4]
      +0x0c: f7ff fffe  bl      MDrv_GPIO_Set_High   (reloc at +0x0c -> 0x7c4)
      +0x10: 8ee0       ldrh    r0, [r4, #54]
      +0x12: b108       cbz     r0, +0x18            (pc=0x16 -> target=0x18: imm=(2>>1)=1 -> 0xb108? check!)
      +0x14: 68bb       ldr     r3, [r7, #8]
      +0x16: 4798       blx     r3
      +0x18: 7920       ldrb    r0, [r4, #4]
      +0x1a: f7ff fffe  bl      MDrv_GPIO_Set_Low    (reloc at +0x1a -> 0x7d2)
      +0x1e: f388 8100  msr     CPSR_c, r8
      +0x22: e8bd 8100  pop.w   {r8, pc}
      +0x26: bf00       nop
    """
    # Check CBZ encoding: cbz r0, target where instr is at +0x12, target is +0x18:
    # target = PC + 4 + ZeroExtend(i:imm5:'0') = 0x12 + 4 + (0x18 - 0x16) = 0x16 + 2 -> imm5 = 1 -> 0xb108!
    # Wait: in Thumb-2, cbz at 0x4e4 jumping to 0x4ea had encoding 0xb108 (0x4ea - 0x4e8 = 2 -> imm5 = 1)!
    # Exact match: +0x12 -> +0x18 is +6 bytes (0x18 - (0x12 + 4) = 2), identical to 0x4e4 -> 0x4ea!
    hws = [
        0xE92D, 0x4100,  # +0x00: push.w {r8, lr}
        0xF3EF, 0x8800,  # +0x04: mrs r8, cpsr
        0xB672,          # +0x08: cpsid i
        0x7920,          # +0x0a: ldrb r0, [r4, #4]
        0xF7FF, 0xFFFE,  # +0x0c: bl MDrv_GPIO_Set_High
        0x8EE0,          # +0x10: ldrh r0, [r4, #54]
        0xB108,          # +0x12: cbz r0, +0x18
        0x68BB,          # +0x14: ldr r3, [r7, #8]
        0x4798,          # +0x16: blx r3
        0x7920,          # +0x18: ldrb r0, [r4, #4]
        0xF7FF, 0xFFFE,  # +0x1a: bl MDrv_GPIO_Set_Low
        0xF388, 0x8100,  # +0x1e: msr cpsr_c, r8
        0xE8BD, 0x8100,  # +0x22: pop.w {r8, pc}
        0xBF00,          # +0x26: nop
    ]
    b = b"".join(struct.pack("<H", hw) for hw in hws)
    assert len(b) == 40
    return b


def patch_ko(in_path: str, out_path: str) -> None:
    data = bytearray(open(in_path, "rb").read())
    md5 = hashlib.md5(data).hexdigest()
    if md5 != STOCK_MD5:
        raise SystemExit(f"error: unexpected cs1237.ko MD5 {md5} (expected {STOCK_MD5})")

    # Parse 32-bit LE ELF section headers
    e_shoff, = struct.unpack_from("<I", data, 32)
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", data, 46)
    assert e_shentsize == 40

    def get_sh(i):
        return struct.unpack_from("<IIIIIIIIII", data, e_shoff + i * 40)

    shstr_off = get_sh(e_shstrndx)[4]

    def sh_name(idx):
        p = shstr_off + get_sh(idx)[0]
        e = data.index(0, p)
        return data[p:e].decode("ascii")

    text_idx = rel_idx = None
    for i in range(e_shnum):
        nm = sh_name(i)
        if nm == ".text":
            text_idx = i
        elif nm == ".rel.text":
            rel_idx = i
    assert text_idx is not None and rel_idx is not None

    text_sh = list(get_sh(text_idx))
    text_off, text_sz = text_sh[4], text_sh[5]
    assert text_sz == 0x7B8, f"unexpected .text size 0x{text_sz:x}"

    text = bytearray(data[text_off:text_off + text_sz])
    assert bytes(text[0x4DA:0x4DA + len(EXP_4DA)]) == EXP_4DA, "mismatch at 0x4da"
    assert bytes(text[0x506:0x506 + len(EXP_506)]) == EXP_506, "mismatch at 0x506"

    helper_addr = text_sz  # 0x7b8
    helper = build_helper()

    # Patch 0x4de..0x4ef (18 bytes) -> bl 0x7b8 + 7 nops
    text[0x4DE:0x4F0] = enc_thm_bl(0x4DE, helper_addr) + b"\x00\xbf" * 7
    # Patch 0x508..0x51b (20 bytes) -> bl 0x7b8 + 8 nops
    text[0x508:0x51C] = enc_thm_bl(0x508, helper_addr) + b"\x00\xbf" * 8
    text.extend(helper)

    # Relocate .text to end of file (4-byte aligned) so no other section offsets move
    while len(data) & 3:
        data.append(0)
    new_text_off = len(data)
    data.extend(text)
    text_sh[4] = new_text_off
    text_sh[5] = len(text)
    struct.pack_into("<IIIIIIIIII", data, e_shoff + text_idx * 40, *text_sh)

    # Update .rel.text: move 0x4de -> 0x7c4, 0x4ec -> 0x7d2, drop 0x508 & 0x518
    rel_sh = list(get_sh(rel_idx))
    rel_off, rel_sz = rel_sh[4], rel_sh[5]
    new_rels = bytearray()
    moved = set()
    dropped = set()
    for p in range(rel_off, rel_off + rel_sz, 8):
        r_offset, r_info = struct.unpack_from("<II", data, p)
        if r_offset == 0x4DE:
            r_offset = helper_addr + 0x0C
            moved.add(0x4DE)
        elif r_offset == 0x4EC:
            r_offset = helper_addr + 0x1A
            moved.add(0x4EC)
        elif r_offset in (0x508, 0x518):
            dropped.add(r_offset)
            continue
        new_rels.extend(struct.pack("<II", r_offset, r_info))
    assert moved == {0x4DE, 0x4EC} and dropped == {0x508, 0x518}

    data[rel_off:rel_off + len(new_rels)] = new_rels
    rel_sh[5] = len(new_rels)
    struct.pack_into("<IIIIIIIIII", data, e_shoff + rel_idx * 40, *rel_sh)

    with open(out_path, "wb") as f:
        f.write(data)
    print(f"patched {in_path} -> {out_path} ({len(data)} bytes, md5={hashlib.md5(data).hexdigest()})")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit(f"usage: {sys.argv[0]} <stock_cs1237.ko> <out_cs1237_fix.ko>")
    patch_ko(sys.argv[1], sys.argv[2])
