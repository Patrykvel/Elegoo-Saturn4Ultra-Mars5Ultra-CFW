#!/usr/bin/env python3
"""Minify a built WebGUI index.html for firmware/OTA packaging.

Uses esbuild (via `npx --no-install` or `npx esbuild`) to safely minify CSS and
inline JS (local identifiers only; top-level globals stay intact) plus safe HTML
comment/indentation stripping. Leaves the checked-in source index.html untouched.

Usage:
  python3 tools/minify_www.py <src_index.html> <dst_index.html>
  python3 tools/minify_www.py --gz-stub <src_index.html> <dst_www_dir>
"""
import gzip
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile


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
    body = re.sub(r"[ \t]{2,}", " ", body)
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


def compress_gz_max(raw: bytes) -> tuple[bytes, str]:
    zopfli = shutil.which("zopfli")
    if zopfli:
        tmp_path = None
        try:
            with tempfile.NamedTemporaryFile(delete=False) as tf:
                tf.write(raw)
                tmp_path = tf.name
            r = subprocess.run([zopfli, "--gzip", "-i15", "-c", tmp_path],
                               capture_output=True, check=True, timeout=120)
            if r.stdout and len(r.stdout) < len(raw):
                return r.stdout, "zopfli-15"
        except Exception:
            pass
        finally:
            if tmp_path and os.path.exists(tmp_path):
                os.unlink(tmp_path)
    return gzip.compress(raw, compresslevel=9, mtime=0), "gzip-9"


def write_gz_stub(src: str, dst_dir: str) -> int:
    os.makedirs(dst_dir, exist_ok=True)
    tmp_min = os.path.join(dst_dir, ".index.min.tmp")
    rc = minify_file(src, tmp_min)
    if rc != 0:
        return rc
    with open(tmp_min, "rb") as fh:
        raw = fh.read()
    os.unlink(tmp_min)
    gz, codec = compress_gz_max(raw)
    md5_8 = hashlib.md5(gz).hexdigest()[:8]
    gz_path = os.path.join(dst_dir, "app.gz.bin")
    with open(gz_path, "wb") as fh:
        fh.write(gz)
    rt_url = f"/tmp/sgweb/index.html?v={md5_8}"
    stub = (
        '<!doctype html><meta charset="utf-8">'
        '<meta name="viewport" content="width=device-width,initial-scale=1">'
        '<title>CFW Dashboard</title>'
        '<style>body{margin:0;background:#0f1115;color:#cbd5e1;font:15px/1.5 system-ui,sans-serif;display:grid;place-items:center;min-height:100vh;padding:24px;text-align:center}a{color:#60a5fa}</style>'
        f'<div id="m">Loading dashboard…<br><small><a href="{rt_url}">Open dashboard</a></small></div>'
        '<script>(function(){'
        f'var u="{rt_url}",m=document.getElementById("m");'
        'var entry=new URL(location.href),target=new URL(u,entry);'
        'entry.searchParams.forEach(function(v,k){if(k!=="v")target.searchParams.append(k,v)});'
        'target.hash=entry.hash;m.querySelector("a").href=target.href;'
        'function chk(){var x=new XMLHttpRequest();x.open("HEAD",target.href,true);x.timeout=5000;'
        'x.onloadend=function(){if(x.status===200){location.replace(target.href);return}'
        'm.firstChild.nodeValue="Waiting for dashboard… Retrying in 3 seconds.";'
        'setTimeout(chk,3000)};x.send()}chk()})()</script>\n'
    )
    with open(os.path.join(dst_dir, "index.html"), "w", encoding="utf-8") as fh:
        fh.write(stub)
    print(f"Packaged app.gz.bin ({codec}): {len(raw):,} -> {len(gz):,} bytes (stub {len(stub)} B, v={md5_8})")
    return 0


def main() -> int:
    if len(sys.argv) == 4 and sys.argv[1] == "--gz-stub":
        return write_gz_stub(sys.argv[2], sys.argv[3])
    if len(sys.argv) != 3:
        print("Usage: minify_www.py [--gz-stub] <src_index.html> <dst>", file=sys.stderr)
        return 2
    return minify_file(sys.argv[1], sys.argv[2])


if __name__ == "__main__":
    raise SystemExit(main())
