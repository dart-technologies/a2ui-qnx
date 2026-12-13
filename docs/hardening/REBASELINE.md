# Rebaseline

## 0. Frozen-asset protection

The following are frozen. Program work never commits to, retags, rebases or
force-pushes them, and never edits their manifests, release pins or
demonstration binaries.

| Asset | a2ui-qnx | aaos-car-libs |
| --- | --- | --- |
| Hackathon submission | `main` @ `786f886` | `main` @ `22a13c3e` |
| BOTOPIA branch | `botopia` @ `9e57132` | `botopia` @ `8b7d967a6` |
| Tags | `botopia-rc.1`, `botopia-stretch-base` | `botopia-rc.1`, `botopia-stretch-base` |
| Open PR | [#28](https://github.com/dart-technologies/a2ui-qnx/pull/28) (head `8e99c25e`), read only | — |
| Manifests / pins | `assurance/FROZEN_MANIFEST.json`, `assurance/challenge/SEALED_MANIFEST.json`, `assurance/RELEASE_CANDIDATE.json`, `THIRD-PARTY.md` pins | `THIRD-PARTY.md`, Gradle version catalog |

The audit below was taken from isolated worktrees at a2ui-qnx `botopia` @
`9e57132` (the base of the `hardening` integration branch) and aaos-car-libs `botopia` @ `8b7d967a6`.
The frozen 140-scenario assurance suite and the sealed 113-scenario challenge
suite remain historical assets: hardened suites are added beside them under
new version numbers, and their expectations are never edited to hide a
regression.

Rebaseline check on this commit (Ubuntu 24.04, g++ 13.3, CMake 3.28,
RelWithDebInfo): host CTest **31/31 passed**.

## 1. Proposal vs. delivered work

"Done" means implemented with recorded evidence on `botopia`; it is not
re-planned. "Partial" items carry a residual risk ID from
[RISK-REGISTER.md](RISK-REGISTER.md).

| Proposal item | Status | What exists (source) | Residual |
| --- | --- | --- | --- |
| Daemon-owned vehicle state, guest snapshots refused | Done | Trusted signal intake separate from drive path; client snapshots only behind `--demo-allow-client-snapshot` (`core/endpoint.h:65`) | R-17 |
| Bounded parsing | Done | Depth 32, 4096 nodes, 4 KiB strings, 256 keys (`core/bounded_json.h`); 64 KiB request / 256 KiB reply caps (`ports/framing.h`) | — |
| Projection admission tied to issued bytes | Partial | Per-display token registry, tag over salt‖id‖bytes (`core/projection_registry.cc:33`) | R-01 |
| State / lifetime / supersession binding | Partial | `admitBound()` checks state revision, supersession and 2 s lifetime (`core/projection_registry.cc:92-95`, `projection_registry.h:40`) but only under `--admit-bind-state` | R-02, R-03 |
| Startup entropy, fail-closed | Partial | Linux/macOS `/dev/urandom`, refuse on failure (`ports/random_salt.cc`); QNX requires `--salt HEX16` (`qnx/a2uid.cc:167`) | R-04, R-05 |
| Connection limits / timeouts | Partial | 32 connections, 10 s idle (`ports/serve_transaction.cc:22-23`); registry capacity 64 per display; signal registry 64 | R-06, R-07, R-08 |
| Audit trail | Done | Rotating fsync'd JSONL verdict log, 0600 (`ports/verdict_log.cc:98`) | R-14 |
| Sanitizers, static analysis, fuzz, mutation | Done | CI: strict build, ASan/UBSan, TSan, Ruff/shellcheck/clang-tidy, Qt interop, 5×30 s libFuzzer smoke, conformance, mutation sensitivity (`.github/workflows/ci.yml`) | R-15 (depth, not presence) |
| Differential / independent challenge assurance | Done | Frozen 140-scenario suite, sealed 113-scenario challenge suite (`assurance/`) | — |
| Native QNX verification | Done | QNX-native vs Linux framed equivalence, 37 cases × 3 paths (`docs/botopia-qnx-equiv-record.json`) | — |
| Guest clients fail closed | Done (opt-in) | Host B render gate and `PolicyServiceClient` (aaos-car-libs); `AdmitGate` disabled by default | R-02, R-12 |
| QNX least privilege (secpol, abilities, identities) | Not started | Image starts `a2uid` from the startup script with no identity change or policy (`images/x86_64-qemu-botopia.bld.in:11`) | R-09 |
| Cryptographic admission | Not started | Docs already state the tag "is not a MAC" (`docs/WIRE-SCHEMA.md`) | R-01 |
| Global resource ceilings and overload measurement | Not started | — | R-06, R-07, R-08 |
| Target-binary hardening evidence (QNX) | Not started | `qnx/Makefile.qnx:12` sets only warnings/optimisation | R-13 |
| Rust feasibility | Not started (C++ was a deliberate scope decision, `docs/PRD-A2UI-QNX-HACKATHON.md`) | — | W7 |
