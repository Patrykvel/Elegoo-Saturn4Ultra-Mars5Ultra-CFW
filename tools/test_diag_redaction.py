#!/usr/bin/env python3
"""Exercise the printer's diagnostic redaction filter with synthetic logs."""

from pathlib import Path
import subprocess
import unittest


class DiagnosticRedactionTest(unittest.TestCase):
    def test_sensitive_app_log_records(self):
        daemon = Path(__file__).resolve().parents[1] / "mods/customer/mod/sgwebd.tcl"
        # Run the same shell function used by GET /api/diag, with no printer access.
        body = daemon.read_text().split("redact_sed() {\n", 1)[1]
        body = body.split("\n                }\n", 1)[0]
        cases = {
            '[wifi] append ssid "Fixture Guest Network" psk "fixture pass phrase"':
                "<REDACTED: Wi-Fi configuration>",
            "[wifi] APPEND\tSSID Fixture Office WiFi PSK fixture pass with spaces":
                "<REDACTED: Wi-Fi configuration>",
            'cloud reply {"userId":987654321,"result":"ok"}':
                "<REDACTED: cloud credentials or user ID>",
            r'cloud reply {\"cloudUserId\":\"member-42\"}':
                "<REDACTED: cloud credentials or user ID>",
            "cloud user id member-42": "<REDACTED: cloud credentials or user ID>",
            'rtcToken="fixture token with spaces"': "<REDACTED: cloud credentials or user ID>",
            '[AGORA] rtm token fixture token; token copied again: fixture token':
                "<REDACTED: Agora record>",
            'reply {"agoraLicense":"fixture license"}': "<REDACTED: Agora record>",
            "license fixture license with spaces": "<REDACTED: cloud credentials or user ID>",
            "[print] Layer 42 exposure 2.5 s": "[print] Layer 42 exposure 2.5 s",
            "[net] IP 192.0.2.10 MAC 01:23:45:67:89:ab":
                "[net] IP <IP> MAC XX:XX:XX:XX:XX:XX",
        }
        result = subprocess.run(
            ["/bin/sh", "-c", "redact_sed() {\n" + body + "\n}\nredact_sed"],
            input="\n".join(cases) + "\n",
            capture_output=True,
            text=True,
            check=True,
        )
        self.assertEqual(result.stdout.splitlines(), list(cases.values()))


if __name__ == "__main__":
    unittest.main()
