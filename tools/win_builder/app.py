#!/usr/bin/env python3
"""Saturn 4 Ultra & Mars 5 Ultra CFW Builder — Standalone Windows GUI (Dark Theme + GitHub Auto-Sync).

Supports all targets defined in the active CFW manifest (6 built-in targets for V1.4.7,
plus any new printers or stock firmware revisions fetched automatically from GitHub).

Connects to the printer over LAN (or opens a local stock ChituUpgrade.bin),
probes its hardware revision, downloads & verifies the cached stock image,
applies the customer-volume-only binary delta patch in pure Python (preferring the
latest verified patches from GitHub, with bundled V1.4.7 offline fallback),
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

APP_TITLE = "OrbitOS Builder — Saturn 4 Ultra & Mars 5 Ultra"
APP_SUBTITLE = "16K · 12K · Mars 5 Ultra (Rev A & Rev B) · Auto-Syncs Latest OrbitOS from GitHub"

# Dark-only industrial telemetry palette matching the WebGUI dark theme
BG = "#0b0e14"
CARD = "#121721"
CARD2 = "#181f2c"
CARD_BD = "#232b3b"
LINE = "#232b3b"
INPUT_BG = "#0e1217"
INPUT_BD = "#2a3240"
INK = "#eef2f6"
INK2 = "#a9b4c4"
MUTED = "#8b96a8"

GREEN = "#22c55e"
GREEN_HOV = "#4ade80"
GREEN_TXT = "#052e16"
ON_BG = "#122b1d"
ON_BD = "#2a5a3a"
ON_TXT = "#4ade80"

AMBER = "#f59e0b"
AMBER_HOV = "#fbbf24"
AMBER_TXT = "#1a1200"
AMBER_BG = "#33240f"
AMBER_BD = "#b47418"
AMBER_INK = "#fbbf24"

BLUE = "#38bdf8"
BLUE_BG = "#0f2537"
BLUE_BD = "#1d3a5f"
BLUE_TXT = "#93c5fd"

BAD = "#ef4444"
ERR_BG = "#2a1316"
ERR_BD = "#7f1d1d"
ERR_TXT = "#fca5a5"

BTN_BG = "#1a2230"
BTN_HOV = "#232e42"
BTN_BD = "#2d394e"
DOT_OFF = "#475569"


def _extract_short_version(manifest: dict) -> str:
    return core.format_cfw_version(manifest)


class CFWBuilderApp(ctk.CTk):
    def __init__(self, patches_dir: str | None = None) -> None:
        ctk.set_appearance_mode("dark")
        ctk.set_default_color_theme("green")
        super().__init__(fg_color=BG)

        self.title(APP_TITLE)
        self.minsize(840, 810)
        self.geometry("910x880")

        # Set window icon if bundled/present (Windows .ico)
        try:
            ico = core.resource_path("icon.ico")
            if os.path.isfile(ico) and sys.platform == "win32":
                self.iconbitmap(ico)
        except Exception:
            pass

        self._q: queue.Queue = queue.Queue()
        self._busy = False
        self._syncing = False
        self._cancel_flag = False
        self._custom_patches_dir = patches_dir
        self._manifest: dict | None = None
        self._patches_dir: str = ""
        self._manifest_source: str = "bundled"  # 'bundled' | 'cached' | 'github' | 'custom'
        self._bundled_version: str = ""
        self._gh_status: dict | None = None
        self._latest_ota: dict | None = None
        self._probe: dict | None = None
        self._local_stock: dict | None = None
        self._built: dict | None = None
        self._work_tmp = tempfile.mkdtemp(prefix="elegoo_cfw_builder_")
        self._usb_drives: list[dict] = []

        self._build_ui()
        self._load_manifest(patches_dir)
        self._refresh_usb_drives()
        self.after(60, self._poll_queue)
        if not patches_dir:
            self.after(250, lambda: self._on_sync_github(auto=True))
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

        # Right side controls: Sync GitHub + Supported Printers
        hdr_r = ctk.CTkFrame(hdr, fg_color="transparent")
        hdr_r.pack(side="right", anchor="ne")

        self.btn_sync_gh = self._btn(
            hdr_r, "Sync GitHub", lambda: self._on_sync_github(auto=False), kind="blue_soft", height=32
        )
        self.btn_sync_gh.pack(side="left", padx=(0, 6))

        self.btn_supported = self._btn(
            hdr_r, "Supported (6)", self._on_show_supported, kind="amber_soft", height=32
        )
        self.btn_supported.pack(side="left")

        # Status pills strip (like WebGUI .hdrmeters / .chips)
        chips = ctk.CTkFrame(wrap, fg_color="transparent")
        chips.pack(fill="x", pady=(0, 8))
        self.dot_printer = self._status_pill(chips, "Printer")
        self.dot_patches = self._status_pill(chips, "Patches")
        self.dot_github = self._status_pill(chips, "GitHub")
        self.dot_usb = self._status_pill(chips, "FAT32 USB")

        self.lbl_gh_chip = ctk.CTkLabel(
            chips,
            text="Checking GitHub...",
            text_color=MUTED,
            font=ctk.CTkFont(family="Segoe UI", size=11),
            anchor="e",
        )
        self.lbl_gh_chip.pack(side="right", padx=(8, 0))

        # Header divider line
        ctk.CTkFrame(wrap, fg_color=LINE, height=1).pack(fill="x", pady=(0, 10))

        # GitHub sync / update info banner (shown when upgraded from GitHub or newer OTA available)
        self.gh_banner = ctk.CTkFrame(
            wrap, fg_color=BLUE_BG, border_color=BLUE_BD, border_width=1, corner_radius=10
        )
        self.lbl_gh_banner = ctk.CTkLabel(
            self.gh_banner,
            text="",
            text_color=BLUE_TXT,
            font=ctk.CTkFont(family="Segoe UI", size=11, weight="bold"),
            anchor="w",
            justify="left",
            wraplength=700,
        )
        self.lbl_gh_banner.pack(side="left", fill="x", expand=True, padx=12, pady=7)
        self.btn_gh_release = self._btn(
            self.gh_banner, "Release Notes", self._on_open_latest_release, kind="blue_soft", height=26
        )
        self.btn_gh_release.pack(side="right", padx=10, pady=5)
        self._wrap = wrap

        # ---------- Card 1: Printer Connection ----------
        c1 = self._make_card(wrap, "1. Printer Connection (or Local Stock Firmware)")
        self._c1 = c1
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
            "40 Hz (Recommended)": "40hz",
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
            text="Stock 5 Hz keeps the STM32 gauge board untouched. Tip: choose 40 Hz (Recommended) — the new Full Auto Tilt Control mode is specifically tuned for 40 Hz.",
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
        local_ok = bool(
            self._local_stock
            and self._local_stock.get("matched_target")
            and not self._local_stock.get("probe_mismatch")
        )
        probe_ok = bool(self._probe and self._probe.get("matched_target"))
        can_build = bool(self._manifest and (local_ok or (not self._local_stock and probe_ok)))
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
        if self._local_stock:
            if not self._local_stock.get("probe_mismatch") and self._local_stock.get("matched_target"):
                return self._local_stock["matched_target"]
            return None
        if self._probe and self._probe.get("matched_target"):
            return self._probe["matched_target"]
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
                text="40 Hz (Recommended, v1.1.6): upgrades the 16K STM32 gauge board from ~5 Hz to ~40 Hz. "
                     "The new Full Auto Tilt Control mode is specifically tuned for 40 Hz, giving much smoother Dynamic Wait, Lift, and peel detection. "
                     "You can switch back to Stock 5 Hz anytime in WebGUI (System -> Diagnostics & Services).",
                text_color=ON_TXT,
            )
        elif gm == "recover5hz":
            self.lbl_gauge_note.configure(
                text="RECOVERY (v1.1.7): keeps stock 5 Hz STM32 code with a higher header version so the "
                     "bootloader accepts reverting a 40 Hz board back to factory 5 Hz (also switchable in WebGUI: System -> Diagnostics & Services).",
                text_color=AMBER,
            )
        else:
            self.lbl_gauge_note.configure(
                text="Stock 5 Hz keeps the STM32 gauge board untouched. We strongly recommend selecting 40 Hz (Recommended) — "
                     "the new Full Auto Tilt Control mode is specifically tuned for 40 Hz (you can also switch 5 Hz <-> 40 Hz anytime in WebGUI: System -> Diagnostics & Services).",
                text_color=AMBER,
            )

    def _apply_active_manifest(self, manifest: dict, patches_dir: str, source: str) -> None:
        self._manifest = manifest
        self._patches_dir = patches_dir
        self._manifest_source = source
        targets = manifest.get("targets", [])
        ver = _extract_short_version(manifest)
        src_lbl = {
            "github": "GitHub",
            "cached": "Cached",
            "bundled": "Bundled",
            "custom": "Local",
        }.get(source, source)
        self.badge_release.configure(
            text=f"{ver} ({src_lbl}) · {len(targets)} targets",
            fg_color=ON_BG,
            text_color=ON_TXT,
        )
        self.btn_supported.configure(text=f"Supported ({len(targets)})")
        self.dot_patches.configure(text_color=GREEN)

    def _show_gh_banner(self, text: str, kind: str = "blue", show_release_btn: bool = True) -> None:
        if kind == "green":
            bg, bd, txt = ON_BG, ON_BD, ON_TXT
        elif kind == "amber":
            bg, bd, txt = AMBER_BG, AMBER_BD, AMBER_INK
        else:
            bg, bd, txt = BLUE_BG, BLUE_BD, BLUE_TXT
        self.gh_banner.configure(fg_color=bg, border_color=bd)
        self.lbl_gh_banner.configure(text=text, text_color=txt)
        if show_release_btn:
            if not self.btn_gh_release.winfo_ismapped():
                self.btn_gh_release.pack(side="right", padx=10, pady=5)
        else:
            self.btn_gh_release.pack_forget()
        if not self.gh_banner.winfo_ismapped():
            self.gh_banner.pack(fill="x", pady=(0, 10), before=self._c1)

    def _on_open_latest_release(self) -> None:
        url = (
            (self._latest_ota or {}).get("html_url")
            or f"https://github.com/{core.GITHUB_REPO}/releases"
        )
        self._open_url(url, "GitHub Release")

    def _load_manifest(self, patches_dir: str | None) -> None:
        try:
            manifest, pdir, source = core.load_best_local_manifest(patches_dir)
            self._apply_active_manifest(manifest, pdir, source)
            ver = _extract_short_version(manifest)
            if source == "bundled":
                self._bundled_version = ver
            else:
                try:
                    bm, _ = core.load_manifest(None)
                    self._bundled_version = _extract_short_version(bm)
                except Exception:
                    self._bundled_version = ver
            names = ", ".join(t["target_id"] for t in manifest.get("targets", []))
            self._log(
                f"Loaded {source} patch manifest ({ver}, built {manifest.get('built_utc', '')}): {names}"
            )
            if patches_dir:
                self.dot_github.configure(text_color=DOT_OFF)
                self.lbl_gh_chip.configure(text="Custom local patches", text_color=MUTED)
        except Exception as e:
            self.badge_release.configure(text="No patches bundled", fg_color=ERR_BG, text_color=ERR_TXT)
            self.dot_patches.configure(text_color=BAD)
            self._log(f"ERROR loading patches: {e}")
            messagebox.showerror(APP_TITLE, f"Could not load CFW patch manifest:\n{e}", parent=self)

    def _on_sync_github(self, auto: bool = False) -> None:
        if self._syncing:
            return
        if self._custom_patches_dir:
            if not auto:
                messagebox.showinfo(
                    APP_TITLE,
                    "Builder was started with a custom local patches folder; GitHub auto-sync is disabled.",
                    parent=self,
                )
            return
        self._syncing = True
        self.btn_sync_gh.configure(state="disabled", text="Syncing...")
        self.dot_github.configure(text_color=AMBER)
        self.lbl_gh_chip.configure(text="Checking GitHub for latest CFW...", text_color=AMBER_INK)
        if not auto:
            self._log("Checking GitHub for newer CFW patches & printer definitions...")

        cur_ver_str = _extract_short_version(self._manifest) if self._manifest else ""
        cur_ver_tup = core.parse_cfw_version(cur_ver_str)

        def worker():
            try:
                status = core.fetch_github_status(timeout=8.0)
                downloaded = None
                dl_err = None
                pr = status.get("latest_patch_release")
                if pr:
                    remote_tup = core.parse_cfw_version(pr.get("version", ""))
                    if remote_tup and remote_tup > cur_ver_tup:
                        self._q.put(("log", f"Newer CFW patches found on GitHub: {pr['tag']} (current: {cur_ver_str or 'none'}) — downloading..."))
                        try:
                            downloaded = core.download_and_verify_patches(pr, timeout=30.0)
                        except Exception as e:
                            dl_err = str(e)
                self._q.put(("done", (self._on_sync_github_done, (True, (status, downloaded, dl_err, auto)))))
            except Exception as e:
                self._q.put(("done", (self._on_sync_github_done, (False, (e, auto)))))

        threading.Thread(target=worker, daemon=True).start()

    def _on_sync_github_done(self, res) -> None:
        self._syncing = False
        self.btn_sync_gh.configure(state="normal", text="Sync GitHub")
        ok, payload = res
        cur_ver = _extract_short_version(self._manifest) if self._manifest else "V1.4.7"

        if not ok:
            err, auto = payload
            self.dot_github.configure(text_color=AMBER)
            self.lbl_gh_chip.configure(
                text=f"Offline — using {cur_ver} fallback", text_color=MUTED
            )
            self._log(f"GitHub sync unavailable ({err}) — using local {cur_ver} patches.")
            if not auto:
                self._show_gh_banner(
                    f"Could not reach GitHub — using built-in {cur_ver} patches (after flashing, you can update via WebGUI OTA).",
                    kind="amber",
                    show_release_btn=False,
                )
            return

        status, downloaded, dl_err, auto = payload
        self._gh_status = status
        self._latest_ota = status.get("latest_ota")
        prev_ver = cur_ver

        if downloaded:
            new_manifest, new_dir = downloaded
            self._apply_active_manifest(new_manifest, new_dir, "github")
            new_ver = _extract_short_version(new_manifest)
            n_targets = len(new_manifest.get("targets", []))
            self.dot_github.configure(text_color=GREEN)
            self.lbl_gh_chip.configure(text=f"GitHub synced · {new_ver}", text_color=ON_TXT)
            self._log(
                f"GitHub sync upgraded builder patches: {prev_ver} -> {new_ver} ({n_targets} targets)."
            )
            self._show_gh_banner(
                f"Updated from GitHub: {prev_ver} → {new_ver} ({n_targets} targets). "
                f"ChituUpgrade.bin will be built directly with {new_ver}.",
                kind="green",
                show_release_btn=True,
            )
            # Re-match any already probed printer/local stock against the updated manifest
            if self._probe and self._probe.get("ip") and not self._busy:
                self._log("Re-checking connected printer against updated GitHub manifest...")
                self._on_probe()
            elif self._local_stock and self._local_stock.get("path") and not self._busy:
                self._recheck_local_stock()
            return

        if dl_err:
            self._log(f"GitHub patch download failed ({dl_err}) — falling back to {cur_ver}.")

        ota = self._latest_ota
        cur_tup = core.parse_cfw_version(cur_ver)
        ota_tup = core.parse_cfw_version((ota or {}).get("version", ""))
        if ota and ota_tup and ota_tup > cur_tup:
            ota_v = f"V{ota['version']}"
            self.dot_github.configure(text_color=BLUE)
            self.lbl_gh_chip.configure(
                text=f"Latest CFW: {ota_v} (WebGUI OTA)", text_color=BLUE_TXT
            )
            self._log(
                f"GitHub reports newer CFW {ota_v} (WebGUI OTA bundle). "
                f"USB image will use {cur_ver} + save latest {ota_v} .tar.gz alongside."
            )
            self._show_gh_banner(
                f"Newer CFW {ota_v} is available on GitHub (WebGUI OTA). "
                f"USB image builds with {cur_ver} — after flashing, open WebGUI to 1-click update to {ota_v}.",
                kind="blue",
                show_release_btn=True,
            )
        else:
            self.dot_github.configure(text_color=GREEN)
            self.lbl_gh_chip.configure(text=f"GitHub ✓ {cur_ver} (up to date)", text_color=ON_TXT)
            self.gh_banner.pack_forget()
            if not auto:
                self._log(f"GitHub check complete: {cur_ver} is the latest release.")

    def _recheck_local_stock(self) -> None:
        if not self._local_stock or not self._manifest:
            return
        path = self._local_stock.get("path")
        if not path or not os.path.isfile(path):
            return
        self._log(f"Re-checking local stock image against updated manifest: {os.path.basename(path)}")
        self._check_local_stock_path(path)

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

        targets = (self._manifest or {}).get("targets", [])
        ver = _extract_short_version(self._manifest) if self._manifest else "CFW"
        ctk.CTkLabel(
            wrap,
            text=f"Supported Printers ({len(targets)} Targets · {ver} / {self._manifest_source})",
            text_color=INK,
            font=ctk.CTkFont(family="Segoe UI", size=16, weight="bold"),
            anchor="w",
        ).pack(fill="x", pady=(0, 4))

        ctk.CTkLabel(
            wrap,
            text="Your printer must be running the required stock Elegoo firmware version below before building CFW. New printers & firmware revisions sync automatically from GitHub.",
            text_color=MUTED,
            font=ctk.CTkFont(family="Segoe UI", size=12),
            anchor="w",
            justify="left",
            wraplength=630,
        ).pack(fill="x", pady=(0, 10))

        box = ctk.CTkScrollableFrame(
            wrap, fg_color=CARD, border_color=CARD_BD, border_width=1, corner_radius=12
        )
        box.pack(fill="both", expand=True, pady=(0, 12))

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

                if data.get("sdcp_fw_mismatch"):
                    self.lbl_status.configure(
                        text=(
                            f"Running firmware ({data['sdcp_fw']}) differs from cached "
                            f"ChituUpgrade.bin ({data['stock_version']})"
                        ),
                        text_color=AMBER_INK,
                    )
                    self.lbl_details.configure(
                        text=(
                            f"Board: {data['board'] or 'unknown'}   Running (SDCP): {data['sdcp_fw']}   "
                            f"Cached file: {data['stock_version']} ({sz_mb})\n"
                            "Automatic patching from the cached file is blocked to prevent version mismatch. "
                            "Run official Elegoo OTA so the cache matches, or select the matching Local Stock .bin."
                        ),
                        text_color=INK,
                    )
                    self._show_fw_link_buttons(bt, bts)
                    self.btn_report.pack(side="left")
                    self.unsup_bar.pack(fill="x", padx=16, pady=(0, 12))
                    self._log(
                        f"Blocked stale cache: SDCP reports {data['sdcp_fw']} while cached "
                        f"ChituUpgrade.bin is {data['stock_version']}."
                    )
                elif bt and mm == "older":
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
                elif bt and mm == "newer":
                    fw_url = core.fw_url_for_target(bt)
                    self.lbl_status.configure(
                        text=f"Newer stock firmware detected on printer: {data['stock_version'] or '?'} (currently supported: {bt['stock_version']})",
                        text_color=AMBER_INK,
                    )
                    self.lbl_details.configure(
                        text=(
                            f"Printer: {bt['label']}   Board: {data['board']}   Cached stock image: {sz_mb}\n"
                            "Elegoo released a newer stock firmware than this manifest supports. "
                            "Click 'Sync GitHub' above to check for updated CFW definitions, or click "
                            "'Dump Stock Firmware & Report' below to submit it for porting support."
                        ),
                        text_color=INK,
                    )
                    self._show_fw_link_buttons(bt, bts)
                    self.btn_dump_fw.configure(state="normal" if data.get("has_stock_cache") else "disabled")
                    self.btn_dump_fw.pack(side="left", padx=(0, 8))
                    self.btn_report.pack(side="left")
                    self.unsup_bar.pack(fill="x", padx=16, pady=(0, 12))
                    self._log(
                        f"Newer stock firmware ({data['stock_version']}) detected on {bt['target_id']} "
                        f"(manifest supports {bt['stock_version']})."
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
        self._check_local_stock_path(path)

    def _check_local_stock_path(self, path: str) -> None:
        if not self._manifest:
            return
        # Keep self._probe intact so we can cross-check the local stock file against a connected printer.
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
                mismatch = core.check_local_stock_against_probe(data, self._probe)
                if mismatch:
                    data["probe_mismatch"] = mismatch
                    self.dot_printer.configure(text_color=BAD)
                    self.info_box.configure(fg_color=ERR_BG, border_color=ERR_BD)
                    self.lbl_status.configure(
                        text="Cross-flash blocked: local stock file does not match connected printer",
                        text_color=ERR_TXT,
                    )
                    self.lbl_details.configure(
                        text=f"{mismatch}\nPick the matching stock firmware file or disconnect/re-probe the target printer.",
                        text_color=INK,
                    )
                    self._log(f"BLOCKED local stock cross-flash: {mismatch}")
                    self._sync_action_buttons()
                    return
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
                if data.get("sdcp_fw_mismatch"):
                    self.lbl_status.configure(
                        text=(
                            f"Running firmware ({data['sdcp_fw']}) differs from cached "
                            f"ChituUpgrade.bin ({data['stock_version']})"
                        ),
                        text_color=AMBER_INK,
                    )
                    self.lbl_details.configure(
                        text=(
                            f"Board: {data['board'] or 'unknown'}   Running (SDCP): {data['sdcp_fw']}   "
                            f"Cached file: {data['stock_version']} ({sz_mb})\n"
                            "Automatic patching from the cached file is blocked to prevent version mismatch. "
                            "Run official Elegoo OTA so the cache matches, or select the matching Local Stock .bin."
                        ),
                        text_color=INK,
                    )
                    self._show_fw_link_buttons(bt, bts)
                    self.btn_report.pack(side="left")
                    self.unsup_bar.pack(fill="x", padx=16, pady=(0, 12))
                    self._log(
                        f"Blocked stale cache: SDCP reports {data['sdcp_fw']} while cached "
                        f"ChituUpgrade.bin is {data['stock_version']}."
                    )
                elif bt and mm == "older":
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
        from_local = bool(
            self._local_stock
            and self._local_stock.get("matched_target")
            and not self._local_stock.get("probe_mismatch")
        )
        from_printer = bool(not from_local and self._probe and self._probe.get("matched_target"))
        if not (from_printer or from_local):
            return

        if from_local:
            mismatch = core.check_local_stock_against_probe(self._local_stock, self._probe)
            if mismatch:
                messagebox.showerror(APP_TITLE, f"Cross-flash blocked:\n\n{mismatch}", parent=self)
                return
            target = self._local_stock["matched_target"]
            probe_identified = bool(
                self._probe
                and (
                    self._probe.get("cfw_target")
                    or self._probe.get("matched_target")
                    or (self._probe.get("board") or "").strip()
                    or (self._probe.get("sdcp_name") or "").strip()
                )
            )
            if not probe_identified:
                ok_off = messagebox.askyesno(
                    APP_TITLE,
                    f"OFFLINE LOCAL STOCK BUILD — VERIFY PRINTER MODEL\n\n"
                    f"Target:   {target['label']} ({target['target_id']})\n"
                    f"Board:    {target['board']}\n"
                    f"Stock FW: {target['stock_version']}\n\n"
                    "No printer was checked over LAN. Make sure this EXACT model and Rev A/B "
                    "revision matches your physical printer.\n"
                    "• Saturn 4 Ultra 12K and Mars 5 Ultra share mainboards (3ds006/3ds006s) — "
                    "flashing the wrong model will break LCD/Z travel and lock future OTA updates to the wrong target.\n\n"
                    "Confirm this matches your printer and continue?",
                    icon="warning",
                    parent=self,
                )
                if not ok_off:
                    self._log(f"Build cancelled by user (offline local stock confirmation for {target['target_id']}).")
                    return
        else:
            target = self._probe["matched_target"]
        tid = target["target_id"]
        gauge_mode = self._gauge_mode()

        if gauge_mode == "40hz":
            ok_g40 = messagebox.askyesno(
                APP_TITLE,
                f"40 Hz STRAIN GAUGE BOARD — RECOMMENDED ({target['label']})\n\n"
                "This build includes the patched STM32 strain-gauge firmware (v1.1.6) that upgrades "
                "your Saturn 4 Ultra 16K gauge board from ~5 Hz to ~40 Hz automatically at boot. "
                "The new Full Auto Tilt Control mode is specifically tuned for 40 Hz, improving "
                "Dynamic Wait, Dynamic Lift, Smart Peel, and force filtering.\n\n"
                "• You can switch back to 5 Hz (or toggle 5 Hz <-> 40 Hz) anytime directly in WebGUI "
                "(System -> Diagnostics & Services), or via the 'Recover 5 Hz' (v1.1.7) option here.\n"
                "• Note: flashing Elegoo's stock firmware alone will not downgrade the STM32 board back to 5 Hz.\n\n"
                "Continue building with 40 Hz gauge board firmware?",
                icon="info",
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
            res["webgui_bundle_ver"] = _extract_short_version(self._manifest)
            # Prefer newer GitHub OTA bundle if available for this target
            ota = self._latest_ota
            cur_tup = core.parse_cfw_version(res["webgui_bundle_ver"])
            ota_tup = core.parse_cfw_version((ota or {}).get("version", ""))
            ota_asset = ((ota or {}).get("assets") or {}).get(tid)
            if ota and ota_asset and ota_tup > cur_tup:
                try:
                    self._q.put(("log", f"Downloading latest GitHub WebGUI OTA bundle ({ota['tag']}: {ota_asset['file']})..."))
                    dl_ota = core.download_ota_bundle(ota_asset, out_dir)
                    res["webgui_bundle"] = os.path.basename(dl_ota)
                    res["webgui_bundle_ver"] = f"V{ota['version']}"
                    self._q.put(("log", f"Saved latest OTA bundle: {dl_ota}"))
                except Exception as e:
                    self._q.put(("log", f"Could not download latest OTA bundle ({e}); falling back to local bundle."))
            if not res["webgui_bundle"] and web_name:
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
            cfw_v = _extract_short_version(self._manifest)
            bundle_note = ""
            if data.get("webgui_bundle"):
                bv = data.get("webgui_bundle_ver") or cfw_v
                bundle_note = f"   |   WebGUI OTA ({bv}): {data['webgui_bundle']}"
            self.lbl_out.configure(
                text=(
                    f"Verified CFW {cfw_v} ready: {data['path']}\n"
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
                "5. Open http://<printer-ip>/ in your browser to set your own printer password (root is locked by default).",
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
