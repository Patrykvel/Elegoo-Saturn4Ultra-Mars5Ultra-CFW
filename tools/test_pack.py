#!/usr/bin/env python3
"""Host unit tests for tools/pack_common.py, tools/pack.py, and tools/win_builder/core.py."""

from __future__ import annotations

import hashlib
import json
import os
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOLS_DIR = os.path.join(REPO_ROOT, "tools")
WIN_DIR = os.path.join(TOOLS_DIR, "win_builder")
for _p in (TOOLS_DIR, WIN_DIR):
    if _p not in sys.path:
        sys.path.insert(0, _p)

import core as wb_core  # noqa: E402
import pack_common  # noqa: E402


def make_fake_ubifs(lebs: int = 2, fmt_version: int = 4, min_io: int = 2048, fill: int = 0xAA) -> bytes:
    """Create a minimal synthetic UBIFS blob with a valid superblock node header."""
    buf = bytearray([fill] * (lebs * pack_common.LEB_SIZE))
    struct.pack_into("<IIQIB", buf, 0, 0x06101831, 0, 1, 4096, pack_common.SB_NODE)
    struct.pack_into(
        "<2xBBIIIIIQIIIIIIIH",
        buf,
        24,
        0, 0, 0,
        min_io,
        pack_common.LEB_SIZE,
        lebs,
        lebs + 4,
        0, 0, 0, 0, 0, 0, 0,
        fmt_version,
        1,
    )
    return bytes(buf)


def make_synthetic_stock_image(cust_payload: bytes) -> tuple[bytes, dict]:
    """Build a synthetic SigmaStar ChituUpgrade.bin with cis (2 chunks), uboot, set_partition, customer."""
    cis0 = b"CIS0" * 256
    cis1 = b"CIS1" * 256
    uboot = b"UBOT" * 512
    alignment = 0x1000

    off_cis0 = pack_common.HEADER_SIZE
    sz_cis0 = len(cis0) + 8
    off_cis1 = pack_common.align(off_cis0 + sz_cis0, alignment)
    sz_cis1 = len(cis1) + 8
    off_uboot = pack_common.align(off_cis1 + sz_cis1, alignment)
    sz_uboot = len(uboot) + 8
    off_cust = pack_common.align(off_uboot + sz_uboot, alignment)
    sz_cust = len(cust_payload) + 8
    data_end = pack_common.align(off_cust + sz_cust, alignment)

    vol_limit = 4 * pack_common.LEB_SIZE
    script = (
        "#upgrade_bin_version=V9.9.9\n"
        "# File Partition: set_partition.es\n"
        f"ubi create customer {vol_limit:#x}\n"
        "# File Partition: cis.es\n"
        f"fatload usb 0 0x21000000 $(UpgradeImage) {sz_cis0:#x} {off_cis0:#x}\n"
        f"fatload usb 0 0x21000000 $(UpgradeImage) {sz_cis1:#x} {off_cis1:#x}\n"
        "# File Partition: uboot.es\n"
        f"fatload usb 0 0x21000000 $(UpgradeImage) {sz_uboot:#x} {off_uboot:#x}\n"
        "# File Partition: customer.es\n"
        f"fatload usb 0 0x21000000 $(UpgradeImage) {sz_cust:#x} {off_cust:#x}\n"
        f"crccheck 0x21000000 {sz_cust:#x}\n"
        f"ubi write 0x21000000 customer {len(cust_payload):#x}\n"
        "# File Partition: set_config.es\n"
        "setenv cbd_board_name zhinengpai-test\n"
        "saveenv\n"
        "%\n"
    ).encode("ascii")

    img = bytearray(b"\xff" * data_end)
    img[:len(script)] = script
    for off, blob in ((off_cis0, cis0), (off_cis1, cis1), (off_uboot, uboot), (off_cust, cust_payload)):
        img[off:off + len(blob) + 8] = blob + (b"%08x" % zlib.crc32(blob))
    img += pack_common.FOOTER_MAGIC + script[:16]
    raw = bytes(img)

    chunks = [
        {"name": "cis_0", "section": "cis", "file": "chunks/cis_0.bin", "offset": off_cis0, "size": sz_cis0,
         "payload_size": len(cis0), "type": "raw", "sha256": hashlib.sha256(cis0).hexdigest()},
        {"name": "cis_1", "section": "cis", "file": "chunks/cis_1.bin", "offset": off_cis1, "size": sz_cis1,
         "payload_size": len(cis1), "type": "raw", "sha256": hashlib.sha256(cis1).hexdigest()},
        {"name": "uboot", "section": "uboot", "file": "chunks/uboot.bin", "offset": off_uboot, "size": sz_uboot,
         "payload_size": len(uboot), "type": "raw", "sha256": hashlib.sha256(uboot).hexdigest()},
        {"name": "customer", "section": "customer", "file": "chunks/customer.bin", "offset": off_cust, "size": sz_cust,
         "payload_size": len(cust_payload), "type": "ubifs", "sha256": hashlib.sha256(cust_payload).hexdigest()},
    ]
    meta = {
        "script": script,
        "blobs": {"cis_0": cis0, "cis_1": cis1, "uboot": uboot, "customer": cust_payload},
        "manifest": {
            "header_size": pack_common.HEADER_SIZE,
            "align": alignment,
            "source_md5": hashlib.md5(raw).hexdigest(),
            "chunks": chunks,
        },
    }
    return raw, meta


class PackTests(unittest.TestCase):
    def test_protected_sets(self) -> None:
        for name in ("cis", "cis_0", "cis_1", "ipl", "ipl_cust", "uboot", "set_partition", "set_config"):
            self.assertTrue(pack_common.is_protected_chunk(name), f"{name} must be protected")
        self.assertFalse(pack_common.is_protected_chunk("customer"))
        self.assertTrue(pack_common.is_protected_section("uboot"))
        self.assertTrue(pack_common.is_protected_section("set_config"))
        self.assertFalse(pack_common.is_protected_section("customer"))

    def test_parse_chunks_multi_and_single(self) -> None:
        cust = make_fake_ubifs(lebs=2)
        _, meta = make_synthetic_stock_image(cust)
        chunks = pack_common.parse_chunks(meta["script"].decode("ascii"))
        self.assertEqual([c["name"] for c in chunks], ["cis_0", "cis_1", "uboot", "customer"])
        self.assertEqual(chunks[-1]["section"], "customer")
        self.assertEqual(chunks[-1]["size"], len(cust) + 8)

    def test_verify_ubifs_superblock_guards(self) -> None:
        good = make_fake_ubifs(lebs=2, fmt_version=4)
        info = pack_common.verify_ubifs_superblock(good, 4 * pack_common.LEB_SIZE)
        self.assertEqual(info["fmt_version"], 4)

        with self.assertRaises(ValueError):
            pack_common.verify_ubifs_superblock(b"BAD!" + good[4:], 4 * pack_common.LEB_SIZE)
        with self.assertRaises(ValueError):
            pack_common.verify_ubifs_superblock(good + b"\x00", 4 * pack_common.LEB_SIZE)
        with self.assertRaises(ValueError):
            pack_common.verify_ubifs_superblock(good, pack_common.LEB_SIZE)
        with self.assertRaises(ValueError):
            pack_common.verify_ubifs_superblock(make_fake_ubifs(lebs=2, fmt_version=5), 4 * pack_common.LEB_SIZE)
        with self.assertRaises(ValueError):
            pack_common.verify_ubifs_superblock(make_fake_ubifs(lebs=2, min_io=4096), 4 * pack_common.LEB_SIZE)

    def test_pack_py_and_core_repack_match_byte_for_byte(self) -> None:
        orig_cust = make_fake_ubifs(lebs=2, fill=0xAA)
        new_cust = make_fake_ubifs(lebs=3, fill=0x55)
        stock_bytes, meta = make_synthetic_stock_image(orig_cust)

        core_out = wb_core.repack_customer_only(stock_bytes, new_cust)

        with tempfile.TemporaryDirectory() as td:
            os.makedirs(os.path.join(td, "chunks"), exist_ok=True)
            with open(os.path.join(td, "script.txt"), "wb") as f:
                f.write(meta["script"])
            with open(os.path.join(td, "manifest.json"), "w", encoding="utf-8") as f:
                json.dump(meta["manifest"], f)
            for name, blob in meta["blobs"].items():
                with open(os.path.join(td, "chunks", f"{name}.bin"), "wb") as f:
                    f.write(blob)
            new_cust_path = os.path.join(td, "new_customer.ubifs")
            with open(new_cust_path, "wb") as f:
                f.write(new_cust)
            pack_out_path = os.path.join(td, "out.bin")

            r = subprocess.run(
                [sys.executable, os.path.join(TOOLS_DIR, "pack.py"), td, pack_out_path,
                 "--only", "customer", "--replace", f"customer={new_cust_path}"],
                capture_output=True, text=True, check=True,
            )
            self.assertIn("customer", r.stdout)
            with open(pack_out_path, "rb") as f:
                pack_out = f.read()

            # Must refuse boot-critical replacements & --only sections
            bad_rep = subprocess.run(
                [sys.executable, os.path.join(TOOLS_DIR, "pack.py"), td, pack_out_path,
                 "--replace", f"uboot={new_cust_path}"],
                capture_output=True, text=True,
            )
            self.assertNotEqual(bad_rep.returncode, 0)
            bad_only = subprocess.run(
                [sys.executable, os.path.join(TOOLS_DIR, "pack.py"), td, pack_out_path,
                 "--only", "uboot"],
                capture_output=True, text=True,
            )
            self.assertNotEqual(bad_only.returncode, 0)

        self.assertEqual(core_out, pack_out, "core.repack_customer_only must match pack.py byte-for-byte")
        out_script, _, _ = wb_core.parse_script_header(core_out)
        self.assertIn("# File Partition: customer.es", out_script)
        for forbidden in ("cis.es", "uboot.es", "set_partition.es", "set_config.es"):
            self.assertNotIn(forbidden, out_script)


if __name__ == "__main__":
    unittest.main()
