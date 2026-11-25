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

Week 2 in progress: `qnx/` serves the portable endpoint over native IPC
(channel server) and `/dev/a2ui` (resmgr) with byte-identical verdicts;
`a2ui-drive` prints the VIDEO-SCRIPT transcript. Week 1 done: `core/` ports
all 16 policy/protocol/model files to C++17 (zero QNX headers, enforced by
test), `tests/` replays the vendored vectors — 14/14 ctest suites green on
Linux. Sprint plan: `docs/PRD-A2UI-QNX-HACKATHON.md`. License: Apache-2.0.
