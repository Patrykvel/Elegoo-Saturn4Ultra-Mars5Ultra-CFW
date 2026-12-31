# Contributing

Before submitting a patch, review the [contribution terms](COMMERCIAL.md#contributions). You retain copyright to your contribution; by submitting a pull request or patch, you grant the maintainer a worldwide, perpetual, irrevocable, non-exclusive, royalty-free license to use, modify, distribute, and sublicense it, including in commercial licenses (see `COMMERCIAL.md` for details).

Thank you for helping. A few rules keep users' printers safe:

* **No Elegoo files** in pull requests (firmware images, extracted rootfs/kernel, UI images, manuals) and **no
  passwords or personal data** (Wi-Fi settings, printer serial numbers, IP addresses of your network).
* Read the *Hard Safety Constraints* in `AGENTS.md`. A change that touches anything but the `customer` volume, or that
  weakens a signature / kill-switch check, will not be merged.
* Say what you tested and how: host test, scratch page with mocked data, or on a real printer (which firmware,
  which image number, power-cycled or not). Untested printer behaviour must be marked as such.
* New library patch points need a code-word signature, a kill switch and a note in `docs/ARCHITECTURE.md`.
* Findings (log excerpts, measurements, RE notes) belong in `docs/` as plain text.
* Before attaching logs or a diagnostic bundle to a public issue or discussion, review the contents and remove any remaining personal data. Older WebGUI bundles may include Wi-Fi names and passwords, cloud user IDs, and Agora tokens or licenses.
* Issues for other board / firmware revisions: attach the output of `board-report/` (read-only).

Working with Claude Code or another agent is welcome; it will follow `AGENTS.md`. Review its changes as you
would any other contribution.

## Reporting Issues (Including AI-Assisted Audits)

Small, concrete issues are much easier to fix completely without dropping sub-items:

* **Scope:** 1 bug per issue, or 1 tightly related subsystem group (aim for ≤ 5 items, formatted as a `- [ ]` checklist so every item can be tracked to resolution).
* **Exact location & impact:** include `file:line`, the concrete failure path, and which targets/`SG_*` capabilities are affected (see `docs/printers/README.md`).
* **Verification status:** mark each finding `[reproduced on printer]` (with target + stock FW version + logs if available) or `[static / unverified]` when inferred only from reading code — stock `chitu` runtime behaviour often differs from static assumptions.
* **Out of scope unless backed by live printer logs:**
  * Changes violating *Hard Safety Constraints* in `AGENTS.md` (e.g. `stock_restore.sh` / IPL / U-Boot / kernel / rootfs).
  * Hardware/protocol constraints such as the STM32 gauge-board version bump in `gauge_mode.sh`.
  * Physical tuning thresholds (e.g. low-Z plate buoyancy on layers 1–20, sensor fail-open margins) without real print telemetry (`peel_log.csv` / `sglog`).
  * Pure style or large cross-cutting refactors mixed into bug reports (open a separate discussion if needed).
