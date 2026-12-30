#!/usr/bin/env python3
"""Verify sgwebd.tcl DNS-rebinding Host allowlist and Origin validation rules."""

from pathlib import Path
import re
import unittest

SGWEBD = Path(__file__).resolve().parents[1] / "mods/customer/mod/sgwebd.tcl"


def extract_proc(src: str, name: str) -> str:
    m = re.search(rf"^proc {re.escape(name)} \{{.*?\}} \{{", src, re.M)
    if not m:
        raise AssertionError(f"proc {name} not found in sgwebd.tcl")
    depth = 0
    start = m.start()
    i = m.end() - 1
    while i < len(src):
        ch = src[i]
        if ch == "\\" and i + 1 < len(src):
            i += 2
            continue
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return src[start : i + 1]
        i += 1
    raise AssertionError(f"unterminated proc {name} in sgwebd.tcl")


def extract_first_regex(proc_src: str) -> re.Pattern:
    m = re.search(r"regexp(?:\s+-nocase)?\s+\{", proc_src)
    if not m:
        raise AssertionError(f"no regexp found in:\n{proc_src}")
    depth = 1
    start = m.end()
    i = start
    while i < len(proc_src):
        ch = proc_src[i]
        if ch == "\\" and i + 1 < len(proc_src):
            i += 2
            continue
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return re.compile(proc_src[start:i])
        i += 1
    raise AssertionError(f"unterminated regexp brace in:\n{proc_src}")


class SgwebdHostAllowlistTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.src = SGWEBD.read_text()
        cls.re_ipv4 = extract_first_regex(extract_proc(cls.src, "valid_ipv4"))
        cls.re_hostname = extract_first_regex(extract_proc(cls.src, "valid_hostname_syntax"))
        cls.re_host_hdr = extract_first_regex(extract_proc(cls.src, "parse_host_hdr"))

    def valid_ipv4(self, h: str) -> bool:
        m = self.re_ipv4.match(h)
        if not m:
            return False
        return all(int(g) <= 255 for g in m.groups())

    def valid_hostname_syntax(self, h: str) -> bool:
        if not h or len(h) > 253:
            return False
        return bool(self.re_hostname.match(h))

    def parse_host_hdr(self, raw: str) -> str:
        m = self.re_host_hdr.match(raw)
        if not m:
            return ""
        h, _, p = m.groups()
        if p and int(p) > 65535:
            return ""
        h = h.lower()
        if not self.valid_ipv4(h) and not self.valid_hostname_syntax(h):
            return ""
        return h

    def valid_host(self, h: str, sys_hostname="chitu", extra=()) -> bool:
        if not h:
            return False
        if self.valid_ipv4(h):
            return True
        if not self.valid_hostname_syntax(h):
            return False
        allowed = {"localhost"}
        sh = sys_hostname.strip().lower()
        if sh and sh != "(none)" and self.valid_hostname_syntax(sh):
            allowed.add(sh)
            if sh != "localhost" and "." not in sh:
                allowed.add(f"{sh}.local")
        for tok in extra:
            t = tok.strip().lower()
            if t and self.valid_hostname_syntax(t):
                allowed.add(t)
        return h in allowed

    def valid_origin(self, origin: str, host: str, **kw) -> bool:
        return bool(host) and self.valid_host(host, **kw) and origin.lower() == f"http://{host}:3030"

    def test_no_raw_origin_host_comparison_remains(self):
        self.assertNotIn('origin ne "http://$host:3030"', self.src)
        for endpoint in (
            "POST /api/setup_password",
            "POST /api/login",
            "POST /api/cfw/stage",
            "POST /api/cfw/apply",
            "POST /api/config/stage",
            "POST /api/config/apply",
            "POST /api/gauge/mode",
            "POST /api/stock/restore",
            "POST /api/password",
        ):
            idx = self.src.find(f'"{endpoint}" {{')
            self.assertGreater(idx, 0, f"missing handler for {endpoint}")
            snippet = self.src[idx : idx + 220]
            self.assertIn("![valid_origin $origin $host]", snippet, f"{endpoint} missing valid_origin")

    def test_on_read_enforces_host_allowlist_before_handle(self):
        on_read = extract_proc(self.src, "on_read")
        self.assertIn("parse_host_hdr", on_read)
        self.assertIn("[valid_host $host]", on_read)
        self.assertIn('err $c 400 "bad Host header"', on_read)
        self.assertIn('err $c 403 "untrusted Host header"', on_read)
        self.assertLess(on_read.index("untrusted Host header"), on_read.index("handle $c"))

    def test_valid_ipv4_literals(self):
        for raw, expected in (
            ("192.168.1.42", "192.168.1.42"),
            ("192.168.1.42:8080", "192.168.1.42"),
            ("192.168.1.42:80", "192.168.1.42"),
            ("127.0.0.1", "127.0.0.1"),
            ("127.0.0.1:8080", "127.0.0.1"),
            ("10.0.0.5:65535", "10.0.0.5"),
            ("0.0.0.0:80", "0.0.0.0"),
        ):
            h = self.parse_host_hdr(raw)
            self.assertEqual(h, expected, raw)
            self.assertTrue(self.valid_host(h), raw)
            self.assertTrue(self.valid_origin(f"http://{h}:3030", h), raw)

    def test_configured_hostnames_allowed(self):
        for raw, expected in (
            ("localhost", "localhost"),
            ("localhost:8080", "localhost"),
            ("chitu", "chitu"),
            ("CHITU:8080", "chitu"),
            ("chitu.local:8080", "chitu.local"),
            ("saturn4.home.arpa:8080", "saturn4.home.arpa"),
        ):
            h = self.parse_host_hdr(raw)
            self.assertEqual(h, expected, raw)
            self.assertTrue(self.valid_host(h, sys_hostname="Chitu", extra=["saturn4.home.arpa"]), raw)
            self.assertTrue(
                self.valid_origin(f"http://{expected}:3030", h, sys_hostname="Chitu", extra=["saturn4.home.arpa"]),
                raw,
            )

    def test_dns_rebinding_hosts_rejected(self):
        for raw in (
            "rebind.evil",
            "rebind.evil:8080",
            "192.168.1.42.nip.io:8080",
            "localhost.evil.com:8080",
            "chitu.evil.com:8080",
            "chitu.local.evil.com:8080",
            "192.168.1.256:8080",
            "127.0.0.01:8080",
            "010.0.0.1:8080",
            "0x7f000001:8080",
            "2130706433:8080",
            "other.local:8080",
        ):
            h = self.parse_host_hdr(raw)
            self.assertFalse(self.valid_host(h), f"should reject Host {raw}")
            self.assertFalse(self.valid_origin(f"http://{h}:3030", h), f"should reject Origin for {raw}")

    def test_malformed_host_headers_rejected(self):
        for raw in (
            "",
            "192.168.1.42:",
            "192.168.1.42:0",
            "192.168.1.42:08080",
            "192.168.1.42:65536",
            "192.168.1.42:abc",
            "192.168.1.42:80:80",
            "192.168.1.42@evil.com",
            "192.168.1.42 evil.com",
            "192.168.1.42/path",
            "*.local",
            "-bad.local",
            "bad-.local",
            "a..b",
            "[::1]:8080",
        ):
            self.assertEqual(self.parse_host_hdr(raw), "", f"should fail syntax for {raw!r}")

    def test_origin_edge_cases(self):
        self.assertTrue(self.valid_origin("http://192.168.1.42:3030", "192.168.1.42"))
        self.assertTrue(self.valid_origin("HTTP://192.168.1.42:3030", "192.168.1.42"))
        for bad in (
            "",
            "null",
            "https://192.168.1.42:3030",
            "http://192.168.1.42:8080",
            "http://192.168.1.42:3030/",
            "http://192.168.1.42:3030 extra",
            "http://evil.com:3030",
            "http://192.168.1.43:3030",
        ):
            self.assertFalse(self.valid_origin(bad, "192.168.1.42"), f"should reject Origin {bad!r}")

    def test_sgwebd_brace_balance(self):
        # Verify all top-level procs in sgwebd.tcl have balanced braces
        for m in re.finditer(r"^proc ([A-Za-z0-9_]+) ", self.src, re.M):
            body = extract_proc(self.src, m.group(1))
            self.assertTrue(body.endswith("}"), m.group(1))

    def test_no_wildcard_cors_and_sensitive_get_auth(self):
        self.assertNotIn("Access-Control-Allow-Origin: *", self.src)
        handle_src = extract_proc(self.src, "handle")
        for ep in ("/api/config/backup", "/api/diag", "/api/pfile", "/api/stm32_bl.bin"):
            self.assertIn(ep, handle_src)
        self.assertIn(
            'if {$method eq "GET" && [lsearch {/api/config/backup /api/diag /api/pfile /api/stm32_bl.bin} $path] >= 0 && ![sess_left 1]}',
            handle_src,
        )

    def test_per_ip_lockout_and_shadow_bak_cleanup(self):
        ac = extract_proc(self.src, "auth_check")
        self.assertIn("req_ip", ac)
        self.assertIn("dict exists $auth_until $ip", ac)
        self.assertIn("dict set auth_until $ip", ac)
        pw = extract_proc(self.src, "pw_set")
        self.assertIn("file delete $shadowfile.bak", pw)

    def test_preauth_stage_body_gate_and_clock_and_ttl(self):
        on_read = extract_proc(self.src, "on_read")
        self.assertIn("stage_auth", on_read)
        self.assertIn("early_reject", on_read)
        handle_src = extract_proc(self.src, "handle")
        self.assertIn("if {!$unset && !$logged}", handle_src)
        m = re.search(r"^set sess_ttl (\d+)", self.src, re.M)
        self.assertIsNotNone(m)
        self.assertLessEqual(int(m.group(1)), 604800)


    def test_gauge_endpoints_without_auto40_hooks(self):
        self.assertIn("/api/gauge/info", self.src)
        self.assertIn("/api/gauge/mode", self.src)
        self.assertNotIn("gauge_auto_check", self.src)
        handle_src = extract_proc(self.src, "handle")
        self.assertIn('"GET /api/gauge/info"', handle_src)
        self.assertIn('"POST /api/gauge/mode"', handle_src)
        cfw_src = (Path(__file__).resolve().parents[1] / "mods/customer/mod/cfw_update.sh").read_text()
        self.assertNotIn("gauge_mode.sh\" auto", cfw_src)

    def test_gauge_mode_auto_migration_and_opt_out(self):
        import hashlib
        import subprocess
        import tempfile

        root = Path(__file__).resolve().parents[1]
        orig_script = (root / "mods/customer/mod/gauge_mode.sh").read_text()

        def make_bin(ver, date_ymd, payload):
            y, m, d = date_ymd
            hdr = bytearray(b"\xff" * 2048)
            hdr[0:7] = bytes([y // 100, y % 100, m, d, ver[0], ver[1], ver[2]])
            hdr[16:32] = hashlib.md5(payload).digest()
            return bytes(hdr) + payload

        pay_5hz = b"5" * (16296 - 2048)
        pay_40hz = b"4" * (16296 - 2048)
        md5_5 = hashlib.md5(pay_5hz).hexdigest()
        md5_40 = hashlib.md5(pay_40hz).hexdigest()
        patched_script = orig_script.replace(
            'MD5_5HZ_PAYLOAD="be888c2f1f335d1b7a71a598c6180e4e"',
            f'MD5_5HZ_PAYLOAD="{md5_5}"',
        ).replace(
            'MD5_40HZ_PAYLOAD="6c2a2f20ace4827cdf742451eb4ccc79"',
            f'MD5_40HZ_PAYLOAD="{md5_40}"',
        )

        with tempfile.TemporaryDirectory() as td:
            tdp = Path(td)
            cust = tdp / "customer"
            mod = cust / "mod"
            res = cust / "resources"
            sglog = tdp / "sglog"
            mod.mkdir(parents=True)
            res.mkdir(parents=True)
            gs = mod / "gauge_mode.sh"
            gs.write_text(patched_script)
            gs.chmod(0o755)

            env = {
                "PATH": "/usr/bin:/bin",
                "GAUGE_CUSTOMER": str(cust),
                "GAUGE_CSVDIR": str(sglog),
                "GAUGE_LIVE": str(tdp / "live.json"),
                "GAUGE_SKIP_IDLE": "1",
            }
            def run_gm(*args, extra_env=None):
                e = dict(env)
                if extra_env:
                    e.update(extra_env)
                return subprocess.run(["/bin/sh", str(gs), *args], env=e, capture_output=True, text=True)

            # 1) 12K / M5U (no templates) -> unsupported no-op
            r = run_gm("auto")
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertIn("ACTION=unsupported", r.stdout)

            # Install 16K templates + untouched stock v1.1.5 binary
            (mod / "gauge_5hz.bin").write_bytes(make_bin((1, 1, 5), (2024, 1, 26), pay_5hz))
            (mod / "gauge_40hz.bin").write_bytes(make_bin((1, 1, 6), (2026, 11, 16), pay_40hz))
            target_bin = res / "upgrade_cbd_app_lcd_strain_gauge_1.1.0.bin"
            target_bin.write_bytes(make_bin((1, 1, 5), (2024, 1, 26), pay_5hz))

            # 2) Deferred while sglog (mmcblk0p2) is not mounted yet
            r = run_gm("auto")
            self.assertEqual(r.returncode, 0)
            self.assertIn("ACTION=deferred", r.stdout)
            self.assertIn("REASON=sglog_unmounted", r.stdout)

            sglog.mkdir()

            # 3) Untouched stock 5 Hz v1.1.5 -> auto-upgrades to 40 Hz v1.1.6 + writes notice
            r = run_gm("auto")
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            self.assertIn("ACTION=upgraded", r.stdout)
            self.assertIn("MODE=40hz", r.stdout)
            self.assertIn("VERSION=1.1.6", r.stdout)
            self.assertTrue((sglog / "GAUGE_AUTO40_NOTICE").is_file())
            self.assertIn("MODE=40hz", (sglog / "GAUGE_VER").read_text())

            info = run_gm("info")
            self.assertIn("FILE_MODE=40hz", info.stdout)
            self.assertIn("AUTO_NOTICE=1", info.stdout)

            # 4) Second auto run is idempotent (already_40hz)
            r = run_gm("auto")
            self.assertEqual(r.returncode, 0)
            self.assertIn("ACTION=already_40hz", r.stdout)

            # 5) ack clears notice
            r = run_gm("ack")
            self.assertEqual(r.returncode, 0)
            self.assertFalse((sglog / "GAUGE_AUTO40_NOTICE").exists())
            self.assertIn("AUTO_NOTICE=0", run_gm("info").stdout)

            # 6) Manual switch back to 5 Hz pins choice -> future auto runs MUST skip
            r = run_gm("set", "5hz")
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            self.assertIn("VERSION=1.1.7", r.stdout)
            self.assertTrue((mod / "gauge_keep_5hz").is_file())

            r = run_gm("auto")
            self.assertIn("ACTION=skipped", r.stdout)
            self.assertIn("REASON=pinned_5hz", r.stdout)

            # Even without gauge_keep_5hz, v1.1.7 header still skips
            (mod / "gauge_keep_5hz").unlink()
            r = run_gm("auto")
            self.assertIn("ACTION=skipped", r.stdout)
            self.assertIn("REASON=reverted_5hz", r.stdout)

            # Even if binary header were reset to v1.1.5, GAUGE_VER MODE=5hz still skips
            target_bin.write_bytes(make_bin((1, 1, 5), (2024, 1, 26), pay_5hz))
            r = run_gm("auto")
            self.assertIn("ACTION=skipped", r.stdout)
            self.assertIn("REASON=user_5hz", r.stdout)


class SecurityScriptsTest(unittest.TestCase):
    def test_cfw_update_rejects_tar_symlink_and_hardlink_before_extract(self):
        import base64
        import subprocess
        import tarfile
        import tempfile

        root = Path(__file__).resolve().parents[1]
        script = root / "mods/customer/mod/cfw_update.sh"
        with tempfile.TemporaryDirectory() as td:
            tdp = Path(td)
            cust = tdp / "customer"
            mod = cust / "mod"
            stage = tdp / "stage"
            outside = tdp / "pwned"
            mod.mkdir(parents=True)
            stage.mkdir(parents=True)
            (mod / "TARGET").write_text(
                "TARGET_ID=s4u12k_revB\nTARGET_LABEL=12K\nTARGET_BOARD=zhinengpai-3ds006s\nSTOCK_VERSION=V1.5.4B\nHAS_HEATER=0\n"
            )

            # 1) Symlink escape archive: files/x -> outside, files/x/hook.sh
            tgz = tdp / "sym.tar.gz"
            with tarfile.open(tgz, "w:gz") as tf:
                ti = tarfile.TarInfo("files/x")
                ti.type = tarfile.SYMTYPE
                ti.linkname = str(outside)
                tf.addfile(ti)
                ti2 = tarfile.TarInfo("files/x/hook.sh")
                data = b"pwned\n"
                ti2.size = len(data)
                import io
                tf.addfile(ti2, io.BytesIO(data))
            (stage / "upload.b64").write_bytes(base64.b64encode(tgz.read_bytes()))
            outside.mkdir()
            env = {
                "PATH": "/usr/bin:/bin",
                "CFW_CUSTOMER": str(cust),
                "CFW_STAGE": str(stage),
                "CFW_SKIP_IDLE": "1",
            }
            res = subprocess.run(["/bin/sh", str(script), "stage"], env=env, capture_output=True, text=True)
            self.assertNotEqual(res.returncode, 0)
            self.assertFalse((outside / "hook.sh").exists(), "symlink escape wrote outside stage!")

            # 2) Hardlink archive
            tgz2 = tdp / "hard.tar.gz"
            with tarfile.open(tgz2, "w:gz") as tf:
                ti = tarfile.TarInfo("files/a")
                ti.size = 2
                tf.addfile(ti, io.BytesIO(b"hi"))
                ti2 = tarfile.TarInfo("files/b")
                ti2.type = tarfile.LNKTYPE
                ti2.linkname = "files/a"
                tf.addfile(ti2)
            (stage / "upload.b64").write_bytes(base64.b64encode(tgz2.read_bytes()))
            res2 = subprocess.run(["/bin/sh", str(script), "stage"], env=env, capture_output=True, text=True)
            self.assertNotEqual(res2.returncode, 0)

    def test_hook_is_public_ip_filters_lan_and_does_not_persist_dns(self):
        import subprocess

        root = Path(__file__).resolve().parents[1]
        hook_src = (root / "mods/customer/mod/hook.sh").read_text()
        self.assertNotIn(">> $M/blackhole_ips", hook_src)
        m = re.search(r"(is_public_ip\(\) \{.*?\n\})", hook_src, re.S)
        self.assertIsNotNone(m)
        fn = m.group(1)
        for bad in ("0.0.0.1", "10.0.0.1", "100.64.0.1", "100.127.255.1", "127.0.0.1",
                    "169.254.1.1", "172.16.0.1", "172.31.255.254", "192.168.1.1", "224.0.0.1", "255.255.255.255"):
            r = subprocess.run(["/bin/sh", "-c", f"{fn}\nis_public_ip {bad}"], capture_output=True)
            self.assertNotEqual(r.returncode, 0, f"should reject non-public IP {bad}")
        for good in ("1.1.1.1", "8.8.8.8", "47.88.1.1", "172.32.0.1", "192.169.1.1", "100.63.0.1"):
            r = subprocess.run(["/bin/sh", "-c", f"{fn}\nis_public_ip {good}"], capture_output=True)
            self.assertEqual(r.returncode, 0, f"should allow public IP {good}")

    def test_ssh_is_opt_in_and_refuses_the_placeholder_key(self):
        import base64
        import subprocess
        import tempfile

        root = Path(__file__).resolve().parents[1]
        real = "ssh-ed25519 " + base64.b64encode(b"\0\0\0\x0bssh-ed25519\0\0\0\x20" + bytes(range(32))).decode() + " test@host"
        example = (root / "mods/src/ssh/authorized_keys.example").read_text()
        key_re = extract_first_regex(extract_proc(SGWEBD.read_text(), "ssh_keys_bad"))
        self.assertRegex(real, key_re)
        bad = [ln for ln in example.splitlines() if ln] + ['command="x" ' + real, "ssh-rsa AAAAB3NzaC1yc2E x", real[:-20], real + "\nx"]
        for line in bad:
            self.assertIsNone(key_re.fullmatch(line), line)
        with tempfile.TemporaryDirectory() as d:
            mod = Path(d)
            (mod / "ssh").mkdir()
            keys = mod / "ssh/authorized_keys"

            def run(what):
                return subprocess.run(["/bin/sh", str(root / "mods/src/ssh/sgssh.sh"), what], env={"MOD_DIR": d, "PATH": "/usr/bin:/bin"}, capture_output=True, text=True)

            keys.write_text(real + "\n")
            self.assertEqual((run("start").returncode, run("start").stdout), (1, "SSH is off\n"))
            (mod / "ssh_enable").touch()
            keys.write_text(example)
            self.assertEqual(run("keys").stdout, "0\n")
            self.assertEqual((run("start").returncode, run("start").stdout), (1, "no valid public key\n"))
            keys.write_text(example + real + "\n")
            self.assertEqual(run("keys").stdout, "1\n")
        updater = (root / "mods/customer/mod/cfw_update.sh").read_text()
        fn = re.search(r"(valid_relpath\(\) \{.*?\n\})", updater, re.S).group(1)
        for rel, ok in (("mod/ssh/authorized_keys", False), ("mod/ssh/hostkey", False), ("mod/ssh_enable", False), ("mod/sgsshd", True), ("mod/sgssh.sh", True)):
            r = subprocess.run(["/bin/sh", "-c", f"{fn}\nvalid_relpath {rel}"])
            self.assertEqual(r.returncode == 0, ok, rel)


if __name__ == "__main__":
    unittest.main()
