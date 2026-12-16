#!/usr/bin/env python3
"""Saturn 4 Ultra & Mars 5 Ultra CFW Builder — Standalone Windows GUI (WebGUI V1.35 Theme).

Supports all 6 Elegoo targets:
  - Saturn 4 Ultra 16K Rev A (V1.5.9) & Rev B (V1.5.7B)
  - Saturn 4 Ultra 12K Rev A (V1.5.3) & Rev B (V1.5.4B)
  - Mars 5 Ultra Rev A (V1.4.3) & Rev B (V1.5.1B)  [Experimental]

Connects to the printer over LAN (or opens a local stock ChituUpgrade.bin),
probes its hardware revision, downloads & verifies the cached stock image,
applies the bundled customer-volume-only binary delta patch in pure Python,
and optionally writes ChituUpgrade.bin to a FAT32 USB stick with full
read-back MD5 verification.
"""

import os
import queue
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import webbrowser
from tkinter import filedialog, messagebox

import customtkinter as ctk

_HERE = os.path.dirname(os.path.abspath(__file__))
if _HERE not in sys.path:
    sys.path.insert(0, _HERE)

import core  # noqa: E402

APP_TITLE = "Saturn 4 Ultra & Mars 5 Ultra CFW Builder"
APP_SUBTITLE = "16K · 12K · Mars 5 Ultra (Rev A & Rev B)"

# Exact (light, dark) industrial telemetry palette sampled from mods/src/www/css/01_base.css (V1.35)
BG = ("#f3f4f1", "#0b0e14")
CARD = ("#ffffff", "#121721")
CARD2 = ("#eef0eb", "#181f2c")
CARD_BD = ("#d8dbd3", "#232b3b")
LINE = ("#d8dbd3", "#232b3b")
INPUT_BG = ("#f3f4f1", "#0e1217")
INPUT_BD = ("#c9ccc3", "#2a3240")
INK = ("#15170f", "#eef2f6")
INK2 = ("#4a4d44", "#a9b4c4")
MUTED = ("#666a5f", "#8b96a8")

GREEN = ("#3c9a20", "#22c55e")
GREEN_HOV = ("#2a7414", "#4ade80")
GREEN_TXT = ("#ffffff", "#052e16")
ON_BG = ("#dff3d6", "#122b1d")
ON_BD = ("#2a7414", "#2a5a3a")
ON_TXT = ("#1f5a10", "#4ade80")

AMBER = ("#d97706", "#f59e0b")
AMBER_HOV = ("#b45309", "#fbbf24")
AMBER_TXT = ("#ffffff", "#1a1200")
AMBER_BG = ("#fef3c7", "#33240f")
AMBER_BD = ("#d97706", "#b47418")
AMBER_INK = ("#92400e", "#fbbf24")

BLUE = ("#2450c0", "#38bdf8")
BLUE_BG = ("#dbe8fb", "#0f2537")
BLUE_BD = ("#93b4e8", "#1d3a5f")
BLUE_TXT = ("#1d47a8", "#93c5fd")

BAD = ("#c02424", "#ef4444")
ERR_BG = ("#fbe3e3", "#2a1316")
ERR_BD = ("#e09a9a", "#7f1d1d")
ERR_TXT = ("#991b1b", "#fca5a5")

BTN_BG = ("#e3eaf5", "#1a2230")
BTN_HOV = ("#d2dff2", "#232e42")
BTN_BD = ("#b5c7e3", "#2d394e")
DOT_OFF = ("#868a80", "#475569")


def _extract_short_version(manifest: dict) -> str:
    """Return clean display version like 'V1.35' from manifest cfw_version or release_tag."""
    cv = manifest.get("cfw_version") or ""
    m = re.search(r"RELEASE\s+(V[0-9][0-9.]*)", cv, re.IGNORECASE)
    if m:
        return m.group(1).upper()
    tag = (manifest.get("release_tag") or "CFW").strip()
    if tag.lower().startswith("v") and len(tag) > 1 and tag[1].isdigit():
        return "V" + tag[1:]
    return tag


class CFWBuilderApp(ctk.CTk):
    def __init__(self, patches_dir: str | None = None) -> None:
        self._theme = "dark"
        ctk.set_appearance_mode("dark")
        ctk.set_default_color_theme("green")
        super().__init__(fg_color=BG)

        self.title(APP_TITLE)
        self.minsize(840, 790)
        self.geometry("900x860")

        # Set window icon if bundled/present (Windows .ico)
        try:
            ico = core.resource_path("icon.ico")
            if os.path.isfile(ico) and sys.platform == "win32":
                self.iconbitmap(ico)
        except Exception:
            pass

        self._q: queue.Queue = queue.Queue()
        self._busy = False
        self._cancel_flag = False
        self._manifest: dict | None = None
        self._patches_dir: str = ""
        self._probe: dict | None = None
        self._local_stock: dict | None = None
        self._built: dict | None = None
        self._work_tmp = tempfile.mkdtemp(prefix="elegoo_cfw_builder_")
        self._usb_drives: list[dict] = []

        self._build_ui()
        self._load_manifest(patches_dir)
        self._refresh_usb_drives()
        self.after(60, self._poll_queue)
        self.protocol("WM_DELETE_WINDOW", self._on_close)

    def _on_close(self) -> None:
        if self._busy:
            if not messagebox.askyesno(
                APP_TITLE,
                "An operation is currently running. Cancel and close?",
                parent=self,
            ):
                return
            self._cancel_flag = True
        try:
            shutil.rmtree(self._work_tmp, ignore_errors=True)
        except Exception:
            pass
        self.destroy()

    # ---------- Reusable WebGUI V1.35 styled widgets ----------

    def _make_card(self, parent, title: str, right_widget_cb=None) -> ctk.CTkFrame:
        card = ctk.CTkFrame(
            parent,
            fg_color=CARD,
            border_color=CARD_BD,
            border_width=1,
            corner_radius=12,
        )
        card.pack(fill="x", pady=(0, 10))
        hdr = ctk.CTkFrame(card, fg_color="transparent")
        hdr.pack(fill="x", padx=16, pady=(11, 7))
        ctk.CTkLabel(
            hdr,
            text=title.upper(),
            text_color=MUTED,
            font=ctk.CTkFont(family="Segoe UI", size=11, weight="bold"),
            anchor="w",
        ).pack(side="left")
        if right_widget_cb:
            right_widget_cb(hdr)
        return card

    def _btn(
        self,
        parent,
        text: str,
        command,
        kind: str = "secondary",
        state: str = "normal",
        width: int = 0,
        height: int = 34,
    ) -> ctk.CTkButton:
        if kind == "primary":
            fg, hov, txt, bw, bc = GREEN, GREEN_HOV, GREEN_TXT, 0, GREEN
        elif kind == "warn":
            fg, hov, txt, bw, bc = AMBER, AMBER_HOV, AMBER_TXT, 0, AMBER
        elif kind == "amber_soft":
            fg, hov, txt, bw, bc = AMBER_BG, CARD2, AMBER_INK, 1, AMBER_BD
        elif kind == "blue_soft":
            fg, hov, txt, bw, bc = BLUE_BG, CARD2, BLUE_TXT, 1, BLUE_BD
        else:
            fg, hov, txt, bw, bc = BTN_BG, BTN_HOV, INK, 1, BTN_BD
        kw = dict(
            text=text,
            command=command,
            fg_color=fg,
            hover_color=hov,
            text_color=txt,
            text_color_disabled=MUTED,
            border_width=bw,
            border_color=bc,
            corner_radius=10,
            height=height,
            font=ctk.CTkFont(family="Segoe UI", size=12, weight="bold"),
            state=state,
        )
        if width > 0:
            kw["width"] = width
        return ctk.CTkButton(parent, **kw)

    def _status_pill(self, parent, label: str) -> ctk.CTkLabel:
        pill = ctk.CTkFrame(
            parent,
            fg_color=CARD,
            border_color=LINE,
            border_width=1,
            corner_radius=8,
        )
        pill.pack(side="left", padx=(0, 6))
        dot = ctk.CTkLabel(
            pill,
            text="●",
            text_color=DOT_OFF,
            font=ctk.CTkFont(size=11),
            width=12,
        )
        dot.pack(side="left", padx=(8, 2), pady=4)
        ctk.CTkLabel(
            pill,
            text=label,
            text_color=INK2,
            font=ctk.CTkFont(family="Segoe UI", size=11, weight="bold"),
        ).pack(side="left", padx=(0, 9), pady=4)
        return dot

    def _toggle_theme(self) -> None:
        self._theme = "light" if self._theme == "dark" else "dark"
        ctk.set_appearance_mode(self._theme)
        self.btn_theme.configure(text="☾" if self._theme == "light" else "☀")

    def _build_ui(self) -> None:
        wrap = ctk.CTkFrame(self, fg_color=BG)
        wrap.pack(fill="both", expand=True, padx=18, pady=14)

        # ---------- WebGUI V1.35 style Header ----------
        hdr = ctk.CTkFrame(wrap, fg_color="transparent")
        hdr.pack(fill="x", pady=(0, 8))

        brand = ctk.CTkFrame(hdr, fg_color="transparent")
        brand.pack(side="left", fill="x", expand=True)

        trow = ctk.CTkFrame(brand, fg_color="transparent")
        trow.pack(fill="x")
        ctk.CTkLabel(
            trow,
            text=APP_TITLE,
            text_color=INK,
            font=ctk.CTkFont(family="Segoe UI", size=18, weight="bold"),
        ).pack(side="left")

        self.badge_release = ctk.CTkLabel(
            trow,
            text="Loading...",
            fg_color=CARD2,
            text_color=MUTED,
            corner_radius=6,
            padx=8,
            pady=2,
            font=ctk.CTkFont(family="Segoe UI", size=11, weight="bold"),
        )
        self.badge_release.pack(side="left", padx=(10, 0))

        ctk.CTkLabel(
            brand,
            text=APP_SUBTITLE,
            text_color=MUTED,
            font=ctk.CTkFont(family="Segoe UI", size=12),
            anchor="w",
        ).pack(fill="x", pady=(2, 0))

        # Right side controls: Supported Printers + Theme switch
        hdr_r = ctk.CTkFrame(hdr, fg_color="transparent")
        hdr_r.pack(side="right", anchor="ne")

        self.btn_supported = self._btn(
            hdr_r, "Supported (6)", self._on_show_supported, kind="amber_soft", height=32
        )
        self.btn_supported.pack(side="left", padx=(0, 6))

        self.btn_theme = self._btn(
            hdr_r, "☀", self._toggle_theme, kind="secondary", width=34, height=32
        )
        self.btn_theme.pack(side="left")

        # Status pills strip (like WebGUI .hdrmeters / .chips)
        chips = ctk.CTkFrame(wrap, fg_color="transparent")
        chips.pack(fill="x", pady=(0, 8))
        self.dot_printer = self._status_pill(chips, "Printer")
        self.dot_patches = self._status_pill(chips, "Patches")
        self.dot_usb = self._status_pill(chips, "FAT32 USB")

        # Header divider line
        ctk.CTkFrame(wrap, fg_color=LINE, height=1).pack(fill="x", pady=(0, 12))

        # ---------- Card 1: Printer Connection ----------
        c1 = self._make_card(wrap, "1. Printer Connection (or Local Stock Firmware)")
        r1 = ctk.CTkFrame(c1, fg_color="transparent")
        r1.pack(fill="x", padx=16, pady=(0, 10))

        ctk.CTkLabel(
            r1, text="Printer IP", text_color=INK2, font=ctk.CTkFont(family="Segoe UI", size=12)
        ).pack(side="left", padx=(0, 8))

        self.var_ip = ctk.StringVar()
        self.ent_ip = ctk.CTkEntry(
            r1,
            textvariable=self.var_ip,
            placeholder_text="192.168.1.42",
            fg_color=INPUT_BG,
            border_color=INPUT_BD,
            border_width=1,
            text_color=INK,
            corner_radius=10,
            height=34,
            width=165,
            font=ctk.CTkFont(family="Consolas", size=13),
        )
        self.ent_ip.pack(side="left", padx=(0, 8))
        self.ent_ip.bind("<Return>", lambda _e: self._on_probe())

        self.btn_check = self._btn(r1, "Connect & Check", self._on_probe, kind="primary")
        self.btn_check.pack(side="left", padx=(0, 6))
        self.btn_discover = self._btn(r1, "Auto-Discover LAN", self._on_discover)
        self.btn_discover.pack(side="left", padx=(0, 6))
        self.btn_local = self._btn(r1, "Local Stock .bin...", self._on_pick_local)
        self.btn_local.pack(side="right")

        # Detected printer info box
        self.info_box = ctk.CTkFrame(
            c1, fg_color=CARD2, border_color=LINE, border_width=1, corner_radius=10
        )
        self.info_box.pack(fill="x", padx=16, pady=(0, 10))

        self.lbl_status = ctk.CTkLabel(
            self.info_box,
            text="Enter your printer's IP address (or click Auto-Discover LAN) to inspect its firmware.",
            text_color=INK2,
            font=ctk.CTkFont(family="Segoe UI", size=13, weight="bold"),
            anchor="w",
            justify="left",
            wraplength=800,
        )
        self.lbl_status.pack(fill="x", padx=12, pady=(10, 2))

        self.lbl_details = ctk.CTkLabel(
            self.info_box,
            text="",
            text_color=INK2,
            font=ctk.CTkFont(family="Consolas", size=11),
            anchor="w",
            justify="left",
            wraplength=800,
        )
        self.lbl_details.pack(fill="x", padx=12, pady=(0, 10))

        # Experimental Mars 5 Ultra callout banner (hidden until Mars 5 Ultra is detected)
        self.exp_banner = ctk.CTkFrame(
            c1, fg_color=AMBER_BG, border_color=AMBER_BD, border_width=1, corner_radius=10
        )
        ctk.CTkLabel(
            self.exp_banner,
            text="⚠  EXPERIMENTAL SUPPORT — ELEGOO MARS 5 ULTRA",
            text_color=AMBER_INK,
            font=ctk.CTkFont(family="Segoe UI", size=12, weight="bold"),
            anchor="w",
        ).pack(fill="x", padx=12, pady=(8, 2))
        self.lbl_exp_desc = ctk.CTkLabel(
            self.exp_banner,
            text=(
                "Mars 5 Ultra CFW support is experimental (statically verified 203/203 signatures, pending first community print test). "
                "Keep your stock backup safe, supervise the first print, and check peel force logs. "
                f"Official Mars firmware: {core.ELEGOO_MARS_FW_URL}"
            ),
            text_color=INK,
            font=ctk.CTkFont(family="Segoe UI", size=11),
            anchor="w",
            justify="left",
            wraplength=800,
        )
        self.lbl_exp_desc.pack(fill="x", padx=12, pady=(0, 8))

        # CFW already installed banner with Open WebGUI shortcut (hidden unless CFW detected)
        self.cfw_banner = ctk.CTkFrame(
            c1, fg_color=BLUE_BG, border_color=BLUE_BD, border_width=1, corner_radius=10
        )
        self.lbl_cfw_info = ctk.CTkLabel(
            self.cfw_banner,
            text="",
            text_color=BLUE_TXT,
            font=ctk.CTkFont(family="Segoe UI", size=11, weight="bold"),
            anchor="w",
            justify="left",
            wraplength=630,
        )
        self.lbl_cfw_info.pack(side="left", fill="x", expand=True, padx=12, pady=8)
        self.btn_open_webgui = self._btn(
            self.cfw_banner, "Open WebGUI", self._on_open_webgui, kind="blue_soft", height=28
        )
        self.btn_open_webgui.pack(side="right", padx=10, pady=6)

        # Unsupported / outdated revision action bar (hidden unless firmware does not match)
        self.unsup_bar = ctk.CTkFrame(c1, fg_color="transparent")
        self.btn_saturn_fw = self._btn(
            self.unsup_bar,
            "Elegoo Saturn Firmware",
            lambda: self._open_url(core.ELEGOO_SATURN_FW_URL, "Elegoo Saturn Firmware Download Center"),
            kind="warn",
        )
        self.btn_mars_fw = self._btn(
            self.unsup_bar,
            "Elegoo Mars Firmware",
            lambda: self._open_url(core.ELEGOO_MARS_FW_URL, "Elegoo Mars Firmware Download Center"),
            kind="warn",
        )
        self.btn_dump_fw = self._btn(
            self.unsup_bar,
            "Dump Stock Firmware & Report",
            self._on_dump_unsupported,
            kind="amber_soft",
        )
        self.btn_report = self._btn(
            self.unsup_bar, "Save Report Only...", self._on_board_report, kind="secondary"
        )

        # ---------- Card 2: Download & Build CFW ----------
        c2 = self._make_card(wrap, "2. Download Stock Firmware & Build Verified CFW")
        r2 = ctk.CTkFrame(c2, fg_color="transparent")
        r2.pack(fill="x", padx=16, pady=(0, 10))

        self.btn_build = self._btn(
            r2, "Download Stock & Build CFW", self._on_build, kind="primary", state="disabled"
        )
        self.btn_build.pack(side="left")

        self.btn_cancel = self._btn(
            r2, "Cancel", self._on_cancel, kind="secondary", state="disabled"
        )
        self.btn_cancel.pack(side="left", padx=(8, 0))

        self.lbl_prog = ctk.CTkLabel(
            r2,
            text="Waiting for supported printer...",
            text_color=MUTED,
            font=ctk.CTkFont(family="Segoe UI", size=12),
        )
        self.lbl_prog.pack(side="right")

        # Optional 16K Strain Gauge Board Mode selector (hidden for 12K / Mars 5 Ultra)
        self._gauge_labels = {
            "Stock 5 Hz": "stock",
            "40 Hz (Exp)": "40hz",
            "Recover 5 Hz": "recover5hz",
        }
        self.gauge_row = ctk.CTkFrame(c2, fg_color=CARD2, corner_radius=8)
        g_top = ctk.CTkFrame(self.gauge_row, fg_color="transparent")
        g_top.pack(fill="x", padx=12, pady=(8, 4))
        ctk.CTkLabel(
            g_top,
            text="16K Strain Gauge Board:",
            text_color=INK2,
            font=ctk.CTkFont(family="Segoe UI", size=12, weight="bold"),
        ).pack(side="left")
        self.seg_gauge = ctk.CTkSegmentedButton(
            g_top,
            values=list(self._gauge_labels.keys()),
            command=self._on_gauge_mode_change,
            height=28,
            font=ctk.CTkFont(family="Segoe UI", size=12),
        )
        self.seg_gauge.set("Stock 5 Hz")
        self.seg_gauge.pack(side="right")
        self.lbl_gauge_note = ctk.CTkLabel(
            self.gauge_row,
            text="Stock 5 Hz keeps the STM32 gauge board untouched (default, 100% reversible).",
            text_color=MUTED,
            font=ctk.CTkFont(family="Segoe UI", size=11),
            anchor="w",
            justify="left",
            wraplength=760,
        )
        self.lbl_gauge_note.pack(fill="x", padx=12, pady=(0, 8))

        self.pbar = ctk.CTkProgressBar(
            c2,
            fg_color=CARD2,
            progress_color=GREEN,
            corner_radius=6,
            height=9,
        )
        self.pbar.set(0.0)
        self.pbar.pack(fill="x", padx=16, pady=(0, 14))

        # ---------- Card 3: Output & Safe FAT32 USB Copy ----------
        c3 = self._make_card(wrap, "3. Save or Flash to FAT32 USB Stick (MD5 Verified)")

        self.lbl_out = ctk.CTkLabel(
            c3,
            text="Build a CFW image first. Only the customer volume is modified (bootloader, kernel & rootfs stay stock).",
            text_color=MUTED,
            font=ctk.CTkFont(family="Segoe UI", size=12),
            anchor="w",
            justify="left",
            wraplength=810,
        )
        self.lbl_out.pack(fill="x", padx=16, pady=(0, 10))

        usb_row = ctk.CTkFrame(c3, fg_color="transparent")
        usb_row.pack(fill="x", padx=16, pady=(0, 10))

        ctk.CTkLabel(
            usb_row, text="USB Drive", text_color=INK2, font=ctk.CTkFont(family="Segoe UI", size=12)
        ).pack(side="left", padx=(0, 8))

        self.var_usb = ctk.StringVar(value="(No removable USB drives detected)")
        self.opt_usb = ctk.CTkOptionMenu(
            usb_row,
            variable=self.var_usb,
            values=["(No removable USB drives detected)"],
            fg_color=INPUT_BG,
            button_color=BTN_BG,
            button_hover_color=BTN_HOV,
            dropdown_fg_color=CARD2,
            dropdown_hover_color=BTN_HOV,
            text_color=INK,
            corner_radius=10,
            height=34,
            width=330,
            font=ctk.CTkFont(family="Segoe UI", size=12),
        )
        self.opt_usb.pack(side="left", padx=(0, 8))

        self.btn_usb_ref = self._btn(usb_row, "Refresh", self._refresh_usb_drives)
        self.btn_usb_ref.pack(side="left", padx=(0, 8))

        self.btn_usb_write = self._btn(
            usb_row, "Copy to USB & Verify MD5", self._on_write_usb, kind="primary", state="disabled"
        )
        self.btn_usb_write.pack(side="right")

        save_row = ctk.CTkFrame(c3, fg_color="transparent")
        save_row.pack(fill="x", padx=16, pady=(0, 8))

        self.btn_save_as = self._btn(
            save_row, "Save ChituUpgrade.bin As...", self._on_save_as, state="disabled"
        )
        self.btn_save_as.pack(side="left", padx=(0, 8))
        self.btn_copy_md5 = self._btn(
            save_row, "Copy MD5", self._on_copy_md5, state="disabled"
        )
        self.btn_copy_md5.pack(side="left", padx=(0, 8))
        self.btn_open_dir = self._btn(
            save_row, "Open Output Folder", self._on_open_dir, state="disabled"
        )
        self.btn_open_dir.pack(side="left")

        ctk.CTkLabel(
            c3,
            text="After USB flashing finishes, always perform a full physical power cycle (switch OFF, then ON). Future updates can be installed directly via WebGUI System -> Printer & Firmware -> Update CFW.",
            text_color=MUTED,
            font=ctk.CTkFont(family="Segoe UI", size=11),
            anchor="w",
            justify="left",
            wraplength=810,
        ).pack(fill="x", padx=16, pady=(2, 12))

        # ---------- Card 4: Activity Log ----------
        def _log_actions(hdr_frame):
            self._btn(
                hdr_frame, "Clear", self._on_clear_log, kind="secondary", width=56, height=24
            ).pack(side="right")

        c4 = self._make_card(wrap, "Activity Log", right_widget_cb=_log_actions)
        c4.pack(fill="both", expand=True, pady=(0, 0))
        self.txt_log = ctk.CTkTextbox(
            c4,
            fg_color=INPUT_BG,
            border_color=LINE,
            border_width=1,
            text_color=INK2,
            corner_radius=10,
            font=ctk.CTkFont(family="Consolas", size=11),
            height=120,
            state="disabled",
            wrap="word",
        )
        self.txt_log.pack(fill="both", expand=True, padx=16, pady=(0, 14))

    # ---------- Helpers & queue dispatch ----------

    def _log(self, msg: str) -> None:
        ts = time.strftime("%H:%M:%S")
        self.txt_log.configure(state="normal")
        self.txt_log.insert("end", f"[{ts}] {msg}\n")
        self.txt_log.see("end")
        self.txt_log.configure(state="disabled")

    def _on_clear_log(self) -> None:
        self.txt_log.configure(state="normal")
        self.txt_log.delete("1.0", "end")
        self.txt_log.configure(state="disabled")

    def _hide_banners(self) -> None:
        self.exp_banner.pack_forget()
        self.cfw_banner.pack_forget()
        self.unsup_bar.pack_forget()
        for b in (self.btn_saturn_fw, self.btn_mars_fw, self.btn_dump_fw, self.btn_report):
            b.pack_forget()

    def _set_busy(self, busy: bool, cancellable: bool = False) -> None:
        self._busy = busy
        st = "disabled" if busy else "normal"
        self.ent_ip.configure(state=st)
        self.btn_check.configure(state=st)
        self.btn_discover.configure(state=st)
        self.btn_local.configure(state=st)
        self.btn_usb_ref.configure(state=st)
        self.btn_saturn_fw.configure(state=st)
        self.btn_mars_fw.configure(state=st)
        self.btn_dump_fw.configure(state=st)
        self.btn_report.configure(state=st)
        self.btn_cancel.configure(state="normal" if (busy and cancellable) else "disabled")
        if busy:
            self.btn_build.configure(state="disabled")
            self.btn_usb_write.configure(state="disabled")
            self.btn_save_as.configure(state="disabled")
            self.btn_copy_md5.configure(state="disabled")
            self.btn_open_dir.configure(state="disabled")
        else:
            self._sync_action_buttons()

    def _sync_action_buttons(self) -> None:
        can_build = bool(
            self._manifest
            and (
                (self._probe and self._probe.get("matched_target"))
                or (self._local_stock and self._local_stock.get("matched_target"))
            )
        )
        self.btn_build.configure(state="normal" if can_build else "disabled")
        self._sync_gauge_ui()
        has_out = bool(self._built and os.path.isfile(self._built["path"]))
        self.btn_save_as.configure(state="normal" if has_out else "disabled")
        self.btn_copy_md5.configure(state="normal" if has_out else "disabled")
        self.btn_open_dir.configure(state="normal" if has_out else "disabled")
        has_fat32 = any(d["is_fat32"] for d in self._usb_drives)
        self.btn_usb_write.configure(state="normal" if (has_out and has_fat32) else "disabled")
        self.dot_usb.configure(text_color=GREEN if has_fat32 else DOT_OFF)

    def _active_target(self) -> dict | None:
        if self._probe and self._probe.get("matched_target"):
            return self._probe["matched_target"]
        if self._local_stock and self._local_stock.get("matched_target"):
            return self._local_stock["matched_target"]
        return None

    def _gauge_mode(self) -> str:
        t = self._active_target()
        if not t or not core.is_16k_target(t):
            return "stock"
        m = self._gauge_labels.get(self.seg_gauge.get(), "stock")
        return m if m in core.available_gauge_modes(t) else "stock"

    def _on_gauge_mode_change(self, _val: str) -> None:
        self._sync_gauge_ui()

    def _sync_gauge_ui(self) -> None:
        t = self._active_target()
        modes = core.available_gauge_modes(t)
        show = bool(t and core.is_16k_target(t) and len(modes) > 1)
        if not show:
            self.gauge_row.pack_forget()
            return
        if not self.gauge_row.winfo_ismapped():
            self.gauge_row.pack(fill="x", padx=16, pady=(0, 10), before=self.pbar)
        self.seg_gauge.configure(state="disabled" if self._busy else "normal")
        gm = self._gauge_mode()
        if gm == "40hz":
            self.lbl_gauge_note.configure(
                text="EXPERIMENTAL (v1.1.6): flashes the 16K STM32 gauge board to ~40 Hz at boot. "
                     "Stock Elegoo firmware will NOT downgrade it back — use 'Recover 5 Hz' (v1.1.7) to return to stock.",
                text_color=AMBER,
            )
        elif gm == "recover5hz":
            self.lbl_gauge_note.configure(
                text="RECOVERY (v1.1.7): keeps stock 5 Hz STM32 code with a higher header version so the "
                     "bootloader accepts reverting a 40 Hz board back to factory 5 Hz.",
                text_color=AMBER,
            )
        else:
            self.lbl_gauge_note.configure(
                text="Stock 5 Hz keeps the STM32 gauge board untouched (default, 100% reversible).",
                text_color=MUTED,
            )

    def _load_manifest(self, patches_dir: str | None) -> None:
        try:
            self._manifest, self._patches_dir = core.load_manifest(patches_dir)
            targets = self._manifest.get("targets", [])
            ver = _extract_short_version(self._manifest)
            names = ", ".join(t["target_id"] for t in targets)
            self.badge_release.configure(
                text=f"{ver} · {len(targets)} targets", fg_color=ON_BG, text_color=ON_TXT
            )
            self.btn_supported.configure(text=f"Supported ({len(targets)})")
            self.dot_patches.configure(text_color=GREEN)
            self._log(
                f"Loaded patch manifest ({ver}, built {self._manifest.get('built_utc', '')}): {names}"
            )
        except Exception as e:
            self.badge_release.configure(text="No patches bundled", fg_color=ERR_BG, text_color=ERR_TXT)
            self.dot_patches.configure(text_color=BAD)
            self._log(f"ERROR loading patches: {e}")
            messagebox.showerror(APP_TITLE, f"Could not load CFW patch manifest:\n{e}", parent=self)

    def _poll_queue(self) -> None:
        try:
            while True:
                kind, payload = self._q.get_nowait()
                if kind == "log":
                    self._log(payload)
                elif kind == "prog":
                    frac, text = payload
                    self.pbar.set(max(0.0, min(1.0, frac)))
                    self.lbl_prog.configure(text=text)
                elif kind == "done":
                    fn, arg = payload
                    fn(arg)
        except queue.Empty:
            pass
        self.after(60, self._poll_queue)

    def _run_bg(self, fn, on_done, cancellable: bool = False) -> None:
        self._cancel_flag = False
        self._set_busy(True, cancellable=cancellable)

        def worker():
            try:
                res = fn()
                self._q.put(("done", (on_done, (True, res))))
            except Exception as e:
                self._q.put(("done", (on_done, (False, e))))

        threading.Thread(target=worker, daemon=True).start()

    def _open_url(self, url: str, label: str = "URL") -> None:
        self._log(f"Opening {label}: {url}")
        try:
            webbrowser.open(url)
        except Exception as e:
            self._log(f"Could not open browser: {e}")

    def _on_open_webgui(self) -> None:
        if not self._probe or not self._probe.get("ip"):
            return
        url = f"http://{self._probe['ip']}/"
        self._open_url(url, "Printer WebGUI")

    def _open_folder(self, folder: str) -> None:
        try:
            if sys.platform == "win32":
                os.startfile(folder)  # type: ignore[attr-defined]
            elif sys.platform == "darwin":
                subprocess.Popen(["open", folder])
            else:
                subprocess.Popen(["xdg-open", folder])
        except Exception as e:
            self._log(f"Could not open folder: {e}")

    # ---------- Supported Printers & Official Firmware Links Modal ----------

    def _on_show_supported(self) -> None:
        dlg = ctk.CTkToplevel(self)
        dlg.title("Supported Printers & Official Firmware")
        dlg.configure(fg_color=BG)
        dlg.geometry("680x470")
        dlg.transient(self)
        dlg.grab_set()

        wrap = ctk.CTkFrame(dlg, fg_color="transparent")
        wrap.pack(fill="both", expand=True, padx=16, pady=14)

        ctk.CTkLabel(
            wrap,
            text="Supported Printers (6 Targets)",
            text_color=INK,
            font=ctk.CTkFont(family="Segoe UI", size=16, weight="bold"),
            anchor="w",
        ).pack(fill="x", pady=(0, 4))

        ctk.CTkLabel(
            wrap,
            text="Your printer must be running the required stock Elegoo firmware version below before building CFW.",
            text_color=MUTED,
            font=ctk.CTkFont(family="Segoe UI", size=12),
            anchor="w",
        ).pack(fill="x", pady=(0, 10))

        box = ctk.CTkScrollableFrame(
            wrap, fg_color=CARD, border_color=CARD_BD, border_width=1, corner_radius=12
        )
        box.pack(fill="both", expand=True, pady=(0, 12))

        targets = (self._manifest or {}).get("targets", [])
        if not targets:
            ctk.CTkLabel(box, text="No manifest loaded.", text_color=MUTED).pack(pady=16)
        else:
            for t in targets:
                row = ctk.CTkFrame(
                    box, fg_color=CARD2, border_color=LINE, border_width=1, corner_radius=8
                )
                row.pack(fill="x", padx=6, pady=4)
                is_exp = core.is_experimental_target(t)

                left = ctk.CTkFrame(row, fg_color="transparent")
                left.pack(side="left", fill="x", expand=True, padx=10, pady=7)
                ctk.CTkLabel(
                    left,
                    text=t.get("label", t["target_id"]),
                    text_color=INK,
                    font=ctk.CTkFont(family="Segoe UI", size=12, weight="bold"),
                    anchor="w",
                ).pack(fill="x")
                ctk.CTkLabel(
                    left,
                    text=f"Target: {t['target_id']}   ·   Board: {t['board']}   ·   Required Stock FW: {t['stock_version']}",
                    text_color=MUTED,
                    font=ctk.CTkFont(family="Consolas", size=10),
                    anchor="w",
                ).pack(fill="x")

                badge = ctk.CTkLabel(
                    row,
                    text="EXPERIMENTAL" if is_exp else "STABLE",
                    fg_color=AMBER_BG if is_exp else ON_BG,
                    text_color=AMBER_INK if is_exp else ON_TXT,
                    corner_radius=6,
                    padx=8,
                    pady=3,
                    font=ctk.CTkFont(family="Segoe UI", size=10, weight="bold"),
                )
                badge.pack(side="right", padx=10)

        # Official Elegoo firmware download buttons
        links = ctk.CTkFrame(wrap, fg_color="transparent")
        links.pack(fill="x", pady=(0, 4))
        self._btn(
            links,
            "Download Saturn Firmware (Elegoo)",
            lambda: self._open_url(core.ELEGOO_SATURN_FW_URL, "Elegoo Saturn Firmware"),
            kind="secondary",
        ).pack(side="left", padx=(0, 8))
        self._btn(
            links,
            "Download Mars 5 Ultra Firmware (Elegoo)",
            lambda: self._open_url(core.ELEGOO_MARS_FW_URL, "Elegoo Mars Firmware"),
            kind="amber_soft",
        ).pack(side="left", padx=(0, 8))
        self._btn(links, "Close", dlg.destroy, kind="primary", width=88).pack(side="right")

    # ---------- Step 1: Discover / Probe / Local Stock ----------

    def _on_discover(self) -> None:
        self._log("Scanning local network for Elegoo Saturn 4 Ultra / Mars 5 Ultra printers (SDCP UDP :3000)...")
        self.pbar.set(0.0)
        self.lbl_prog.configure(text="Scanning LAN...")

        def task():
            return core.discover_printers(timeout=2.5)

        def done(res):
            ok, data = res
            self._set_busy(False)
            self.lbl_prog.configure(text="Idle")
            if not ok:
                self._log(f"LAN scan error: {data}")
                return
            if not data:
                self._log("No printers responded to SDCP broadcast. Enter the printer's IP address manually.")
                messagebox.showinfo(
                    APP_TITLE,
                    "No Elegoo printers responded to the LAN broadcast.\n\n"
                    "Make sure the printer is powered on and connected to the same Wi-Fi/LAN, "
                    "then enter its IP address manually (check Settings -> Network on the printer screen).",
                    parent=self,
                )
                return
            for p in data:
                self._log(f"Found printer: {p['name']} at {p['ip']} (FW {p['fw'] or '?'})")
            if len(data) == 1:
                self.var_ip.set(data[0]["ip"])
                self._on_probe()
            else:
                self._pick_discovered_dialog(data)

        self._run_bg(task, done)

    def _pick_discovered_dialog(self, printers: list[dict]) -> None:
        dlg = ctk.CTkToplevel(self)
        dlg.title("Select Printer")
        dlg.configure(fg_color=BG)
        dlg.geometry("480x300")
        dlg.transient(self)
        dlg.grab_set()

        ctk.CTkLabel(
            dlg,
            text="Select a printer found on your network:",
            text_color=INK,
            font=ctk.CTkFont(family="Segoe UI", size=13, weight="bold"),
        ).pack(padx=16, pady=(14, 10), anchor="w")

        box = ctk.CTkScrollableFrame(
            dlg, fg_color=CARD, border_color=CARD_BD, border_width=1, corner_radius=12
        )
        box.pack(fill="both", expand=True, padx=16, pady=(0, 12))

        for p in printers:
            label = f"{p['ip']}   ·   {p['name']} ({p['fw'] or 'unknown FW'})"
            self._btn(
                box,
                label,
                lambda ip=p["ip"]: (self.var_ip.set(ip), dlg.destroy(), self._on_probe()),
                kind="secondary",
            ).pack(fill="x", pady=4, padx=4)

        self._btn(dlg, "Cancel", dlg.destroy, kind="secondary", width=90).pack(pady=(0, 12))

    def _show_fw_link_buttons(self, bt: dict | None, bts: list[dict]) -> None:
        """Pack the appropriate Elegoo Saturn / Mars download button(s) into unsup_bar."""
        if bt is not None:
            if core.is_mars_target(bt):
                self.btn_mars_fw.pack(side="left", padx=(0, 8))
            else:
                self.btn_saturn_fw.pack(side="left", padx=(0, 8))
            return
        if bts:
            has_sat = any(not core.is_mars_target(x) for x in bts)
            has_mars = any(core.is_mars_target(x) for x in bts)
            if has_sat:
                self.btn_saturn_fw.pack(side="left", padx=(0, 8))
            if has_mars:
                self.btn_mars_fw.pack(side="left", padx=(0, 8))
            return
        self.btn_saturn_fw.pack(side="left", padx=(0, 8))
        self.btn_mars_fw.pack(side="left", padx=(0, 8))

    def _on_probe(self) -> None:
        ip = self.var_ip.get().strip()
        if not ip:
            messagebox.showwarning(APP_TITLE, "Please enter your printer's IP address.", parent=self)
            return
        self._local_stock = None
        self._probe = None
        self._hide_banners()
        self.dot_printer.configure(text_color=AMBER)
        self._log(f"Connecting to {ip}:3030 (read-only probe)...")
        self.lbl_prog.configure(text=f"Probing {ip}...")

        def task():
            return core.probe_printer(ip, self._manifest)

        def done(res):
            ok, data = res
            self._set_busy(False)
            self.lbl_prog.configure(text="Ready")
            if not ok:
                self.dot_printer.configure(text_color=BAD)
                self.info_box.configure(fg_color=ERR_BG, border_color=ERR_BD)
                self.lbl_status.configure(text=f"Connection failed: {data}", text_color=ERR_TXT)
                self.lbl_details.configure(text="")
                self._log(f"Probe failed: {data}")
                return

            self._probe = data
            t = data.get("matched_target")
            cfw_ver = data.get("cfw_version") or data.get("cfw_build") or data.get("cfw_target")
            cfw_note = f"CFW installed ({cfw_ver})" if data["cfw_installed"] else "Stock firmware"
            sz_mb = f"{data['stock_size'] / (1024*1024):.1f} MB" if data["stock_size"] else "unknown"

            if t:
                is_exp = core.is_experimental_target(t)
                self.dot_printer.configure(text_color=AMBER if is_exp else GREEN)
                self.info_box.configure(
                    fg_color=AMBER_BG if is_exp else ON_BG,
                    border_color=AMBER_BD if is_exp else ON_BD,
                )
                status_prefix = "Experimental printer detected" if is_exp else "Supported printer detected"
                self.lbl_status.configure(
                    text=f"{status_prefix}: {t['label']}",
                    text_color=AMBER_INK if is_exp else ON_TXT,
                )
                self.lbl_details.configure(
                    text=(
                        f"Target: {t['target_id']}   Board: {data['board']}   Stock FW: {data['stock_version']}\n"
                        f"Status: {cfw_note}   Cached stock image: {sz_mb} (ready to download)"
                    ),
                    text_color=INK,
                )
                self.btn_build.configure(text=f"Download Stock & Build CFW ({t['target_id']})")
                self._log(
                    f"Matched {'EXPERIMENTAL ' if is_exp else ''}target {t['target_id']} ({t['label']}); {cfw_note}."
                )
                if is_exp:
                    self.exp_banner.pack(fill="x", padx=16, pady=(0, 10))
                if data["cfw_installed"]:
                    self.lbl_cfw_info.configure(
                        text=(
                            f"CFW is already installed on {ip} ({cfw_ver}). "
                            "You can update directly in WebGUI (System -> Update CFW) using the .tar.gz bundle."
                        )
                    )
                    self.cfw_banner.pack(fill="x", padx=16, pady=(0, 10))
            else:
                self.dot_printer.configure(text_color=AMBER)
                self.info_box.configure(fg_color=AMBER_BG, border_color=AMBER_BD)
                bt = data.get("board_target")
                bts = data.get("board_targets") or []
                mm = data.get("fw_mismatch", "")

                if bt and mm == "older":
                    fw_url = core.fw_url_for_target(bt)
                    self.lbl_status.configure(
                        text=f"Older stock firmware detected: {data['stock_version'] or '?'} (latest required: {bt['stock_version']})",
                        text_color=AMBER_INK,
                    )
                    self.lbl_details.configure(
                        text=(
                            f"Printer: {bt['label']}   Board: {data['board']}\n"
                            f"Please update your printer to official Elegoo {bt['stock_version']} via OTA update on the printer screen, "
                            f"or download the firmware from:\n{fw_url}"
                        ),
                        text_color=INK,
                    )
                    self._show_fw_link_buttons(bt, bts)
                    self.btn_report.pack(side="left")
                    self.unsup_bar.pack(fill="x", padx=16, pady=(0, 12))
                    self._log(
                        f"Older stock firmware ({data['stock_version']}) on {bt['target_id']} — "
                        f"update to {bt['stock_version']} via OTA or {fw_url}"
                    )
                elif bt:
                    fw_url = core.fw_url_for_target(bt)
                    self.lbl_status.configure(
                        text=f"Different stock firmware detected: {data['stock_version'] or '?'} (supported: {bt['stock_version']})",
                        text_color=AMBER_INK,
                    )
                    self.lbl_details.configure(
                        text=(
                            f"Printer: {bt['label']}   Board: {data['board']}   Cached stock image: {sz_mb}\n"
                            f"For {bt['stock_version']}, update via OTA or download from {fw_url}.\n"
                            "If Elegoo released a newer firmware, click 'Dump Stock Firmware & Report' below to request porting support."
                        ),
                        text_color=INK,
                    )
                    self._show_fw_link_buttons(bt, bts)
                    self.btn_dump_fw.configure(state="normal" if data.get("has_stock_cache") else "disabled")
                    self.btn_dump_fw.pack(side="left", padx=(0, 8))
                    self.btn_report.pack(side="left")
                    self.unsup_bar.pack(fill="x", padx=16, pady=(0, 12))
                    self._log(
                        f"Firmware version mismatch on {bt['target_id']} ({data['stock_version']} vs {bt['stock_version']})."
                    )
                elif bts:
                    # Shared board (3ds006 / 3ds006s) with unknown firmware version
                    opts = "  OR  ".join(f"{x['label']}" for x in bts)
                    self.lbl_status.configure(
                        text=f"Shared board detected ({data['board']}), firmware {data['stock_version'] or '?'} not matched",
                        text_color=AMBER_INK,
                    )
                    self.lbl_details.configure(
                        text=(
                            f"Supported on this board: {opts}\n"
                            f"Saturn downloads: {core.ELEGOO_SATURN_FW_URL}\n"
                            f"Mars downloads:   {core.ELEGOO_MARS_FW_URL}"
                        ),
                        text_color=INK,
                    )
                    self._show_fw_link_buttons(None, bts)
                    self.btn_dump_fw.configure(state="normal" if data.get("has_stock_cache") else "disabled")
                    self.btn_dump_fw.pack(side="left", padx=(0, 8))
                    self.btn_report.pack(side="left")
                    self.unsup_bar.pack(fill="x", padx=16, pady=(0, 12))
                    self._log(f"Shared board {data['board']} firmware mismatch ({data['stock_version'] or '?'}).")
                else:
                    reason = data["error"] or f"Unsupported board/firmware ({data['board'] or '?'} / {data['stock_version'] or '?'})."
                    self.lbl_status.configure(
                        text=f"Unsupported revision detected: {reason}", text_color=AMBER_INK
                    )
                    self.lbl_details.configure(
                        text=(
                            f"Board: {data['board'] or 'unknown'}   Stock FW: {data['stock_version'] or 'unknown'}   "
                            f"Cached stock image: {sz_mb}\n"
                            "Click 'Dump Stock Firmware & Report' below to save the untouched stock image and board report for porting support."
                        ),
                        text_color=INK,
                    )
                    self.btn_dump_fw.configure(state="normal" if data.get("has_stock_cache") else "disabled")
                    self.btn_dump_fw.pack(side="left", padx=(0, 8))
                    self.btn_report.pack(side="left")
                    self.unsup_bar.pack(fill="x", padx=16, pady=(0, 12))
                    self._log(
                        f"Unsupported revision ({data['board'] or '?'} / {data['stock_version'] or '?'}) — ready to dump stock firmware."
                    )
            self._sync_action_buttons()

        self._run_bg(task, done)

    def _on_pick_local(self) -> None:
        if not self._manifest:
            return
        path = filedialog.askopenfilename(
            title="Select Stock ChituUpgrade.bin",
            filetypes=[("Firmware images", "*.bin"), ("All files", "*.*")],
            parent=self,
        )
        if not path:
            return
        self._probe = None
        self._local_stock = None
        self._hide_banners()
        self._log(f"Checking local stock image: {path}")

        def task():
            return core.identify_stock_file(
                path, self._manifest, progress_cb=lambda f, m: self._q.put(("prog", (f, m)))
            )

        def done(res):
            ok, data = res
            self._set_busy(False)
            self.pbar.set(0.0)
            self.lbl_prog.configure(text="Ready")
            if not ok:
                self.dot_printer.configure(text_color=BAD)
                self.info_box.configure(fg_color=ERR_BG, border_color=ERR_BD)
                self.lbl_status.configure(text=f"Invalid stock file: {data}", text_color=ERR_TXT)
                self.lbl_details.configure(text="")
                self._log(f"Local stock check failed: {data}")
                return
            self._local_stock = data
            t = data.get("matched_target")
            if t:
                is_exp = core.is_experimental_target(t)
                self.dot_printer.configure(text_color=AMBER if is_exp else GREEN)
                self.info_box.configure(
                    fg_color=AMBER_BG if is_exp else ON_BG,
                    border_color=AMBER_BD if is_exp else ON_BD,
                )
                prefix = "Verified experimental stock image" if is_exp else "Verified stock image"
                self.lbl_status.configure(
                    text=f"{prefix}: {t['label']}",
                    text_color=AMBER_INK if is_exp else ON_TXT,
                )
                self.lbl_details.configure(
                    text=(
                        f"Target: {t['target_id']}   Board: {data['board']}   Stock FW: {data['stock_version']}\n"
                        f"File: {os.path.basename(data['path'])}   MD5: {data['md5']}"
                    ),
                    text_color=INK,
                )
                self.btn_build.configure(text=f"Build CFW ({t['target_id']})")
                self._log(
                    f"Verified local stock file for {'EXPERIMENTAL ' if is_exp else ''}{t['target_id']} (MD5 {data['md5']})."
                )
                if is_exp:
                    self.exp_banner.pack(fill="x", padx=16, pady=(0, 10))
            else:
                self.dot_printer.configure(text_color=AMBER)
                self.info_box.configure(fg_color=AMBER_BG, border_color=AMBER_BD)
                bt = data.get("board_target")
                bts = data.get("board_targets") or []
                mm = data.get("fw_mismatch", "")
                if bt and mm == "older":
                    fw_url = core.fw_url_for_target(bt)
                    self.lbl_status.configure(
                        text=f"Older stock firmware image: {data['stock_version'] or '?'} (latest required: {bt['stock_version']})",
                        text_color=AMBER_INK,
                    )
                    self.lbl_details.configure(
                        text=(
                            f"Board: {data['board']} ({bt['label']})   MD5: {data['md5']}\n"
                            f"Please update to official Elegoo {bt['stock_version']} via OTA or download from:\n{fw_url}"
                        ),
                        text_color=INK,
                    )
                    self._show_fw_link_buttons(bt, bts)
                    self.unsup_bar.pack(fill="x", padx=16, pady=(0, 12))
                    self._log(
                        f"Local stock file is older ({data['stock_version']} vs {bt['stock_version']}) — "
                        f"download latest from {fw_url}"
                    )
                else:
                    self.lbl_status.configure(
                        text=f"Unrecognized stock firmware ({data['board'] or '?'} / {data['stock_version'] or '?'}).",
                        text_color=AMBER_INK,
                    )
                    self.lbl_details.configure(
                        text=(
                            f"MD5: {data['md5']}   Size: {data['size']:,} bytes\n"
                            f"Saturn downloads: {core.ELEGOO_SATURN_FW_URL}\n"
                            f"Mars downloads:   {core.ELEGOO_MARS_FW_URL}"
                        ),
                        text_color=INK,
                    )
                    self._show_fw_link_buttons(bt, bts)
                    self.unsup_bar.pack(fill="x", padx=16, pady=(0, 12))
                    self._log(f"Local stock image did not match any supported target (MD5 {data['md5']}).")
            self._sync_action_buttons()

        self._run_bg(task, done)

    # ---------- Unsupported Printer: Dump Stock Firmware + Board Report ----------

    def _on_dump_unsupported(self) -> None:
        if not self._probe:
            return
        ip = self._probe["ip"]
        board = self._probe.get("board") or "unknown"
        ver = self._probe.get("stock_version") or "unknown"
        dl = os.path.join(os.path.expanduser("~"), "Downloads")
        base = dl if os.path.isdir(dl) else os.path.expanduser("~")
        default_dir = os.path.join(base, f"Elegoo-Dump_{board}_{ver}")

        chosen = filedialog.askdirectory(
            title="Choose Folder to Save Stock Firmware Dump & Board Report",
            initialdir=base,
            parent=self,
        )
        out_dir = os.path.join(chosen, f"Elegoo-Dump_{board}_{ver}") if chosen else default_dir
        if not chosen:
            return

        self.pbar.set(0.0)
        self._log(f"Dumping untouched stock firmware & board report from {ip} ({board} / {ver})...")

        def task():
            return core.dump_unsupported_firmware(
                ip,
                out_dir,
                board=board,
                stock_version=ver,
                progress_cb=lambda f, m: self._q.put(("prog", (f, m))),
                cancel_check=lambda: self._cancel_flag,
            )

        def done(res):
            ok, data = res
            self._set_busy(False)
            if not ok:
                self.pbar.set(0.0)
                self.lbl_prog.configure(text="Dump failed")
                self._log(f"Firmware dump failed: {data}")
                if not isinstance(data, InterruptedError):
                    messagebox.showerror(APP_TITLE, f"Firmware dump failed:\n\n{data}", parent=self)
                return
            self.pbar.set(1.0)
            self.lbl_prog.configure(text="Stock firmware dumped OK")
            self._log(
                f"DUMP COMPLETE: {data['bin_path']} ({data['size']:,} B, MD5 {data['md5']}) + {os.path.basename(data['report_path'])}"
            )
            self._open_folder(data["out_dir"])
            messagebox.showinfo(
                APP_TITLE,
                "Untouched stock firmware and board report saved successfully!\n\n"
                f"Folder: {data['out_dir']}\n"
                f"Firmware: {data['bin_name']} ({data['size']:,} bytes)\n"
                f"MD5: {data['md5']}\n"
                f"Report: {os.path.basename(data['report_path'])}\n\n"
                "You can share these files with the project maintainer to request CFW support for this printer revision.",
                parent=self,
            )

        self._run_bg(task, done, cancellable=True)

    def _on_board_report(self) -> None:
        if not self._probe:
            return
        ip = self._probe["ip"]
        out = filedialog.asksaveasfilename(
            title="Save Read-Only Board Report",
            initialfile=f"board_report_{ip.replace('.', '_')}.txt",
            defaultextension=".txt",
            filetypes=[("Text files", "*.txt")],
            parent=self,
        )
        if not out:
            return
        self._log(f"Collecting read-only board report from {ip}...")

        def task():
            return core.save_board_report(ip, out, progress_cb=lambda f, m: self._q.put(("prog", (f, m))))

        def done(res):
            ok, data = res
            self._set_busy(False)
            self.pbar.set(1.0 if ok else 0.0)
            if ok:
                self._log(f"Board report saved to {data}")
                messagebox.showinfo(APP_TITLE, f"Board report saved to:\n{data}", parent=self)
            else:
                self._log(f"Board report failed: {data}")
                messagebox.showerror(APP_TITLE, f"Board report failed:\n{data}", parent=self)

        self._run_bg(task, done)

    # ---------- Step 2: Download Stock + Build Verified CFW ----------

    def _on_cancel(self) -> None:
        self._cancel_flag = True
        self._log("Cancellation requested...")

    def _default_output_dir(self, target_id: str) -> str:
        dl = os.path.join(os.path.expanduser("~"), "Downloads")
        base = dl if os.path.isdir(dl) else os.path.expanduser("~")
        return os.path.join(base, "Elegoo-CFW", target_id)

    def _on_build(self) -> None:
        if not self._manifest:
            return
        from_printer = self._probe is not None and self._probe.get("matched_target") is not None
        from_local = self._local_stock is not None and self._local_stock.get("matched_target") is not None
        if not (from_printer or from_local):
            return

        target = self._probe["matched_target"] if from_printer else self._local_stock["matched_target"]
        tid = target["target_id"]
        gauge_mode = self._gauge_mode()

        if gauge_mode == "40hz":
            ok_g40 = messagebox.askyesno(
                APP_TITLE,
                f"EXPERIMENTAL 40 Hz STRAIN GAUGE BOARD ({target['label']})\n\n"
                "This build includes a patched STM32 strain-gauge firmware (header v1.1.6) that upgrades "
                "your Saturn 4 Ultra 16K gauge board from ~5 Hz to ~40 Hz automatically at boot.\n\n"
                "• Flashing Elegoo's stock firmware later will NOT downgrade the STM32 board back to 5 Hz.\n"
                "• To return to factory 5 Hz, build and flash the 'Recover 5 Hz' (v1.1.7) option here.\n\n"
                "Continue building with 40 Hz gauge board firmware?",
                icon="warning",
                parent=self,
            )
            if not ok_g40:
                self._log(f"Build cancelled by user (16K 40 Hz gauge warning for {tid}).")
                return

        if core.is_experimental_target(target):
            ok_exp = messagebox.askyesno(
                APP_TITLE,
                f"EXPERIMENTAL TARGET: {target['label']}\n\n"
                "Mars 5 Ultra CFW support is currently EXPERIMENTAL (statically verified across all 203 signatures, "
                "but not yet live-tested on a physical Mars 5 Ultra printer).\n\n"
                "• Only the /customer UBI volume is modified (bootloader, kernel & rootfs stay stock).\n"
                "• Keep your stock backup file safe and supervise your first print.\n\n"
                "Continue building CFW for Mars 5 Ultra?",
                icon="warning",
                parent=self,
            )
            if not ok_exp:
                self._log(f"Build cancelled by user (experimental warning for {tid}).")
                return

        out_dir = self._default_output_dir(tid)
        out_cfw = os.path.join(out_dir, "ChituUpgrade.bin")
        stock_backup = os.path.join(out_dir, f"stock_backup_{tid}_{target['stock_version']}.bin")

        self.pbar.set(0.0)
        self._built = None
        self._log(f"Starting CFW build for {tid} ({target['label']})...")

        def task():
            os.makedirs(out_dir, exist_ok=True)
            if from_printer:
                ip = self._probe["ip"]
                stock_path = stock_backup
                reuse = False
                if os.path.isfile(stock_path) and os.path.getsize(stock_path) == target["stock_size"]:
                    self._q.put(("log", f"Checking existing stock backup: {stock_path}"))
                    h = core.hash_file(
                        stock_path,
                        progress_cb=lambda f, m: self._q.put(("prog", (0.2 * f, "Checking cached stock backup..."))),
                    )
                    if h["md5"] == target["stock_md5"] and h["sha256"] == target["stock_sha256"]:
                        reuse = True
                        self._q.put(("log", "Existing stock backup verified OK — skipping download."))

                if not reuse:
                    self._q.put(("log", f"Downloading stock firmware from http://{ip}:3030/media/mmcblk0p1/ChituUpgrade.bin..."))
                    dl_info = core.fetch_stock_firmware(
                        ip,
                        stock_path,
                        progress_cb=lambda f, m: self._q.put(("prog", (0.65 * f, m))),
                        cancel_check=lambda: self._cancel_flag,
                    )
                    self._q.put(("log", f"Downloaded {dl_info['size']:,} bytes (MD5 {dl_info['md5']})."))
                    if dl_info["md5"] != target["stock_md5"] or dl_info["sha256"] != target["stock_sha256"]:
                        raise ValueError(
                            f"Downloaded stock image checksum mismatch!\n"
                            f"Expected MD5 {target['stock_md5']}, got {dl_info['md5']}.\n"
                            "Refusing to patch an unverified image."
                        )
                    self._q.put(("log", f"Stock firmware verified OK and backed up to {stock_path}"))
                base_frac = 0.65
            else:
                stock_path = self._local_stock["path"]
                base_frac = 0.05

            res = core.build_cfw_image(
                stock_path,
                out_cfw,
                target,
                self._patches_dir,
                progress_cb=lambda f, m: self._q.put(("prog", (base_frac + (1.0 - base_frac) * f, m))),
                gauge_mode=gauge_mode,
            )
            web_name = target.get("webgui_update_file")
            res["webgui_bundle"] = ""
            if web_name:
                web_src = os.path.join(self._patches_dir, web_name)
                if os.path.isfile(web_src):
                    shutil.copy2(web_src, os.path.join(out_dir, web_name))
                    res["webgui_bundle"] = web_name
            with open(os.path.join(out_dir, "MD5SUMS"), "w", encoding="utf-8") as mf:
                mf.write(f"{res['md5']}  ChituUpgrade.bin\n")
            return res

        def done(res):
            ok, data = res
            self._set_busy(False)
            if not ok:
                self.pbar.set(0.0)
                self.lbl_prog.configure(text="Failed")
                self._log(f"Build error: {data}")
                if not isinstance(data, InterruptedError):
                    messagebox.showerror(APP_TITLE, f"CFW build failed:\n\n{data}", parent=self)
                return

            self._built = data
            self.pbar.set(1.0)
            self.lbl_prog.configure(text="Build complete & verified")
            pw_hint = self._manifest.get("default_password_hint", "")
            bundle_note = f"   |   WebGUI bundle: {data['webgui_bundle']}" if data.get("webgui_bundle") else ""
            self.lbl_out.configure(
                text=(
                    f"Verified CFW ready: {data['path']}\n"
                    f"Target: {data['label']}   Size: {data['size']:,} B   MD5: {data['md5']}{bundle_note}"
                    + (f"\nInitial dashboard password: {pw_hint}" if pw_hint else "")
                ),
                text_color=ON_TXT,
            )
            self._log(f"SUCCESS: {data['path']} ({data['size']:,} B, MD5 {data['md5']})")
            self._refresh_usb_drives()
            self._sync_action_buttons()

        self._run_bg(task, done, cancellable=from_printer)

    # ---------- Step 3: USB Copy + Verify / Save As ----------

    def _refresh_usb_drives(self) -> None:
        self._usb_drives = core.list_fat32_usb_drives()
        labels = []
        for d in self._usb_drives:
            gb = d["free_bytes"] / (1024 ** 3)
            tag = "FAT32" if d["is_fat32"] else f"{d['fs']} (NOT FAT32!)"
            labels.append(f"{d['root']}  {d['label']}  [{tag}, {gb:.1f} GB free]")
        if not labels:
            msg = "(No removable USB drives detected)" if sys.platform == "win32" else "(USB auto-detect is Windows-only)"
            self.opt_usb.configure(values=[msg])
            self.var_usb.set(msg)
        else:
            self.opt_usb.configure(values=labels)
            fat_idx = next((i for i, d in enumerate(self._usb_drives) if d["is_fat32"]), 0)
            self.var_usb.set(labels[fat_idx])
        self._sync_action_buttons()

    def _selected_usb_drive(self) -> dict | None:
        if not self._usb_drives:
            return None
        cur = self.var_usb.get()
        for d in self._usb_drives:
            if cur.startswith(d["root"]):
                return d
        return self._usb_drives[0]

    def _on_write_usb(self) -> None:
        if not self._built:
            return
        drv = self._selected_usb_drive()
        if not drv:
            return
        if not drv["is_fat32"]:
            messagebox.showerror(
                APP_TITLE,
                f"Drive {drv['root']} is formatted as {drv['fs']}.\n\n"
                "The Elegoo bootloader ONLY reads FAT32 USB sticks. "
                "Please format the USB stick as FAT32 first.",
                parent=self,
            )
            return
        dest = os.path.join(drv["root"], "ChituUpgrade.bin")
        if os.path.exists(dest):
            if not messagebox.askyesno(
                APP_TITLE,
                f"{dest} already exists on this USB stick.\n\nOverwrite it with the new CFW image?",
                parent=self,
            ):
                return

        self._log(f"Writing ChituUpgrade.bin to {dest} and verifying MD5...")
        self.pbar.set(0.0)

        def task():
            return core.copy_to_usb_and_verify(
                self._built["path"],
                drv["root"],
                self._built["md5"],
                progress_cb=lambda f, m: self._q.put(("prog", (f, m))),
            )

        def done(res):
            ok, data = res
            self._set_busy(False)
            if not ok:
                self.pbar.set(0.0)
                self.lbl_prog.configure(text="USB verification failed")
                self._log(f"USB write/verify FAILED: {data}")
                messagebox.showerror(APP_TITLE, str(data), parent=self)
                return
            self.pbar.set(1.0)
            self.lbl_prog.configure(text="USB stick verified OK")
            self._log(f"USB VERIFIED OK: {data['dest']} (MD5 {data['md5']})")
            messagebox.showinfo(
                APP_TITLE,
                f"ChituUpgrade.bin was copied to {data['dest']} and read back with a 100% MD5 match!\n\n"
                f"MD5: {data['md5']}\n\n"
                "Next steps:\n"
                "1. Safely eject the USB stick from Windows.\n"
                "2. Power off the printer, insert the USB stick, and power on.\n"
                "3. Wait for the update bar to complete.\n"
                "4. Unplug the USB stick and do a full physical power cycle (switch OFF, then ON).\n"
                "5. Open http://<printer-ip>/ in your browser and change the default password.",
                parent=self,
            )

        self._run_bg(task, done)

    def _on_save_as(self) -> None:
        if not self._built:
            return
        dest = filedialog.asksaveasfilename(
            title="Save ChituUpgrade.bin",
            initialfile="ChituUpgrade.bin",
            defaultextension=".bin",
            filetypes=[("Firmware image", "*.bin")],
            parent=self,
        )
        if not dest:
            return
        try:
            shutil.copy2(self._built["path"], dest)
            h = core.hash_file(dest)
            if h["md5"] != self._built["md5"]:
                raise IOError("Copied file MD5 mismatch!")
            self._log(f"Saved & verified: {dest} (MD5 {h['md5']})")
            messagebox.showinfo(APP_TITLE, f"Saved and MD5-verified:\n{dest}\n\nMD5: {h['md5']}", parent=self)
        except Exception as e:
            self._log(f"Save failed: {e}")
            messagebox.showerror(APP_TITLE, f"Save failed:\n{e}", parent=self)

    def _on_copy_md5(self) -> None:
        if not self._built:
            return
        self.clipboard_clear()
        self.clipboard_append(self._built["md5"])
        self._log(f"Copied MD5 to clipboard: {self._built['md5']}")

    def _on_open_dir(self) -> None:
        if not self._built:
            return
        self._open_folder(os.path.dirname(self._built["path"]))


def main() -> None:
    pdir = sys.argv[1] if len(sys.argv) > 1 else None
    app = CFWBuilderApp(patches_dir=pdir)
    app.mainloop()


if __name__ == "__main__":
    main()
