#!/usr/bin/env python3
"""Shared SigmaStar/Chitu ChituUpgrade.bin constants, safety sets, and helpers.

Used by both tools/pack.py (Linux CLI packer) and tools/win_builder/core.py
(Windows CFW Builder) so boot-critical protection rules and script rewriting
cannot diverge.
"""

from __future__ import annotations

import re
import struct

HEADER_SIZE = 0x4000
CRC_LEN = 8
LEB_SIZE = 126976
SCRIPT_MAX = 4096
FOOTER_MAGIC = b"12345678"
UBIFS_MAGIC = b"\x31\x18\x10\x06"
SB_NODE = 6

# Boot-critical partition sections & chunk names that must NEVER be modified or
# included in customer-only update images.
PROTECTED_SECTIONS = frozenset({"cis", "set_partition", "ipl", "ipl_cust", "uboot", "set_config"})
PROTECTED_CHUNKS = frozenset({"cis", "cis_0", "cis_1", "ipl", "ipl_cust", "uboot"})

FATLOAD_RE = re.compile(
    r"(fatload usb 0 0x[0-9a-fA-F]+ \$\(UpgradeImage\) )(0x[0-9a-fA-F]+) (0x[0-9a-fA-F]+)"
)
FATLOAD_PARSE_RE = re.compile(
    r"fatload usb 0 (0x[0-9a-fA-F]+) \$\(UpgradeImage\) (0x[0-9a-fA-F]+) (0x[0-9a-fA-F]+)"
)
PARTITION_RE = re.compile(r"^# File Partition: (\S+)")


def align(n: int, a: int) -> int:
    return (n + a - 1) // a * a


def hex_like(old_token: str, value: int) -> str:
    """Format value as hex using the same letter case as old_token."""
    s = "%x" % value
    return "0x" + (s.upper() if old_token[2:] != old_token[2:].lower() else s)


def split_sections(lines: list[str]) -> list[tuple[str | None, list[str]]]:
    """Split script lines into [(section_name or None for header, [lines])]."""
    sections: list[tuple[str | None, list[str]]] = [(None, [])]
    for line in lines:
        m = PARTITION_RE.match(line)
        if m:
            sections.append((m.group(1).removesuffix(".es"), []))
        sections[-1][1].append(line)
    return sections


def replace_size_tokens(line: str, old_size: int, new_size: int) -> str:
    """Replace hex tokens equal to old_size (any case) by new_size, keeping case style."""
    def sub(m: re.Match[str]) -> str:
        tok = m.group(0)
        return hex_like(tok, new_size) if int(tok, 16) == old_size else tok

    return re.sub(r"0x[0-9a-fA-F]+", sub, line)


def parse_chunks(script: str) -> list[dict]:
    """Parse fatload chunk entries from a SigmaStar U-Boot upgrade script."""
    chunks: list[dict] = []
    section: str | None = None
    for lineno, line in enumerate(script.splitlines()):
        m = PARTITION_RE.match(line)
        if m:
            section = m.group(1).removesuffix(".es")
            continue
        m = FATLOAD_PARSE_RE.search(line)
        if m:
            chunks.append({
                "section": section,
                "load_addr": m.group(1),
                "size": int(m.group(2), 16),
                "offset": int(m.group(3), 16),
                "script_line": lineno,
            })
    counts: dict[str | None, int] = {}
    for c in chunks:
        counts[c["section"]] = counts.get(c["section"], 0) + 1
    seen: dict[str | None, int] = {}
    for c in chunks:
        s = c["section"]
        if counts[s] > 1:
            c["name"] = f"{s}_{seen.get(s, 0)}"
            seen[s] = seen.get(s, 0) + 1
        else:
            c["name"] = s
    return chunks


def is_protected_chunk(name: str) -> bool:
    if name in PROTECTED_CHUNKS or name in PROTECTED_SECTIONS:
        return True
    base = name.rsplit("_", 1)[0] if "_" in name else name
    return base in PROTECTED_SECTIONS


def is_protected_section(name: str | None) -> bool:
    return name in PROTECTED_SECTIONS


def verify_ubifs_superblock(ubifs_bytes: bytes, max_vol_bytes: int) -> dict:
    """Validate UBIFS magic, LEB alignment, volume limit, and Linux 4.9 fmt_version=4."""
    if len(ubifs_bytes) < 4096 or ubifs_bytes[:4] != UBIFS_MAGIC:
        raise ValueError("Generated customer volume is not a valid UBIFS image")
    if len(ubifs_bytes) % LEB_SIZE != 0:
        raise ValueError(f"UBIFS size {len(ubifs_bytes)} is not a multiple of LEB size {LEB_SIZE}")
    if len(ubifs_bytes) > max_vol_bytes:
        raise ValueError(f"UBIFS size {len(ubifs_bytes):#x} exceeds UBI volume limit {max_vol_bytes:#x}")
    _magic, _crc, _sqnum, _len, node_type = struct.unpack_from("<IIQIB", ubifs_bytes, 0)
    if node_type != SB_NODE:
        raise ValueError("UBIFS superblock node missing at offset 0")
    (
        _kh, _kf, _flags, min_io, leb_size, leb_cnt, max_leb_cnt,
        _bud, _log, _lpt, _orph, _jh, _fan, _lsave, fmt_version, default_compr,
    ) = struct.unpack_from("<2xBBIIIIIQIIIIIIIH", ubifs_bytes, 24)
    if fmt_version != 4:
        raise ValueError(f"Unsafe UBIFS fmt_version={fmt_version} (kernel 4.9 requires fmt_version=4)")
    if min_io != 2048 or leb_size != LEB_SIZE:
        raise ValueError(f"Unexpected UBIFS geometry: min_io={min_io}, leb_size={leb_size}")
    return {
        "fmt_version": fmt_version,
        "leb_cnt": leb_cnt,
        "max_leb_cnt": max_leb_cnt,
        "default_compr": default_compr,
    }
