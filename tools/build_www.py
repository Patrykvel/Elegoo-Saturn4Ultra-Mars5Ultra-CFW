#!/usr/bin/env python3
"""Assemble mods/customer/mod/www/index.html from modular sources in mods/src/www/.

Usage:
  python3 tools/build_www.py          # build mods/customer/mod/www/index.html
  python3 tools/build_www.py --check  # verify index.html matches mods/src/www/
"""
import argparse
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC_DIR = os.path.join(ROOT, "mods", "src", "www")
OUT_FILE = os.path.join(ROOT, "mods", "customer", "mod", "www", "index.html")


def read_parts(subdir: str, ext: str) -> str:
    d = os.path.join(SRC_DIR, subdir)
    if not os.path.isdir(d):
        raise FileNotFoundError(f"Missing source directory: {d}")
    files = sorted(f for f in os.listdir(d) if f.endswith(ext) and not f.startswith("."))
    if not files:
        raise RuntimeError(f"No {ext} files found in {d}")
    chunks = []
    for name in files:
        with open(os.path.join(d, name), "r", encoding="utf-8") as fh:
            chunks.append(fh.read())
    return "".join(chunks)


def check_duplicate_ids(html_body: str) -> list[str]:
    counts: dict[str, int] = {}
    for m in re.finditer(r'\bid="([^"]+)"', html_body):
        ident = m.group(1)
        counts[ident] = counts.get(ident, 0) + 1
    return sorted(k for k, v in counts.items() if v > 1)


def check_js_syntax(html_out: str, require_node: bool = False) -> None:
    node = shutil.which("node")
    if not node:
        if require_node:
            raise RuntimeError("node is not installed or not in PATH (required for JS syntax verification)")
        print("warning: node not found in PATH — skipping JS syntax check", file=sys.stderr)
        return
    for idx, m in enumerate(re.finditer(r"<script\b[^>]*>(.*?)</script>", html_out, flags=re.S | re.I), 1):
        code = m.group(1)
        if not code.strip():
            continue
        r = subprocess.run([node, "--check", "-"], input=code, text=True, capture_output=True)
        if r.returncode != 0:
            err = (r.stderr or r.stdout).strip()
            raise RuntimeError(f"JavaScript syntax error in <script> block #{idx}:\n{err}")


def assemble(require_node: bool = False) -> str:
    tmpl_path = os.path.join(SRC_DIR, "template.html")
    with open(tmpl_path, "r", encoding="utf-8") as fh:
        tmpl = fh.read()

    css = read_parts("css", ".css")
    html = read_parts("html", ".html")
    js = read_parts("js", ".js")

    dups = check_duplicate_ids(html)
    if dups:
        raise RuntimeError(f"Duplicate HTML id(s) found in mods/src/www/html/: {', '.join(dups)}")

    out = tmpl
    for marker, payload in (("/* @CSS */\n", css), ("<!-- @HTML -->\n", html), ("/* @JS */\n", js)):
        if marker not in out:
            raise RuntimeError(f"Missing placeholder {marker.strip()!r} in {tmpl_path}")
        out = out.replace(marker, payload, 1)

    check_js_syntax(out, require_node=require_node)
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description="Build dashboard index.html from mods/src/www/")
    ap.add_argument("--check", action="store_true", help="Verify output is up to date without writing")
    args = ap.parse_args()

    out = assemble(require_node=args.check)
    if args.check:
        if not os.path.exists(OUT_FILE):
            print(f"MISSING: {OUT_FILE}", file=sys.stderr)
            return 1
        with open(OUT_FILE, "r", encoding="utf-8") as fh:
            cur = fh.read()
        if cur != out:
            print(f"OUT OF DATE: {OUT_FILE} differs from mods/src/www/ (run python3 tools/build_www.py)", file=sys.stderr)
            return 1
        print(f"OK: {os.path.relpath(OUT_FILE, ROOT)} is up to date ({len(out):,} bytes)")
        return 0

    tmp = OUT_FILE + ".tmp"
    os.makedirs(os.path.dirname(OUT_FILE), exist_ok=True)
    with open(tmp, "w", encoding="utf-8", newline="") as fh:
        fh.write(out)
    os.replace(tmp, OUT_FILE)
    print(f"Built {os.path.relpath(OUT_FILE, ROOT)} ({len(out):,} bytes, {out.count(chr(10))} lines)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
