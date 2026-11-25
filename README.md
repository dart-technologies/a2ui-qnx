# a2ui-qnx

QNX-native A2UI v1.0 compatibility layer: a QNX process that receives a bounded
A2UI surface plus a trusted, display-specific vehicle-context snapshot over
native synchronous IPC, and returns the allowed surface projection with action
decisions. Built for the [QNX Global Hackathon](https://qnx.devpost.com)
(Category 5: Open-Source Contribution & Ports).

## Upstream

This is a new repository, not a fork. The upstream project is
[aaos-car-libs](https://github.com/dart-technologies/aaos-car-libs), referenced
by URL and pinned by commit — see [UPSTREAM.md](UPSTREAM.md). `vectors/`
vendors the upstream JSON/YAML artifacts byte-for-byte at the pinned commit.

## Layout (target)

```
core/      portable C++17: surface validation, pruner, policy, protocol encode
qnx/       thin QNX adapter: channel server + resource-manager frontend
vectors/   vendored upstream artifacts (schemas, conformance, scenarios)
tests/     C++ harness replaying the vendored vectors (host + QEMU)
images/    mkifs buildfile + QEMU launch for the demo
codelab/   tutorial: the port, step by step
```

## Status

Submission-ready: `core/` ports all 16 policy/protocol/model files (zero
QNX headers, enforced by test); `qnx/` serves them over channel IPC and
`/dev/a2ui` with byte-identical verdicts; 107 tests green on Linux and QEMU;
99-second demo video (`demo/render-video.py`); final codelab (`codelab/`) and
submission package (`docs/SUBMISSION.md`, `docs/CATEGORY-STRATEGY.md`).
Sprint plan: `docs/PRD-A2UI-QNX-HACKATHON.md`. License: Apache-2.0.
