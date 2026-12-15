# a2ui-qnx

QNX-native A2UI v1.0 compatibility layer: a QNX process that receives a bounded
A2UI surface plus a trusted, display-specific vehicle-context snapshot over
native synchronous IPC, and returns the allowed surface projection with action
decisions. Built for the [QNX Global Hackathon](https://qnx.devpost.com)
(Automotive & Mobility).

## Demo video

[![Dart Automotive A2UI Policy Runtime — QNX Global Hackathon demo](https://img.youtube.com/vi/pUEYxtromyw/hqdefault.jpg)](https://youtu.be/pUEYxtromyw)

Two minutes: parked vs. driving on the AAOS emulator, the same order refused
on both native QNX interfaces, and the real-time scheduling evidence.
Watch with captions: https://youtu.be/pUEYxtromyw

## Upstream

This is a new repository, not a fork. The upstream project is
[aaos-car-libs](https://github.com/dart-technologies/aaos-car-libs), referenced
by URL and pinned by commit — see [UPSTREAM.md](UPSTREAM.md). `vectors/`
vendors the upstream JSON/YAML artifacts byte-for-byte at the pinned commit.

## Layout (target)

```
core/      portable C++17: surface validation, pruner, policy, protocol encode
ports/     daemon seams: framing, UDS/TCP servers, signal intake, adapters
qnx/       thin QNX adapter: channel server + resource-manager frontend
vectors/   vendored upstream artifacts (schemas, conformance, scenarios)
tests/     C++ harness replaying the vendored vectors (host + QEMU)
images/    mkifs buildfile + QEMU launch for the demo
schemas/   JSON Schemas for rule tables and wire shapes (CI-validated)
scripts/   gates (mutation, conformance, rules) + QNX test driver
codelab/   tutorial: the port, step by step
```

## Status

Submission-ready: `core/` ports the policy/protocol/model engine (portable
C++17, zero QNX headers, enforced by test); `qnx/` serves it over channel IPC
and `/dev/a2ui` with byte-identical verdicts; 255 test cases (C++ `TEST()` macros
in `tests/`) green on Linux and QEMU; demo video on YouTube
(https://youtu.be/pUEYxtromyw); final codelab (`codelab/`) and
submission package (`docs/SUBMISSION.md`, `docs/CATEGORY-STRATEGY.md`).
Operators start at the living runbooks: `docs/PILOT-RUNBOOK.md`
(acceptance, operator profiles), `docs/BENCH-RUNBOOK.md` (build, boot,
itest), `images/BOOT-NOTES.md` (QNX platform findings).
Sprint plan: `docs/PRD-A2UI-QNX-HACKATHON.md`. License: Apache-2.0.

## Security

This is a prototype reference implementation — no production, ASIL or
real-vehicle validation is claimed. Trust assumptions, supported-version
policy and responsible disclosure: [SECURITY.md](SECURITY.md).
