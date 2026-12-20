#!/usr/bin/env python3
"""Minify a built WebGUI index.html for firmware/OTA packaging.

Uses esbuild (via `npx --no-install` or `npx esbuild`) to safely minify CSS and
inline JS (local identifiers only; top-level globals stay intact) plus safe HTML
comment/indentation stripping. Leaves the checked-in source index.html untouched.

Usage:
  python3 tools/minify_www.py <src_index.html> <dst_index.html>
"""
import os
import re
import shutil
import subprocess
import sys


def find_esbuild() -> list[str] | None:
    direct = shutil.which("esbuild")
    if direct:
        return [direct]
    npx = shutil.which("npx")
    if npx:
        try:
            r = subprocess.run([npx, "--yes", "esbuild", "--version"],
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                               timeout=15)
            if r.returncode == 0:
                return [npx, "esbuild"]
        except Exception:
            pass
    return None


def min_html(body: str) -> str:
    # Preserve <pre> and <textarea> blocks verbatim
    kept: list[str] = []

    def stash(m: re.Match[str]) -> str:
        kept.append(m.group(0))
        return f"\x00KEEP{len(kept) - 1}\x00"

    body = re.sub(r"<(pre|textarea)\b[^>]*>.*?</\1>", stash, body, flags=re.S | re.I)
    body = re.sub(r"<!--.*?-->", "", body, flags=re.S)
    body = re.sub(r"\n[ \t]+", "\n", body)
    body = re.sub(r">[ \t]*\n+[ \t]*<", "><", body)
    body = body.strip()
    for i, block in enumerate(kept):
        body = body.replace(f"\x00KEEP{i}\x00", block)
    return body


def minify_file(src: str, dst: str) -> int:
    with open(src, "r", encoding="utf-8") as fh:
        html = fh.read()

    esbuild = find_esbuild()
    if not esbuild:
        print(f"minify_www: esbuild not found, copying {src} unmodified", file=sys.stderr)
        os.makedirs(os.path.dirname(os.path.abspath(dst)), exist_ok=True)
        with open(dst, "w", encoding="utf-8") as fh:
            fh.write(html)
        return 0

    def run_esbuild(code: str, loader: str, extra: list[str]) -> str:
        r = subprocess.run(
            [*esbuild, f"--loader={loader}", *extra],
            input=code,
            text=True,
            capture_output=True,
            check=True,
        )
        return r.stdout.rstrip("\n")

    # Minify <style>...</style>
    html = re.sub(
        r"(<style>\n?)(.*?)(\n?</style>)",
        lambda m: m.group(1) + run_esbuild(m.group(2), "css", ["--minify"]) + m.group(3),
        html,
        count=1,
        flags=re.S,
    )

    # Minify body HTML between <body> and the final <script>
    body_start = html.find("<body>")
    js_start = html.rfind("<script>")
    js_end = html.rfind("</script>")
    if body_start != -1 and js_start > body_start:
        b_open_end = html.find(">", body_start) + 1
        html_body = min_html(html[b_open_end:js_start])
        html = html[:b_open_end] + "\n" + html_body + "\n" + html[js_start:]
        # Recompute js positions after replacing body
        js_start = html.rfind("<script>")
        js_end = html.rfind("</script>")

    # Minify final inline <script> (global script: top-level globals stay intact)
    if js_start != -1 and js_end > js_start:
        js_open_end = html.find(">", js_start) + 1
        js_min = run_esbuild(html[js_open_end:js_end], "js", ["--minify", "--target=es2018"])
        # Quick syntax check with node if available
        node = shutil.which("node")
        if node:
            subprocess.run([node, "--check", "-"], input=js_min, text=True, check=True)
        html = html[:js_open_end] + js_min + html[js_end:]

    os.makedirs(os.path.dirname(os.path.abspath(dst)), exist_ok=True)
    with open(dst, "w", encoding="utf-8") as fh:
        fh.write(html)

    orig_sz = os.path.getsize(src)
    new_sz = os.path.getsize(dst)
    print(f"Minified {os.path.basename(dst)}: {orig_sz:,} -> {new_sz:,} bytes ({100.0 * new_sz / orig_sz:.1f}%)")
    return 0


def main() -> int:
    if len(sys.argv) != 3:
        print("Usage: minify_www.py <src_index.html> <dst_index.html>", file=sys.stderr)
        return 2
    return minify_file(sys.argv[1], sys.argv[2])


if __name__ == "__main__":
    raise SystemExit(main())
