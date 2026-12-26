#!/usr/bin/env python3
"""Audit mods/src/www/ for design-system drift against 00_design_system.css.

Usage:
  python3 tools/audit_gui.py           # summary metrics + top offenders
  python3 tools/audit_gui.py --detail  # also print offending lines
  python3 tools/audit_gui.py --strict  # fail on undefined CSS vars or native title=
"""
from __future__ import annotations

import collections
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
CSS_DIR = ROOT / "mods/src/www/css"
HTML_DIR = ROOT / "mods/src/www/html"
JS_DIR = ROOT / "mods/src/www/js"

HEX_RE = re.compile(r"#[0-9a-fA-F]{3,8}\b")
RGB_RE = re.compile(r"rgba?\([^)]+\)")
FS_RE = re.compile(r"font-size\s*:\s*([^;}\n]+)")
BR_RE = re.compile(r"border-radius\s*:\s*([^;}\n]+)")
IMP_RE = re.compile(r"!important")
VAR_USE_RE = re.compile(r"var\(\s*(--[a-zA-Z0-9_-]+)\s*([,)])")
VAR_DEF_RE = re.compile(r"(--[a-zA-Z0-9_-]+)\s*:")
STYLE_HTML_RE = re.compile(r'style="([^"]*)"')
STYLE_JS_RE = re.compile(r'style=\\?["\']')
TITLE_HTML_RE = re.compile(r'\btitle="[^"]*"')
TITLE_JS_RE = re.compile(r'(?<!document)\.title\s*=|\btitle="|\btitle=\'')
ALLOWED_BR = {"0", "0px", "50%"}


def strip_comments(text: str) -> str:
    return re.sub(r"/\*.*?\*/", "", text, flags=re.S)


def main() -> int:
    detail = "--detail" in sys.argv[1:]
    strict = "--strict" in sys.argv[1:]
    totals = collections.Counter()

    ds_path = CSS_DIR / "00_design_system.css"
    ds_text = ds_path.read_text(encoding="utf-8")
    defined = set(VAR_DEF_RE.findall(strip_comments(ds_text)))

    print("=== CSS Design-System Audit ===")
    for p in sorted(CSS_DIR.glob("*.css")):
        raw = p.read_text(encoding="utf-8")
        nc = strip_comments(raw)
        scope = re.sub(r":root[^{]*\{[^}]*\}", "", nc) if p.name == "00_design_system.css" else nc

        hexes = HEX_RE.findall(scope)
        rgbs = RGB_RE.findall(scope)
        fs_raw = [m.strip() for m in FS_RE.findall(nc) if "var(" not in m]
        br_raw = [m.strip() for m in BR_RE.findall(nc) if "var(" not in m and m.strip() not in ALLOWED_BR]
        imps = len(IMP_RE.findall(nc))
        vuses = len(VAR_USE_RE.findall(nc))

        totals["hex"] += len(hexes)
        totals["rgb"] += len(rgbs)
        totals["fs_raw"] += len(fs_raw)
        totals["br_raw"] += len(br_raw)
        totals["important"] += imps

        print(
            f"{p.name:22s} | lines={len(raw.splitlines()):3d} | var={vuses:3d} "
            f"| hex={len(hexes):2d} | rgb={len(rgbs):2d} "
            f"| raw-fs={len(fs_raw):2d} | raw-r={len(br_raw):2d} | !imp={imps}"
        )
        if detail:
            for lineno, line in enumerate(raw.splitlines(), 1):
                if HEX_RE.search(line) and p.name != "00_design_system.css":
                    print(f"  color  {p.name}:{lineno}: {line.strip()[:100]}")
                elif RGB_RE.search(line) and p.name != "00_design_system.css":
                    print(f"  rgba   {p.name}:{lineno}: {line.strip()[:100]}")

    print(
        f"{'TOTAL CSS':22s} | hex={totals['hex']} rgb={totals['rgb']} "
        f"raw-fs={totals['fs_raw']} raw-r={totals['br_raw']} !imp={totals['important']}"
    )

    used_css_vars = set()
    used_required = set()
    for p in sorted(CSS_DIR.glob("*.css")):
        txt = strip_comments(p.read_text(encoding="utf-8"))
        defined.update(VAR_DEF_RE.findall(txt))
        for name, delim in VAR_USE_RE.findall(txt):
            used_css_vars.add(name)
            if delim == ")":
                used_required.add(name)
    for p in sorted(HTML_DIR.glob("*.html")):
        for name, delim in VAR_USE_RE.findall(p.read_text(encoding="utf-8")):
            used_css_vars.add(name)
            if delim == ")":
                used_required.add(name)

    missing = sorted(used_required - defined)
    print(f"\n=== Tokens ===\nDefined (all CSS): {len(defined)} | Used: {len(used_css_vars)} | Undefined: {len(missing)}")
    if missing:
        print("  Undefined vars:", ", ".join(missing))

    print("\n=== Inline style= ===")
    html_total = 0
    for p in sorted(HTML_DIR.glob("*.html")):
        ms = STYLE_HTML_RE.findall(p.read_text(encoding="utf-8"))
        html_total += len(ms)
        if ms:
            hx = sum(len(HEX_RE.findall(m)) + len(RGB_RE.findall(m)) for m in ms)
            print(f"  {p.name:20s}: {len(ms):3d} (with color: {hx})")
    js_total = 0
    for p in sorted(JS_DIR.glob("*.js")):
        n = len(STYLE_JS_RE.findall(p.read_text(encoding="utf-8")))
        js_total += n
        if n:
            print(f"  {p.name:20s}: {n:3d}")
    print(f"  TOTAL: HTML={html_total} | JS={js_total}")

    print("\n=== Native title= Tooltips (must be 0 — use #sgtip data-tip-t / data-tip-d) ===")
    t_html = sum(len(TITLE_HTML_RE.findall(p.read_text(encoding="utf-8"))) for p in sorted(HTML_DIR.glob("*.html")))
    t_js = 0
    for p in sorted(JS_DIR.glob("*.js")):
        for line in p.read_text(encoding="utf-8").splitlines():
            if "document.title" in line or "adoptNativeTitle" in line:
                continue
            t_js += len(TITLE_JS_RE.findall(line))
    print(f"  HTML={t_html} | JS={t_js}")
    if missing or (strict and (t_html or t_js)):
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
