#!/usr/bin/env python3
"""Minimal-token live build & atomic telnet deploy helper for S4U/M5U CFW.

Auto-detects changed files from git, rebuilds only affected artifacts, verifies
/customer/mod/TARGET on the printer, skips files already matching remote MD5,
backs up replaced files, uploads to .new, checks MD5 before atomic mv + sync,
and restarts sgwebd/sgcam when needed.

Password is NEVER stored in this script or repo:
  - env TPW=...
  - optional user-owned file ~/.config/s4u-cfw/deploy.env (chmod 600, TPW=...)
  - interactive prompt (if TTY)

Examples:
  python3 tools/deploy_live.py                 # auto-detect git changes & deploy
  python3 tools/deploy_live.py www sgwebd.tcl  # deploy explicit targets
  python3 tools/deploy_live.py --build-only    # rebuild changed artifacts locally
  python3 tools/deploy_live.py --dry-run       # show plan without building/sending
  python3 tools/deploy_live.py --bg            # run background file watcher
  python3 tools/deploy_live.py --status        # check background watcher + log tail
  python3 tools/deploy_live.py --stop          # stop background watcher
"""
import argparse
import base64
import datetime as dt
import getpass
import gzip
import hashlib
import os
import re
import shlex
import signal
import socket
import subprocess
import sys
import time

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.dirname(SCRIPT_DIR)
sys.path.insert(0, SCRIPT_DIR)
from tsh import read_until, strip_iac  # noqa: E402

DEFAULT_HOST = "192.168.1.42"
DEFAULT_TARGET = "s4u12k_revB"
DEFAULT_WORK = "work/s4u12k_v154B"
DEFAULT_AA = "1"
DEFAULT_ENV_FILE = os.path.expanduser("~/.config/s4u-cfw/deploy.env")
PID_FILE = "/tmp/deploy_live.pid"
LOG_FILE = "/tmp/deploy_live.log"

WWW_SRC = "mods/src/www"
SGTAP_SRC = "mods/src/sgtap"
SSH_SRC = "mods/src/ssh"
BOOTMARK_SRC = "mods/src/bootmark"
BOOTMARK_IMG = "mods/src/bootmark/orbitos.png"
CUST_ROOT = "mods/customer"
WWW_OUT = "mods/customer/mod/www/index.html"
WWW_GZ_DIR = "build/www"
WWW_GZ_OUT = "build/www/app.gz.bin"
WWW_STUB_OUT = "build/www/index.html"
SGTAP_OUT = "build/sgtap/libsgtap.stripped.so"
SGCAM_OUT = "build/sgcam/sgcam.stripped"
SGBOOTMARK_OUT = "build/sgbootmark/sgbootmark.stripped"
SSH_OUT = "build/ssh/sgsshd"
SSH_LIC = "build/ssh/DROPBEAR_LICENSE"
SSH_SCRIPT = "mods/src/ssh/sgssh.sh"

EXEC_NAMES = {"libsgtap.so", "sgcam", "sgsshd", "sgbootmark"}
SAFE_PRINT_REMOTES = {
    "/customer/mod/www/index.html",
    "/customer/mod/www/app.gz.bin",
}
BLOCKED_RE = re.compile(r"(^|/)(shadow(_.*)?|\..*)$")


def log_line(msg: str) -> None:
    if sys.stdout.isatty():
        print(msg, flush=True)
    else:
        print(msg, flush=True)


def ts_prefix() -> str:
    return dt.datetime.now().strftime("%H:%M:%S")


def md5_file(path: str) -> str:
    h = hashlib.md5()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def parse_env_file(path: str) -> dict[str, str]:
    data: dict[str, str] = {}
    if not path or not os.path.isfile(path):
        return data
    try:
        mode = os.stat(path).st_mode & 0o777
        if mode & 0o077:
            log_line(f"WARN  {path} permissions are {oct(mode)}; recommend chmod 600")
    except OSError:
        pass
    allowed = {"TPW", "DEPLOY_HOST", "DEPLOY_TARGET", "DEPLOY_WORK", "DEPLOY_AA"}
    with open(path, "r", encoding="utf-8", errors="replace") as fh:
        for raw in fh:
            line = raw.strip()
            if not line or line.startswith("#"):
                continue
            if line.startswith("export "):
                line = line[7:].strip()
            if "=" not in line:
                continue
            k, v = line.split("=", 1)
            k = k.strip()
            v = v.strip()
            if k not in allowed:
                continue
            if len(v) >= 2 and v[0] == v[-1] and v[0] in ("'", '"'):
                v = v[1:-1]
            data[k] = v
    return data


def resolve_password(env_cfg: dict[str, str], env_file: str, allow_prompt: bool) -> str:
    pw = os.environ.get("TPW") or env_cfg.get("TPW", "")
    if pw:
        return pw
    if allow_prompt and sys.stdin.isatty():
        pw = getpass.getpass("Printer root password (not stored): ")
        if pw:
            return pw
    raise RuntimeError(
        "Missing telnet password. Pass TPW=... or put TPW=... in "
        f"{env_file} (chmod 600). Password is never saved in the repo."
    )


def customer_to_remote(rel_path: str) -> tuple[str, str] | None:
    rel = rel_path.replace("\\", "/").lstrip("./")
    if not rel.startswith(CUST_ROOT + "/") or ".." in rel.split("/"):
        return None
    if BLOCKED_RE.search(rel):
        return None
    sub = rel[len(CUST_ROOT) + 1 :]
    remote = "/customer/" + sub
    base = os.path.basename(remote)
    mode = "755" if (base in EXEC_NAMES or base.endswith(".sh")) else "644"
    return remote, mode


def is_c_test_file(rel: str) -> bool:
    base = os.path.basename(rel)
    return base.endswith("test.c") or base.startswith("test_")


def resolve_explicit_target(token: str) -> tuple[set[str], set[str]]:
    """Return (components, customer_rel_paths) for one CLI token."""
    tok = token.strip().replace("\\", "/")
    comps: set[str] = set()
    files: set[str] = set()
    low = tok.lower()
    if low == "all":
        comps.update({"www", "sgtap", "sgcam", "ssh", "bootmark"})
        for root, _, names in os.walk(os.path.join(REPO_ROOT, CUST_ROOT)):
            for n in names:
                full = os.path.join(root, n)
                rel = os.path.relpath(full, REPO_ROOT).replace("\\", "/")
                if rel != WWW_OUT and customer_to_remote(rel):
                    files.add(rel)
        return comps, files
    if low in ("www", "gui", "web", "index"):
        return {"www"}, set()
    if low in ("sgtap", "so", "lib", "libsgtap", "libsgtap.so"):
        return {"sgtap"}, set()
    if low in ("sgcam", "cam"):
        return {"sgcam"}, set()
    if low in ("bootmark", "sgbootmark", "orbitos", "logo"):
        return {"bootmark"}, set()
    if low in ("ssh", "sgsshd", "sgssh", "sgssh.sh"):
        return {"ssh"}, set()
    if low in ("tcl", "sgwebd", "sgwebd.tcl"):
        return set(), {"mods/customer/mod/sgwebd.tcl"}
    if low in ("hook", "hook.sh"):
        return set(), {"mods/customer/mod/hook.sh"}
    if low in ("version",):
        return set(), {"mods/customer/mod/VERSION"}
    if low in ("app0", "app0.sh"):
        return set(), {"mods/customer/app0.sh"}

    cand = tok
    if not os.path.exists(os.path.join(REPO_ROOT, cand)):
        for prefix in ("mods/customer/mod/", "mods/customer/", "mods/customer/mod/www/"):
            p = prefix + tok
            if os.path.exists(os.path.join(REPO_ROOT, p)):
                cand = p
                break
    cand = os.path.normpath(cand).replace("\\", "/")
    if cand.startswith(WWW_SRC + "/") or cand == WWW_SRC:
        return {"www"}, set()
    if cand == SGTAP_SRC + "/sgcam.c":
        return {"sgcam"}, set()
    if cand == SGTAP_SRC + "/sgbootmark.c" or cand.startswith(BOOTMARK_SRC + "/") or cand == BOOTMARK_SRC:
        return {"bootmark"}, set()
    if cand.startswith(SGTAP_SRC + "/") or cand == SGTAP_SRC:
        return {"sgtap"}, set()
    if cand.startswith(SSH_SRC + "/") or cand == SSH_SRC:
        return {"ssh"}, set()
    if cand == WWW_OUT:
        return set(), {WWW_OUT}
    if customer_to_remote(cand) and os.path.isfile(os.path.join(REPO_ROOT, cand)):
        return set(), {cand}
    raise ValueError(f"Unknown or blocked deploy target: {token}")


def _classify_paths(paths: list[str]) -> tuple[set[str], set[str]]:
    comps: set[str] = set()
    files: set[str] = set()
    for raw in paths:
        path = raw.strip()
        if path.startswith('"') and path.endswith('"'):
            path = path[1:-1]
        path = path.replace("\\", "/")
        if path.startswith(WWW_SRC + "/"):
            comps.add("www")
        elif path == WWW_OUT:
            files.add(WWW_OUT)
        elif path == SGTAP_SRC + "/sgcam.c":
            comps.add("sgcam")
        elif path == SGTAP_SRC + "/sgbootmark.c" or path.startswith(BOOTMARK_SRC + "/"):
            comps.add("bootmark")
        elif path.startswith(SGTAP_SRC + "/") and (path.endswith(".c") or path.endswith(".h")):
            if not is_c_test_file(path):
                comps.add("sgtap")
        elif path.startswith(SSH_SRC + "/"):
            comps.add("ssh")
        elif path.startswith(CUST_ROOT + "/") and customer_to_remote(path):
            full = os.path.join(REPO_ROOT, path)
            if os.path.isfile(full):
                files.add(path)
    if "www" in comps:
        files.discard(WWW_OUT)
    return comps, files


def _git_name_status(args: list[str]) -> list[str]:
    res = subprocess.run(args, cwd=REPO_ROOT, capture_output=True, text=True)
    if res.returncode != 0:
        return []
    out: list[str] = []
    for line in res.stdout.splitlines():
        parts = line.split("\t")
        if len(parts) < 2:
            continue
        st = parts[0]
        if st.startswith("D"):
            continue
        out.append(parts[-1])
    return out


def detect_git_changes() -> tuple[set[str], set[str]]:
    res = subprocess.run(
        ["git", "status", "--porcelain", "-uall"],
        cwd=REPO_ROOT,
        capture_output=True,
        text=True,
        check=True,
    )
    wt_paths: list[str] = []
    for line in res.stdout.splitlines():
        if len(line) < 4:
            continue
        status = line[:2]
        if "D" in status and "R" not in status:
            continue
        path = line[3:].strip()
        if " -> " in path:
            path = path.split(" -> ", 1)[1].strip()
        wt_paths.append(path)
    comps, files = _classify_paths(wt_paths)
    if comps or files:
        return comps, files

    # Working tree clean: fall back to unpushed commits (@{u}..HEAD), else latest commit (HEAD)
    unpushed = _git_name_status(["git", "diff", "--name-status", "@{u}..HEAD"])
    comps, files = _classify_paths(unpushed)
    if comps or files:
        log_line("AUTO  working tree clean; using unpushed commits (@{u}..HEAD)")
        return comps, files

    head_paths = _git_name_status(["git", "diff-tree", "--no-commit-id", "--name-status", "-r", "HEAD"])
    comps, files = _classify_paths(head_paths)
    if comps or files:
        log_line("AUTO  working tree clean; using latest commit (HEAD)")
    return comps, files


def run_build(label: str, cmd: list[str], env: dict[str, str], artifact: str, verbose: bool) -> str:
    t0 = time.monotonic()
    res = subprocess.run(
        cmd,
        cwd=REPO_ROOT,
        env=env,
        capture_output=True,
        text=True,
    )
    elapsed = time.monotonic() - t0
    combined = (res.stdout or "") + (res.stderr or "")
    has_warn = bool(re.search(r"(^|\n).*\bwarning:", combined))
    if res.returncode != 0:
        log_line(f"FAIL  build {label} ({elapsed:.1f}s)")
        sys.stderr.write(combined)
        raise RuntimeError(f"Build failed for {label}")
    if verbose or has_warn:
        if has_warn and not verbose:
            warn_lines = [ln for ln in combined.splitlines() if "warning:" in ln or "error:" in ln]
            if warn_lines:
                log_line(f"WARN  {label}: {len(warn_lines)} warning(s)")
                for ln in warn_lines[:20]:
                    log_line("      " + ln)
        elif combined.strip():
            sys.stdout.write(combined)
    full = os.path.join(REPO_ROOT, artifact)
    if not os.path.isfile(full):
        raise RuntimeError(f"Expected artifact missing: {artifact}")
    size = os.path.getsize(full)
    digest = md5_file(full)
    log_line(f"BUILD {label} ok ({size}B, {elapsed:.1f}s, md5={digest})")
    return digest


def build_and_collect(
    comps: set[str],
    files: set[str],
    work: str,
    aa: str,
    verbose: bool,
    dry_run: bool,
) -> list[dict[str, str]]:
    items: list[dict[str, str]] = []
    env = os.environ.copy()
    env["WORK"] = work
    env["AA"] = aa

    def _collect_www(rebuild_src: bool) -> None:
        if dry_run:
            if rebuild_src:
                log_line(f"PLAN  build www -> {WWW_OUT} -> {WWW_GZ_OUT} + {WWW_STUB_OUT}")
            else:
                log_line(f"PLAN  package www -> {WWW_GZ_OUT} + {WWW_STUB_OUT}")
            items.append({"name": "index.html", "local": os.path.join(REPO_ROOT, WWW_STUB_OUT), "remote": "/customer/mod/www/index.html", "mode": "644"})
            items.append({"name": "app.gz.bin", "local": os.path.join(REPO_ROOT, WWW_GZ_OUT), "remote": "/customer/mod/www/app.gz.bin", "mode": "644"})
            return
        if rebuild_src:
            run_build("www", [sys.executable, "tools/build_www.py"], env, WWW_OUT, verbose)
        gz_md5 = run_build("www-gz", [sys.executable, "tools/minify_www.py", "--gz-stub", WWW_OUT, WWW_GZ_DIR], env, WWW_GZ_OUT, verbose)
        stub_md5 = md5_file(os.path.join(REPO_ROOT, WWW_STUB_OUT))
        # Stage tiny redirect stub FIRST so replacing any legacy 900 KB index.html frees /customer flash before uploading app.gz.bin
        items.append({"name": "index.html", "local": os.path.join(REPO_ROOT, WWW_STUB_OUT), "remote": "/customer/mod/www/index.html", "mode": "644", "md5": stub_md5})
        items.append({"name": "app.gz.bin", "local": os.path.join(REPO_ROOT, WWW_GZ_OUT), "remote": "/customer/mod/www/app.gz.bin", "mode": "644", "md5": gz_md5})

    if "www" in comps:
        _collect_www(rebuild_src=True)

    if "sgtap" in comps:
        if not os.path.isdir(os.path.join(REPO_ROOT, work, "fs", "rootfs", "lib")):
            raise RuntimeError(f"Missing WORK rootfs lib: {work}/fs/rootfs/lib")
        if dry_run:
            log_line(f"PLAN  build sgtap (WORK={work} AA={aa}) -> {SGTAP_OUT}")
            items.append({"name": "libsgtap.so", "local": os.path.join(REPO_ROOT, SGTAP_OUT), "remote": "/customer/mod/libsgtap.so", "mode": "755"})
        else:
            digest = run_build("sgtap", ["bash", "tools/build_sgtap.sh"], env, SGTAP_OUT, verbose)
            items.append({"name": "libsgtap.so", "local": os.path.join(REPO_ROOT, SGTAP_OUT), "remote": "/customer/mod/libsgtap.so", "mode": "755", "md5": digest})

    if "sgcam" in comps:
        if not os.path.isdir(os.path.join(REPO_ROOT, work, "fs", "rootfs", "lib")):
            raise RuntimeError(f"Missing WORK rootfs lib: {work}/fs/rootfs/lib")
        if dry_run:
            log_line(f"PLAN  build sgcam (WORK={work}) -> {SGCAM_OUT}")
            items.append({"name": "sgcam", "local": os.path.join(REPO_ROOT, SGCAM_OUT), "remote": "/customer/mod/sgcam", "mode": "755"})
        else:
            digest = run_build("sgcam", ["bash", "tools/build_sgcam.sh"], env, SGCAM_OUT, verbose)
            items.append({"name": "sgcam", "local": os.path.join(REPO_ROOT, SGCAM_OUT), "remote": "/customer/mod/sgcam", "mode": "755", "md5": digest})

    if "bootmark" in comps:
        if not os.path.isdir(os.path.join(REPO_ROOT, work, "fs", "rootfs", "lib")):
            raise RuntimeError(f"Missing WORK rootfs lib: {work}/fs/rootfs/lib")
        if dry_run:
            log_line(f"PLAN  build sgbootmark (WORK={work}) -> {SGBOOTMARK_OUT} + {BOOTMARK_IMG}")
            items.append({"name": "sgbootmark", "local": os.path.join(REPO_ROOT, SGBOOTMARK_OUT), "remote": "/customer/mod/sgbootmark", "mode": "755"})
            items.append({"name": "orbitos.png", "local": os.path.join(REPO_ROOT, BOOTMARK_IMG), "remote": "/customer/mod/orbitos.png", "mode": "644"})
        else:
            digest = run_build("sgbootmark", ["bash", "tools/build_sgbootmark.sh"], env, SGBOOTMARK_OUT, verbose)
            items.append({"name": "sgbootmark", "local": os.path.join(REPO_ROOT, SGBOOTMARK_OUT), "remote": "/customer/mod/sgbootmark", "mode": "755", "md5": digest})
            items.append({"name": "orbitos.png", "local": os.path.join(REPO_ROOT, BOOTMARK_IMG), "remote": "/customer/mod/orbitos.png", "mode": "644", "md5": md5_file(os.path.join(REPO_ROOT, BOOTMARK_IMG))})

    if "ssh" in comps:
        if dry_run:
            log_line(f"PLAN  build ssh -> {SSH_OUT} + {SSH_SCRIPT} + {SSH_LIC}")
            items.append({"name": "sgsshd", "local": os.path.join(REPO_ROOT, SSH_OUT), "remote": "/customer/mod/sgsshd", "mode": "755"})
            items.append({"name": "sgssh.sh", "local": os.path.join(REPO_ROOT, SSH_SCRIPT), "remote": "/customer/mod/sgssh.sh", "mode": "755"})
            items.append({"name": "DROPBEAR_LICENSE", "local": os.path.join(REPO_ROOT, SSH_LIC), "remote": "/customer/mod/DROPBEAR_LICENSE", "mode": "644"})
        else:
            digest = run_build("ssh", ["bash", "tools/build_ssh.sh"], env, SSH_OUT, verbose)
            items.append({"name": "sgsshd", "local": os.path.join(REPO_ROOT, SSH_OUT), "remote": "/customer/mod/sgsshd", "mode": "755", "md5": digest})
            items.append({"name": "sgssh.sh", "local": os.path.join(REPO_ROOT, SSH_SCRIPT), "remote": "/customer/mod/sgssh.sh", "mode": "755", "md5": md5_file(os.path.join(REPO_ROOT, SSH_SCRIPT))})
            items.append({"name": "DROPBEAR_LICENSE", "local": os.path.join(REPO_ROOT, SSH_LIC), "remote": "/customer/mod/DROPBEAR_LICENSE", "mode": "644", "md5": md5_file(os.path.join(REPO_ROOT, SSH_LIC))})

    for rel in sorted(files):
        if rel == WWW_OUT:
            _collect_www(rebuild_src=False)
            continue
        mapped = customer_to_remote(rel)
        if not mapped:
            continue
        remote, mode = mapped
        full = os.path.join(REPO_ROOT, rel)
        name = os.path.basename(remote)
        if dry_run:
            log_line(f"PLAN  file {rel} -> {remote} (mode {mode})")
            items.append({"name": name, "local": full, "remote": remote, "mode": mode})
        else:
            digest = md5_file(full)
            items.append({"name": name, "local": full, "remote": remote, "mode": mode, "md5": digest})

    # deduplicate by remote path, preserving last entry
    dedup: dict[str, dict[str, str]] = {}
    for it in items:
        dedup[it["remote"]] = it
    return list(dedup.values())


class TelnetSession:
    def __init__(self, host: str, password: str, timeout: float = 60.0):
        self.host = host
        self.timeout = timeout
        self.seq = 0
        self.sock = socket.create_connection((host, 23), timeout=10)
        read_until(self.sock, [b"login:"], 10)
        self.sock.sendall(b"root\r\n")
        read_until(self.sock, [b"Password:"], 10)
        self.sock.sendall(password.encode() + b"\r\n")
        r = read_until(self.sock, [b"# ", b"$ ", b": ", b"incorrect"], 10)
        if b"incorrect" in r:
            self.close()
            raise RuntimeError(f"Telnet login failed on {host}")
        self.run("stty -echo 2>/dev/null || true", timeout=10)

    def run(self, cmd: str, timeout: float | None = None) -> str:
        self.seq += 1
        mark = f"__D{os.getpid()}_{self.seq}__"
        split = f"__D{os.getpid()}_''{self.seq}__"
        self.sock.sendall(f"{cmd}; echo {split}\r\n".encode())
        raw = read_until(
            self.sock,
            [mark.encode() + b"\r\n", mark.encode() + b"\n"],
            timeout or self.timeout,
        )
        text = raw.decode("utf-8", "replace").replace("\r\n", "\n")
        if mark in text:
            text = text.split(mark, 1)[0]
        return text

    def upload_file(self, local_path: str, remote_path: str) -> None:
        with open(local_path, "rb") as fh:
            payload = fh.read()
        already_gz = local_path.endswith((".gz", ".gz.bin"))
        b64 = base64.b64encode(payload if already_gz else gzip.compress(payload, compresslevel=9)).decode("ascii")
        qdst = shlex.quote(remote_path)
        tmp_b64 = f"/tmp/.dlup_{os.getpid()}_{self.seq}.b64"
        qb64 = shlex.quote(tmp_b64)
        self.run(f"rm -f {qb64} {qdst} {shlex.quote(remote_path + '.b64')}", timeout=15)
        lines = [b64[i : i + 512] for i in range(0, len(b64), 512)]
        # Pace every 6 lines (~3.2 KB < 4096 B Linux N_TTY PTY buffer) to prevent silent drops under load
        batch = 6
        for i, chunk in enumerate(lines):
            self.sock.sendall(f"echo {chunk} >> {qb64}\r\n".encode())
            if i % batch == batch - 1 or i == len(lines) - 1:
                self.sock.sendall(f"echo __S{i}''__\r\n".encode())
                ack = read_until(self.sock, [f"__S{i}__".encode()], 30)
                if f"__S{i}__".encode() not in ack:
                    self.run(f"rm -f {qb64} {qdst}", timeout=10)
                    raise RuntimeError(f"Upload stalled on {remote_path} (chunk {i}/{len(lines)})")
        decode_cmd = f"base64 -d {qb64} > {qdst}" if already_gz else f"base64 -d {qb64} | gunzip > {qdst}"
        self.sock.sendall(
            f"({decode_cmd}) && echo __U''P_OK__ || (rm -f {qdst}; echo __U''P_ERR__); rm -f {qb64}\r\n".encode()
        )
        ack = read_until(self.sock, [b"__UP_OK__", b"__UP_ERR__"], 45)
        if b"__UP_OK__" not in ack:
            detail = ack.decode("utf-8", "replace").replace("__UP_ERR__", "").strip()
            detail = " | ".join(ln.strip() for ln in detail.splitlines() if ln.strip())[-200:]
            raise RuntimeError(
                f"Upload decode failed on {remote_path}" + (f" ({detail})" if detail else "")
            )

    def close(self) -> None:
        try:
            self.sock.sendall(b"exit\r\n")
        except OSError:
            pass
        try:
            self.sock.close()
        except OSError:
            pass


def deploy_items(
    host: str,
    password: str,
    expected_target: str,
    items: list[dict[str, str]],
    force: bool,
    restart: bool,
    allow_printing: bool = False,
) -> None:
    if not items:
        return
    t0 = time.monotonic()
    sess = TelnetSession(host, password)
    try:
        # 1) Verify printer target & idle state
        out = sess.run(
            "printf '%s%s\\n' '@@T' \"ARGET_START\"; cat /customer/mod/TARGET 2>/dev/null; "
            "printf '%s%s\\n' '@@T' \"ARGET_END\"; "
            "printf '%s%s\\n' '@@L' \"IVE_START\"; cat /tmp/sgweb/live.json 2>/dev/null; "
            "printf '\\n%s%s\\n' '@@L' \"IVE_END\""
        )
        actual_target = ""
        in_target = False
        in_live = False
        target_lines: list[str] = []
        live_lines: list[str] = []
        for ln in out.splitlines():
            s = ln.strip()
            if s == "@@TARGET_START":
                in_target = True
                continue
            if s == "@@TARGET_END":
                in_target = False
                continue
            if s == "@@LIVE_START":
                in_live = True
                continue
            if s == "@@LIVE_END":
                in_live = False
                continue
            if in_target and s:
                target_lines.append(s)
            elif in_live and s:
                live_lines.append(s)
        for s in target_lines:
            if s.startswith("TARGET_ID="):
                actual_target = s.split("=", 1)[1].strip().strip("'\"")
                break
        if not actual_target and target_lines:
            actual_target = target_lines[0].strip().strip("'\"")
        if actual_target != expected_target:
            raise RuntimeError(
                f"TARGET mismatch on {host}: got '{actual_target or 'unknown'}', expected '{expected_target}'"
            )

        md5_cmds = []
        for idx, it in enumerate(items):
            qrem = shlex.quote(it["remote"])
            md5_cmds.append(
                f"if [ -f {qrem} ]; then printf '%s%d=%s\\n' '@@M' {idx} \"$(md5sum {qrem} | cut -d' ' -f1)\"; "
                f"else printf '%s%d=MISSING\\n' '@@M' {idx}; fi"
            )
        out = sess.run("; ".join(md5_cmds))
        remote_md5: dict[int, str] = {}
        for ln in out.splitlines():
            m = re.match(r"^@@M(\d+)=([0-9a-f]{32}|MISSING)$", ln.strip())
            if m:
                remote_md5[int(m.group(1))] = m.group(2)

        todo: list[dict[str, str]] = []
        skipped = 0
        for idx, it in enumerate(items):
            if not force and remote_md5.get(idx) == it["md5"]:
                log_line(f"SKIP  {it['name']} (unchanged on printer)")
                skipped += 1
            else:
                todo.append(it)

        if not todo:
            log_line(f"DONE  0 deployed, {skipped} skipped ({time.monotonic() - t0:.1f}s)")
            return

        todo_remotes = {it["remote"] for it in todo}
        unsafe_during_print = sorted(r for r in todo_remotes if r not in SAFE_PRINT_REMOTES)
        if not allow_printing:
            if not live_lines:
                log_line(f"WARN  /tmp/sgweb/live.json missing/empty on {host} — cannot verify print state")
            else:
                import json as _json
                try:
                    live = _json.loads("\n".join(live_lines))
                except _json.JSONDecodeError as e:
                    log_line(f"WARN  /tmp/sgweb/live.json parse failed ({e}); continuing deploy")
                    live = {}
                heat = live.get("heat") or {}
                job = live.get("job") or {}
                if heat.get("printing") or job.get("active"):
                    if unsafe_during_print:
                        log_line(
                            f"WARN  printer {host} is currently printing — deploying "
                            f"{', '.join(unsafe_during_print)} anyway"
                        )
                    else:
                        log_line(f"INFO  printer {host} is printing — allowing safe WebGUI-only deploy")

        # 2) Idempotent backup before upload
        bdir = f"/media/mmcblk0p2/sglog/live_backup_{dt.datetime.now().strftime('%Y%m%d')}"
        qbdir = shlex.quote(bdir)
        bk_cmds = [f"mkdir -p {qbdir}"]
        for it in todo:
            qrem = shlex.quote(it["remote"])
            qdst = shlex.quote(f"{bdir}/{it['name']}")
            bk_cmds.append(f"[ ! -f {qrem} ] || [ -e {qdst} ] || cp -p {qrem} {qdst}")
        sess.run("; ".join(bk_cmds))

        # 2.5) If deploying app.gz.bin, confirm printer's sgwebd.tcl supports it (or is being deployed now)
        if "/customer/mod/www/app.gz.bin" in todo_remotes and "/customer/mod/sgwebd.tcl" not in todo_remotes:
            chk = sess.run("grep -q 'app\\.gz\\.bin' /customer/mod/sgwebd.tcl 2>/dev/null && printf '%s%s\\n' '@@GZ' '_OK' || printf '%s%s\\n' '@@GZ' '_OLD'")
            if "@@GZ_OK" not in chk:
                raise RuntimeError(
                    "Printer's /customer/mod/sgwebd.tcl does not support app.gz.bin yet; run: "
                    "python3 tools/deploy_live.py sgwebd.tcl www"
                )

        # 3) Clean stale .new staging files, then upload, verify MD5, and swap one file at a time
        #    so peak /customer flash overhead is max(file_size) instead of sum(all_files).
        sess.run("rm -f /customer/mod/*.new /customer/mod/www/*.new")
        for it in todo:
            qnew = shlex.quote(it["remote"] + ".new")
            qrem = shlex.quote(it["remote"])
            sess.upload_file(it["local"], it["remote"] + ".new")
            swap_script = (
                f'if test "$(md5sum {qnew} | cut -d\' \' -f1)" = {shlex.quote(it["md5"])}; then '
                f"chmod {it['mode']} {qnew} && mv {qnew} {qrem} && printf '%s%s\\n' '@@SW' 'AP_OK'; "
                f"else rm -f {qnew}; printf '%s%s\\n' '@@SW' 'AP_FAIL'; fi"
            )
            out = sess.run(swap_script, timeout=30)
            if "@@SWAP_OK" not in out:
                raise RuntimeError(f"Remote MD5 verification or swap failed on {host} ({it['name']}); live file untouched")
            size = os.path.getsize(it["local"])
            log_line(f"SEND  {it['name']} -> {it['remote']} ({size}B, md5={it['md5']})")
        if "/customer/mod/www/app.gz.bin" in todo_remotes:
            sess.run(
                "mkdir -p /tmp/sgweb && gzip -dc /customer/mod/www/app.gz.bin > /tmp/sgweb/index.html.tmp "
                "&& chmod 644 /tmp/sgweb/index.html.tmp && mv -f /tmp/sgweb/index.html.tmp /tmp/sgweb/index.html",
                timeout=30,
            )
        sess.run("sync", timeout=30)

        # 5) Activate / restart hints
        names = {it["remote"] for it in todo}
        notes: list[str] = []
        if "/customer/mod/sgbootmark" in names or "/customer/mod/orbitos.png" in names:
            bm_out = sess.run(
                f"if [ -x /customer/mod/sgbootmark ] && [ -f /customer/mod/orbitos.png ]; then "
                f"/customer/mod/sgbootmark /customer {shlex.quote(actual_target)} /customer/mod/orbitos.png 2>&1; fi",
                timeout=60,
            ).strip()
            if bm_out:
                last_ln = [ln.strip() for ln in bm_out.splitlines() if ln.strip()][-1]
                notes.append(last_ln)
        if restart and "/customer/mod/sgwebd.tcl" in names:
            rs = sess.run(
                "for p in $(ps | grep '[j]imsh.*sgwebd\\.tcl' | while read pid _; do echo $pid; done); do kill $p 2>/dev/null; done; "
                "i=0; np=''; while [ $i -lt 15 ]; do sleep 1; i=$((i+1)); "
                "np=$(ps | grep '[j]imsh.*sgwebd\\.tcl' | head -n1 | while read pid _; do echo $pid; done); "
                "[ -n \"$np\" ] && break; done; printf '%s%s\\n' '@@SGW' \"=$np\"",
                timeout=25,
            )
            npid = ""
            for ln in rs.splitlines():
                if ln.startswith("@@SGW="):
                    npid = ln.split("=", 1)[1].strip()
                    break
            notes.append(f"sgwebd restarted (pid={npid})" if npid else "sgwebd restart PENDING (check hook.sh)")

        if restart and "/customer/mod/sgcam" in names:
            rs = sess.run(
                "for p in $(ps | grep '[/]customer/mod/sgcam' | while read pid _; do echo $pid; done); do kill $p 2>/dev/null; done; "
                "i=0; np=''; while [ $i -lt 15 ]; do sleep 1; i=$((i+1)); "
                "np=$(ps | grep '[/]customer/mod/sgcam' | head -n1 | while read pid _; do echo $pid; done); "
                "[ -n \"$np\" ] && break; done; printf '%s%s\\n' '@@CAM' \"=$np\"",
                timeout=25,
            )
            npid = ""
            for ln in rs.splitlines():
                if ln.startswith("@@CAM="):
                    npid = ln.split("=", 1)[1].strip()
                    break
            notes.append(f"sgcam restarted (pid={npid})" if npid else "sgcam restart PENDING")

        if "/customer/mod/libsgtap.so" in names:
            notes.append("POWER CYCLE REQUIRED for libsgtap.so (do NOT soft reboot)")
        elif names <= {"/customer/mod/www/index.html", "/customer/mod/www/app.gz.bin"}:
            notes.append(f"reload browser http://{host}:3030")

        suffix = f" | {'; '.join(notes)}" if notes else ""
        log_line(f"DONE  {len(todo)} deployed, {skipped} skipped, {time.monotonic() - t0:.1f}s (backup: {bdir}){suffix}")
    finally:
        sess.close()


def watch_snapshot(watch_comps: set[str], watch_files: set[str]) -> dict[str, float]:
    snap: dict[str, float] = {}

    def scan_dir(rel_dir: str, exts: tuple[str, ...] | None = None, skip_index: bool = False) -> None:
        base = os.path.join(REPO_ROOT, rel_dir)
        if not os.path.isdir(base):
            return
        for root, dirs, names in os.walk(base):
            dirs[:] = [d for d in dirs if not d.startswith(".") and d != "__pycache__"]
            for n in names:
                if n.startswith(".") or n.endswith((".tmp", ".new", ".pyc")):
                    continue
                full = os.path.join(root, n)
                rel = os.path.relpath(full, REPO_ROOT).replace("\\", "/")
                if skip_index and rel == WWW_OUT:
                    continue
                if exts and not rel.endswith(exts):
                    continue
                if rel.startswith(CUST_ROOT + "/") and not customer_to_remote(rel):
                    continue
                try:
                    snap[rel] = os.path.getmtime(full)
                except OSError:
                    pass

    if "www" in watch_comps:
        scan_dir(WWW_SRC, (".css", ".html", ".js"))
    if "sgtap" in watch_comps:
        scan_dir(SGTAP_SRC, (".c", ".h"))
        snap.pop(SGTAP_SRC + "/sgcam.c", None)
        snap.pop(SGTAP_SRC + "/sgbootmark.c", None)
    if "sgcam" in watch_comps:
        p = os.path.join(REPO_ROOT, SGTAP_SRC, "sgcam.c")
        if os.path.isfile(p):
            snap[SGTAP_SRC + "/sgcam.c"] = os.path.getmtime(p)
    if "bootmark" in watch_comps:
        scan_dir(BOOTMARK_SRC, (".png",))
        p = os.path.join(REPO_ROOT, SGTAP_SRC, "sgbootmark.c")
        if os.path.isfile(p):
            snap[SGTAP_SRC + "/sgbootmark.c"] = os.path.getmtime(p)
    if watch_files == {"__ALL_CUSTOMER__"}:
        scan_dir(CUST_ROOT, skip_index=True)
    else:
        for rel in watch_files:
            full = os.path.join(REPO_ROOT, rel)
            if os.path.isfile(full):
                try:
                    snap[rel] = os.path.getmtime(full)
                except OSError:
                    pass
    return snap


def map_watch_changes(changed_paths: set[str]) -> tuple[set[str], set[str]]:
    comps: set[str] = set()
    files: set[str] = set()
    for p in changed_paths:
        if p.startswith(WWW_SRC + "/"):
            comps.add("www")
        elif p == SGTAP_SRC + "/sgcam.c":
            comps.add("sgcam")
        elif p == SGTAP_SRC + "/sgbootmark.c" or p.startswith(BOOTMARK_SRC + "/"):
            comps.add("bootmark")
        elif p.startswith(SGTAP_SRC + "/"):
            if not is_c_test_file(p):
                comps.add("sgtap")
        elif p.startswith(CUST_ROOT + "/") and customer_to_remote(p):
            files.add(p)
    if "www" in comps:
        files.discard(WWW_OUT)
    return comps, files


def run_watch_loop(
    args: argparse.Namespace,
    env_cfg: dict[str, str],
    password: str,
    host: str,
    target: str,
    work: str,
    aa: str,
) -> int:
    if args.targets:
        watch_comps: set[str] = set()
        watch_files: set[str] = set()
        for tok in args.targets:
            c, f = resolve_explicit_target(tok)
            watch_comps |= c
            watch_files |= f
    else:
        watch_comps = {"www", "sgcam"}
        if args.watch_sgtap:
            watch_comps.add("sgtap")
        watch_files = {"__ALL_CUSTOMER__"}

    stop = False

    def _sig(_s, _f):
        nonlocal stop
        stop = True

    signal.signal(signal.SIGINT, _sig)
    signal.signal(signal.SIGTERM, _sig)

    log_line(f"[{ts_prefix()}] WATCH start host={host} target={target} work={work} interval={args.interval}s")
    if args.now:
        try:
            comps, files = (
                (watch_comps, set() if watch_files == {"__ALL_CUSTOMER__"} else watch_files)
                if args.targets
                else detect_git_changes()
            )
            if comps or files:
                items = build_and_collect(comps, files, work, aa, args.verbose, False)
                if not args.build_only:
                    deploy_items(host, password, target, items, args.force, not args.no_restart, args.allow_printing)
        except Exception as exc:
            log_line(f"[{ts_prefix()}] ERR   {exc}")

    prev = watch_snapshot(watch_comps, watch_files)
    while not stop:
        time.sleep(args.interval)
        if stop:
            break
        cur = watch_snapshot(watch_comps, watch_files)
        changed = {k for k, m in cur.items() if prev.get(k) != m}
        if not changed:
            prev = cur
            continue
        # debounce multi-file saves
        time.sleep(args.debounce)
        cur2 = watch_snapshot(watch_comps, watch_files)
        changed |= {k for k, m in cur2.items() if prev.get(k) != m}
        prev = cur2
        comps, files = map_watch_changes(changed)
        if not args.targets and not args.watch_sgtap and "sgtap" in comps:
            comps.discard("sgtap")
            log_line(f"[{ts_prefix()}] SKIP  libsgtap.so in watch mode (pass --watch-sgtap or explicit 'sgtap' to enable)")
        if not comps and not files:
            continue
        log_line(f"[{ts_prefix()}] CHG   {', '.join(sorted(changed)[:5])}{' ...' if len(changed) > 5 else ''}")
        try:
            items = build_and_collect(comps, files, work, aa, args.verbose, False)
            if not args.build_only:
                deploy_items(host, password, target, items, args.force, not args.no_restart, args.allow_printing)
        except Exception as exc:
            log_line(f"[{ts_prefix()}] ERR   {exc}")
    log_line(f"[{ts_prefix()}] WATCH stopped")
    return 0


def read_pid(pid_file: str) -> int | None:
    try:
        pid = int(open(pid_file, "r", encoding="utf-8").read().strip())
        os.kill(pid, 0)
        return pid
    except (OSError, ValueError):
        return None


def main() -> int:
    ap = argparse.ArgumentParser(description="Minimal-token live build & atomic telnet deploy")
    ap.add_argument("targets", nargs="*", help="Components (www, sgtap, sgcam, tcl, all) or file paths; omit for git auto-detect")
    ap.add_argument("--host", help=f"Printer IP (default {DEFAULT_HOST})")
    ap.add_argument("--target", help=f"Expected /customer/mod/TARGET (default {DEFAULT_TARGET})")
    ap.add_argument("--work", help=f"Unpacked stock firmware dir (default {DEFAULT_WORK})")
    ap.add_argument("--aa", choices=("0", "1"), help=f"AA build flag (default {DEFAULT_AA})")
    ap.add_argument("--env-file", default=os.environ.get("DEPLOY_ENV", DEFAULT_ENV_FILE), help="Optional local env file (outside repo)")
    ap.add_argument("--build-only", action="store_true", help="Rebuild locally without connecting to printer")
    ap.add_argument("--dry-run", action="store_true", help="Show plan without building or deploying")
    ap.add_argument("--force", action="store_true", help="Upload even if remote MD5 already matches")
    ap.add_argument("--allow-printing", action="store_true", help="Allow deploying even while a print is active")
    ap.add_argument("--watch-sgtap", action="store_true", help="Include libsgtap.so in --watch/--bg auto-deploy (off by default)")
    ap.add_argument("--no-restart", action="store_true", help="Do not restart sgwebd/sgcam after deploy")
    ap.add_argument("--verbose", action="store_true", help="Print full compiler/build output")
    ap.add_argument("--watch", action="store_true", help="Watch files in foreground and auto-deploy on change")
    ap.add_argument("--bg", action="store_true", help="Start background file watcher daemon")
    ap.add_argument("--now", action="store_true", help="With --watch/--bg, deploy current changes immediately")
    ap.add_argument("--stop", action="store_true", help="Stop background watcher daemon")
    ap.add_argument("--status", action="store_true", help="Show background watcher status and last log lines")
    ap.add_argument("--interval", type=float, default=2.0, help="Watch poll interval in seconds")
    ap.add_argument("--debounce", type=float, default=0.8, help="Watch debounce delay in seconds")
    ap.add_argument("--log", default=LOG_FILE, help=f"Log file for --bg (default {LOG_FILE})")
    ap.add_argument("--_daemon", action="store_true", help=argparse.SUPPRESS)
    args = ap.parse_args()

    if args.stop:
        pid = read_pid(PID_FILE)
        if not pid:
            log_line("WATCH not running")
            if os.path.exists(PID_FILE):
                os.remove(PID_FILE)
            return 0
        os.kill(pid, signal.SIGTERM)
        for _ in range(20):
            time.sleep(0.1)
            if not read_pid(PID_FILE):
                break
        if os.path.exists(PID_FILE):
            os.remove(PID_FILE)
        log_line(f"WATCH stopped (pid={pid})")
        return 0

    if args.status:
        pid = read_pid(PID_FILE)
        log_line(f"WATCH {'running (pid=' + str(pid) + ')' if pid else 'stopped'} | log={args.log}")
        if os.path.isfile(args.log):
            with open(args.log, "r", encoding="utf-8", errors="replace") as fh:
                tail = fh.readlines()[-12:]
            sys.stdout.write("".join(tail))
        return 0

    env_cfg = parse_env_file(args.env_file)
    host = args.host or os.environ.get("DEPLOY_HOST") or env_cfg.get("DEPLOY_HOST") or DEFAULT_HOST
    target = args.target or os.environ.get("DEPLOY_TARGET") or env_cfg.get("DEPLOY_TARGET") or DEFAULT_TARGET
    work = args.work or os.environ.get("DEPLOY_WORK") or env_cfg.get("DEPLOY_WORK") or DEFAULT_WORK
    aa = args.aa or os.environ.get("DEPLOY_AA") or env_cfg.get("DEPLOY_AA") or DEFAULT_AA

    try:
        if args.bg:
            old_pid = read_pid(PID_FILE)
            if old_pid:
                log_line(f"WATCH already running (pid={old_pid}, log={args.log})")
                return 0
            if not args.build_only:
                # Verify password exists before detaching (never pass password on argv)
                pw = resolve_password(env_cfg, args.env_file, allow_prompt=True)
                child_env = os.environ.copy()
                child_env["TPW"] = pw
            else:
                child_env = os.environ.copy()
            cmd = [sys.executable, os.path.abspath(__file__), "--_daemon", "--watch"]
            for flag, val in (
                ("--host", host),
                ("--target", target),
                ("--work", work),
                ("--aa", aa),
                ("--env-file", args.env_file),
                ("--interval", str(args.interval)),
                ("--debounce", str(args.debounce)),
                ("--log", args.log),
            ):
                cmd.extend([flag, val])
            for flag in ("build_only", "force", "allow_printing", "watch_sgtap", "no_restart", "verbose", "now"):
                if getattr(args, flag):
                    cmd.append("--" + flag.replace("_", "-"))
            cmd.extend(args.targets)
            with open(args.log, "a", encoding="utf-8") as logf:
                proc = subprocess.Popen(
                    cmd,
                    stdin=subprocess.DEVNULL,
                    stdout=logf,
                    stderr=logf,
                    env=child_env,
                    start_new_session=True,
                )
            with open(PID_FILE, "w", encoding="utf-8") as pf:
                pf.write(str(proc.pid) + "\n")
            time.sleep(0.35)
            if proc.poll() is not None:
                if os.path.exists(PID_FILE):
                    os.remove(PID_FILE)
                raise RuntimeError(f"Background watcher exited immediately; check {args.log}")
            log_line(f"WATCH started in background (pid={proc.pid}, log={args.log})")
            return 0

        if args.watch or args._daemon:
            pw = "" if args.build_only else resolve_password(env_cfg, args.env_file, allow_prompt=not args._daemon)
            return run_watch_loop(args, env_cfg, pw, host, target, work, aa)

        # One-shot mode
        if args.targets:
            comps: set[str] = set()
            files: set[str] = set()
            for tok in args.targets:
                c, f = resolve_explicit_target(tok)
                comps |= c
                files |= f
        else:
            comps, files = detect_git_changes()

        if not comps and not files:
            log_line("IDLE  no changed deployable files (pass www/sgtap/sgcam/tcl/all to force)")
            return 0

        if args.dry_run:
            log_line(f"PLAN  host={host} target={target} work={work} aa={aa}")
            build_and_collect(comps, files, work, aa, args.verbose, dry_run=True)
            return 0

        pw = ""
        if not args.build_only:
            pw = resolve_password(env_cfg, args.env_file, allow_prompt=True)

        items = build_and_collect(comps, files, work, aa, args.verbose, dry_run=False)
        if args.build_only:
            log_line(f"DONE  built {len(items)} artifact(s) (build-only)")
            return 0

        deploy_items(host, pw, target, items, args.force, not args.no_restart, args.allow_printing)
        return 0
    except Exception as exc:
        log_line(f"ERR   {exc}")
        return 1


if __name__ == "__main__":
    sys.exit(main())
