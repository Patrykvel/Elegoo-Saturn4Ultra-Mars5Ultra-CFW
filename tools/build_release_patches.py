#!/usr/bin/env python3
"""Generate verified SGPATCH1 binary delta patches for the Windows CFW Builder.

Runs `tools/build_mod.sh` for each unpacked stock target in `work/`, computes the
compact `.sgpatch` binary delta (`raw/customer.bin` -> `customer.ubifs`), copies
the WebGUI update bundle (`cfw_update_<target>.tar.gz`), writes `manifest.json`,
and performs a strict byte-for-byte round-trip verification using the exact
pure-Python builder (`tools/win_builder/core.py`) that ships inside the `.exe`.

Usage (on Linux / WSL):
  python3 tools/build_release_patches.py --release-tag v1.2.0 --release 1
  python3 tools/build_release_patches.py --release-tag dev-test --release 0

Output directory (default: `build/win_patches`):
  manifest.json
  s4u16k_revA.sgpatch
  s4u16k_revB.sgpatch
  s4u12k_revA.sgpatch
  s4u12k_revB.sgpatch
  cfw_update_<target>.tar.gz

None of the generated `.sgpatch` files contain copyrighted Elegoo binaries; they
require the user's own stock `ChituUpgrade.bin` fetched from their printer.
"""

import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import zipfile

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOLS_DIR = os.path.join(REPO_ROOT, "tools")
sys.path.insert(0, TOOLS_DIR)

import delta  # noqa: E402
import ed25519  # noqa: E402
import targets  # noqa: E402
from win_builder import core  # noqa: E402


DEFAULT_WORK_CANDIDATES = [
    ("work/s4u16k_v159", "work/s4u16k_v1.5.9.bin"),
    ("work/s4u16k_v157B", "work/s4u16k_v1.5.7B.bin"),
    ("work/s4u12k_v153", "work/s4u12k_v1.5.3.bin"),
    ("work/s4u12k_v154B", "work/s4u12k_v1.5.4B.bin"),
    ("work/m5u_v143", "work/m5u_v1.4.3.bin"),
    ("work/m5u_v151B", "work/m5u_v1.5.1B.bin"),
]


def default_release_tag() -> str:
    """Derive default release tag (e.g. 'v1.35') from mods/customer/mod/VERSION."""
    import re
    ver_path = os.path.join(REPO_ROOT, "mods", "customer", "mod", "VERSION")
    if os.path.isfile(ver_path):
        txt = open(ver_path, encoding="utf-8").read()
        m = re.search(r"RELEASE\s+V([0-9][0-9.]*)", txt, re.IGNORECASE)
        if m:
            return f"v{m.group(1)}"
    return "v1.35"


def sha256_file(path: str) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while True:
            b = f.read(262144)
            if not b:
                break
            h.update(b)
    return h.hexdigest()


def md5_file(path: str) -> str:
    h = hashlib.md5()
    with open(path, "rb") as f:
        while True:
            b = f.read(262144)
            if not b:
                break
            h.update(b)
    return h.hexdigest()


def find_stock_bin(work_dir: str, stock_md5: str, hint_bin: str | None = None) -> str | None:
    """Locate the original stock .bin file matching stock_md5 for full round-trip test."""
    candidates = []
    if hint_bin:
        candidates.append(os.path.join(REPO_ROOT, hint_bin))
    work_root = os.path.join(REPO_ROOT, "work")
    if os.path.isdir(work_root):
        for name in sorted(os.listdir(work_root)):
            if name.endswith(".bin"):
                candidates.append(os.path.join(work_root, name))
    seen = set()
    for c in candidates:
        c = os.path.abspath(c)
        if c in seen or not os.path.isfile(c):
            continue
        seen.add(c)
        if md5_file(c) == stock_md5:
            return c
    return None


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--release-tag", default=None, help="Release tag/prefix for build names (default: auto from mods/customer/mod/VERSION)")
    ap.add_argument("--out-dir", default="build/win_patches", help="Output directory for patches and manifest.json")
    ap.add_argument("--release", type=int, choices=(0, 1), default=1,
                    help="1 = use mods/release/shadow (public release), 0 = use mods/customer/mod/shadow (dev)")
    ap.add_argument("--default-password-hint", default="Set your own password on first WebGUI visit (root is locked by default)",
                    help="Non-secret note displayed to users in the Windows builder after flashing")
    ap.add_argument("--sign-key", default=None, help="Ed25519 signing seed file (default: CFW_SIGN_KEY or mods/release/cfw_sign.key)")
    ap.add_argument("--allow-unsigned", action="store_true", help="Dev-only: allow building without Ed25519 signing key")
    ap.add_argument("--preset", type=int, default=6, help="LZMA compression preset for .sgpatch (0-9, default 6)")
    ap.add_argument("--jobs", "-j", type=int, default=0,
                    help="Parallel build workers (default: auto = min(6, cpu_count); 1 = sequential)")
    ap.add_argument("--targets", nargs="*", help="Optional subset of target IDs to build (default: all unpacked in work/)")
    ap.add_argument("--bundle-release", action="store_true",
                    help="Also package win_patches.zip + 6x cfw_update_<target>.tar.gz + MD5SUMS into out/release_<tag>/ ready for gh release create")
    args = ap.parse_args()
    if not args.release_tag:
        args.release_tag = default_release_tag()
    jobs = args.jobs if args.jobs > 0 else min(6, os.cpu_count() or 4)

    out_dir = os.path.join(REPO_ROOT, args.out_dir) if not os.path.isabs(args.out_dir) else args.out_dir
    os.makedirs(out_dir, exist_ok=True)

    ver_path = os.path.join(REPO_ROOT, "mods", "customer", "mod", "VERSION")
    cfw_version = open(ver_path, encoding="utf-8").read().strip() if os.path.isfile(ver_path) else args.release_tag

    # Discover unpacked stock trees in work/
    found_trees = []
    for wrel, hint_bin in DEFAULT_WORK_CANDIDATES:
        wpath = os.path.join(REPO_ROOT, wrel)
        if not os.path.isdir(os.path.join(wpath, "fs", "customer")):
            continue
        t = targets.detect_target(wpath)
        if args.targets and t["id"] not in args.targets:
            continue
        found_trees.append((wrel, wpath, hint_bin, t))

    if not found_trees:
        sys.exit("No unpacked stock firmware trees found in work/. Run tools/unpack.py first.")

    safe_tag = "".join(c if c.isalnum() or c in "._-" else "_" for c in args.release_tag)
    sign_key_path = args.sign_key or os.environ.get("CFW_SIGN_KEY") or os.path.join(REPO_ROOT, "mods", "release", "cfw_sign.key")
    sign_seed: bytes | None = None
    if os.path.isfile(sign_key_path):
        sign_seed = ed25519.load_hex_key(sign_key_path, 32)
        pub_hex = ed25519.public_key_from_seed(sign_seed).hex()
        if pub_hex != core.CFW_RELEASE_PUBKEY_HEX:
            sys.exit(f"Signing key {sign_key_path} pubkey ({pub_hex}) does not match core.CFW_RELEASE_PUBKEY_HEX ({core.CFW_RELEASE_PUBKEY_HEX})")
    elif args.release == 1 and not args.allow_unsigned:
        sys.exit(f"Ed25519 signing key missing ({sign_key_path}). Generate with tools/ed25519.py keygen or pass --allow-unsigned for dev.")
    print_lock = threading.Lock()
    t_total = time.monotonic()

    with tempfile.TemporaryDirectory(prefix="rel_shared_") as shared_tmp:
        # Pre-build shared target-independent artifacts once (WebGUI + sgcam)
        prebuilt_www = os.path.join(shared_tmp, "www")
        os.makedirs(prebuilt_www, exist_ok=True)
        if os.path.isdir(os.path.join(REPO_ROOT, "mods", "src", "www")):
            subprocess.run([sys.executable, os.path.join(REPO_ROOT, "tools", "build_www.py")],
                           cwd=REPO_ROOT, check=True)
            subprocess.run([sys.executable, os.path.join(REPO_ROOT, "tools", "minify_www.py"),
                            "--gz-stub",
                            os.path.join(REPO_ROOT, "mods", "customer", "mod", "www", "index.html"),
                            prebuilt_www],
                           cwd=REPO_ROOT, check=True)

        prebuilt_sgcam_dir = os.path.join(shared_tmp, "sgcam")
        sgcam_env = dict(os.environ, WORK=found_trees[0][0], SGCAM_OUT=prebuilt_sgcam_dir)
        subprocess.run(["bash", os.path.join(REPO_ROOT, "tools", "build_sgcam.sh")],
                       cwd=REPO_ROOT, env=sgcam_env, check=True, stdout=subprocess.DEVNULL)
        prebuilt_sgcam = os.path.join(prebuilt_sgcam_dir, "sgcam.stripped")

        prebuilt_sgverify_dir = os.path.join(shared_tmp, "sgverify")
        sgverify_env = dict(os.environ, WORK=found_trees[0][0], SGVERIFY_OUT=prebuilt_sgverify_dir)
        subprocess.run(["bash", os.path.join(REPO_ROOT, "tools", "build_sgverify.sh")],
                       cwd=REPO_ROOT, env=sgverify_env, check=True, stdout=subprocess.DEVNULL)
        prebuilt_sgverify = os.path.join(prebuilt_sgverify_dir, "sgverify.stripped")

        print(f"Shared WebGUI + sgcam + sgverify ready in {time.monotonic() - t_total:.1f}s; building {len(found_trees)} targets with jobs={jobs}")

        def run_build_mod(build_name: str, env: dict) -> str:
            res = subprocess.run(
                ["bash", os.path.join(REPO_ROOT, "tools", "build_mod.sh"), build_name],
                cwd=REPO_ROOT,
                env=env,
                capture_output=True,
                text=True,
            )
            if res.returncode != 0:
                raise RuntimeError(
                    f"build_mod.sh {build_name} failed (rc={res.returncode}):\n{res.stdout}\n{res.stderr}"
                )
            return res.stdout

        def build_base_target(item: tuple) -> tuple[str, dict, bytes, str, str]:
            wrel, wpath, hint_bin, t = item
            tid = t["id"]
            build_name = f"rel_{safe_tag}_{tid}_normal"
            env = dict(
                os.environ,
                WORK=wrel,
                VARIANT="normal",
                RELEASE=str(args.release),
                CFW_VER=safe_tag,
                CFW_SIGN_KEY=sign_key_path if sign_seed is not None else "",
                ALLOW_UNSIGNED="1" if args.allow_unsigned else "0",
                GAUGE40="0",
                PREBUILT_WWW_DIR=prebuilt_www,
                PREBUILT_SGCAM=prebuilt_sgcam,
                PREBUILT_SGVERIFY=prebuilt_sgverify,
                SKIP_GLOBAL_MD5="1",
            )
            log_out = run_build_mod(build_name, env)

            stock_cust_path = os.path.join(wpath, "raw", "customer.bin")
            mod_cust_path = os.path.join(REPO_ROOT, "build", "mod", build_name, "customer.ubifs")
            out_bin_path = os.path.join(REPO_ROOT, "out", build_name, "ChituUpgrade.bin")
            web_tgz_name = f"cfw_update_{tid}_{safe_tag}.tar.gz"
            web_tgz_path = os.path.join(REPO_ROOT, "out", build_name, web_tgz_name)
            base_sgtap = os.path.join(REPO_ROOT, "build", "mod", build_name, "extra", "mod", "libsgtap.so")

            stock_cust = open(stock_cust_path, "rb").read()
            mod_cust = open(mod_cust_path, "rb").read()

            t0 = time.monotonic()
            patch_bytes = delta.create_bytes(stock_cust, mod_cust, preset=args.preset)
            patch_name = f"{tid}.sgpatch"
            patch_path = os.path.join(out_dir, patch_name)
            with open(patch_path, "wb") as f:
                f.write(patch_bytes)
            dt = time.monotonic() - t0

            web_tgz_dest = None
            if os.path.isfile(web_tgz_path):
                web_tgz_dest = web_tgz_name
                shutil.copy2(web_tgz_path, os.path.join(out_dir, web_tgz_dest))

            stock_bin_path = find_stock_bin(wpath, t["stock_md5"], hint_bin)
            if not stock_bin_path:
                raise RuntimeError(
                    f"Stock .bin for {tid} (MD5 {t['stock_md5']}) not found in work/ — needed for stock SHA-256 & verification"
                )

            is_mars = tid.startswith("m5u_")
            entry = {
                "target_id": tid,
                "label": t["label"],
                "model": t["model"],
                "family": "mars" if is_mars else "saturn",
                "experimental": False,
                "fw_url": core.ELEGOO_MARS_FW_URL if is_mars else core.ELEGOO_SATURN_FW_URL,
                "revision": t["revision"],
                "board": t["board_name"],
                "stock_version": t["fw_version"],
                "has_heater": bool(t["has_heater"]),
                "stock_size": t["stock_size"],
                "stock_md5": t["stock_md5"],
                "stock_sha256": sha256_file(stock_bin_path),
                "stock_customer_sha256": hashlib.sha256(stock_cust).hexdigest(),
                "mod_customer_sha256": hashlib.sha256(mod_cust).hexdigest(),
                "build": build_name,
                "patch_file": patch_name,
                "patch_size": len(patch_bytes),
                "patch_sha256": hashlib.sha256(patch_bytes).hexdigest(),
                "webgui_update_file": web_tgz_dest,
                "out_bin_size": os.path.getsize(out_bin_path),
                "out_bin_md5": md5_file(out_bin_path),
                "out_bin_sha256": sha256_file(out_bin_path),
            }

            with tempfile.TemporaryDirectory(prefix=f"rt_{tid}_") as td:
                rt_out = os.path.join(td, "ChituUpgrade.bin")
                res = core.build_cfw_image(stock_bin_path, rt_out, entry, out_dir)
                assert res["md5"] == entry["out_bin_md5"]
                assert res["sha256"] == entry["out_bin_sha256"]
                assert open(rt_out, "rb").read() == open(out_bin_path, "rb").read()

            with print_lock:
                print(f"\n================ Built {tid} ({t['label']}) ================")
                print(log_out.rstrip())
                print(f"Delta patch: {patch_name} = {len(patch_bytes):,} bytes ({len(patch_bytes)/1024:.1f} KB) in {dt:.2f} s")
                print(f"ROUND-TRIP PASS ({tid}): pure-Python builder output is 100% byte-for-byte identical (MD5 {entry['out_bin_md5']})", flush=True)

            return tid, entry, stock_cust, stock_bin_path, base_sgtap

        def build_gauge_variant(
            tid: str, wrel: str, entry: dict, stock_cust: bytes, stock_bin_path: str,
            base_sgtap: str, gmode: str, gflag: str, gsuffix: str
        ) -> tuple[str, str, dict]:
            gbname = f"rel_{safe_tag}_{tid}_{gsuffix}"
            genv = dict(
                os.environ,
                WORK=wrel,
                VARIANT="normal",
                RELEASE=str(args.release),
                CFW_VER=safe_tag,
                CFW_SIGN_KEY=sign_key_path if sign_seed is not None else "",
                ALLOW_UNSIGNED="1" if args.allow_unsigned else "0",
                GAUGE40=gflag,
                PREBUILT_WWW_DIR=prebuilt_www,
                PREBUILT_SGCAM=prebuilt_sgcam,
                PREBUILT_SGVERIFY=prebuilt_sgverify,
                PREBUILT_SGTAP=base_sgtap,
                SKIP_GLOBAL_MD5="1",
            )
            log_out = run_build_mod(gbname, genv)
            g_mod_cust = open(os.path.join(REPO_ROOT, "build", "mod", gbname, "customer.ubifs"), "rb").read()
            g_out_bin = os.path.join(REPO_ROOT, "out", gbname, "ChituUpgrade.bin")
            g_patch_bytes = delta.create_bytes(stock_cust, g_mod_cust, preset=args.preset)
            g_patch_name = f"{tid}_{gsuffix}.sgpatch"
            with open(os.path.join(out_dir, g_patch_name), "wb") as gf:
                gf.write(g_patch_bytes)
            g_entry = {
                "build": gbname,
                "patch_file": g_patch_name,
                "patch_size": len(g_patch_bytes),
                "patch_sha256": hashlib.sha256(g_patch_bytes).hexdigest(),
                "mod_customer_sha256": hashlib.sha256(g_mod_cust).hexdigest(),
                "out_bin_size": os.path.getsize(g_out_bin),
                "out_bin_md5": md5_file(g_out_bin),
                "out_bin_sha256": sha256_file(g_out_bin),
            }
            rt_entry = dict(entry, gauge_variants={gmode: g_entry})
            with tempfile.TemporaryDirectory(prefix=f"rt_{tid}_{gmode}_") as td:
                rt_out = os.path.join(td, "ChituUpgrade.bin")
                res = core.build_cfw_image(stock_bin_path, rt_out, rt_entry, out_dir, gauge_mode=gmode)
                assert res["md5"] == g_entry["out_bin_md5"]
                assert res["sha256"] == g_entry["out_bin_sha256"]
                assert open(rt_out, "rb").read() == open(g_out_bin, "rb").read()

            with print_lock:
                print(f"\n---- Built {tid} gauge variant: {gmode} (GAUGE40={gflag}) ----")
                print(log_out.rstrip())
                print(f"ROUND-TRIP PASS ({tid}/{gmode}): {g_patch_name} ({len(g_patch_bytes)/1024:.1f} KB, MD5 {g_entry['out_bin_md5']})", flush=True)

            return tid, gmode, g_entry

        entries_by_tid: dict[str, dict] = {}
        gauge_by_tid: dict[str, dict[str, dict]] = {}
        wrel_by_tid = {t["id"]: wrel for wrel, _, _, t in found_trees}

        with ThreadPoolExecutor(max_workers=jobs) as pool:
            base_futs = {pool.submit(build_base_target, item): item[3]["id"] for item in found_trees}
            gauge_futs = []
            for fut in as_completed(base_futs):
                tid, entry, stock_cust, stock_bin_path, base_sgtap = fut.result()
                entries_by_tid[tid] = entry
                if tid in ("s4u16k_revA", "s4u16k_revB"):
                    for gmode, gflag, gsuffix in (
                        ("40hz", "1", "gauge40"),
                        ("recover5hz", "recover", "gauge_recover5hz"),
                    ):
                        gauge_futs.append(
                            pool.submit(
                                build_gauge_variant,
                                tid, wrel_by_tid[tid], entry, stock_cust, stock_bin_path,
                                base_sgtap, gmode, gflag, gsuffix,
                            )
                        )
            for gfut in as_completed(gauge_futs):
                tid, gmode, g_entry = gfut.result()
                gauge_by_tid.setdefault(tid, {})[gmode] = g_entry

    manifest_targets = []
    for _, _, _, t in found_trees:
        tid = t["id"]
        entry = entries_by_tid[tid]
        if tid in gauge_by_tid:
            entry["gauge_variants"] = {
                m: gauge_by_tid[tid][m] for m in ("40hz", "recover5hz") if m in gauge_by_tid[tid]
            }
        manifest_targets.append(entry)

    manifest = {
        "schema_version": 1,
        "release_tag": args.release_tag,
        "cfw_version": cfw_version,
        "built_utc": time.strftime("%Y-%m-%d %H:%M UTC", time.gmtime()),
        "release_mode": args.release,
        "default_password_hint": args.default_password_hint,
        "targets": manifest_targets,
    }
    manifest_path = os.path.join(out_dir, "manifest.json")
    manifest_bytes = (json.dumps(manifest, indent=2) + "\n").encode("utf-8")
    with open(manifest_path, "wb") as f:
        f.write(manifest_bytes)
    sig_path = os.path.join(out_dir, "manifest.json.sig")
    if sign_seed is not None:
        sig_hex = ed25519.sign(sign_seed, manifest_bytes).hex()
        with open(sig_path, "w", encoding="utf-8") as sf:
            sf.write(sig_hex + "\n")
    elif os.path.exists(sig_path):
        os.remove(sig_path)
    core.verify_patches_dir(out_dir, allow_unsigned=(sign_seed is None))

    total_patch_kb = sum(e["patch_size"] for e in manifest_targets) / 1024.0
    print(f"\n=== ALL {len(manifest_targets)} TARGETS VERIFIED PASS in {time.monotonic() - t_total:.1f}s ===")
    print(f"Manifest: {manifest_path}")
    print(f"Total delta patches size: {total_patch_kb:.1f} KB ({total_patch_kb/1024:.2f} MB)")

    if args.bundle_release:
        rel_dir = os.path.join(REPO_ROOT, "out", f"release_{safe_tag}")
        if os.path.isdir(rel_dir):
            shutil.rmtree(rel_dir)
        os.makedirs(rel_dir, exist_ok=True)

        zip_path = os.path.join(rel_dir, "win_patches.zip")
        with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED) as zf:
            for name in sorted(os.listdir(out_dir)):
                p = os.path.join(out_dir, name)
                if os.path.isfile(p):
                    zf.write(p, arcname=name)

        md5_lines = []
        for e in manifest_targets:
            wf = e.get("webgui_update_file")
            if wf:
                src_wf = os.path.join(out_dir, wf)
                if os.path.isfile(src_wf):
                    dst_wf = os.path.join(rel_dir, wf)
                    shutil.copy2(src_wf, dst_wf)
                    md5_lines.append(f"{md5_file(dst_wf)}  {wf}")
        md5_lines.append(f"{md5_file(zip_path)}  win_patches.zip")
        md5_lines.sort(key=lambda l: l.split("  ", 1)[1])
        with open(os.path.join(rel_dir, "MD5SUMS"), "w", encoding="utf-8") as mf:
            mf.write("\n".join(md5_lines) + "\n")

        print(f"Release upload directory ready: {rel_dir}")
        print(f"  win_patches.zip: {os.path.getsize(zip_path):,} bytes")
        print(f"  Upload with: gh release create {args.release_tag} {rel_dir}/* --title '...'")


if __name__ == "__main__":
    main()
