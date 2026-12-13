# Runtime hardening program: rebaseline (sections 0–1)

This directory starts the program that moves the Dart Automotive Agent Policy
Runtime from a demonstrated research prototype toward an OEM-evaluable,
security-hardened component. It does **not** claim bulletproof security,
production certification or ASIL compliance, and nothing here is real-vehicle
validation.

| Document | Purpose |
| --- | --- |
| [REBASELINE.md](REBASELINE.md) | Frozen-asset protection, audited commits, and what BOTOPIA already delivered vs. the earlier hardening proposal |
| [RISK-REGISTER.md](RISK-REGISTER.md) | Residual risks with source references, severity, trust boundary, mitigation, remediation, effort and acceptance evidence |
| [ASSUMPTIONS.md](ASSUMPTIONS.md) | Explicit assumptions about guest, transport, daemon, OS, trusted signal producers and vehicle integration |
| [WORKSTREAMS.md](WORKSTREAMS.md) | The seven specialist workstreams, sequencing and acceptance gates |
| [QNX-SECPOL.md](QNX-SECPOL.md) | Draft QNX least-privilege profile and OEM validation plan |
| [evidence/](evidence/) | Reproducers for findings first measured in this rebaseline |

## Branching

All program work happens on short-lived feature branches merged into the
`hardening` integration branch, which was cut from `botopia` @ `9e57132`. Frozen competition assets are
listed in [REBASELINE.md](REBASELINE.md#0-frozen-asset-protection) and are
never modified; the hackathon submission stays on `main`.
