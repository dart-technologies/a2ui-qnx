# Specialist workstreams

The Product Engineer Bot owns prioritisation, integration into `hardening`,
and final acceptance. Each workstream has an implementer and a separate
verifier: the verifier writes or reviews the acceptance suite and is not the
author of the change. Results are recorded at an exact commit with toolchain
versions, commands, raw output and hashes. No workstream touches the frozen
assets in [REBASELINE.md](REBASELINE.md#0-frozen-asset-protection), production
systems, real vehicle actuators or unrelated credentials.

## Sequencing

| Phase | Workstreams | Exit gate |
| --- | --- | --- |
| P1 (start now, parallel) | W4 registry bound (R-06), W7 binary-hardening report (R-13), W6 hardened-suite skeleton | R-06 closed with probe evidence; Linux + QNX hardening report |
| P2 | W1 crypto design + review, W2 entropy abstraction | Signed-off design: primitive, encoding, key lifecycle, wire v2 |
| P3 | W1 implementation, W5 wire v2 clients, W3 secpol policy | Hardened profile builds; cross-language v2 conformance; QNX negative privilege tests |
| P4 | W4 overload benchmarks, W6 independent assurance, W7 Rust spike report | OEM-evaluation package with residual-risk statement |

## W1 Cryptographic architecture and token protocol

- **Scope:** R-01, R-02, R-03. Choose the MAC (keyed BLAKE2b via Monocypher,
  HMAC-SHA256, or an OEM-approved library) by review of size, QNX build,
  licence, constant-time behaviour and certification history. Define
  token v2: 256-bit key, ≥128-bit tag, constant-time verification,
  domain-separated length-prefixed encoding of version, display, state
  revision, issue time, id and projection bytes. Make bound admission
  mandatory in the hardened profile. Specify expiry, restart, eviction and
  replay semantics, and separate admission (idempotent display authorisation)
  from consequential action authorisation with daemon-side duplicate
  rejection.
- **Depends on:** W2 for key source; W5 for client rollout.
- **Deliverables:** design note, implementation behind a hardened build
  profile, KAT vectors.
- **Acceptance:** KATs; forged-tag, bit-flip, cross-display, expired,
  superseded and restart suites fail closed; independent crypto review.
- **Effort:** M (design S, implementation M).

## W2 QNX runtime entropy and lifecycle

- **Scope:** R-04, R-05. One `TrustedRandom` interface: `getrandom` on Linux,
  `getentropy` on macOS, the QNX SDP 8.0 native random service on QNX
  (evaluate readiness at early boot and BSP/hypervisor requirements). Generate
  the key in-process per boot; fail closed when the source is absent, not
  ready or reports an error. Remove `--salt` and `@DEMO_SALT@` from the
  hardened profile; confine deterministic keys to test targets.
- **Depends on:** none.
- **Acceptance:** native QNX boots of one image produce different keys; no key
  in argv, image or build output; forced-failure startup test.
- **Effort:** M.

## W3 QNX security policy and least privilege

- **Scope:** R-09, R-10, R-11, R-17. Dedicated uid/gid; `secpol` policy using
  `secpol_transition_type` and `secpol_resmgr_attach`; split initialisation
  abilities (attach `/dev/a2ui`, signal device, channel) from steady state;
  complete the drop before the first untrusted message. Linux equivalent:
  private runtime directory, SO_PEERCRED allow-list for signal producers.
  Refuse demo flags during hardened daemon argument parsing and exclude their
  runtime wiring: Linux guards demo TCP and client snapshots under
  `A2UI_HARDENED_PROFILE`; QNX guards client snapshots under either
  `A2UI_HARDENED_PROFILE` or `A2UI_SECPOL` and has no demo TCP flag.
  Linux refusal is pinned by the hardened CTest `daemon_hardened_flags`
  (`tests/test_daemon_hardened_flags.py`).
- **Depends on:** W7 (QNX build flags), access to the QNX Outpost.
- **Acceptance:** native QNX negative tests (filesystem access, privilege
  reacquisition, restricted services fail) with the full functional suite
  still passing; Linux unauthorised-producer test.
- **Effort:** L.

## W4 Resource bounds, concurrency and availability

- **Implementation and Linux evidence:** [AVAILABILITY.md](AVAILABILITY.md).
- **Scope:** R-06, R-07, R-08, R-14. Audit allocations, parser budgets,
  registry partitions, client identifiers, frame lengths, queues and
  concurrent execution. Add global ceilings beside per-transaction and
  per-display limits; evaluate bounded worker pools, per-peer fairness, rate
  limits and recovery. Measure memory, CPU, queue depth, latency
  distribution, overload recovery, legitimate progress, and stale/unavailable
  safety behaviour, in controlled environments only.
- **Depends on:** none for R-06; QNX Outpost for R-07.
- **Acceptance:** [registry probe](evidence/registry_growth_probe.py) shows
  bounded RSS; flood/slow-client benchmarks on Linux and QNX with published
  latency budgets and recovery times.
- **Effort:** S for R-06, M overall.

## W5 AAOS, Python and Qt guest compatibility

- **Scope:** R-02, R-12. Wire schema v2 token in Java (`PolicyServiceClient`,
  `AdmitGate`, Host B render gate), Python and Qt clients; version
  negotiation window; hardened clients enable the gate by default.
- **Depends on:** W1 wire design.
- **Acceptance:** shared v2 conformance vectors pass in all three languages;
  v1 clients refuse v2 cleanly; JVM/Robolectric (with Maven mirror to avoid
  HTTP 429), Qt interop and Python interop green.
- **Effort:** M.

## W6 Independent security assurance

- **Scope:** R-15, R-16. Keep the frozen 140-scenario and sealed 113-scenario
  suites unchanged. Add versioned hardened suites: cryptographic admission,
  restart/expiry, cross-display isolation, privilege boundaries, persistent
  lifecycle, native renderer/action handling, exhaustion/recovery,
  parser/framing, concurrency and state transitions. Nightly long fuzzing;
  extended static analysis (memory operations, integer conversion,
  ownership, error paths, synchronisation) without blanket suppressions;
  SBOM for a2ui-qnx.
- **Independence:** suites are authored by a session that did not implement
  the change under test, and sealed before the implementation is merged.
- **Acceptance:** exact-commit evidence bundle with raw results, hashes,
  toolchain versions and reviewer sign-off.
- **Effort:** L (continuous).

## W7 Toolchain modernisation and Rust feasibility

- **Scope:** R-13, R-16. Explicit hardening flags (stack protector, PIE,
  RELRO/BIND_NOW, `_FORTIFY_SOURCE`) in CMake and `qnx/Makefile.qnx`,
  verified against what qcc 12.2 actually supports; CI check of produced
  binaries. Bounded Rust feasibility spike, off the critical path: QNX
  target support, FFI boundary, parser/policy port feasibility,
  qualification story, memory-safety benefit, binary size, startup,
  performance and reuse of existing corpora.
- **Acceptance:** per-binary hardening report for Linux and QNX; Rust spike
  report with an evidence-based go/no-go recommendation, no rewrite.
- **Effort:** S (flags), M (spike).
