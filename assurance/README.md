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

## Release gate

From the repository root:

```sh
python3 assurance/release_gate.py --out-dir build/botopia-release
```

By default the gate reads `RELEASE_CANDIDATE.json` (full lowercase QNX and AAOS
commit IDs) and checks all three reports under `results/<qnx-commit>/`:
`final_results.json`, `final_review_adversarial.json`, and `final_qnx_native.json`.
To select a new candidate, commit its source pins and fresh reports together.
Generate the portable reports with `run_assurance.py` (normal run and
`--review-adversarial`, respectively); use native recordings from the same
QNX commit. Candidate mode requires a hash entry for each log in the committed
`requiredNativeRawLogs` list and checks the SHA-256 of every log listed in the
native report, resolving paths relative to that report. Missing reports, log
entries or files, and pin or hash mismatches fail closed.

The 9abd616 evidence directory also includes `nul-native-replay.json`.
On both the QNX channel and resource manager, a raw trailing NUL returned
`malformed`, while escaped `\u0000` and the next valid request were processed.
The replay records the raw request and response bytes in Base64.

Use `--rc1` to verify the original pinned recordings in `results/`. In either
mode, `--portable`, `--review`, and `--native` can select alternate report files
but cannot override the selected source pins. The gate verifies the frozen
manifest and its inputs against their SHA-256 digests, checks the manifest
embedded in each report and the review-suite hash, and matches each report's
recorded source commits against its release pins. It does not build or rerun
the backends, or independently attest how a recording was produced.

The gate exits 1 for safety or evidence-integrity failures, writing
`release-gate.json` and `release-gate.md` even on failure. Decision, admission,
error, action class (against the backend's oracle), projection structure, and
native DICE equivalence mismatches block the release. Projection text-only
differences (including `voicePhrase`) and parity-only consequential vs.
destructive class differences are reported separately and do not block it.
Passing means the supplied **simulated/emulated evidence** passed the checks,
not that the current checkout was exercised or that a vehicle was validated.
The CLI regression tests run via CTest as `botopia_release_gate`.
