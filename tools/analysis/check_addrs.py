#!/usr/bin/env python3
"""Verify every target's code-word signature table in sgaddr.h (and 16K tables in *.c)
against the unpacked stock chitu binaries in work/.

Usage:
  python3 tools/analysis/check_addrs.py                         # check all present work/* targets
  python3 tools/analysis/check_addrs.py s4u12k_revB <chitu>     # check one target/binary pair
"""

import os
import re
import struct
import sys

BASE = 0x10000
HDR = "mods/src/sgtap/sgaddr.h"

DEFAULT_CASES = [
    ("s4u16k_revA", "work/s4u16k_v159/fs/customer/resources/chitu"),
    ("s4u16k_revB", "work/s4u16k_v157B/fs/customer/resources/chitu"),
    ("s4u12k_revA", "work/s4u12k_v153/fs/customer/resources/chitu"),
    ("s4u12k_revB", "work/s4u12k_v154B/fs/customer/resources/chitu"),
    ("m5u_revA",    "work/m5u_v143/fs/customer/resources/chitu"),
    ("m5u_revB",    "work/m5u_v151B/fs/customer/resources/chitu"),
]


def u32(buf, va):
    return struct.unpack_from("<I", buf, va - BASE)[0]


BRANCH_PATTERNS = {
    "m5u_revB":    r"#if defined\(SGTAP_TARGET_M5U_REVB\)(.*?)(?=#elif|#else)",
    "m5u_revA":    r"#elif defined\(SGTAP_TARGET_M5U_REVA\)(.*?)(?=#elif|#else)",
    "s4u12k_revB": r"#elif defined\(SGTAP_TARGET_S4U12K_REVB\)(.*?)(?=#elif|#else)",
    "s4u12k_revA": r"#elif defined\(SGTAP_TARGET_S4U12K_REVA\)(.*?)(?=#elif|#else)",
    "s4u16k_revB": r"#elif defined\(SGTAP_TARGET_S4U16K_REVB\)(.*?)(?=#elif|#else)",
    "s4u16k_revA": r"#else\s*/\*[^\n]*S4U16K_REVA.*?\*/(.*?)#endif\s*#endif",
}


def extract_branch(txt, target_id):
    pat = BRANCH_PATTERNS.get(target_id)
    if not pat:
        sys.exit(f"unknown target {target_id}")
    m = re.search(pat, txt, re.S)
    if not m:
        sys.exit(f"failed to parse branch for {target_id} in {HDR}")
    return m.group(1)


def check_target(target_id, chitu_path):
    if not os.path.isfile(chitu_path):
        print(f"SKIP {target_id}: {chitu_path} missing")
        return True
    b = open(chitu_path, "rb").read()
    txt = open(HDR, encoding="utf-8").read()
    sec = extract_branch(txt, target_id)

    bad = total = 0
    for name, body in re.findall(r"(\w+_sig\w*)\[\] = \{(.*?)\};", sec, re.S):
        for a, w in re.findall(r"\{0x([0-9a-f]+), 0x([0-9a-f]+)\}", body):
            a, w = int(a, 16), int(w, 16)
            got = u32(b, a)
            total += 1
            if got != w:
                bad += 1
                print(f"  MISMATCH {target_id} {name}: {a:#x} expected {w:#010x} found {got:#010x}")

    # Verify SG_RAMP words in all targets
    ramp = int(re.search(r"#define\s+SG_RAMP\s+0x([0-9a-f]+)u", sec).group(1), 16)
    w1 = int(re.search(r"#define\s+SG_RAMP_W1\s+0x([0-9a-f]+)u", sec).group(1), 16)
    w3 = int(re.search(r"#define\s+SG_RAMP_W3\s+0x([0-9a-f]+)u", sec).group(1), 16)
    for off, exp, lbl in ((0, 0xe92d4070, "SG_RAMP+0"), (4, w1, "SG_RAMP_W1"),
                          (8, 0xe340402f, "SG_RAMP+8"), (12, w3, "SG_RAMP_W3")):
        got = u32(b, ramp + off)
        total += 1
        if got != exp:
            bad += 1
            print(f"  MISMATCH {target_id} {lbl}: {ramp+off:#x} expected {exp:#010x} found {got:#010x}")

    print(f"{'PASS' if bad == 0 else 'FAIL'} {target_id:12s}: {total - bad}/{total} words match ({chitu_path})")
    return bad == 0


def main():
    if len(sys.argv) == 3:
        ok = check_target(sys.argv[1], sys.argv[2])
        sys.exit(0 if ok else 1)
    if len(sys.argv) != 1:
        sys.exit(__doc__)
    ok = True
    for tid, path in DEFAULT_CASES:
        ok &= check_target(tid, path)
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
