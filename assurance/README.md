# DICE policy assurance baseline

From the `a2ui-qnx` root on the assurance branch:

```sh
cmake -S . -B build && cmake --build build -j8
cd assurance
PYTHONDONTWRITEBYTECODE=1 python3 run_assurance.py --out results/baseline_results.json
```

The manifest records the pre-remediation freeze. `generate_scenarios.py` is a
one-time generator: in a checkout with no manifest, it writes both deterministic
suites and timestamps their hashes and the oracle hash. It will not replace a
freeze. `run_assurance.py` verifies the hashes before running; use a new output
path for post-fix results. `--strict` writes results but exits 1 on oracle
mismatches. A normal run records baseline failures without treating them as a
broken harness.

Run the supplementary review suite separately:

```sh
PYTHONDONTWRITEBYTECODE=1 python3 run_assurance.py --extra-suite scenarios/review_adversarial.json \
  --out results/baseline_review_adversarial.json
```

The supplementary suite is not part of the freeze. It covers repeated IDs
within a versioned component-update batch, daemon projection and frame
boundaries, and rapid state changes on the daemon side of the renderer gate.
It does not execute a renderer, a guest SDK's projection extractor, or
multiple lifecycle messages against a persistent surface. For the wire probes,
projection issuance is setup and only the admission or framing response counts.

The runner defaults to the adjacent `aaos-car-libs` checkout and the Outpost
`tools/` install: Temurin 21, the API 37 platform (`android.jar` and
`optional/android.car.jar`), AndroidX `annotation-jvm:1.11.0`, Kotlin
`kotlin-stdlib:2.1.20`, and Gson 2.14.0 (the cached Gradle dependency or
`assurance-jvm-deps/gson-2.14.0.jar`). `--help` lists path overrides.
The runner recompiles the model sources with the CLI; there are no AAOS edits,
Gradle tasks, Android emulator, or real vehicle requirements.

Each counted evaluation is one parsed result for a distinct
`(scenario, reading or operation step, backend)` compared with the oracle.
Signal setup/acks and waits are not counted. AAOS has no daemon admission
operation, so only the two daemon configurations run `admit`. Parity counts
compare AAOS against each daemon configuration separately; an identical delta
on both daemon configurations counts as two pairwise comparisons. Timing is
nearest-rank p50/p95/max over end-to-end JSONL/UDS request-response times on
this machine; it excludes compilation, device rendering, signal setup, waits,
and real vehicle latency.

Contract and scope:

- Catalog expectations come from `a2ui-automotive/conformance/automotive.yaml`.
  Use `docs/WIRE-SCHEMA.md` for signal and admission semantics, and
  `schemas/action-classes-v1.json` for action class vocabulary.
- The Java adapter uses the generic `a2ui-model` classifier and typed message
  processor, not the gateway transport, trusted handler registry, or DICE
  Android host. Its JSON parser checks the shared harness input shape. Unknown
  class fallback is profiled explicitly (generic AAOS is consequential;
  trusted/daemon is destructive), so that expected class-only parity deltas do
  not count as oracle failures.
- The contract does not specify a Unicode counting unit. The frozen oracle
  uses Unicode scalar units; UTF-16/scalar deltas show parity differences,
  not automatically Dart policy defects.
- `invoke` is a class/decision query, not execution and not admission.
  The token authenticity test changes a tag on a token locally issued by the
  baseline daemon; it does not compute or recover a daemon secret.
- The held-out input families are isolated from main inputs and are first
  evaluated against the untouched baseline. Keep tuning against the main
  suite only. `results/baseline_results.json` covers portable Linux and the
  JVM; `results/baseline_qnx_native.json` separately records the QNX SDP 8.0
  guest runs in QEMU, including DICE equivalence, the frozen subset, and the
  stock endpoint test. Neither is real-vehicle testing or certification.
