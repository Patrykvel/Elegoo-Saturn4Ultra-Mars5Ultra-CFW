#!/usr/bin/env python3
"""Zero-dependency RFC 8032 Ed25519 signing & verification + CFW package canonicalizer.

Used by:
  - tools/build_mod.sh & tools/build_release_patches.py (sign cfw_update_*.tar.gz & manifest.json)
  - tools/win_builder/core.py (verify manifest.json.sig & OTA bundles inside standalone .exe)
  - Host tests cross-checking mods/src/sgtap/sgverify.c

Canonical message for a CFW WebGUI update package directory (<pkg_dir>):
  1. All lines of MANIFEST except any `SIG_ED25519=...` line, each ending with `\n`
  2. Separator line `---\n`
  3. For each entry `<md5> <mode> <rel>` in FILES.md5 (in file order):
       `<sha256_hex(files/<rel>)> <mode> <rel>\n`
This keeps top-level tar entries unchanged (`MANIFEST`, `FILES.md5`, `files/`) so older
v1.4.x-v1.5.3 printers running legacy `cfw_update.sh` accept signed packages seamlessly.
"""

from __future__ import annotations

import argparse
import hashlib
import os
import secrets
import sys
import tarfile

# Curve25519 / Ed25519 constants (RFC 8032 Section 5.1)
_P = (1 << 255) - 19
_L = (1 << 252) + 27742317777372353535851937790883648493
_D = (-121665 * pow(121666, _P - 2, _P)) % _P
_I = pow(2, (_P - 1) // 4, _P)
_BY = (4 * pow(5, _P - 2, _P)) % _P


def _xrecover(y: int) -> int:
    xx = (y * y - 1) * pow(_D * y * y + 1, _P - 2, _P) % _P
    x = pow(xx, (_P + 3) // 8, _P)
    if (x * x - xx) % _P != 0:
        x = (x * _I) % _P
    if x % 2 != 0:
        x = _P - x
    return x


_BX = _xrecover(_BY)
_B = (_BX % _P, _BY % _P, 1, (_BX * _BY) % _P)
_ZERO = (0, 1, 1, 0)


def _point_add(p: tuple[int, int, int, int], q: tuple[int, int, int, int]) -> tuple[int, int, int, int]:
    x1, y1, z1, t1 = p
    x2, y2, z2, t2 = q
    a = ((y1 - x1) * (y2 - x2)) % _P
    b = ((y1 + x1) * (y2 + x2)) % _P
    c = (2 * _D * t1 * t2) % _P
    d = (2 * z1 * z2) % _P
    e = (b - a) % _P
    f = (d - c) % _P
    g = (d + c) % _P
    h = (b + a) % _P
    return ((e * f) % _P, (g * h) % _P, (f * g) % _P, (e * h) % _P)


def _point_mul(s: int, p: tuple[int, int, int, int]) -> tuple[int, int, int, int]:
    q = _ZERO
    while s > 0:
        if s & 1:
            q = _point_add(q, p)
        p = _point_add(p, p)
        s >>= 1
    return q


def _point_encode(p: tuple[int, int, int, int]) -> bytes:
    x, y, z, _ = p
    zi = pow(z, _P - 2, _P)
    x = (x * zi) % _P
    y = (y * zi) % _P
    bits = y | ((x & 1) << 255)
    return bits.to_bytes(32, "little")


def _point_decode(b: bytes) -> tuple[int, int, int, int]:
    if len(b) != 32:
        raise ValueError("invalid point length")
    raw = int.from_bytes(b, "little")
    y = raw & ((1 << 255) - 1)
    sign = raw >> 255
    if y >= _P:
        raise ValueError("non-canonical y coordinate")
    y2 = (y * y) % _P
    u = (y2 - 1) % _P
    v = (_D * y2 + 1) % _P
    v3 = (v * v * v) % _P
    v7 = (v3 * v3 * v) % _P
    x = (u * v3 * pow((u * v7) % _P, (_P - 5) // 8, _P)) % _P
    vx2 = (v * x * x) % _P
    if vx2 != u:
        if vx2 == (-u) % _P:
            x = (x * _I) % _P
        else:
            raise ValueError("point not on Ed25519 curve")
    if x == 0 and sign == 1:
        raise ValueError("invalid sign bit for x == 0")
    if (x & 1) != sign:
        x = _P - x
    return (x, y, 1, (x * y) % _P)


def _point_equal(p: tuple[int, int, int, int], q: tuple[int, int, int, int]) -> bool:
    x1, y1, z1, _ = p
    x2, y2, z2, _ = q
    return ((x1 * z2 - x2 * z1) % _P == 0) and ((y1 * z2 - y2 * z1) % _P == 0)


def _clamp_scalar(h: bytes) -> int:
    a = bytearray(h[:32])
    a[0] &= 248
    a[31] &= 127
    a[31] |= 64
    return int.from_bytes(a, "little")


def public_key_from_seed(seed: bytes) -> bytes:
    if len(seed) != 32:
        raise ValueError("Ed25519 seed must be 32 bytes")
    h = hashlib.sha512(seed).digest()
    a = _clamp_scalar(h)
    return _point_encode(_point_mul(a, _B))


def generate_keypair() -> tuple[bytes, bytes]:
    seed = secrets.token_bytes(32)
    return seed, public_key_from_seed(seed)


def sign(seed: bytes, message: bytes) -> bytes:
    if len(seed) != 32:
        raise ValueError("Ed25519 seed must be 32 bytes")
    h = hashlib.sha512(seed).digest()
    a = _clamp_scalar(h)
    prefix = h[32:]
    pub = _point_encode(_point_mul(a, _B))
    r = int.from_bytes(hashlib.sha512(prefix + message).digest(), "little") % _L
    r_enc = _point_encode(_point_mul(r, _B))
    k = int.from_bytes(hashlib.sha512(r_enc + pub + message).digest(), "little") % _L
    s = (r + k * a) % _L
    return r_enc + s.to_bytes(32, "little")


def verify(pubkey: bytes, message: bytes, signature: bytes) -> bool:
    if len(pubkey) != 32 or len(signature) != 64:
        return False
    try:
        a_pt = _point_decode(pubkey)
        r_pt = _point_decode(signature[:32])
    except ValueError:
        return False
    s = int.from_bytes(signature[32:], "little")
    if s >= _L:
        return False
    k = int.from_bytes(hashlib.sha512(signature[:32] + pubkey + message).digest(), "little") % _L
    lhs = _point_mul(s, _B)
    rhs = _point_add(r_pt, _point_mul(k, a_pt))
    return _point_equal(lhs, rhs)


def load_hex_key(path: str, expected_len: int) -> bytes:
    raw = open(path, "r", encoding="utf-8").read().strip()
    # Allow comments or whitespace-separated first token
    for line in raw.splitlines():
        s = line.strip()
        if s and not s.startswith("#"):
            raw = s.split()[0]
            break
    data = bytes.fromhex(raw)
    if len(data) != expected_len:
        raise ValueError(f"Expected {expected_len} bytes in {path}, got {len(data)}")
    return data


def _sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _sha256_file(path: str) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while True:
            b = f.read(65536)
            if not b:
                break
            h.update(b)
    return h.hexdigest()


def build_pkg_canonical_from_dir(pkg_dir: str) -> tuple[bytes, str | None]:
    """Build canonical signing message and extract optional SIG_ED25519 hex from a package dir."""
    manifest_path = os.path.join(pkg_dir, "MANIFEST")
    files_md5_path = os.path.join(pkg_dir, "FILES.md5")
    sig_hex: str | None = None
    out_lines: list[str] = []

    with open(manifest_path, "r", encoding="utf-8") as f:
        for line in f:
            line = line.rstrip("\r\n")
            if line.startswith("SIG_ED25519="):
                sig_hex = line.split("=", 1)[1].strip()
                continue
            out_lines.append(line)
    out_lines.append("---")

    with open(files_md5_path, "r", encoding="utf-8") as f:
        for line in f:
            s = line.strip()
            if not s:
                continue
            parts = s.split()
            if len(parts) != 3:
                raise ValueError(f"Malformed FILES.md5 line: {s!r}")
            _, mode, rel = parts
            fp = os.path.join(pkg_dir, "files", rel)
            if not os.path.isfile(fp) or os.path.islink(fp):
                raise FileNotFoundError(f"Missing package file: {rel}")
            out_lines.append(f"{_sha256_file(fp)} {mode} {rel}")

    return ("\n".join(out_lines) + "\n").encode("utf-8"), sig_hex


def verify_ota_tarball(tgz_path: str, pubkey: bytes, allow_unsigned: bool = False) -> tuple[bool, str]:
    """Verify an OTA cfw_update_*.tar.gz directly from tar stream.

    Returns (ok, status) where status is 'signed', 'unsigned', or an error message.
    Invalid/tampered signatures ALWAYS return (False, ...), even when allow_unsigned=True.
    """
    try:
        with tarfile.open(tgz_path, "r:gz") as tf:
            members = {m.name.lstrip("./"): m for m in tf.getmembers()}
            if "MANIFEST" not in members or "FILES.md5" not in members:
                return False, "MANIFEST or FILES.md5 missing from archive"
            mf_f = tf.extractfile(members["MANIFEST"])
            fm_f = tf.extractfile(members["FILES.md5"])
            if mf_f is None or fm_f is None:
                return False, "cannot read MANIFEST or FILES.md5"
            mf_txt = mf_f.read().decode("utf-8")
            fm_txt = fm_f.read().decode("utf-8")

            sig_hex: str | None = None
            out_lines: list[str] = []
            for line in mf_txt.splitlines():
                line = line.rstrip("\r\n")
                if line.startswith("SIG_ED25519="):
                    sig_hex = line.split("=", 1)[1].strip()
                    continue
                out_lines.append(line)
            out_lines.append("---")

            for line in fm_txt.splitlines():
                s = line.strip()
                if not s:
                    continue
                parts = s.split()
                if len(parts) != 3:
                    return False, f"malformed FILES.md5 entry: {s!r}"
                _, mode, rel = parts
                key = f"files/{rel}"
                m = members.get(key)
                if m is None or not m.isfile():
                    return False, f"missing file in archive: {rel}"
                rf = tf.extractfile(m)
                if rf is None:
                    return False, f"unreadable file in archive: {rel}"
                out_lines.append(f"{_sha256_bytes(rf.read())} {mode} {rel}")

            if not sig_hex:
                if allow_unsigned:
                    return True, "unsigned"
                return False, "unsigned OTA bundle (missing SIG_ED25519 in MANIFEST)"

            try:
                sig_bytes = bytes.fromhex(sig_hex)
            except ValueError:
                return False, "malformed SIG_ED25519 hex in MANIFEST"
            msg = ("\n".join(out_lines) + "\n").encode("utf-8")
            if not verify(pubkey, msg, sig_bytes):
                return False, "Ed25519 signature verification FAILED"
            return True, "signed"
    except Exception as e:
        return False, f"OTA verification error: {e}"


def _selftest() -> None:
    # RFC 8032 Section 7.1 Test Vectors 1, 2, 3
    vectors = [
        (
            "9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60",
            "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a",
            "",
            "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e06522490155"
            "5fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b",
        ),
        (
            "4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb",
            "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c",
            "72",
            "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da"
            "085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00",
        ),
        (
            "c5aa8df43f9f837bedb7442f31dcb7b166d38535076f094b85ce3a2e0b4458f7",
            "fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025",
            "af82",
            "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac"
            "18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a",
        ),
    ]
    for idx, (seed_h, pub_h, msg_h, sig_h) in enumerate(vectors, 1):
        seed = bytes.fromhex(seed_h)
        pub = bytes.fromhex(pub_h)
        msg = bytes.fromhex(msg_h)
        sig = bytes.fromhex(sig_h)
        assert public_key_from_seed(seed) == pub, f"vec {idx} pubkey mismatch"
        assert sign(seed, msg) == sig, f"vec {idx} sign mismatch"
        assert verify(pub, msg, sig), f"vec {idx} verify failed"
        bad = bytearray(sig)
        bad[0] ^= 1
        assert not verify(pub, msg, bytes(bad)), f"vec {idx} tampered sig accepted"
        assert not verify(pub, msg + b"\x00", sig), f"vec {idx} tampered msg accepted"
    print("RFC 8032 Ed25519 self-test PASS (3/3 vectors)")


def main() -> None:
    ap = argparse.ArgumentParser(description="Ed25519 release signing tool")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_kg = sub.add_parser("keygen", help="Generate a new Ed25519 keypair")
    p_kg.add_argument("priv_out", help="Private seed output path (mode 600, git-ignored)")
    p_kg.add_argument("pub_out", help="Public key output path (64 hex chars)")

    p_pk = sub.add_parser("pubkey", help="Print public key hex from private seed")
    p_pk.add_argument("priv_key")

    p_sf = sub.add_parser("sign-file", help="Sign a file into <sig_out> (128 hex chars)")
    p_sf.add_argument("priv_key")
    p_sf.add_argument("target_file")
    p_sf.add_argument("sig_out")

    p_vf = sub.add_parser("verify-file", help="Verify a file signature")
    p_vf.add_argument("pub_key")
    p_vf.add_argument("sig_file")
    p_vf.add_argument("target_file")

    p_sp = sub.add_parser("sign-pkg", help="Append SIG_ED25519=... to <pkg_dir>/MANIFEST")
    p_sp.add_argument("priv_key")
    p_sp.add_argument("pkg_dir")

    p_vp = sub.add_parser("verify-pkg", help="Verify <pkg_dir>/MANIFEST SIG_ED25519")
    p_vp.add_argument("pub_key")
    p_vp.add_argument("pkg_dir")

    sub.add_parser("selftest", help="Run RFC 8032 Ed25519 test vectors")

    args = ap.parse_args()
    if args.cmd == "selftest":
        _selftest()
    elif args.cmd == "keygen":
        seed, pub = generate_keypair()
        os.makedirs(os.path.dirname(os.path.abspath(args.priv_out)), exist_ok=True)
        os.makedirs(os.path.dirname(os.path.abspath(args.pub_out)), exist_ok=True)
        fd = os.open(args.priv_out, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
        with os.fdopen(fd, "w", encoding="utf-8") as f:
            f.write(seed.hex() + "\n")
        with open(args.pub_out, "w", encoding="utf-8") as f:
            f.write(pub.hex() + "\n")
        print(f"Generated Ed25519 keypair: priv={args.priv_out} (0600) pub={args.pub_out} ({pub.hex()})")
    elif args.cmd == "pubkey":
        seed = load_hex_key(args.priv_key, 32)
        print(public_key_from_seed(seed).hex())
    elif args.cmd == "sign-file":
        seed = load_hex_key(args.priv_key, 32)
        msg = open(args.target_file, "rb").read()
        sig = sign(seed, msg)
        with open(args.sig_out, "w", encoding="utf-8") as f:
            f.write(sig.hex() + "\n")
    elif args.cmd == "verify-file":
        pub = load_hex_key(args.pub_key, 32)
        sig = load_hex_key(args.sig_file, 64)
        msg = open(args.target_file, "rb").read()
        if not verify(pub, msg, sig):
            sys.exit("Ed25519 signature verification FAILED")
    elif args.cmd == "sign-pkg":
        seed = load_hex_key(args.priv_key, 32)
        msg, _ = build_pkg_canonical_from_dir(args.pkg_dir)
        sig = sign(seed, msg)
        mpath = os.path.join(args.pkg_dir, "MANIFEST")
        lines = [l.rstrip("\r\n") for l in open(mpath, "r", encoding="utf-8") if not l.startswith("SIG_ED25519=")]
        lines.append(f"SIG_ED25519={sig.hex()}")
        with open(mpath, "w", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n")
    elif args.cmd == "verify-pkg":
        pub = load_hex_key(args.pub_key, 32)
        msg, sig_hex = build_pkg_canonical_from_dir(args.pkg_dir)
        if not sig_hex:
            sys.exit(2)
        try:
            sig = bytes.fromhex(sig_hex)
        except ValueError:
            sys.exit(1)
        if not verify(pub, msg, sig):
            sys.exit(1)


if __name__ == "__main__":
    main()
