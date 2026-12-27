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


if __name__ == "__main__":
    unittest.main()
