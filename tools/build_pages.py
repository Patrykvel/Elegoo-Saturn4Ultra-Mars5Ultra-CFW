#!/usr/bin/env python3
"""Generate the GitHub Pages site for OrbitOS (Elegoo-Saturn4Ultra-Mars5Ultra-CFW).

Produces a rich, self-contained, Midnight-Glass documentation landing page
(index.html), copies repository screenshots and the full user manual
(manual.html), and writes sitemap.xml, robots.txt, and the Google Search
Console verification file.

Usage:
  python3 tools/build_pages.py --out-dir site --manifest site/updates/latest.json
  python3 tools/build_pages.py --out-dir /tmp/cfw_pages_test --repo Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW
"""

from __future__ import annotations

import argparse
import datetime as _dt
import html
import json
import re
import shutil
from pathlib import Path

GSC_VERIFY_FILE = "google48c3ace8c7bb74d6.html"
DISCORD_URL = "https://discord.gg/8kWVfcQmP5"
BUYMEACOFFEE_URL = "https://www.buymeacoffee.com/patrykvel"

DEFAULT_TARGETS = (
    "s4u16k_revA",
    "s4u16k_revB",
    "s4u12k_revA",
    "s4u12k_revB",
    "m5u_revA",
    "m5u_revB",
)

FAQ_ITEMS = [
    (
        "Why do I see a force-sensor or strain-gauge warning right after updating?",
        "Perform a full physical power cycle (flip the rear power switch OFF, wait 5 seconds, then turn it ON). A soft reboot does not cleanly reset the strain-gauge MCU and triggers a false self-check error.",
    ),
    (
        "Why does the UV light stay dark or show blank exposure after flashing?",
        "This happens when a Rev A package is flashed on a Rev B mainboard (or vice versa). Check your stock firmware suffix (V1.x.x = Rev A, V1.x.xB = Rev B) and install the matching target, or flash your backed-up stock ChituUpgrade.bin from a FAT32 USB stick.",
    ),
    (
        "Should I enable 40 Hz Strain Gauge mode on the Saturn 4 Ultra 16K?",
        "Yes — 40 Hz mode is recommended for the best Dynamic Wait, Dynamic Lift, Dynamic Tilt, and 40 Hz Telemetry accuracy. You can switch between 5 Hz and 40 Hz live anytime under System -> Diagnostics & Services without re-flashing.",
    ),
    (
        "Can I still use the Elegoo Matrix mobile app with OrbitOS?",
        "Yes. Elegoo Cloud and forced OTA are blocked by default for local privacy, and you can toggle Elegoo Cloud ON or OFF live without rebooting under System -> Diagnostics & Services.",
    ),
    (
        "What if the Windows OrbitOS Builder says no cached stock firmware was found?",
        "Run the official Wi-Fi OTA update once from the printer touchscreen so Elegoo's stock image is cached on the printer, or select Local Stock .bin in the builder with the exact official stock firmware file for your model and board revision.",
    ),
    (
        "How do I return to 100% stock Elegoo firmware?",
        "Use System -> Settings -> Return to stock firmware inside the WebGUI, or flash your backed-up stock ChituUpgrade.bin from a FAT32 USB stick at any time. The bootloader, kernel, and rootfs are never modified.",
    ),
]


def _read_version_fallback(repo_root: Path) -> str:
    ver_file = repo_root / "mods" / "customer" / "mod" / "VERSION"
    if ver_file.is_file():
        m = re.search(r"([0-9]+(?:\.[0-9]+)+)", ver_file.read_text(encoding="utf-8", errors="ignore"))
        if m:
            return m.group(1)
    return "1.5.4"


def _copy_assets(repo_root: Path, out_dir: Path) -> tuple[bool, bool]:
    logo_src = repo_root / "docs" / "orbitos_logo.svg"
    if logo_src.is_file():
        shutil.copy2(logo_src, out_dir / "orbitos_logo.svg")

    has_shots = False
    shots_src = repo_root / "docs" / "screenshots"
    if shots_src.is_dir():
        shots_dst = out_dir / "screenshots"
        shots_dst.mkdir(parents=True, exist_ok=True)
        for p in sorted(shots_src.iterdir()):
            if p.is_file() and p.suffix.lower() in {".png", ".jpg", ".jpeg", ".webp"}:
                shutil.copy2(p, shots_dst / p.name)
                has_shots = True

    img_src = repo_root / "docs" / "img"
    if img_src.is_dir():
        img_dst = out_dir / "img"
        img_dst.mkdir(parents=True, exist_ok=True)
        for p in sorted(img_src.iterdir()):
            if p.is_file() and p.suffix.lower() in {".png", ".jpg", ".jpeg", ".webp"}:
                shutil.copy2(p, img_dst / p.name)

    has_manual = False
    manual_src = repo_root / "docs" / "user_manual.html"
    if manual_src.is_file():
        has_manual = True
    return has_shots, has_manual


def _lightbox_snippet(img_selector: str) -> str:
    return f"""
<style>
{img_selector}{{cursor:zoom-in;transition:transform .16s ease,border-color .16s ease,box-shadow .16s ease}}
{img_selector}:hover{{border-color:rgba(96,165,250,.6)!important;box-shadow:0 8px 28px rgba(0,0,0,.45)}}
#sg-lb{{
  position:fixed;inset:0;z-index:9999;display:none;flex-direction:column;align-items:center;justify-content:center;
  background:rgba(5,8,15,.9);backdrop-filter:blur(10px);-webkit-backdrop-filter:blur(10px);
  padding:52px 18px 22px;box-sizing:border-box;
}}
#sg-lb.open{{display:flex}}
#sg-lb-bar{{
  position:fixed;top:0;left:0;right:0;z-index:10001;
  display:flex;align-items:center;justify-content:space-between;gap:12px;
  padding:10px 18px;background:rgba(11,15,23,.82);border-bottom:1px solid rgba(148,163,184,.18);
  font-family:system-ui,-apple-system,sans-serif;font-size:13px;color:#cbd5e1;
}}
#sg-lb-bar-right{{display:flex;align-items:center;gap:10px}}
#sg-lb-open{{
  color:#93c5fd;text-decoration:none;padding:5px 10px;border-radius:8px;
  border:1px solid rgba(148,163,184,.25);background:rgba(30,41,59,.7);font-weight:600;
}}
#sg-lb-open:hover{{border-color:#60a5fa;color:#fff;text-decoration:none}}
#sg-lb-close,#sg-lb-prev,#sg-lb-next{{
  appearance:none;border:1px solid rgba(148,163,184,.28);background:rgba(15,23,42,.82);color:#f8fafc;
  cursor:pointer;border-radius:10px;display:inline-flex;align-items:center;justify-content:center;
  font-family:system-ui,-apple-system,sans-serif;transition:border-color .15s,background .15s;
}}
#sg-lb-close{{width:34px;height:34px;font-size:22px;line-height:1}}
#sg-lb-close:hover,#sg-lb-prev:hover,#sg-lb-next:hover{{border-color:#60a5fa;background:rgba(30,41,59,.95)}}
#sg-lb-prev,#sg-lb-next{{
  position:fixed;top:50%;transform:translateY(-50%);z-index:10001;
  width:44px;height:56px;font-size:28px;line-height:1;
}}
#sg-lb-prev{{left:14px}}
#sg-lb-next{{right:14px}}
#sg-lb-stage{{
  max-width:94vw;max-height:80vh;overflow:auto;display:flex;align-items:center;justify-content:center;
  border-radius:12px;
}}
#sg-lb-stage.zoomed{{align-items:flex-start;justify-content:flex-start}}
#sg-lb-img{{
  display:block;max-width:92vw;max-height:78vh;width:auto;height:auto;object-fit:contain;
  border-radius:10px;border:1px solid rgba(148,163,184,.24);box-shadow:0 24px 64px rgba(0,0,0,.65);
  background:#090d16;cursor:zoom-in;
}}
#sg-lb-stage.zoomed #sg-lb-img{{max-width:none;max-height:none;cursor:zoom-out}}
#sg-lb-cap{{
  margin-top:12px;max-width:86ch;text-align:center;color:#cbd5e1;
  font-family:system-ui,-apple-system,sans-serif;font-size:14px;line-height:1.45;
}}
@media (max-width:640px){{
  #sg-lb-prev,#sg-lb-next{{width:36px;height:44px;font-size:22px}}
  #sg-lb-prev{{left:6px}}
  #sg-lb-next{{right:6px}}
}}
</style>
<div id="sg-lb" role="dialog" aria-modal="true" aria-label="Image viewer">
  <div id="sg-lb-bar">
    <span id="sg-lb-count"></span>
    <div id="sg-lb-bar-right">
      <a id="sg-lb-open" href="#" target="_blank" rel="noopener">Open original &#8599;</a>
      <button id="sg-lb-close" type="button" aria-label="Close image viewer">&times;</button>
    </div>
  </div>
  <button id="sg-lb-prev" type="button" aria-label="Previous image">&#8249;</button>
  <div id="sg-lb-stage"><img id="sg-lb-img" alt=""></div>
  <button id="sg-lb-next" type="button" aria-label="Next image">&#8250;</button>
  <div id="sg-lb-cap"></div>
</div>
<script>
(function(){{
  var imgs = Array.prototype.slice.call(document.querySelectorAll({json.dumps(img_selector)}));
  if (!imgs.length) return;
  var lb = document.getElementById("sg-lb");
  var stage = document.getElementById("sg-lb-stage");
  var lbImg = document.getElementById("sg-lb-img");
  var cap = document.getElementById("sg-lb-cap");
  var cnt = document.getElementById("sg-lb-count");
  var openLink = document.getElementById("sg-lb-open");
  var btnClose = document.getElementById("sg-lb-close");
  var btnPrev = document.getElementById("sg-lb-prev");
  var btnNext = document.getElementById("sg-lb-next");
  var idx = 0, lastFocus = null;

  function captionFor(el){{
    var fig = el.closest ? el.closest("figure") : null;
    if (fig) {{
      var fc = fig.querySelector("figcaption");
      if (fc && fc.textContent.trim()) return fc.textContent.trim();
    }}
    return el.getAttribute("alt") || "";
  }}
  function show(i){{
    idx = (i + imgs.length) % imgs.length;
    var el = imgs[idx];
    var src = el.currentSrc || el.getAttribute("src") || "";
    stage.classList.remove("zoomed");
    lbImg.src = src;
    lbImg.alt = el.getAttribute("alt") || "";
    cap.textContent = captionFor(el);
    cnt.textContent = (idx + 1) + " / " + imgs.length + " — Click image to zoom 1:1";
    openLink.href = src;
    btnPrev.style.display = imgs.length > 1 ? "" : "none";
    btnNext.style.display = imgs.length > 1 ? "" : "none";
  }}
  function openAt(i){{
    lastFocus = document.activeElement;
    show(i);
    lb.classList.add("open");
    document.body.style.overflow = "hidden";
    btnClose.focus();
  }}
  function close(){{
    lb.classList.remove("open");
    stage.classList.remove("zoomed");
    document.body.style.overflow = "";
    if (lastFocus && typeof lastFocus.focus === "function") lastFocus.focus();
  }}

  imgs.forEach(function(el, i){{
    el.setAttribute("tabindex", "0");
    el.setAttribute("role", "button");
    if (!el.getAttribute("title")) el.setAttribute("title", "Click to enlarge");
    el.addEventListener("click", function(e){{ e.preventDefault(); openAt(i); }});
    el.addEventListener("keydown", function(e){{
      if (e.key === "Enter" || e.key === " ") {{ e.preventDefault(); openAt(i); }}
    }});
  }});

  lbImg.addEventListener("click", function(e){{
    e.stopPropagation();
    stage.classList.toggle("zoomed");
  }});
  btnClose.addEventListener("click", close);
  btnPrev.addEventListener("click", function(e){{ e.stopPropagation(); show(idx - 1); }});
  btnNext.addEventListener("click", function(e){{ e.stopPropagation(); show(idx + 1); }});
  lb.addEventListener("click", function(e){{
    if (e.target === lb || e.target === stage) close();
  }});
  document.addEventListener("keydown", function(e){{
    if (!lb.classList.contains("open")) return;
    if (e.key === "Escape") close();
    else if (e.key === "ArrowLeft") show(idx - 1);
    else if (e.key === "ArrowRight") show(idx + 1);
  }});
}})();
</script>
"""


def _build_manual(repo_root: Path, out_dir: Path, site_root: str, repo_url: str) -> bool:
    manual_src = repo_root / "docs" / "user_manual.html"
    if not manual_src.is_file():
        return False

    raw = manual_src.read_text(encoding="utf-8", errors="replace")
    manual_url = f"{site_root}manual.html"
    og_img = f"{site_root}screenshots/overview.png"
    seo_head = (
        "<!doctype html>\n"
        '<html lang="en">\n'
        "<head>\n"
        '<meta charset="utf-8">\n'
        '<meta name="viewport" content="width=device-width,initial-scale=1">\n'
        '<meta name="description" content="Complete user manual for OrbitOS — Custom Firmware for Elegoo Saturn 4 Ultra (12K &amp; 16K) and Mars 5 Ultra: Dynamic Wait, Dynamic Tilt, Smart Peel, Live RLE EFC, XY Shrinkage, Calibration Studio, and Bed Leveling.">\n'
        '<meta name="robots" content="index, follow, max-image-preview:large">\n'
        '<link rel="icon" type="image/svg+xml" href="orbitos_logo.svg">\n'
        f'<link rel="canonical" href="{manual_url}">\n'
        f'<meta property="og:title" content="OrbitOS User Manual — Elegoo Saturn 4 Ultra &amp; Mars 5 Ultra">\n'
        f'<meta property="og:url" content="{manual_url}">\n'
        f'<meta property="og:image" content="{og_img}">\n'
    )
    top_nav = (
        '<div style="background:#0f172a;color:#e2e8f0;padding:10px 18px;font-family:system-ui,-apple-system,sans-serif;'
        'font-size:14px;display:flex;flex-wrap:wrap;gap:14px;align-items:center;border-bottom:1px solid #1e293b">'
        f'<a href="{site_root}" style="color:#60a5fa;font-weight:600;text-decoration:none;display:inline-flex;align-items:center;gap:7px"><img src="orbitos_logo.svg" alt="" width="20" height="20" style="border-radius:4px">&larr; OrbitOS Home</a>'
        f'<a href="{DISCORD_URL}" target="_blank" rel="noopener" style="color:#a5b4fc;font-weight:600;text-decoration:none">Discord</a>'
        f'<a href="{repo_url}" style="color:#cbd5e1;text-decoration:none">GitHub Repository</a>'
        f'<a href="{repo_url}/releases/latest" style="color:#cbd5e1;text-decoration:none">Latest Release</a>'
        "</div>\n"
    )

    if re.search(r"<!doctype\s+html|<html\b", raw, re.I):
        if "</head>" in raw:
            inject = (
                f'<link rel="canonical" href="{manual_url}">\n'
                '<meta name="robots" content="index, follow, max-image-preview:large">\n'
            )
            out_html = raw.replace("</head>", inject + "</head>", 1)
        else:
            out_html = raw
        if re.search(r"<body[^>]*>", out_html, re.I):
            out_html = re.sub(r"(<body[^>]*>)", r"\1\n" + top_nav, out_html, count=1, flags=re.I)
    else:
        # docs/user_manual.html starts directly with <title> + <style> + content
        if "</style>" in raw:
            head_part, body_part = raw.split("</style>", 1)
            out_html = f"{seo_head}{head_part}</style>\n</head>\n<body>\n{top_nav}{body_part}\n</body>\n</html>\n"
        else:
            out_html = f"{seo_head}</head>\n<body>\n{top_nav}{raw}\n</body>\n</html>\n"

    lightbox = _lightbox_snippet("main img")
    if re.search(r"</body>", out_html, re.I):
        out_html = re.sub(r"</body>", lightbox + "\n</body>", out_html, count=1, flags=re.I)
    else:
        out_html += lightbox

    (out_dir / "manual.html").write_text(out_html, encoding="utf-8")
    return True


def _build_index_html(
    *,
    repo: str,
    version: str,
    tag_name: str,
    pub_date: str,
    latest_url: str,
    targets: list[str],
    has_manual: bool,
) -> str:
    owner, name = repo.split("/", 1)
    site_root = f"https://{owner.lower()}.github.io/{name}/"
    hub_root = f"https://{owner.lower()}.github.io/"
    pages_base = f"{site_root}updates"
    repo_url = f"https://github.com/{repo}"
    profile_url = f"https://github.com/{owner}"
    releases_url = f"{repo_url}/releases"
    issues_url = f"{repo_url}/issues"
    discussions_url = f"{repo_url}/discussions"
    builder_url = f"{repo_url}/releases/tag/cfw-builder"
    builder_exe_url = f"{repo_url}/releases/download/cfw-builder/Saturn4Ultra-Mars5Ultra-CFW-Builder.exe"
    manual_url = f"{site_root}manual.html"
    og_image = f"{site_root}screenshots/overview.png"

    title = "OrbitOS — Custom Firmware for Elegoo Saturn 4 Ultra (12K & 16K) & Mars 5 Ultra"
    desc = (
        "OrbitOS — custom firmware (CFW) for Elegoo Saturn 4 Ultra (12K & 16K) and Mars 5 Ultra "
        "(Rev A & B): closed-loop 40 Hz strain-gauge Dynamic Wait/Lift/Tilt, live RLE EFC & XY scaling, "
        "browser STL calibration slicer, and local frosted-glass WebGUI."
    )

    ld_software = {
        "@context": "https://schema.org",
        "@type": ["SoftwareApplication", "SoftwareSourceCode"],
        "name": "OrbitOS — Elegoo Saturn 4 Ultra & Mars 5 Ultra Custom Firmware",
        "alternateName": [
            "OrbitOS",
            "OrbitOS CFW",
            name,
            "Saturn 4 Ultra CFW",
            "Saturn 4 Ultra 16K Custom Firmware",
            "Saturn 4 Ultra 12K Custom Firmware",
            "Mars 5 Ultra Custom Firmware",
        ],
        "description": desc,
        "url": site_root,
        "codeRepository": repo_url,
        "downloadUrl": latest_url,
        "softwareVersion": version,
        "dateModified": pub_date or None,
        "applicationCategory": "UtilitiesApplication",
        "operatingSystem": "Embedded Linux (Elegoo Saturn 4 Ultra / Mars 5 Ultra), Windows (OrbitOS Builder)",
        "license": f"{repo_url}/blob/{tag_name}/LICENSE",
        "isAccessibleForFree": True,
        "offers": {
            "@type": "Offer",
            "price": "0",
            "priceCurrency": "USD",
        },
        "image": og_image,
        "screenshot": [
            f"{site_root}screenshots/overview.png",
            f"{site_root}screenshots/telemetry_studio.png",
            f"{site_root}screenshots/calibration_studio.png",
            f"{site_root}screenshots/bed_leveling_adjust.png",
            f"{site_root}screenshots/mobile_cockpit.png",
        ],
        "keywords": (
            "OrbitOS, OrbitOS CFW, Elegoo, Saturn 4 Ultra, Saturn 4 Ultra 12K, Saturn 4 Ultra 16K, Mars 5 Ultra, "
            "custom firmware, CFW, Elegoo-Saturn4Ultra-Mars5Ultra-CFW, resin 3D printer, MSLA, "
            "strain gauge, 40 Hz force sensor, Dynamic Wait, Dynamic Tilt, Dynamic Lift, "
            "Elephant Foot Compensation, XY shrinkage, calibration slicer, Patrykvel"
        ),
        "author": {
            "@type": "Person",
            "name": owner,
            "url": profile_url,
            "sameAs": [profile_url, hub_root],
        },
    }

    ld_faq = {
        "@context": "https://schema.org",
        "@type": "FAQPage",
        "mainEntity": [
            {
                "@type": "Question",
                "name": q,
                "acceptedAnswer": {
                    "@type": "Answer",
                    "text": a,
                },
            }
            for q, a in FAQ_ITEMS
        ],
    }

    e_title = html.escape(title)
    e_desc = html.escape(desc, quote=True)
    e_tag = html.escape(tag_name)
    e_ver = html.escape(version)
    e_pub = html.escape(pub_date or "latest")
    e_owner = html.escape(owner)
    e_name = html.escape(name)
    e_repo = html.escape(repo)

    manual_btn = (
        f'<a class="btn" href="{manual_url}">User Manual</a>'
        if has_manual
        else ""
    )
    manual_footer = (
        f' · <a href="{manual_url}">User Manual</a>'
        if has_manual
        else ""
    )
    faq_html = "\n".join(
        f"""<details class="faq-item">
<summary>{html.escape(q)}</summary>
<p>{html.escape(a)}</p>
</details>"""
        for q, a in FAQ_ITEMS
    )
    target_chips = "".join(f"<li><code>{html.escape(t)}</code></li>" for t in targets)

    return f"""<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>{e_title}</title>
<meta name="description" content="{e_desc}">
<meta name="robots" content="index, follow, max-image-preview:large">
<meta name="author" content="{e_owner}">
<link rel="icon" type="image/svg+xml" href="orbitos_logo.svg">
<link rel="canonical" href="{site_root}">
<meta property="og:type" content="website">
<meta property="og:title" content="{e_title}">
<meta property="og:description" content="{e_desc}">
<meta property="og:url" content="{site_root}">
<meta property="og:site_name" content="OrbitOS">
<meta property="og:image" content="{og_image}">
<meta property="og:image:alt" content="OrbitOS Frosted-Glass WebGUI Overview for Elegoo Saturn 4 Ultra and Mars 5 Ultra">
<meta name="twitter:card" content="summary_large_image">
<meta name="twitter:title" content="{e_title}">
<meta name="twitter:description" content="{e_desc}">
<meta name="twitter:image" content="{og_image}">
<script type="application/ld+json">{json.dumps(ld_software, indent=2)}</script>
<script type="application/ld+json">{json.dumps(ld_faq, indent=2)}</script>
<style>
:root{{
  --bg:#0b0f17;--bg2:#101726;--card:rgba(20,28,44,.78);--card-solid:#141c2c;
  --rim:rgba(148,163,184,.18);--ink:#edf2f7;--ink2:#cbd5e1;--muted:#94a3b8;
  --accent:#3b82f6;--accent-hi:#60a5fa;--green:#22c55e;--amber:#f59e0b;
  --radius:14px;
}}
*{{box-sizing:border-box}}
html{{scroll-behavior:smooth}}
body{{
  margin:0;color:var(--ink);
  font-family:system-ui,-apple-system,"Segoe UI",Roboto,sans-serif;
  line-height:1.6;
  background:radial-gradient(1200px 600px at 15% -10%,rgba(59,130,246,.22),transparent 60%),
             radial-gradient(900px 500px at 88% 0%,rgba(16,185,129,.14),transparent 55%),
             var(--bg);
}}
a{{color:var(--accent-hi);text-decoration:none}}
a:hover{{text-decoration:underline}}
code{{background:rgba(15,23,42,.85);border:1px solid var(--rim);padding:2px 6px;border-radius:6px;font-size:.9em;color:#e2e8f0}}
.wrap{{max-width:1080px;margin:0 auto;padding:0 20px}}
nav.topbar{{
  position:sticky;top:0;z-index:20;
  backdrop-filter:blur(14px);-webkit-backdrop-filter:blur(14px);
  background:rgba(11,15,23,.8);border-bottom:1px solid var(--rim);
}}
.topbar-in{{display:flex;align-items:center;justify-content:space-between;gap:14px;padding:12px 0;flex-wrap:wrap}}
.brand{{display:inline-flex;align-items:center;gap:9px;font-weight:700;color:#fff;font-size:1.02rem;letter-spacing:.01em}}
.brand:hover{{text-decoration:none}}
.brand img{{display:block;border-radius:6px}}
.brand span{{color:var(--accent-hi)}}
.navlinks{{display:flex;flex-wrap:wrap;gap:14px;font-size:.9rem}}
.navlinks a{{color:var(--ink2)}}
.navlinks a:hover{{color:#fff}}
header.hero{{padding:44px 0 28px}}
.badges{{display:flex;flex-wrap:wrap;gap:8px;margin-bottom:14px}}
.badge{{
  display:inline-flex;align-items:center;gap:6px;padding:4px 10px;border-radius:999px;
  font-size:.82rem;font-weight:600;border:1px solid var(--rim);background:var(--card);color:var(--ink2);
}}
.badge.ver{{border-color:rgba(59,130,246,.45);color:#93c5fd}}
.badge.ok{{border-color:rgba(34,197,94,.4);color:#86efac}}
h1{{font-size:clamp(1.75rem,3.4vw,2.65rem);line-height:1.18;margin:0 0 14px;letter-spacing:-.02em}}
.lead{{font-size:1.08rem;color:var(--ink2);max-width:78ch;margin:0 0 22px}}
.cta{{display:flex;flex-wrap:wrap;gap:10px;margin:20px 0 26px}}
.btn{{
  display:inline-flex;align-items:center;gap:8px;padding:11px 17px;border-radius:10px;
  font-weight:600;font-size:.95rem;border:1px solid var(--rim);background:var(--card-solid);color:#f8fafc;
  transition:border-color .15s,transform .15s,background .15s;
}}
.btn:hover{{text-decoration:none;border-color:rgba(96,165,250,.55);transform:translateY(-1px)}}
.btn.primary{{background:linear-gradient(135deg,#2563eb,#1d4ed8);border-color:#3b82f6}}
.btn.green{{background:linear-gradient(135deg,#16a34a,#15803d);border-color:#22c55e}}
.btn.discord{{background:linear-gradient(135deg,#5865F2,#4752C4);border-color:#7289DA}}
.btn.coffee{{background:linear-gradient(135deg,#f59e0b,#d97706);border-color:#fbbf24;color:#0b0f17}}
.btn.coffee:hover{{border-color:#fde68a;color:#0b0f17}}
.support-card{{
  background:var(--card);border:1px solid var(--rim);border-radius:var(--radius);
  padding:22px 24px;display:flex;flex-wrap:wrap;align-items:center;justify-content:space-between;gap:16px;
}}
.support-card p{{margin:6px 0 0;max-width:62ch}}
.hero-shot{{
  border-radius:16px;overflow:hidden;border:1px solid var(--rim);background:#0f172a;
  box-shadow:0 24px 60px rgba(0,0,0,.45);
}}
.hero-shot img{{display:block;width:100%;height:auto}}
.caption{{font-size:.88rem;color:var(--muted);padding:10px 14px;border-top:1px solid var(--rim)}}
section{{padding:34px 0}}
h2{{font-size:1.55rem;margin:0 0 12px;letter-spacing:-.01em}}
h3{{font-size:1.12rem;margin:0 0 8px;color:#f1f5f9}}
p{{color:var(--ink2)}}
.table-wrap{{overflow-x:auto;border:1px solid var(--rim);border-radius:var(--radius);background:var(--card)}}
table{{width:100%;border-collapse:collapse;font-size:.94rem}}
th,td{{text-align:left;padding:12px 14px;border-bottom:1px solid rgba(148,163,184,.12);vertical-align:top}}
th{{background:rgba(15,23,42,.75);color:#f8fafc;font-weight:600}}
tr:last-child td{{border-bottom:none}}
.grid-2{{display:grid;grid-template-columns:repeat(auto-fit,minmax(310px,1fr));gap:18px}}
.card{{
  background:var(--card);border:1px solid var(--rim);border-radius:var(--radius);
  padding:18px;display:flex;flex-direction:column;gap:10px;
}}
.card img{{width:100%;height:auto;border-radius:10px;border:1px solid rgba(148,163,184,.14);display:block}}
.card ul{{margin:4px 0 0;padding-left:18px;color:var(--ink2)}}
.card li{{margin:5px 0}}
.phone-pair{{display:grid;grid-template-columns:1fr 1fr;gap:10px}}
.phone-pair img{{max-height:420px;object-fit:contain;background:#090d16}}
.callout{{
  border:1px solid rgba(245,158,11,.35);background:rgba(245,158,11,.08);
  border-radius:12px;padding:14px 16px;margin-top:16px;color:#fde68a;font-size:.94rem;
}}
.callout strong{{color:#fef3c7}}
ol.steps{{padding-left:20px;color:var(--ink2)}}
ol.steps li{{margin:8px 0}}
.targets{{display:flex;flex-wrap:wrap;gap:8px;list-style:none;padding:0;margin:12px 0 0}}
.faq-item{{
  background:var(--card);border:1px solid var(--rim);border-radius:12px;
  padding:14px 16px;margin-bottom:10px;
}}
.faq-item summary{{cursor:pointer;font-weight:600;color:#f8fafc}}
.faq-item p{{margin:10px 0 0}}
footer{{
  margin-top:26px;padding:26px 0 42px;border-top:1px solid var(--rim);
  font-size:.9rem;color:var(--muted);
}}
footer .foot-links{{display:flex;flex-wrap:wrap;gap:10px 14px;margin-bottom:10px}}
</style>
</head>
<body>

<nav class="topbar" aria-label="Primary">
  <div class="wrap topbar-in">
    <a class="brand" href="{site_root}"><img src="orbitos_logo.svg" alt="" width="26" height="26">Orbit<span>OS</span></a>
    <div class="navlinks">
      <a href="#compare">Stock vs OrbitOS</a>
      <a href="#features">Modules</a>
      <a href="#printers">Printers</a>
      <a href="#install">Install</a>
      <a href="#faq">FAQ</a>
      <a href="{DISCORD_URL}" target="_blank" rel="noopener">Discord</a>
      <a href="{repo_url}">GitHub</a>
    </div>
  </div>
</nav>

<main class="wrap">
  <header class="hero">
    <div class="badges">
      <span class="badge ver">Latest Release: {e_tag} ({e_pub})</span>
      <span class="badge ok">6 Targets · 16K · 12K · Mars 5 Ultra</span>
      <span class="badge">100% Local LAN · No Cloud Required</span>
      <span class="badge">Source available</span>
    </div>
    <h1>OrbitOS — Custom Firmware for Elegoo Saturn 4 Ultra (12K / 16K) &amp; Mars 5 Ultra</h1>
    <p class="lead">
      Closed-loop 40 Hz strain-gauge resin printing, live LCD RLE Elephant's Foot &amp; XY shrinkage compensation,
      an in-browser STL calibration slicer with 3D nameplates, guided Klipper <code>HH:MM</code> bed leveling,
      and a frosted-glass desktop &amp; mobile web dashboard — built by <strong>{e_owner}</strong>
      (<code>{e_repo}</code>).
    </p>
    <div class="cta">
      <a class="btn green" href="{builder_exe_url}">Download Windows OrbitOS Builder (.exe)</a>
      <a class="btn primary" href="{latest_url}">Latest OrbitOS Release ({e_tag})</a>
      <a class="btn discord" href="{DISCORD_URL}" target="_blank" rel="noopener">Join Discord Community</a>
      <a class="btn" href="{repo_url}">GitHub Repository</a>
      {manual_btn}
    </div>
    <figure class="hero-shot" style="margin:0">
      <img src="screenshots/overview.png" alt="OrbitOS frosted-glass local WebGUI dashboard for Elegoo Saturn 4 Ultra and Mars 5 Ultra showing live 40 Hz force chart and layer preview" width="1600" height="900">
      <figcaption class="caption">OrbitOS frosted-glass local WebGUI (<code>http://&lt;printer-ip&gt;/</code>) — live 40 Hz force chart, 640&times;360 real-time layer preview, and instant dynamic mode controls.</figcaption>
    </figure>
  </header>

  <section id="compare">
    <h2>Stock Elegoo Firmware vs. OrbitOS</h2>
    <p>Stock firmware runs fixed blind wait timers and full 140&deg; tilt strokes on every layer regardless of model geometry or resin viscosity. OrbitOS taps the printer's built-in force sensor and live LCD RLE stream to adapt wait times, peel kinematics, exposure, and dimensional accuracy in real time.</p>
    <div class="table-wrap">
      <table>
        <thead>
          <tr><th>Area</th><th>Stock Elegoo Firmware</th><th>OrbitOS (Custom Firmware)</th></tr>
        </thead>
        <tbody>
          <tr><td><strong>Wait Before Cure</strong></td><td>Blind fixed timer per slicer profile</td><td><strong>Dynamic Wait</strong> — triggers UV the moment squeeze-out settles (down to <code>0.6 s</code>)</td></tr>
          <tr><td><strong>Tilt Peel &amp; Speed</strong></td><td>Fixed speed &amp; full <code>140&deg;</code> stroke on every layer</td><td><strong>Dynamic Lift + Auto-Slow + Dynamic Tilt</strong> — adapts speed to suction &amp; reverses early (<code>&ge; 45&deg;</code>)</td></tr>
          <tr><td><strong>Z-Axis Step</strong></td><td>Two slow <code>0.05 mm/s</code> Z pauses per layer</td><td><strong>Z Single Rise</strong> — one smooth continuous Z lift during vat return (<code>0.05&ndash;5.0 mm/s</code>)</td></tr>
          <tr><td><strong>Elephant's Foot &amp; XY Scale</strong></td><td>Static slicer bake (erodes thin details)</td><td><strong>Live RLE Engine</strong> — true 2-stage Core &rarr; Edge EFC &amp; per-resin <code>95&ndash;105%</code> XY scaling without re-slicing</td></tr>
          <tr><td><strong>Exposure Calibration</strong></td><td>Slice, duplicate &amp; label manually on PC</td><td><strong>Browser STL Slicer</strong> — 1&ndash;8 zones at native LCD resolution with raised 3D nameplate tabs</td></tr>
          <tr><td><strong>Bed Leveling</strong></td><td>Paper guesswork</td><td><strong>Guided 7-Step Puck Probe</strong> with Klipper <code>HH:MM</code> screw turn guide</td></tr>
          <tr><td><strong>16K Force Sensor</strong></td><td>Throttled <code>5 Hz</code> sampling</td><td><strong>IRQ-safe 40 Hz mode</strong> (live <code>5 Hz &harr; 40 Hz</code> toggle in WebGUI)</td></tr>
          <tr><td><strong>Telemetry &amp; Diagnostics</strong></td><td>None</td><td><strong>Telemetry Studio</strong> — 40 Hz min/max force envelope, anomaly pills, 4K PNG &amp; CSV/ZIP export</td></tr>
          <tr><td><strong>Safety &amp; Privacy</strong></td><td>Cloud telemetry, forced OTA, settings reset bug</td><td><strong>100% Local LAN</strong> (+ live Elegoo Cloud toggle), Vat Debris Guard, Settings/Wi-Fi backup guard, 1-click Wi-Fi OTA</td></tr>
        </tbody>
      </table>
    </div>
  </section>

  <section id="features">
    <h2>Core Feature Modules</h2>
    <p>Every module can be toggled independently — including mid-print (changes queue and apply cleanly between layers).</p>
    <div class="grid-2">
      <article class="card">
        <h3>Telemetry Studio &amp; 4K UHD PNG Export</h3>
        <img src="screenshots/telemetry_studio.png" alt="Telemetry Studio synchronized 40 Hz dual-chart inspector for resin peel force and print stages" loading="lazy">
        <ul>
          <li>Live streaming from layer 1 and post-print replay of archived jobs from <code>sglog/</code>.</li>
          <li>True 40 Hz min/max force envelope alongside solid area, islands, peel chord, Dynamic Wait, speeds, tilt angles, and vat temp.</li>
          <li>Anomaly jump pills (Top-3 peaks, Max Wait, No-Peel, Slowed), Algorithm Inspector, 1-click 4K PNG, and CSV/ZIP export.</li>
        </ul>
      </article>

      <article class="card">
        <h3>Full Auto Tilt Control</h3>
        <img src="screenshots/full_auto.png" style="max-width:360px" alt="Full Auto on Fast with live settings for all four controls" loading="lazy">
        <p>Start with <strong>Balanced</strong>, choose <strong>Delicate</strong> for fine supports or <strong>Fast</strong> for sturdy models. Full Auto adjusts wait time, peel speed, force limit and tilt angle together on each layer.</p>
        <p>Prefer to tune individual values? Loading a Manual preset copies the settings once and leaves you in control.</p>
        <a href="{manual_url}#full-auto">Compare presets and read the live force limits</a>
      </article>
      <article class="card">
        <h3>Dynamic Wait (Real-Time Squeeze-Out Settling)</h3>
        <img src="screenshots/mod_dynamic_wait.png" alt="Dynamic Wait settings and per-layer settling bars in the WebGUI" loading="lazy">
        <ul>
          <li>Monitors downward squeeze-out force after retraction and starts UV cure as soon as resin stops flowing within your gram window (down to <code>0.6 s</code>).</li>
          <li>Independent bottom &amp; transition rules eliminate blooming while saving hours on light support layers.</li>
        </ul>
      </article>

      <article class="card">
        <h3>Dynamic Tilt, Dynamic Lift &amp; Z Single Rise</h3>
        <img src="screenshots/mod_dynamic_tilt.png" alt="Dynamic Tilt, Dynamic Lift, Auto-Slow, and Z Single Rise configuration panel" loading="lazy">
        <ul>
          <li><strong>Dynamic Lift + Auto-Slow:</strong> speeds up easy layers and slows smoothly when suction approaches your Max Peel Force ceiling or upcoming area jumps.</li>
          <li><strong>Dynamic Tilt:</strong> detects film separation (<code>Sep&deg;</code>) and reverses early (down to <code>45&deg;</code> vs. stock <code>140&deg;</code>) with Geometry Gate and optional Snap-Off Finish.</li>
          <li><strong>Z Single Rise &amp; Quiet Tilt:</strong> continuous Z lift during vat return plus opt-in ~31 kHz silent stepper drive.</li>
        </ul>
      </article>

      <article class="card">
        <h3>True 2-Stage Elephant's Foot Compensation (Live RLE)</h3>
        <img src="screenshots/mod_efc.png" alt="True 2-stage Core to Edge Elephant Foot Compensation panel with 6-zone test" loading="lazy">
        <ul>
          <li>Splits bottom and transition layers live in the printer's compressed RLE stream into <strong>Core Curing</strong> followed by <strong>Edge Curing</strong>.</li>
          <li>Anchors the part inside-out while squeezed resin escapes freely — zero bottom flare, full adhesion, intact fine details, no re-slicing.</li>
          <li>Built-in 6-Zone EFC calibration test prints 6 inset widths (&micro;m) in a single run.</li>
        </ul>
      </article>

      <article class="card">
        <h3>Per-Resin XY Shrinkage &amp; Resin Profiles</h3>
        <img src="screenshots/mod_resins_xy.png" alt="Resin Profiles, UV Power percentage, live XY Shrinkage Compensation, and Manual Exposure" loading="lazy">
        <ul>
          <li>Independent live X/Y scaling (<code>95.00%&ndash;105.00%</code>) in the RLE stream with Area Anti-Aliasing preservation and edge-clip detection.</li>
          <li>Reusable per-resin, per-layer-height profiles covering exposure, wait limits, UV Power (<code>30&ndash;100%</code>), EFC, and XY scale.</li>
          <li>Mid-print Manual Exposure overrides and support for &gt;2 GB <code>.goo</code>/<code>.ctb</code> uploads.</li>
        </ul>
      </article>

      <article class="card">
        <h3>Exposure Calibration Studio (Browser STL Slicer)</h3>
        <img src="screenshots/calibration_studio.png" alt="In-browser STL Exposure Calibration Studio with 1 to 8 exposure zones and 3D nameplate preview" loading="lazy">
        <ul>
          <li>Drop any <code>.stl</code>, <code>.goo</code>, or <code>.ctb</code> in your browser — slices at native 16K/12K/9K resolution with 1&ndash;8 independent exposure zones.</li>
          <li>Fuses raised 3D nameplate tabs onto every tile (<code>#1 1.85s &middot; 35um &middot; UV100%</code>) so pieces never mix up during wash &amp; cure.</li>
          <li>Includes Spot Vat Clean and a resin-free 6-Zone LCD Screen Test.</li>
        </ul>
      </article>

      <article class="card">
        <h3>Guided Bed Leveling (Klipper HH:MM) &amp; Force Calibration</h3>
        <img src="screenshots/bed_leveling_adjust.png" alt="Guided Bed Leveling Step 7 showing exact Klipper HH:MM clock-face screw turn instructions" loading="lazy">
        <ul>
          <li>Low-force 7-step puck wizard probes center and 4 corners below spring preload and outputs exact <strong>Klipper <code>HH:MM</code></strong> Allen screw turns.</li>
          <li>5-step Force Sensor Calibration Wizard fits true <code>raw/g</code> slope and plate weight, with automatic boot-zero corruption recovery.</li>
        </ul>
      </article>

      <article class="card">
        <h3>Mobile Cockpit, Live Camera &amp; Vat Debris Guard</h3>
        <div class="phone-pair">
          <img src="screenshots/mobile_cockpit.png" alt="Mobile Cockpit compact overview with live layer preview and force chart" loading="lazy">
          <img src="screenshots/mobile_library.png" alt="Mobile Library files, history, and resin profiles hub" loading="lazy">
        </div>
        <ul>
          <li>Compact mobile layout, Landscape Cockpit, and dedicated on-demand Camera tab with iOS Safari support.</li>
          <li>Vat Debris Guard halts Z if cured debris is detected at print start; 16K Smart Vat Heating up to 50&deg;C; 25 kHz ultrasonic silent UV fan PWM on 12K / Mars 5 Ultra.</li>
        </ul>
      </article>
    </div>
  </section>

  <section id="printers">
    <h2>Supported Printers &amp; Firmware Revisions</h2>
    <p>All 6 hardware targets share the full feature set (built-in vat heater controls appear automatically on Saturn 4 Ultra 16K). Both the Windows Builder and WebGUI OTA updater verify hardware identity and block mismatched packages.</p>
    <div class="table-wrap">
      <table>
        <thead>
          <tr><th>Target ID</th><th>Printer &amp; Board Revision</th><th>Required Stock FW</th><th>Notes</th></tr>
        </thead>
        <tbody>
          <tr><td><code>s4u16k_revA</code></td><td><strong>Elegoo Saturn 4 Ultra 16K (Rev A)</strong></td><td><code>V1.5.9</code></td><td>Built-in vat heater + 40 Hz strain gauge</td></tr>
          <tr><td><code>s4u16k_revB</code></td><td><strong>Elegoo Saturn 4 Ultra 16K (Rev B)</strong></td><td><code>V1.5.7B</code></td><td>Built-in vat heater + 40 Hz strain gauge</td></tr>
          <tr><td><code>s4u12k_revA</code></td><td><strong>Elegoo Saturn 4 Ultra 12K (Rev A)</strong></td><td><code>V1.5.3</code></td><td>Full feature set + 25 kHz silent UV fan</td></tr>
          <tr><td><code>s4u12k_revB</code></td><td><strong>Elegoo Saturn 4 Ultra 12K (Rev B)</strong></td><td><code>V1.5.4B</code></td><td>Full feature set + 25 kHz silent UV fan</td></tr>
          <tr><td><code>m5u_revA</code></td><td><strong>Elegoo Mars 5 Ultra 9K (Rev A)</strong></td><td><code>V1.4.3</code></td><td>Full feature set + 25 kHz silent UV fan</td></tr>
          <tr><td><code>m5u_revB</code></td><td><strong>Elegoo Mars 5 Ultra 9K (Rev B)</strong></td><td><code>V1.5.1B</code></td><td>Full feature set + 25 kHz silent UV fan</td></tr>
        </tbody>
      </table>
    </div>
    <ul class="targets" aria-label="Published OTA targets">{target_chips}</ul>
    <div class="callout">
      <strong>Never cross-flash between models or board revisions (Rev A vs. Rev B):</strong>
      Saturn 4 Ultra 12K and Mars 5 Ultra differ in LCD resolution and Z travel, and Rev A (<code>V1.x.x</code>) vs. Rev B (<code>V1.x.xB</code>) boards use different UV lamp drivers.
    </div>
  </section>

  <section id="install">
    <h2>Install &amp; 1-Click Wi-Fi Updates</h2>
    <div class="grid-2">
      <div class="card">
        <h3>First-Time Install (Windows OrbitOS Builder)</h3>
        <img src="screenshots/windows_builder.png" alt="Windows OrbitOS Builder application for Elegoo Saturn 4 Ultra and Mars 5 Ultra" loading="lazy">
        <ol class="steps">
          <li>Download <a href="{builder_url}"><code>Saturn4Ultra-Mars5Ultra-CFW-Builder.exe</code></a> — it automatically pulls the latest OrbitOS delta patches from GitHub.</li>
          <li>Enter your printer IP (or click <strong>Auto-Discover LAN</strong>) and run <strong>Connect &amp; Check</strong> to detect your exact model &amp; board revision.</li>
          <li>Build a verified <code>ChituUpgrade.bin</code> from your printer's cached stock firmware (the builder also saves a stock backup on your PC).</li>
          <li>Insert a <strong>FAT32</strong> USB stick and click <strong>Copy to USB &amp; Verify MD5</strong>.</li>
          <li>Flash via USB on the printer, unplug the stick, perform a <strong>full rear-switch power cycle</strong>, and open <code>http://&lt;printer-ip&gt;/</code>.</li>
        </ol>
      </div>
      <div class="card">
        <h3>1-Click Wi-Fi OTA &amp; Safety Guarantees</h3>
        <img src="img/ota_update.png" alt="1-Click WebGUI Wi-Fi OTA Auto-Update modal" loading="lazy">
        <ul>
          <li><strong>1-Click WebGUI OTA:</strong> Once on OrbitOS, your browser checks GitHub releases while the printer remains 100% offline on your LAN, verifies target &amp; MD5, and preserves passwords, calibration, and profiles.</li>
          <li><strong>Customer-Volume Only:</strong> Only the <code>/customer</code> UBI application volume is modified. Bootloader, partition layout, kernel, and rootfs remain 100% stock.</li>
          <li><strong>No Hardware Mods:</strong> Never open the printer; standard USB update is always available for full stock recovery.</li>
          <li><strong>Privacy First:</strong> Elegoo Cloud &amp; forced OTA are blocked by default, Telnet is off by default, and diagnostic bundles redact Wi-Fi &amp; cloud secrets.</li>
        </ul>
      </div>
    </div>
  </section>

  <section id="faq">
    <h2>Frequently Asked Questions</h2>
    {faq_html}
  </section>

  <section id="support">
    <div class="support-card">
      <div>
        <h2 style="margin:0 0 4px">Community &amp; Support the Project</h2>
        <p>The <a href="{repo_url}/blob/main/LICENSE">OrbitOS Non-Commercial License 2.0</a> allows free non-commercial use. <a href="{repo_url}/blob/main/COMMERCIAL.md">Commercial use requires a separate written license</a>, including printing items for sale on one printer, running a commercial farm or integrating OrbitOS into a product. Join the Discord for help, resin profiles, and RayCraft Slicer updates — or buy me a coffee if OrbitOS improved your prints or saved you hours.</p>
      </div>
      <div class="cta" style="margin:0">
        <a class="btn discord" href="{DISCORD_URL}" target="_blank" rel="noopener">Join Discord Community</a>
        <a class="btn coffee" href="{BUYMEACOFFEE_URL}" target="_blank" rel="noopener">&#9749; Buy Me a Coffee</a>
      </div>
    </div>
  </section>
</main>

<footer>
  <div class="wrap">
    <div class="foot-links">
      <a href="{repo_url}">GitHub: {e_repo}</a> ·
      <a href="{DISCORD_URL}" target="_blank" rel="noopener">Discord Community</a> ·
      <a href="{BUYMEACOFFEE_URL}" target="_blank" rel="noopener">Buy Me a Coffee</a> ·
      <a href="{releases_url}">All Releases ({e_ver})</a> ·
      <a href="{builder_url}">Windows OrbitOS Builder</a> ·
      <a href="{issues_url}">Issues &amp; Porting</a> ·
      <a href="{discussions_url}">Discussions</a>{manual_footer} ·
      <a href="{profile_url}">Author: {e_owner}</a> ·
      <a href="{hub_root}">Patrykvel Projects</a> ·
      <a href="{pages_base}/latest.json">OTA Manifest (JSON)</a>
    </div>
    <div>Not affiliated with, endorsed, or supported by Elegoo. See the <a href="{repo_url}/blob/{e_tag}/LICENSE">license for {e_tag}</a>. Earlier releases retain their original terms. No Elegoo binaries are hosted in this repository.</div>
  </div>
</footer>
{_lightbox_snippet(".hero-shot img, .card img, .phone-pair img")}
</body>
</html>
"""


def main() -> None:
    ap = argparse.ArgumentParser(description="Build GitHub Pages site for CFW.")
    ap.add_argument("--out-dir", default="site", help="Output directory (default: site)")
    ap.add_argument("--repo", default="Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW", help="owner/repo")
    ap.add_argument("--manifest", default="", help="Optional path to latest.json manifest")
    ap.add_argument("--tag", default="", help="Override release tag")
    ap.add_argument("--version", default="", help="Override version string")
    ap.add_argument("--published-at", default="", help="Override ISO published timestamp")
    ap.add_argument("--html-url", default="", help="Override release HTML URL")
    args = ap.parse_args()

    repo_root = Path(__file__).resolve().parent.parent
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    manifest = {}
    if args.manifest and Path(args.manifest).is_file():
        manifest = json.loads(Path(args.manifest).read_text(encoding="utf-8"))

    version = (args.version or manifest.get("version") or _read_version_fallback(repo_root)).strip()
    tag_name = (args.tag or manifest.get("tag") or f"v{version}").strip()
    published_at = (args.published_at or manifest.get("published_at") or "").strip()
    pub_date = published_at[:10] if published_at else _dt.datetime.now(_dt.timezone.utc).strftime("%Y-%m-%d")
    latest_url = (
        args.html_url
        or manifest.get("html_url")
        or f"https://github.com/{args.repo}/releases/latest"
    ).strip()
    assets_map = manifest.get("assets") or {}
    targets = sorted(assets_map.keys()) if assets_map else list(DEFAULT_TARGETS)

    owner, name = args.repo.split("/", 1)
    site_root = f"https://{owner.lower()}.github.io/{name}/"
    repo_url = f"https://github.com/{args.repo}"

    _copy_assets(repo_root, out_dir)
    has_manual = _build_manual(repo_root, out_dir, site_root, repo_url)

    index_html = _build_index_html(
        repo=args.repo,
        version=version,
        tag_name=tag_name,
        pub_date=pub_date,
        latest_url=latest_url,
        targets=targets,
        has_manual=has_manual,
    )
    (out_dir / "index.html").write_text(index_html, encoding="utf-8")

    (out_dir / "robots.txt").write_text(
        f"User-agent: *\nAllow: /\nSitemap: {site_root}sitemap.xml\n",
        encoding="utf-8",
    )

    lastmod_xml = f"<lastmod>{html.escape(pub_date)}</lastmod>" if pub_date else ""
    urls = [f"  <url><loc>{site_root}</loc>{lastmod_xml}</url>"]
    if has_manual:
        urls.append(f"  <url><loc>{site_root}manual.html</loc>{lastmod_xml}</url>")
    (out_dir / "sitemap.xml").write_text(
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">\n'
        + "\n".join(urls)
        + "\n</urlset>\n",
        encoding="utf-8",
    )

    (out_dir / GSC_VERIFY_FILE).write_text(
        f"google-site-verification: {GSC_VERIFY_FILE}",
        encoding="utf-8",
    )

    print(
        f"Built GitHub Pages site in {out_dir} (tag={tag_name}, version={version}, "
        f"manual={has_manual}, targets={len(targets)})"
    )


if __name__ == "__main__":
    main()
