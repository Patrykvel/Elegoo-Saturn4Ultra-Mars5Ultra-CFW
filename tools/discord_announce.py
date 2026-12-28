#!/usr/bin/env python3
"""Post OrbitOS release announcements to Discord webhooks (#announcements and #main-discussion).

Reads release metadata from the GitHub Releases API and posts:
  1. A full formatted release embed to DISCORD_ANNOUNCE_WEBHOOK (#announcements)
  2. A concise, friendly launch card to DISCORD_MAIN_WEBHOOK (#main-discussion)

Environment variables:
  DISCORD_ANNOUNCE_WEBHOOK  Webhook URL for #announcements (optional; skipped if empty)
  DISCORD_MAIN_WEBHOOK      Webhook URL for #main-discussion (optional; skipped if empty)
  GH_TOKEN / GITHUB_TOKEN   Optional GitHub token for higher API rate limits

Usage:
  python3 tools/discord_announce.py --repo Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW --tag v1.5.4
  python3 tools/discord_announce.py --repo Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW --dry-run
"""

from __future__ import annotations

import argparse
import json
import os
import re
import sys
import urllib.error
import urllib.request

ANNOUNCE_CHANNEL_ID = "1583547620939534497"


def _fetch_release(repo: str, tag: str, gh_token: str) -> dict:
    url = (
        f"https://api.github.com/repos/{repo}/releases/tags/{tag}"
        if tag
        else f"https://api.github.com/repos/{repo}/releases/latest"
    )
    headers = {
        "Accept": "application/vnd.github+json",
        "User-Agent": "OrbitOS-Discord-Announcer/1.0",
    }
    if gh_token:
        headers["Authorization"] = f"Bearer {gh_token}"
    req = urllib.request.Request(url, headers=headers)
    with urllib.request.urlopen(req, timeout=20) as r:
        return json.loads(r.read().decode("utf-8"))


def _clean_markdown(text: str) -> str:
    # Collapse excess blank lines and strip HTML comments/tags
    text = re.sub(r"<!--.*?-->", "", text, flags=re.S)
    text = re.sub(r"<[^>]+>", "", text)
    return text.strip()


def _extract_intro_and_highlights(body: str) -> tuple[str, list[str], list[str]]:
    """Return (intro_paragraph, full_highlights, short_highlights)."""
    body = _clean_markdown(body or "")
    lines = body.splitlines()

    intro_lines: list[str] = []
    for ln in lines:
        s = ln.strip()
        if not s:
            if intro_lines:
                break
            continue
        if s.startswith(("#", ">", "-", "*", "|")):
            if intro_lines:
                break
            continue
        intro_lines.append(s)
    intro = " ".join(intro_lines)
    if len(intro) > 420:
        intro = intro[:417].rsplit(" ", 1)[0] + "…"

    # Collect highlights from sections after "## What's New" (or anywhere if absent)
    full_items: list[str] = []
    short_items: list[str] = []
    in_skip = False
    for ln in lines:
        s = ln.strip()
        if s.startswith("## "):
            low = s.lower()
            in_skip = any(k in low for k in ("checksum", "md5", "install", "download", "assets", "sha256", "upgrade"))
            continue
        if in_skip or s.startswith(">"):
            continue
        if s.startswith("### "):
            heading = s[4:].strip()
            if heading:
                full_items.append(f"\n**{heading}**")
                if len(short_items) < 5:
                    short_items.append(f"• **{heading}**")
        elif re.match(r"^[-*]\s+", s):
            item = re.sub(r"^[-*]\s+", "", s).strip()
            item = re.sub(r"\[([^\]]+)\]\([^)]+\)", r"\1", item)
            if len(item) > 260:
                item = item[:257].rsplit(" ", 1)[0] + "…"
            full_items.append(f"• {item}")

    if not short_items:
        for it in full_items:
            if it.startswith("• "):
                short_items.append(it[:140] + ("…" if len(it) > 140 else ""))
                if len(short_items) >= 5:
                    break

    return intro, full_items, short_items


def _pack_lines(lines: list[str], max_chars: int) -> str:
    out: list[str] = []
    total = 0
    for ln in lines:
        add = len(ln) + (1 if out else 0)
        if total + add > max_chars - 24:
            out.append("• *…and more in the full changelog!*")
            break
        out.append(ln)
        total += add
    return "\n".join(out).strip()


def _build_payloads(repo: str, rel: dict) -> tuple[dict, dict]:
    owner, name = repo.split("/", 1)
    site_url = f"https://{owner.lower()}.github.io/{name}/"
    manual_url = f"{site_url}manual.html"
    repo_url = f"https://github.com/{repo}"
    builder_exe = f"{repo_url}/releases/download/cfw-builder/Saturn4Ultra-Mars5Ultra-CFW-Builder.exe"

    tag = (rel.get("tag_name") or "").strip()
    title_raw = (rel.get("name") or tag).strip()
    html_url = (rel.get("html_url") or f"{repo_url}/releases/latest").strip()
    pub_date = (rel.get("published_at") or "")[:10]
    body = rel.get("body") or ""

    intro, full_items, short_items = _extract_intro_and_highlights(body)
    if not intro:
        intro = (
            f"**OrbitOS {tag}** is now available for all 6 supported Elegoo Saturn 4 Ultra (12K / 16K) "
            "and Mars 5 Ultra (Rev A & Rev B) targets!"
        )

    highlights_text = _pack_lines(full_items, 1800)
    desc_announce = intro
    if highlights_text:
        desc_announce = f"{intro}\n\n__**What's New**__\n{highlights_text}"
    if len(desc_announce) > 3900:
        desc_announce = desc_announce[:3890].rsplit("\n", 1)[0] + "\n…"

    announce_payload = {
        "username": "OrbitOS Releases",
        "embeds": [
            {
                "title": f"🚀 {title_raw}" if "orbitos" in title_raw.lower() else f"🚀 OrbitOS {tag} Released!",
                "url": html_url,
                "description": desc_announce,
                "color": 0x0A84FF,
                "fields": [
                    {
                        "name": "⚡ How to Update",
                        "value": (
                            "• **Already on OrbitOS / CFW (V1.3.0+):** Open `http://<printer-ip>/` → "
                            "**System → Printer & Firmware → Check updates** (1-click Wi-Fi OTA — keeps password, profiles & calibration).\n"
                            f"• **First-time install:** Download the [**Windows OrbitOS Builder (.exe)**]({builder_exe}).\n"
                            "• **Important:** After updating, flip the physical rear power switch **OFF (5 s) → ON**."
                        ),
                        "inline": False,
                    },
                    {
                        "name": "🔗 Links",
                        "value": (
                            f"📦 [**Full Release Notes & Downloads**]({html_url})\n"
                            f"🌐 [**OrbitOS Website**]({site_url}) · 📖 [**User Manual (22 Chapters)**]({manual_url})"
                        ),
                        "inline": False,
                    },
                ],
                "footer": {
                    "text": f"OrbitOS {tag} · 6 Targets (S4U 16K/12K & Mars 5 Ultra Rev A/B)"
                    + (f" · {pub_date}" if pub_date else "")
                },
            }
        ],
    }

    short_list = _pack_lines(short_items, 750)
    main_desc = f"🎉 **OrbitOS {tag}** is live and ready for 1-click Wi-Fi OTA update!\n"
    if short_list:
        main_desc += f"\n**Highlights:**\n{short_list}\n"
    main_desc += (
        f"\n👉 Full changelog & download links in <#{ANNOUNCE_CHANNEL_ID}> "
        f"or on [**GitHub Releases**]({html_url}).\n"
        "Remember to do a **rear-switch power cycle** after updating — drop your feedback or questions right here!"
    )

    main_payload = {
        "username": "OrbitOS Releases",
        "embeds": [
            {
                "title": f"✨ New Firmware Released: OrbitOS {tag}",
                "url": html_url,
                "description": main_desc,
                "color": 0x30D158,
                "footer": {"text": "Update in 1 click via WebGUI → System → Check updates"},
            }
        ],
    }

    return announce_payload, main_payload


def _post_webhook(url: str, payload: dict) -> dict:
    sep = "&" if "?" in url else "?"
    req = urllib.request.Request(
        f"{url}{sep}wait=true",
        data=json.dumps(payload).encode("utf-8"),
        headers={
            "Content-Type": "application/json",
            "User-Agent": "OrbitOS-Discord-Announcer/1.0",
        },
        method="POST",
    )
    with urllib.request.urlopen(req, timeout=20) as r:
        return json.loads(r.read().decode("utf-8"))


def main() -> int:
    ap = argparse.ArgumentParser(description="Announce an OrbitOS GitHub release to Discord webhooks.")
    ap.add_argument("--repo", default="Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW", help="owner/repo")
    ap.add_argument("--tag", default="", help="Release tag (defaults to latest release)")
    ap.add_argument("--dry-run", action="store_true", help="Print formatted payloads without posting")
    args = ap.parse_args()

    gh_token = os.environ.get("GH_TOKEN") or os.environ.get("GITHUB_TOKEN") or ""
    wh_announce = (os.environ.get("DISCORD_ANNOUNCE_WEBHOOK") or "").strip()
    wh_main = (os.environ.get("DISCORD_MAIN_WEBHOOK") or "").strip()

    rel = _fetch_release(args.repo, args.tag.strip(), gh_token)
    tag = rel.get("tag_name", "")
    if tag.startswith(("cfw-builder", "builder-")):
        print(f"Skipping non-firmware release tag: {tag}")
        return 0

    announce_payload, main_payload = _build_payloads(args.repo, rel)

    if args.dry_run:
        print("=== #announcements payload ===")
        print(json.dumps(announce_payload, indent=2, ensure_ascii=False))
        print("\n=== #main-discussion payload ===")
        print(json.dumps(main_payload, indent=2, ensure_ascii=False))
        return 0

    if not wh_announce and not wh_main:
        print("No Discord webhook URLs configured; skipping announcement.")
        return 0

    if wh_announce:
        msg = _post_webhook(wh_announce, announce_payload)
        print(f"Posted full announcement to #announcements (message_id={msg.get('id')})")
    if wh_main:
        msg = _post_webhook(wh_main, main_payload)
        print(f"Posted launch summary to #main-discussion (message_id={msg.get('id')})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
