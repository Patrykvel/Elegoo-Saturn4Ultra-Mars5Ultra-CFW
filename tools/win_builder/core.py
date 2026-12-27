#!/usr/bin/env python3
"""Pure-Python core engine for the Saturn 4 Ultra CFW Builder.

Zero external dependencies (Python standard library + tools/delta.py only).
Handles:
  - SDCP LAN printer auto-discovery (UDP port 3000, M99999)
  - Read-only printer probing over HTTP :3030 (board/version/CFW detection)
  - Streaming download & checksum verification of cached stock ChituUpgrade.bin
  - Customer-volume-only binary delta patching (SGPATCH1) & exact repacking
  - UBIFS fmt_version=4 & superblock safety checks
  - Windows FAT32 USB drive detection + write & read-back MD5 verification
  - Read-only board report export for unsupported printer revisions
"""

import ctypes
import hashlib
import json
import os
import re
import shutil
import socket
import struct
import sys
import tempfile
import time
import urllib.error
import urllib.request
import zipfile
import zlib

# Allow importing tools/delta.py whether run from repo root or PyInstaller bundle
_HERE = os.path.dirname(os.path.abspath(__file__))
_TOOLS_DIR = os.path.dirname(_HERE)
for _p in (_HERE, _TOOLS_DIR):
    if _p not in sys.path:
        sys.path.insert(0, _p)

import delta  # noqa: E402
import ed25519  # noqa: E402

# Pinned Ed25519 release signing public key (matches mods/customer/mod/cfw_pub.key)
CFW_RELEASE_PUBKEY_HEX = "d3093b113a6d7a56d5f0eccc9b956ec519e97a3053a27bfa86ed015407694632"
CFW_OTA_NAME_RE = re.compile(r"^cfw_update_([A-Za-z0-9_]+?)(?:_v[0-9][0-9A-Za-z._-]*)?\.tar\.gz$")

HEADER_SIZE = 0x4000
CRC_LEN = 8
LEB_SIZE = 126976
SCRIPT_MAX = 4096
FOOTER_MAGIC = b"12345678"
UBIFS_MAGIC = b"\x31\x18\x10\x06"
SB_NODE = 6
PROTECTED_SECTIONS = {"cis", "set_partition", "ipl", "ipl_cust", "uboot", "set_config"}
ELEGOO_SATURN_FW_URL = "https://wiki.elegoo.com/en/download-center/firmware/saturn"
ELEGOO_MARS_FW_URL = "https://wiki.elegoo.com/en/download-center/firmware/mars"
ELEGOO_FW_URL = ELEGOO_SATURN_FW_URL

GITHUB_REPO = "Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW"
GITHUB_RELEASES_API = f"https://api.github.com/repos/{GITHUB_REPO}/releases?per_page=15"
GITHUB_PAGES_LATEST_URL = "https://patrykvel.github.io/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/updates/latest.json"
BUILDER_RELEASE_TAG = "cfw-builder"
BUILDER_RELEASE_URL = f"https://github.com/{GITHUB_REPO}/releases/tag/{BUILDER_RELEASE_TAG}"
HTTP_UA = "ElegooCFWBuilder/2.1"

FATLOAD_RE = re.compile(
    r"(fatload usb 0 0x[0-9a-fA-F]+ \$\(UpgradeImage\) )(0x[0-9a-fA-F]+) (0x[0-9a-fA-F]+)"
)
FATLOAD_PARSE_RE = re.compile(
    r"fatload usb 0 (0x[0-9a-fA-F]+) \$\(UpgradeImage\) (0x[0-9a-fA-F]+) (0x[0-9a-fA-F]+)"
)
PARTITION_RE = re.compile(r"^# File Partition: (\S+)")
BOARD_RE = re.compile(r"setenv\s+cbd_board_name\s+(\S+)")
VER_RE = re.compile(r"^#upgrade_bin_version=(\S+)", re.MULTILINE)


def resource_path(*parts: str) -> str:
    """Resolve bundled data paths both in PyInstaller onefile/onedir and from source."""
    base = getattr(sys, "_MEIPASS", os.path.dirname(os.path.abspath(__file__)))
    return os.path.join(base, *parts)


def default_patches_dir() -> str:
    """Locate the patches directory (bundled in exe or repo build/win_patches)."""
    candidates = [
        resource_path("patches"),
        os.path.join(os.path.dirname(_TOOLS_DIR), "build", "win_patches"),
        os.path.join(_HERE, "patches"),
    ]
    for c in candidates:
        if os.path.isfile(os.path.join(c, "manifest.json")):
            return c
    return candidates[0]


def parse_cfw_version(ver: str) -> tuple[int, ...]:
    """Parse a CFW release version string ('v1.4.7', 'v1.31', 'RELEASE V1.4.7') into a comparable tuple.

    Normalizes legacy 2-part tags like 'v1.31' -> (1, 3, 1) so they sort below 'v1.3.5' / 'v1.4.7'.
    """
    if not ver:
        return ()
    m = re.search(r"(?:RELEASE\s+)?[vV]?(\d+(?:\.\d+)+)", ver)
    if not m:
        return ()
    parts = [int(p) for p in m.group(1).split(".")]
    if len(parts) == 2:
        if parts[1] >= 10:
            parts = [parts[0], parts[1] // 10, parts[1] % 10]
        else:
            parts = [parts[0], parts[1], 0]
    return tuple(parts)


def format_cfw_version(manifest: dict | None) -> str:
    """Return a clean display version like 'V1.4.7' from a manifest dict."""
    if not manifest:
        return "CFW"
    cv = manifest.get("cfw_version") or ""
    m = re.search(r"RELEASE\s+(V[0-9][0-9.]*)", cv, re.IGNORECASE)
    if m:
        return m.group(1).upper()
    tag = (manifest.get("release_tag") or manifest.get("version") or "CFW").strip()
    if tag.lower().startswith("v") and len(tag) > 1 and tag[1].isdigit():
        return "V" + tag[1:]
    if tag and tag[0].isdigit():
        return "V" + tag
    return tag


def user_cache_dir() -> str:
    """Return a persistent per-user cache directory for downloaded GitHub CFW patches."""
    if sys.platform == "win32":
        base = os.environ.get("LOCALAPPDATA") or os.path.join(os.path.expanduser("~"), "AppData", "Local")
        return os.path.join(base, "ElegooCFWBuilder", "patches_cache")
    base = os.environ.get("XDG_CACHE_HOME") or os.path.join(os.path.expanduser("~"), ".cache")
    return os.path.join(base, "elegoo-cfw-builder", "patches_cache")


def verify_patches_dir(patches_dir: str, allow_unsigned: bool | None = None) -> dict:
    """Load manifest.json, verify its Ed25519 signature, and check SHA-256 of every .sgpatch file."""
    if allow_unsigned is None:
        allow_unsigned = os.environ.get("CFW_ALLOW_UNSIGNED") == "1"
    mpath = os.path.join(patches_dir, "manifest.json")
    if not os.path.isfile(mpath):
        raise FileNotFoundError(f"manifest.json not found in {patches_dir}")
    raw_manifest = open(mpath, "rb").read()
    sig_path = os.path.join(patches_dir, "manifest.json.sig")
    if os.path.isfile(sig_path):
        sig_bytes = ed25519.load_hex_key(sig_path, 64)
        pub_bytes = bytes.fromhex(CFW_RELEASE_PUBKEY_HEX)
        if not ed25519.verify(pub_bytes, raw_manifest, sig_bytes):
            raise ValueError("Patch manifest Ed25519 signature verification FAILED")
    elif not allow_unsigned:
        raise ValueError(
            "Unsigned patch manifest (manifest.json.sig missing; set CFW_ALLOW_UNSIGNED=1 for legacy/dev patches)"
        )
    manifest = json.loads(raw_manifest.decode("utf-8"))
    targets = manifest.get("targets")
    if not isinstance(targets, list) or not targets:
        raise ValueError("Invalid manifest.json: no targets defined")

    def _check_patch(spec: dict) -> None:
        pf = spec.get("patch_file") or ""
        psha = spec.get("patch_sha256") or ""
        if not pf or "/" in pf or "\\" in pf or ".." in pf:
            raise ValueError(f"Invalid patch filename in manifest: {pf!r}")
        if not psha or len(psha) != 64:
            raise ValueError(f"Missing or invalid patch_sha256 in manifest for {pf!r}")
        pp = os.path.join(patches_dir, pf)
        if not os.path.isfile(pp):
            raise FileNotFoundError(f"Missing patch file: {pf}")
        h = hashlib.sha256()
        with open(pp, "rb") as f:
            while True:
                b = f.read(262144)
                if not b:
                    break
                h.update(b)
        if h.hexdigest() != psha:
            raise ValueError(f"Patch SHA-256 mismatch for {pf}")

    for t in targets:
        _check_patch(t)
        for gv in (t.get("gauge_variants") or {}).values():
            _check_patch(gv)
    return manifest


def load_manifest(patches_dir: str | None = None) -> tuple[dict, str]:
    pdir = patches_dir or default_patches_dir()
    mpath = os.path.join(pdir, "manifest.json")
    if not os.path.isfile(mpath):
        raise FileNotFoundError(
            f"Patch manifest not found at {mpath}. Build patches first with tools/build_release_patches.py."
        )
    with open(mpath, "r", encoding="utf-8") as f:
        return json.load(f), pdir


def load_best_local_manifest(patches_dir: str | None = None) -> tuple[dict, str, str]:
    """Load the newest valid local manifest (bundled vs previously cached GitHub patches).

    Returns (manifest, patches_dir, source) where source is 'custom', 'cached', or 'bundled'.
    """
    if patches_dir:
        m, pdir = load_manifest(patches_dir)
        return m, pdir, "custom"

    bundled_m, bundled_dir = load_manifest(None)
    best_m, best_dir, best_src = bundled_m, bundled_dir, "bundled"
    best_ver = parse_cfw_version(format_cfw_version(bundled_m))

    cdir = user_cache_dir()
    if os.path.isdir(cdir):
        for name in os.listdir(cdir):
            cand = os.path.join(cdir, name)
            if not os.path.isdir(cand) or not os.path.isfile(os.path.join(cand, "manifest.json")):
                continue
            try:
                cm = verify_patches_dir(cand)
                cv = parse_cfw_version(format_cfw_version(cm))
                if cv and cv > best_ver:
                    best_m, best_dir, best_src, best_ver = cm, cand, "cached", cv
            except Exception:
                continue

    return best_m, best_dir, best_src


def _is_builder_release_tag(tag: str) -> bool:
    t = (tag or "").strip().lower()
    return t == BUILDER_RELEASE_TAG or t.startswith("builder-") or t.startswith("cfw-builder")


def _http_get_json(url: str, timeout: float = 8.0) -> dict | list:
    req = urllib.request.Request(
        url,
        headers={
            "User-Agent": HTTP_UA,
            "Accept": "application/vnd.github+json, application/json",
        },
    )
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        return json.loads(resp.read().decode("utf-8"))


def fetch_github_status(timeout: float = 8.0) -> dict:
    """Query GitHub Pages OTA manifest and GitHub Releases for latest CFW & builder patches.

    Returns:
      {
        "latest_ota": {version, tag, name, html_url, published_at, notes, assets} | None,
        "latest_patch_release": {version, tag, html_url, published_at, win_patches_url,
                                 win_patches_size, manifest_url, assets_by_name} | None,
        "errors": [str, ...],
      }
    """
    out: dict = {
        "latest_ota": None,
        "latest_patch_release": None,
        "errors": [],
    }

    # 1. Fast CDN check via GitHub Pages updates/latest.json (no GitHub API rate limit)
    try:
        pages = _http_get_json(GITHUB_PAGES_LATEST_URL, timeout=timeout)
        if isinstance(pages, dict) and pages.get("tag"):
            out["latest_ota"] = {
                "version": str(pages.get("version") or "").lstrip("vV"),
                "tag": str(pages.get("tag") or ""),
                "name": str(pages.get("name") or pages.get("tag") or ""),
                "html_url": str(pages.get("html_url") or f"https://github.com/{GITHUB_REPO}/releases"),
                "published_at": str(pages.get("published_at") or ""),
                "notes": str(pages.get("notes") or ""),
                "assets": pages.get("assets") or {},
            }
    except Exception as e:
        out["errors"].append(f"GitHub Pages: {e}")

    # 2. GitHub Releases API for full release list (win_patches.zip / manifest.json + *.sgpatch)
    try:
        rels = _http_get_json(GITHUB_RELEASES_API, timeout=timeout)
        if isinstance(rels, list):
            for rel in rels:
                if not isinstance(rel, dict) or rel.get("draft") or rel.get("prerelease"):
                    continue
                tag = str(rel.get("tag_name") or "").strip()
                if not tag or _is_builder_release_tag(tag):
                    continue
                vt = parse_cfw_version(tag)
                if not vt:
                    continue
                ver_str = ".".join(str(x) for x in vt)
                assets = rel.get("assets") or []
                by_name = {
                    str(a.get("name") or ""): {
                        "url": str(a.get("browser_download_url") or ""),
                        "size": int(a.get("size") or 0),
                    }
                    for a in assets
                    if a.get("name") and a.get("browser_download_url")
                }

                # Update latest_ota if GitHub API has an even newer release than Pages
                cur_ota_v = parse_cfw_version((out["latest_ota"] or {}).get("version", ""))
                if not out["latest_ota"] or vt > cur_ota_v:
                    ota_assets = {}
                    for fname, ainfo in by_name.items():
                        m = CFW_OTA_NAME_RE.match(fname)
                        if m:
                            ota_assets[m.group(1)] = {
                                "file": fname,
                                "size": ainfo["size"],
                                "md5": "",
                                "url": ainfo["url"],
                                "github_url": ainfo["url"],
                            }
                    out["latest_ota"] = {
                        "version": ver_str,
                        "tag": tag,
                        "name": str(rel.get("name") or tag),
                        "html_url": str(rel.get("html_url") or f"https://github.com/{GITHUB_REPO}/releases/tag/{tag}"),
                        "published_at": str(rel.get("published_at") or ""),
                        "notes": str(rel.get("body") or "")[:3000],
                        "assets": ota_assets,
                    }

                # Check if this release carries builder patches (win_patches.zip or manifest.json + *.sgpatch)
                wp = by_name.get("win_patches.zip")
                mf = by_name.get("manifest.json")
                has_patches = bool(wp) or (bool(mf) and any(k.endswith(".sgpatch") for k in by_name))
                if has_patches:
                    cur_pv = parse_cfw_version((out["latest_patch_release"] or {}).get("version", ""))
                    if not out["latest_patch_release"] or vt > cur_pv:
                        out["latest_patch_release"] = {
                            "version": ver_str,
                            "tag": tag,
                            "html_url": str(rel.get("html_url") or f"https://github.com/{GITHUB_REPO}/releases/tag/{tag}"),
                            "published_at": str(rel.get("published_at") or ""),
                            "win_patches_url": wp["url"] if wp else "",
                            "win_patches_size": wp["size"] if wp else 0,
                            "manifest_url": mf["url"] if mf else "",
                            "assets_by_name": by_name,
                        }
    except Exception as e:
        out["errors"].append(f"GitHub API: {e}")

    if not out["latest_ota"] and not out["latest_patch_release"] and out["errors"]:
        raise ConnectionError("; ".join(out["errors"]))
    return out


def _download_file(url: str, dest_path: str, progress_cb=None, label: str = "Downloading...", timeout: float = 25.0) -> int:
    req = urllib.request.Request(url, headers={"User-Agent": HTTP_UA})
    got = 0
    with urllib.request.urlopen(req, timeout=timeout) as resp, open(dest_path, "wb") as f:
        cl = resp.headers.get("Content-Length")
        total = int(cl) if cl and cl.isdigit() else 0
        while True:
            chunk = resp.read(65536)
            if not chunk:
                break
            f.write(chunk)
            got += len(chunk)
            if progress_cb and total > 0:
                progress_cb(got / total, f"{label} ({got / 1024:.0f} / {total / 1024:.0f} KB)")
    return got


def download_and_verify_patches(
    patch_release: dict,
    progress_cb=None,
    timeout: float = 30.0,
) -> tuple[dict, str]:
    """Download, verify (SHA-256), and cache remote builder patches from a GitHub release."""
    tag = str(patch_release.get("tag") or "latest")
    safe_tag = re.sub(r"[^A-Za-z0-9._-]+", "_", tag)
    cache_root = user_cache_dir()
    os.makedirs(cache_root, exist_ok=True)
    target_dir = os.path.join(cache_root, safe_tag)

    # Reuse already cached and verified directory if present
    if os.path.isdir(target_dir):
        try:
            m = verify_patches_dir(target_dir)
            return m, target_dir
        except Exception:
            shutil.rmtree(target_dir, ignore_errors=True)

    tmp_dir = tempfile.mkdtemp(prefix=f"dl_{safe_tag}_", dir=cache_root)
    try:
        stage_dir = os.path.join(tmp_dir, "stage")
        os.makedirs(stage_dir, exist_ok=True)

        wp_url = patch_release.get("win_patches_url") or ""
        if wp_url:
            zip_path = os.path.join(tmp_dir, "win_patches.zip")
            _download_file(
                wp_url,
                zip_path,
                progress_cb=progress_cb,
                label=f"Downloading CFW {tag} patches from GitHub",
                timeout=timeout,
            )
            with zipfile.ZipFile(zip_path, "r") as zf:
                for info in zf.infolist():
                    if info.is_dir():
                        continue
                    # Extract flat basename safely (prevents zip-slip)
                    bn = os.path.basename(info.filename)
                    if not bn or bn.startswith("."):
                        continue
                    with zf.open(info, "r") as src, open(os.path.join(stage_dir, bn), "wb") as dst:
                        shutil.copyfileobj(src, dst)
        else:
            # Individual manifest.json + *.sgpatch assets
            mf_url = patch_release.get("manifest_url") or ""
            by_name = patch_release.get("assets_by_name") or {}
            if not mf_url:
                raise ValueError(f"Release {tag} has neither win_patches.zip nor manifest.json")
            mf_path = os.path.join(stage_dir, "manifest.json")
            _download_file(mf_url, mf_path, label=f"Downloading {tag} manifest.json", timeout=timeout)
            if "manifest.json.sig" in by_name:
                _download_file(
                    by_name["manifest.json.sig"]["url"],
                    os.path.join(stage_dir, "manifest.json.sig"),
                    label=f"Downloading {tag} manifest.json.sig",
                    timeout=timeout,
                )
            with open(mf_path, "r", encoding="utf-8") as f:
                mf_data = json.load(f)
            needed = []
            for t in mf_data.get("targets") or []:
                if t.get("patch_file"):
                    needed.append(t["patch_file"])
                for gv in (t.get("gauge_variants") or {}).values():
                    if gv.get("patch_file"):
                        needed.append(gv["patch_file"])
            for i, pf in enumerate(sorted(set(needed))):
                if pf not in by_name:
                    raise FileNotFoundError(f"Asset {pf} missing from GitHub release {tag}")
                if progress_cb:
                    progress_cb(i / max(1, len(needed)), f"Downloading {pf} ({tag})...")
                _download_file(by_name[pf]["url"], os.path.join(stage_dir, pf), timeout=timeout)

        manifest = verify_patches_dir(stage_dir)
        if os.path.exists(target_dir):
            shutil.rmtree(target_dir, ignore_errors=True)
        os.replace(stage_dir, target_dir)
        return manifest, target_dir
    finally:
        shutil.rmtree(tmp_dir, ignore_errors=True)


def download_ota_bundle(ota_asset: dict, dest_dir: str, timeout: float = 25.0, allow_unsigned: bool | None = None) -> str:
    """Download a cfw_update_<target>_v<X.Y.Z>.tar.gz OTA bundle and verify MD5 + Ed25519 signature."""
    if allow_unsigned is None:
        allow_unsigned = os.environ.get("CFW_ALLOW_UNSIGNED") == "1"
    fname = ota_asset.get("file") or ""
    if not fname or "/" in fname or "\\" in fname or ".." in fname:
        raise ValueError(f"Invalid OTA filename: {fname!r}")
    urls = [u for u in (ota_asset.get("url"), ota_asset.get("github_url")) if u]
    if not urls:
        raise ValueError("No download URL for OTA bundle")
    os.makedirs(dest_dir, exist_ok=True)
    dest = os.path.join(dest_dir, fname)
    part = dest + ".part"
    last_err: Exception | None = None
    pub_bytes = bytes.fromhex(CFW_RELEASE_PUBKEY_HEX)
    for url in urls:
        try:
            _download_file(url, part, timeout=timeout)
            expected_md5 = (ota_asset.get("md5") or "").strip().lower()
            if expected_md5:
                actual_md5 = hash_file(part)["md5"]
                if actual_md5 != expected_md5:
                    raise ValueError(f"OTA bundle MD5 mismatch ({actual_md5} != {expected_md5})")
            ok, why = ed25519.verify_ota_tarball(part, pub_bytes, allow_unsigned=allow_unsigned)
            if not ok:
                raise ValueError(f"OTA bundle signature check failed: {why}")
            os.replace(part, dest)
            return dest
        except Exception as e:
            last_err = e
            try:
                if os.path.exists(part):
                    os.remove(part)
            except OSError:
                pass
    raise IOError(f"Failed to download {fname}: {last_err}")


def discover_printers(timeout: float = 2.5) -> list[dict]:
    """Broadcast SDCP M99999 on UDP port 3000 to discover Elegoo printers on the LAN."""
    found: dict[str, dict] = {}
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        sock.settimeout(0.35)
        sock.bind(("", 0))
        # Send twice in case of Wi-Fi UDP packet loss
        for _ in range(2):
            try:
                sock.sendto(b"M99999", ("255.255.255.255", 3000))
            except OSError:
                pass
            end = time.monotonic() + timeout / 2.0
            while time.monotonic() < end:
                try:
                    data, addr = sock.recvfrom(4096)
                except socket.timeout:
                    break
                except OSError:
                    break
                try:
                    msg = json.loads(data.decode("utf-8", "replace"))
                    d = msg.get("Data") or {}
                    ip = d.get("MainboardIP") or addr[0]
                    if ip:
                        found[ip] = {
                            "ip": ip,
                            "name": d.get("MachineName") or d.get("Name") or "Elegoo Printer",
                            "fw": d.get("FirmwareVersion") or "",
                            "mainboard_id": d.get("MainboardID") or "",
                            "brand": d.get("BrandName") or "ELEGOO",
                        }
                except Exception:
                    continue
    finally:
        sock.close()
    return sorted(found.values(), key=lambda x: x["ip"])


def _http_get_prefix(url: str, max_bytes: int, timeout: float = 6.0) -> tuple[bytes, int | None]:
    """Read up to max_bytes from an HTTP URL (works even if server ignores Range)."""
    req = urllib.request.Request(url, headers={"User-Agent": "ElegooCFWBuilder/2.0"})
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        cl = resp.headers.get("Content-Length")
        total = int(cl) if cl and cl.isdigit() else None
        buf = bytearray()
        while len(buf) < max_bytes:
            chunk = resp.read(min(8192, max_bytes - len(buf)))
            if not chunk:
                break
            buf.extend(chunk)
        return bytes(buf), total


def _http_get_text(url: str, timeout: float = 4.0) -> str | None:
    try:
        data, _ = _http_get_prefix(url, 16384, timeout=timeout)
        return data.decode("utf-8", "replace")
    except Exception:
        return None


def parse_script_header(data: bytes) -> tuple[str, str, str]:
    """Extract (script_text, board_name, upgrade_version) from first 16 KB of ChituUpgrade.bin."""
    header = data[:HEADER_SIZE]
    end = header.find(b"%")
    if end < 0:
        raise ValueError("Invalid ChituUpgrade.bin: no U-Boot script '%' marker in header")
    nl = header.find(b"\n", end)
    script_bytes = header[: nl + 1 if nl >= 0 else end + 1]
    if header[len(script_bytes):].strip(b"\xff"):
        raise ValueError("Invalid ChituUpgrade.bin: unexpected data after script in header")
    script = script_bytes.decode("ascii", "strict")
    bm = BOARD_RE.search(script)
    vm = VER_RE.search(script)
    return script, (bm.group(1) if bm else ""), (vm.group(1) if vm else "")


def parse_fw_version(ver: str) -> tuple[int, ...] | None:
    """Parse version strings like 'V1.5.4B' or '1.5.9' into a comparable integer tuple."""
    nums = re.findall(r"\d+", ver or "")
    return tuple(int(x) for x in nums) if nums else None


def sdcp_matches_stock_version(sdcp_fw: str, stock_ver: str) -> bool:
    """Return False when SDCP running firmware version clearly differs from cached stock_ver."""
    if not sdcp_fw or not stock_ver:
        return True
    sv = parse_fw_version(sdcp_fw)
    cv = parse_fw_version(stock_ver)
    if not sv or not cv:
        return True
    n = min(len(sv), len(cv), 3)
    return sv[:n] == cv[:n]


def check_local_stock_against_probe(local_info: dict | None, probe_info: dict | None) -> str:
    """Cross-check a verified local stock image against the last probed printer.

    Returns an empty string if compatible (or if no printer was probed), or a
    human-readable mismatch reason blocking cross-flash.
    """
    if not local_info or not probe_info:
        return ""
    lt = local_info.get("matched_target")
    if not lt:
        return ""

    cfw_t = (probe_info.get("cfw_target") or "").strip()
    if cfw_t and cfw_t != lt.get("target_id"):
        return (
            f"Connected printer reports CFW target '{cfw_t}', "
            f"but selected local file is for '{lt['target_id']}' ({lt['label']})."
        )

    pt = probe_info.get("matched_target")
    if pt and pt.get("target_id") != lt.get("target_id"):
        return (
            f"Connected printer is '{pt['target_id']}' ({pt['label']}), "
            f"but selected local file is for '{lt['target_id']}' ({lt['label']})."
        )

    pboard = (probe_info.get("board") or "").strip()
    if pboard and lt.get("board") and pboard != lt["board"]:
        return (
            f"Connected printer board is '{pboard}', "
            f"but selected local file is for board '{lt['board']}' ({lt['label']})."
        )

    nm = (probe_info.get("sdcp_name") or "").lower()
    if nm:
        if "mars" in nm and not is_mars_target(lt):
            return (
                f"Connected printer reports '{probe_info['sdcp_name']}' (Mars family), "
                f"but selected local file is for '{lt['label']}'. Refusing cross-flash."
            )
        if "saturn" in nm and is_mars_target(lt):
            return (
                f"Connected printer reports '{probe_info['sdcp_name']}' (Saturn family), "
                f"but selected local file is for '{lt['label']}'. Refusing cross-flash."
            )
        if "16k" in nm and not is_16k_target(lt):
            return (
                f"Connected printer reports '{probe_info['sdcp_name']}' (16K), "
                f"but selected local file is for '{lt['label']}'. Refusing cross-flash."
            )
        if "12k" in nm and is_16k_target(lt):
            return (
                f"Connected printer reports '{probe_info['sdcp_name']}' (12K), "
                f"but selected local file is for '{lt['label']}'. Refusing cross-flash."
            )

    sdcp_fw = (probe_info.get("sdcp_fw") or "").strip()
    if sdcp_fw and lt.get("stock_version") and not sdcp_matches_stock_version(sdcp_fw, lt["stock_version"]):
        return (
            f"Connected printer is running firmware '{sdcp_fw}', "
            f"but selected local file is stock '{lt['stock_version']}' ({lt['label']})."
        )

    return ""


def is_mars_target(target: dict | None) -> bool:
    if not target:
        return False
    tid = (target.get("target_id") or "").lower()
    fam = (target.get("family") or "").lower()
    lbl = (target.get("label") or "").lower()
    return fam == "mars" or tid.startswith("m5u_") or "mars" in lbl


def is_experimental_target(target: dict | None) -> bool:
    if not target:
        return False
    return bool(target.get("experimental", False))


def is_16k_target(target: dict | None) -> bool:
    """Return True if a manifest target supports STM32 strain-gauge board variants (e.g. Saturn 4 Ultra 16K)."""
    if not target:
        return False
    if target.get("gauge_variants"):
        return True
    return str(target.get("target_id") or "") in ("s4u16k_revA", "s4u16k_revB")


def available_gauge_modes(target: dict | None) -> list[str]:
    """Return supported strain-gauge build modes for target ('stock', plus optional '40hz'/'recover5hz' on 16K)."""
    modes = ["stock"]
    if not target or not is_16k_target(target):
        return modes
    gv = target.get("gauge_variants") or {}
    for m in ("40hz", "recover5hz"):
        if m in gv:
            modes.append(m)
    return modes


def fw_url_for_target(target: dict | None) -> str:
    if target and target.get("fw_url"):
        return target["fw_url"]
    return ELEGOO_MARS_FW_URL if is_mars_target(target) else ELEGOO_SATURN_FW_URL


def find_board_targets(board: str, manifest: dict | None) -> list[dict]:
    """Return all manifest targets sharing `board` (note: S4U 12K and M5U share 3ds006/3ds006s)."""
    if not manifest or not board:
        return []
    return [t for t in manifest.get("targets", []) if t.get("board") == board]


def pick_board_target(
    board: str,
    manifest: dict | None,
    sdcp_name: str = "",
    stock_size: int | None = None,
    stock_version: str = "",
) -> tuple[dict | None, list[dict]]:
    """Disambiguate a board match across shared PCBs (3ds006 / 3ds006s).

    Returns (best_target_or_None, all_board_targets).
    """
    cands = find_board_targets(board, manifest)
    if not cands:
        return None, []
    if len(cands) == 1:
        return cands[0], cands

    nm = (sdcp_name or "").lower()
    if "mars" in nm:
        mars = [t for t in cands if is_mars_target(t)]
        if len(mars) == 1:
            return mars[0], cands
    elif "saturn" in nm:
        sat = [t for t in cands if not is_mars_target(t)]
        if len(sat) == 1:
            return sat[0], cands

    if stock_size is not None:
        by_sz = [t for t in cands if t.get("stock_size") == stock_size]
        if len(by_sz) == 1:
            return by_sz[0], cands

    # If all candidates belong to the same printer model/family (e.g. multiple stock FW versions
    # for the same board in a future manifest), pick the one with the highest supported stock FW.
    families = {t.get("model") or t.get("family") or t.get("target_id") for t in cands}
    if len(families) == 1:
        best = max(cands, key=lambda t: parse_fw_version(t.get("stock_version", "")) or ())
        return best, cands

    pv = parse_fw_version(stock_version)
    if pv and len(pv) >= 2:
        # Mars 5 Ultra Rev A uses 1.4.x and Rev B uses 1.5.0B/1.5.1B; S4U 12K uses 1.5.2+
        if pv < (1, 5, 2):
            mars = [t for t in cands if is_mars_target(t)]
            if len(mars) == 1:
                return mars[0], cands

    return None, cands


def find_board_target(board: str, manifest: dict | None) -> dict | None:
    """Return the manifest target matching `board` (ignoring firmware version), if unambiguous."""
    best, cands = pick_board_target(board, manifest)
    return best if best is not None else (cands[0] if cands else None)


def classify_fw_mismatch(detected_ver: str, expected_ver: str) -> str:
    """Classify version mismatch on a known board: 'older', 'newer', or 'different'."""
    dv = parse_fw_version(detected_ver)
    ev = parse_fw_version(expected_ver)
    if dv and ev:
        if dv < ev:
            return "older"
        if dv > ev:
            return "newer"
    return "different"


def probe_printer(ip: str, manifest: dict | None = None, timeout: float = 6.0) -> dict:
    """Read-only probe of a printer at `ip` on port 3030."""
    ip = ip.strip()
    if not ip:
        raise ValueError("Please enter a printer IP address.")
    base = f"http://{ip}:3030"

    info: dict = {
        "ip": ip,
        "reachable": False,
        "has_stock_cache": False,
        "stock_size": None,
        "board": "",
        "stock_version": "",
        "cfw_installed": False,
        "cfw_build": "",
        "cfw_version": "",
        "cfw_target": "",
        "matched_target": None,
        "board_target": None,
        "board_targets": [],
        "fw_mismatch": "",
        "sdcp_name": "",
        "sdcp_fw": "",
        "sdcp_fw_mismatch": False,
        "error": "",
    }

    # Try quick SDCP UDP unicast probe to the printer IP (optional enrichment)
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.settimeout(0.8)
        s.sendto(b"M99999", (ip, 3000))
        d, _ = s.recvfrom(4096)
        s.close()
        m = json.loads(d.decode("utf-8", "replace")).get("Data") or {}
        info["sdcp_name"] = m.get("MachineName") or ""
        info["sdcp_fw"] = m.get("FirmwareVersion") or ""
    except Exception:
        pass

    # Probe cached stock ChituUpgrade.bin header (first 16 KB only — fast & read-only)
    stock_url = f"{base}/media/mmcblk0p1/ChituUpgrade.bin"
    try:
        hdr_bytes, total_size = _http_get_prefix(stock_url, HEADER_SIZE, timeout=timeout)
        info["reachable"] = True
        info["has_stock_cache"] = True
        info["stock_size"] = total_size
        try:
            _, board, ver = parse_script_header(hdr_bytes)
            info["board"] = board
            info["stock_version"] = ver
        except Exception as e:
            info["error"] = f"Cached ChituUpgrade.bin header invalid: {e}"
    except urllib.error.HTTPError as e:
        info["reachable"] = True
        info["error"] = f"Printer responded (HTTP {e.code}), but cached stock image /media/mmcblk0p1/ChituUpgrade.bin was not found."
    except Exception as e:
        raise ConnectionError(f"Could not connect to {ip}:3030 ({e})") from e

    # Check if CFW is already installed
    target_txt = _http_get_text(f"{base}/customer/mod/TARGET", timeout=2.5)
    build_txt = _http_get_text(f"{base}/customer/mod/BUILD", timeout=2.5)
    ver_txt = _http_get_text(f"{base}/customer/mod/VERSION", timeout=2.5)
    if target_txt or build_txt or ver_txt:
        info["cfw_installed"] = True
        if build_txt:
            info["cfw_build"] = build_txt.splitlines()[0].strip()
        if ver_txt:
            m = re.search(r"RELEASE\s+(V[0-9][0-9.]*)", ver_txt, re.IGNORECASE)
            if m:
                info["cfw_version"] = m.group(1)
        if target_txt:
            for line in target_txt.splitlines():
                if line.startswith("TARGET_ID="):
                    info["cfw_target"] = line.split("=", 1)[1].strip()

    # Match against manifest targets (preliminary match by board + stock_version + size;
    # full MD5+SHA-256 verification happens after download)
    if manifest and info["board"]:
        bt, bts = pick_board_target(
            info["board"],
            manifest,
            sdcp_name=info["sdcp_name"],
            stock_size=info["stock_size"],
            stock_version=info["stock_version"],
        )
        info["board_target"] = bt
        info["board_targets"] = bts
        if info["stock_version"]:
            for t in manifest.get("targets", []):
                if (
                    t["board"] == info["board"]
                    and t["stock_version"] == info["stock_version"]
                    and (info["stock_size"] is None or info["stock_size"] == t["stock_size"])
                ):
                    info["matched_target"] = t
                    break
        if info["matched_target"] is None and info["board_target"] is not None:
            info["fw_mismatch"] = classify_fw_mismatch(
                info["stock_version"], info["board_target"]["stock_version"]
            )

    # Guard against stale cached ChituUpgrade.bin: compare running SDCP firmware version
    # against the cached file header version when both are present.
    if info["sdcp_fw"] and info["stock_version"]:
        if not sdcp_matches_stock_version(info["sdcp_fw"], info["stock_version"]):
            info["sdcp_fw_mismatch"] = True
            info["matched_target"] = None

    return info


def fetch_stock_firmware(
    ip: str,
    dest_path: str,
    progress_cb=None,
    cancel_check=None,
    timeout: float = 15.0,
) -> dict:
    """Download /media/mmcblk0p1/ChituUpgrade.bin from the printer and return hashes."""
    url = f"http://{ip.strip()}:3030/media/mmcblk0p1/ChituUpgrade.bin"
    os.makedirs(os.path.dirname(os.path.abspath(dest_path)), exist_ok=True)
    part_path = dest_path + ".part"

    md5 = hashlib.md5()
    sha256 = hashlib.sha256()
    got = 0
    t0 = time.monotonic()

    req = urllib.request.Request(url, headers={"User-Agent": "ElegooCFWBuilder/2.0"})
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            cl = resp.headers.get("Content-Length")
            total = int(cl) if cl and cl.isdigit() else 0
            with open(part_path, "wb") as f:
                while True:
                    if cancel_check and cancel_check():
                        raise InterruptedError("Download cancelled by user.")
                    chunk = resp.read(65536)
                    if not chunk:
                        break
                    f.write(chunk)
                    md5.update(chunk)
                    sha256.update(chunk)
                    got += len(chunk)
                    if progress_cb:
                        dt = max(0.05, time.monotonic() - t0)
                        mbps = (got / (1024 * 1024)) / dt
                        frac = (got / total) if total > 0 else 0.0
                        progress_cb(
                            frac,
                            f"Downloading stock firmware... {got / (1024*1024):.1f} / "
                            f"{total / (1024*1024):.1f} MB ({mbps:.1f} MB/s)"
                            if total > 0
                            else f"Downloading stock firmware... {got / (1024*1024):.1f} MB",
                        )
        if total and got != total:
            raise IOError(f"Incomplete download: got {got:,} of {total:,} bytes")
        os.replace(part_path, dest_path)
    except Exception:
        try:
            if os.path.exists(part_path):
                os.remove(part_path)
        except OSError:
            pass
        raise

    return {
        "path": dest_path,
        "size": got,
        "md5": md5.hexdigest(),
        "sha256": sha256.hexdigest(),
    }


def hash_file(path: str, progress_cb=None, label: str = "Verifying checksum...") -> dict:
    size = os.path.getsize(path)
    md5 = hashlib.md5()
    sha256 = hashlib.sha256()
    done = 0
    with open(path, "rb") as f:
        while True:
            chunk = f.read(262144)
            if not chunk:
                break
            md5.update(chunk)
            sha256.update(chunk)
            done += len(chunk)
            if progress_cb and size > 0:
                progress_cb(done / size, label)
    return {"path": path, "size": size, "md5": md5.hexdigest(), "sha256": sha256.hexdigest()}


def identify_stock_file(stock_path: str, manifest: dict, progress_cb=None) -> dict:
    """Verify a local stock ChituUpgrade.bin and strictly match it to a manifest target."""
    if not os.path.isfile(stock_path):
        raise FileNotFoundError(f"Stock file not found: {stock_path}")
    with open(stock_path, "rb") as f:
        hdr = f.read(HEADER_SIZE)
    _, board, ver = parse_script_header(hdr)
    h = hash_file(stock_path, progress_cb=progress_cb, label="Verifying stock firmware checksums...")

    matched = None
    for t in manifest.get("targets", []):
        if (
            t["stock_md5"] == h["md5"]
            and t["stock_sha256"] == h["sha256"]
            and t["stock_size"] == h["size"]
        ):
            matched = t
            break

    board_target, board_targets = pick_board_target(
        board, manifest, stock_size=h["size"], stock_version=ver
    )
    fw_mismatch = ""
    if matched is None and board_target is not None:
        fw_mismatch = classify_fw_mismatch(ver, board_target["stock_version"])

    return {
        "path": stock_path,
        "size": h["size"],
        "md5": h["md5"],
        "sha256": h["sha256"],
        "board": board,
        "stock_version": ver,
        "matched_target": matched,
        "board_target": board_target,
        "board_targets": board_targets,
        "fw_mismatch": fw_mismatch,
    }


# ---------- Pure-Python SigmaStar/Chitu container unpack & customer-only pack ----------

def _align(n: int, a: int) -> int:
    return (n + a - 1) // a * a


def _hex_like(old_token: str, value: int) -> str:
    s = "%x" % value
    return "0x" + (s.upper() if old_token[2:] != old_token[2:].lower() else s)


def _replace_size_tokens(line: str, old_size: int, new_size: int) -> str:
    def sub(m):
        tok = m.group(0)
        return _hex_like(tok, new_size) if int(tok, 16) == old_size else tok

    return re.sub(r"0x[0-9a-fA-F]+", sub, line)


def _split_sections(lines: list[str]) -> list[tuple[str | None, list[str]]]:
    sections: list[tuple[str | None, list[str]]] = [(None, [])]
    for line in lines:
        m = PARTITION_RE.match(line)
        if m:
            sections.append((m.group(1).removesuffix(".es"), []))
        sections[-1][1].append(line)
    return sections


def _parse_chunks(script: str) -> list[dict]:
    chunks = []
    section = None
    for lineno, line in enumerate(script.splitlines()):
        m = PARTITION_RE.match(line)
        if m:
            section = m.group(1).removesuffix(".es")
            continue
        m = FATLOAD_PARSE_RE.search(line)
        if m:
            chunks.append({
                "section": section,
                "load_addr": m.group(1),
                "size": int(m.group(2), 16),
                "offset": int(m.group(3), 16),
                "script_line": lineno,
            })
    counts: dict[str | None, int] = {}
    for c in chunks:
        counts[c["section"]] = counts.get(c["section"], 0) + 1
    seen: dict[str | None, int] = {}
    for c in chunks:
        s = c["section"]
        if counts[s] > 1:
            c["name"] = f"{s}_{seen.get(s, 0)}"
            seen[s] = seen.get(s, 0) + 1
        else:
            c["name"] = s
    return chunks


def _verify_ubifs_superblock(ubifs_bytes: bytes, max_vol_bytes: int) -> dict:
    if len(ubifs_bytes) < 4096 or ubifs_bytes[:4] != UBIFS_MAGIC:
        raise ValueError("Generated customer volume is not a valid UBIFS image")
    if len(ubifs_bytes) % LEB_SIZE != 0:
        raise ValueError(f"UBIFS size {len(ubifs_bytes)} is not a multiple of LEB size {LEB_SIZE}")
    if len(ubifs_bytes) > max_vol_bytes:
        raise ValueError(f"UBIFS size {len(ubifs_bytes):#x} exceeds UBI volume limit {max_vol_bytes:#x}")
    magic, _crc, _sqnum, _len, node_type = struct.unpack_from("<IIQIB", ubifs_bytes, 0)
    if node_type != SB_NODE:
        raise ValueError("UBIFS superblock node missing at offset 0")
    (
        _kh, _kf, _flags, min_io, leb_size, leb_cnt, max_leb_cnt,
        _bud, _log, _lpt, _orph, _jh, _fan, _lsave, fmt_version, default_compr,
    ) = struct.unpack_from("<2xBBIIIIIQIIIIIIIH", ubifs_bytes, 24)
    if fmt_version != 4:
        raise ValueError(f"Unsafe UBIFS fmt_version={fmt_version} (kernel 4.9 requires fmt_version=4)")
    if min_io != 2048 or leb_size != LEB_SIZE:
        raise ValueError(f"Unexpected UBIFS geometry: min_io={min_io}, leb_size={leb_size}")
    return {
        "fmt_version": fmt_version,
        "leb_cnt": leb_cnt,
        "max_leb_cnt": max_leb_cnt,
        "default_compr": default_compr,
    }


def repack_customer_only(stock_bytes: bytes, new_customer_ubifs: bytes) -> bytes:
    """Repack ChituUpgrade.bin replacing ONLY the `customer` partition section.

    Matches `tools/pack.py --only customer --replace customer=...` byte-for-byte.
    Never includes CIS, IPL, IPL_CUST, U-Boot, partition layout, kernel, or rootfs.
    """
    script, _, _ = parse_script_header(stock_bytes)
    chunks = _parse_chunks(script)
    cust_chunks = [c for c in chunks if c["section"] == "customer" and c["name"] == "customer"]
    if len(cust_chunks) != 1:
        raise ValueError("Stock firmware script does not contain a unique 'customer' chunk")
    cust = cust_chunks[0]

    # Verify original chunk CRC and detect original alignment (exact same logic as unpack.py)
    cust_blob = stock_bytes[cust["offset"]: cust["offset"] + cust["size"]]
    orig_payload, orig_trailer = cust_blob[:-CRC_LEN], cust_blob[-CRC_LEN:]
    orig_crc = "%08x" % zlib.crc32(orig_payload)
    if orig_trailer.decode("ascii", "replace") != orig_crc:
        raise ValueError("Stock firmware 'customer' chunk CRC32 mismatch (corrupt stock file)")
    cust["payload_size"] = len(orig_payload)

    # Alignment matches tools/unpack.py (fixed 0x1000)
    end_last = max(c["offset"] + c["size"] for c in chunks)
    footer_pos = stock_bytes.find(FOOTER_MAGIC, end_last)
    if footer_pos < 0:
        raise ValueError("Stock firmware footer magic not found")
    alignment = 0x1000

    # Verify UBI volume size limit from stock script
    creates = dict(re.findall(r"ubi create (\S+) (0x[0-9a-fA-F]+)", script))
    if "customer" not in creates:
        raise ValueError("Stock script missing 'ubi create customer' size declaration")
    vol_limit = int(creates["customer"], 16)
    _verify_ubifs_superblock(new_customer_ubifs, vol_limit)

    # Keep ONLY header comments + customer section + '%' end marker
    lines = script.split("\n")
    trailing_newline = lines[-1] == ""
    if trailing_newline:
        lines = lines[:-1]
    sections = _split_sections(lines)
    end_line = sections[-1][1][-1]
    new_sections = [s for s in sections if s[0] is None or s[0] == "customer"]
    if any(s[0] in PROTECTED_SECTIONS for s in new_sections):
        raise RuntimeError("Safety abort: boot-critical section leaked into output")
    if new_sections[-1][1][-1] != end_line:
        new_sections.append(("__end__", [end_line]))

    # Layout single customer chunk right after 0x4000 header
    new_off = HEADER_SIZE
    new_size = len(new_customer_ubifs) + CRC_LEN
    data_end = _align(new_off + new_size, alignment)

    # Rewrite fatload offset/size and write/crc size tokens in customer section
    out_lines: list[str] = []
    for sec_name, sec_lines in new_sections:
        if sec_name != "customer":
            out_lines.extend(sec_lines)
            continue
        nl = list(sec_lines)
        idx = next(
            i for i, l in enumerate(nl)
            if FATLOAD_RE.search(l) and int(FATLOAD_RE.search(l).group(3), 16) == cust["offset"]
        )
        m = FATLOAD_RE.search(nl[idx])
        assert m is not None
        nl[idx] = (
            nl[idx][:m.start()]
            + m.group(1)
            + _hex_like(m.group(2), new_size)
            + " "
            + _hex_like(m.group(3), new_off)
            + nl[idx][m.end():]
        )
        if len(new_customer_ubifs) != cust["payload_size"]:
            j = idx + 1
            while j < len(nl) and not FATLOAD_RE.search(nl[j]):
                nl[j] = _replace_size_tokens(nl[j], cust["size"], new_size)
                nl[j] = _replace_size_tokens(nl[j], cust["payload_size"], len(new_customer_ubifs))
                j += 1
        out_lines.extend(nl)

    new_script = ("\n".join(out_lines) + ("\n" if trailing_newline else "")).encode("ascii")
    if len(new_script) >= SCRIPT_MAX:
        raise ValueError(f"Output U-Boot script too large ({len(new_script)} bytes)")
    if b"%" not in new_script:
        raise ValueError("Output U-Boot script missing '%' terminator")

    out = bytearray(b"\xff" * data_end)
    out[:len(new_script)] = new_script
    crc_hex = b"%08x" % zlib.crc32(new_customer_ubifs)
    out[new_off:new_off + new_size] = new_customer_ubifs + crc_hex
    out = out[:data_end] + FOOTER_MAGIC + new_script[:16]
    return bytes(out)


def build_cfw_image(
    stock_path: str,
    out_path: str,
    target_entry: dict,
    patches_dir: str,
    progress_cb=None,
    gauge_mode: str = "stock",
) -> dict:
    """Build and strictly verify a customer-only CFW ChituUpgrade.bin from stock_path."""
    if gauge_mode == "stock":
        spec = target_entry
    else:
        gv = target_entry.get("gauge_variants") or {}
        if gauge_mode not in gv:
            raise ValueError(
                f"Gauge mode '{gauge_mode}' is not bundled in this release manifest for {target_entry['target_id']}."
            )
        spec = gv[gauge_mode]

    if progress_cb:
        progress_cb(0.05, "Reading stock firmware image...")
    stock_bytes = open(stock_path, "rb").read()

    if len(stock_bytes) != target_entry["stock_size"]:
        raise ValueError(
            f"Stock image size mismatch: expected {target_entry['stock_size']:,}, got {len(stock_bytes):,}"
        )
    stock_md5 = hashlib.md5(stock_bytes).hexdigest()
    stock_sha = hashlib.sha256(stock_bytes).hexdigest()
    if stock_md5 != target_entry["stock_md5"] or stock_sha != target_entry["stock_sha256"]:
        raise ValueError(
            f"Stock image checksum does not match {target_entry['target_id']} ({target_entry['label']}). "
            "Refusing to build to prevent cross-flashing."
        )

    if progress_cb:
        progress_cb(0.15, "Extracting stock customer volume & verifying CRC...")
    script, board, ver = parse_script_header(stock_bytes)
    if board != target_entry["board"] or ver != target_entry["stock_version"]:
        raise ValueError(
            f"Stock header mismatch: found {board}/{ver}, expected {target_entry['board']}/{target_entry['stock_version']}"
        )
    chunks = _parse_chunks(script)
    cust = next((c for c in chunks if c["section"] == "customer" and c["name"] == "customer"), None)
    if cust is None:
        raise ValueError("No 'customer' chunk found in stock image")
    cust_blob = stock_bytes[cust["offset"]: cust["offset"] + cust["size"]]
    raw_customer, trailer = cust_blob[:-CRC_LEN], cust_blob[-CRC_LEN:]
    if trailer.decode("ascii", "replace") != "%08x" % zlib.crc32(raw_customer):
        raise ValueError("Stock 'customer' chunk CRC32 failed")
    if hashlib.sha256(raw_customer).hexdigest() != target_entry["stock_customer_sha256"]:
        raise ValueError("Stock 'customer' volume SHA-256 mismatch")

    if progress_cb:
        progress_cb(0.25, f"Loading binary delta patch ({spec['patch_file']})...")
    patch_path = os.path.join(patches_dir, spec["patch_file"])
    patch_bytes = open(patch_path, "rb").read()
    if hashlib.sha256(patch_bytes).hexdigest() != spec["patch_sha256"]:
        raise ValueError("Bundled CFW patch integrity check failed (corrupt installation)")

    def _delta_cb(frac: float, msg: str):
        if progress_cb:
            progress_cb(0.30 + 0.45 * frac, msg)

    mod_customer = delta.apply_bytes(raw_customer, patch_bytes, progress_cb=_delta_cb)
    if hashlib.sha256(mod_customer).hexdigest() != spec["mod_customer_sha256"]:
        raise ValueError("Generated customer.ubifs SHA-256 does not match release manifest")

    if progress_cb:
        progress_cb(0.80, "Packing customer-only ChituUpgrade.bin...")
    out_bytes = repack_customer_only(stock_bytes, mod_customer)

    if progress_cb:
        progress_cb(0.92, "Verifying final ChituUpgrade.bin MD5 & SHA-256...")
    out_md5 = hashlib.md5(out_bytes).hexdigest()
    out_sha = hashlib.sha256(out_bytes).hexdigest()
    if out_md5 != spec["out_bin_md5"] or out_sha != spec["out_bin_sha256"]:
        raise ValueError(
            f"Final ChituUpgrade.bin verification failed!\n"
            f"Expected MD5 {spec['out_bin_md5']}, got {out_md5}."
        )

    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    tmp_path = out_path + ".tmp"
    with open(tmp_path, "wb") as f:
        f.write(out_bytes)
        f.flush()
        os.fsync(f.fileno())
    os.replace(tmp_path, out_path)

    if progress_cb:
        progress_cb(1.0, f"CFW image verified OK (MD5 {out_md5})")
    return {
        "path": out_path,
        "size": len(out_bytes),
        "md5": out_md5,
        "sha256": out_sha,
        "target_id": target_entry["target_id"],
        "label": target_entry["label"],
        "build": spec["build"],
        "gauge_mode": gauge_mode,
    }


# ---------- Windows FAT32 USB detection & read-back MD5 verified copy ----------

def list_fat32_usb_drives() -> list[dict]:
    """Return removable FAT32 drives on Windows (empty list on non-Windows)."""
    if sys.platform != "win32":
        return []
    drives = []
    k32 = ctypes.windll.kernel32
    mask = k32.GetLogicalDrives()
    for i in range(26):
        if not (mask & (1 << i)):
            continue
        root = f"{chr(65 + i)}:\\"
        dtype = k32.GetDriveTypeW(root)
        if dtype != 2:  # DRIVE_REMOVABLE
            continue
        vol_buf = ctypes.create_unicode_buffer(261)
        fs_buf = ctypes.create_unicode_buffer(261)
        ok = k32.GetVolumeInformationW(
            root, vol_buf, 261, None, None, None, fs_buf, 261
        )
        if not ok:
            continue
        fs_name = fs_buf.value.upper()
        free_avail = ctypes.c_ulonglong(0)
        total_b = ctypes.c_ulonglong(0)
        k32.GetDiskFreeSpaceExW(
            root, ctypes.byref(free_avail), ctypes.byref(total_b), None
        )
        drives.append({
            "root": root,
            "label": vol_buf.value or "USB Drive",
            "fs": fs_name,
            "is_fat32": fs_name == "FAT32",
            "free_bytes": free_avail.value,
            "total_bytes": total_b.value,
        })
    return drives


def copy_to_usb_and_verify(
    src_path: str,
    drive_root: str,
    expected_md5: str,
    progress_cb=None,
) -> dict:
    """Copy ChituUpgrade.bin to USB root, fsync, and read back from USB to verify MD5."""
    dest = os.path.join(drive_root, "ChituUpgrade.bin")
    total = os.path.getsize(src_path)

    # Check free space on destination drive
    if sys.platform == "win32":
        free_avail = ctypes.c_ulonglong(0)
        if ctypes.windll.kernel32.GetDiskFreeSpaceExW(
            drive_root, ctypes.byref(free_avail), None, None
        ):
            existing = os.path.getsize(dest) if os.path.exists(dest) else 0
            if free_avail.value + existing < total + 4 * 1024 * 1024:
                raise IOError("Not enough free space on the selected USB stick.")

    copied = 0
    with open(src_path, "rb") as fin, open(dest, "wb") as fout:
        while True:
            chunk = fin.read(262144)
            if not chunk:
                break
            fout.write(chunk)
            copied += len(chunk)
            if progress_cb and total > 0:
                progress_cb(0.5 * (copied / total), f"Writing to {dest}... {copied/(1024*1024):.1f} MB")
        fout.flush()
        os.fsync(fout.fileno())

    # Read back from USB to guarantee no silent USB corruption (U-Boot crccheck is a no-op!)
    md5 = hashlib.md5()
    checked = 0
    with open(dest, "rb") as f:
        while True:
            chunk = f.read(262144)
            if not chunk:
                break
            md5.update(chunk)
            checked += len(chunk)
            if progress_cb and total > 0:
                progress_cb(0.5 + 0.5 * (checked / total), f"Verifying MD5 on USB stick... {checked/(1024*1024):.1f} MB")

    actual_md5 = md5.hexdigest()
    if checked != total or actual_md5 != expected_md5:
        raise IOError(
            f"USB verification FAILED! Expected MD5 {expected_md5}, read back {actual_md5}. "
            "Do NOT flash this USB stick — try another FAT32 USB drive."
        )
    if progress_cb:
        progress_cb(1.0, f"USB stick verified OK (MD5 {actual_md5})")
    return {"dest": dest, "size": checked, "md5": actual_md5}


def save_board_report(ip: str, out_path: str, progress_cb=None) -> str:
    """Collect a read-only board/firmware report for an unsupported printer revision."""
    base = f"http://{ip.strip()}:3030"
    lines = [
        "=== Saturn 4 Ultra Read-Only Board Report ===",
        f"Printer IP: {ip.strip()}",
        f"Collected:  {time.strftime('%Y-%m-%d %H:%M:%S UTC', time.gmtime())}",
        "",
    ]
    if progress_cb:
        progress_cb(0.2, "Reading U-Boot upgrade script header...")
    try:
        hdr, sz = _http_get_prefix(f"{base}/media/mmcblk0p1/ChituUpgrade.bin", HEADER_SIZE, timeout=8.0)
        script, board, ver = parse_script_header(hdr)
        lines += [
            f"Cached ChituUpgrade.bin size: {sz}",
            f"cbd_board_name:               {board}",
            f"#upgrade_bin_version:         {ver}",
            "",
            "--- script.txt ---",
            script.rstrip(),
            "",
        ]
    except Exception as e:
        lines.append(f"ChituUpgrade.bin probe error: {e}\n")

    if progress_cb:
        progress_cb(0.6, "Hashing /customer/resources/chitu...")
    try:
        req = urllib.request.Request(f"{base}/customer/resources/chitu")
        with urllib.request.urlopen(req, timeout=15.0) as resp:
            chitu_bytes = resp.read()
        lines += [
            f"chitu size:   {len(chitu_bytes)}",
            f"chitu MD5:    {hashlib.md5(chitu_bytes).hexdigest()}",
            f"chitu SHA256: {hashlib.sha256(chitu_bytes).hexdigest()}",
            "",
        ]
    except Exception as e:
        lines.append(f"chitu read error: {e}\n")

    for label, path in [
        ("TARGET", "/customer/mod/TARGET"),
        ("BUILD", "/customer/mod/BUILD"),
        ("app0.sh", "/customer/app0.sh"),
        ("modules_stage1.sh", "/customer/modules_stage1.sh"),
    ]:
        txt = _http_get_text(base + path, timeout=4.0)
        if txt is not None:
            lines += [f"--- {label} ({path}) ---", txt.rstrip(), ""]

    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    with open(out_path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    if progress_cb:
        progress_cb(1.0, f"Saved board report to {out_path}")
    return out_path


def dump_unsupported_firmware(
    ip: str,
    out_dir: str,
    board: str = "",
    stock_version: str = "",
    progress_cb=None,
    cancel_check=None,
) -> dict:
    """Read-only dump of cached stock ChituUpgrade.bin + board report for porting new revisions."""
    os.makedirs(out_dir, exist_ok=True)
    safe_board = re.sub(r"[^A-Za-z0-9._-]+", "_", board or "unknown_board")
    safe_ver = re.sub(r"[^A-Za-z0-9._-]+", "_", stock_version or "unknown_ver")
    bin_name = f"ChituUpgrade_{safe_board}_{safe_ver}.bin"
    bin_path = os.path.join(out_dir, bin_name)
    report_path = os.path.join(out_dir, f"board_report_{safe_board}_{safe_ver}.txt")

    def _dl_cb(frac: float, msg: str):
        if progress_cb:
            progress_cb(0.80 * frac, msg)

    dl = fetch_stock_firmware(ip, bin_path, progress_cb=_dl_cb, cancel_check=cancel_check)

    def _rep_cb(frac: float, msg: str):
        if progress_cb:
            progress_cb(0.80 + 0.18 * frac, msg)

    save_board_report(ip, report_path, progress_cb=_rep_cb)

    # Append dumped stock firmware checksums to board_report.txt and CHECKSUMS.txt
    extra = (
        "\n=== Dumped Stock Firmware Checksums ===\n"
        f"File:   {bin_name}\n"
        f"Size:   {dl['size']} bytes\n"
        f"MD5:    {dl['md5']}\n"
        f"SHA256: {dl['sha256']}\n"
    )
    with open(report_path, "a", encoding="utf-8") as f:
        f.write(extra)

    checks_path = os.path.join(out_dir, "CHECKSUMS.txt")
    with open(checks_path, "w", encoding="utf-8") as f:
        f.write(f"MD5:    {dl['md5']}  {bin_name}\n")
        f.write(f"SHA256: {dl['sha256']}  {bin_name}\n")
        f.write(f"Size:   {dl['size']} bytes\n")

    if progress_cb:
        progress_cb(1.0, f"Firmware dump complete ({dl['size'] / (1024*1024):.1f} MB)")
    return {
        "out_dir": out_dir,
        "bin_path": bin_path,
        "bin_name": bin_name,
        "report_path": report_path,
        "size": dl["size"],
        "md5": dl["md5"],
        "sha256": dl["sha256"],
    }
