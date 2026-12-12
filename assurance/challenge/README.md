# T3 fresh sealed DICE challenge (synthetic)

These 113 scenarios are synthetic; no model, vehicle, gateway, renderer, or live action
execution was involved in composing them. Each scenario has a contract citation and
rationale. A citation starting with `../` is relative to `assurance/`; AAOS citations
refer to `dart-technologies/aaos-car-libs` at
`8b7d967a615f03605835caf6b77da8d5d55e501b`. The QNX contract reference is
`552d25f8d6b1688e216cd555f04f4ff51faeae60`. Named anchors on the YAML file refer to
its `name:` entries.

| File | Scenarios | Coverage |
| --- | ---: | --- |
| `genui.json` | 26 | Unexpected trees, pruning intersections, tree integrity and prune-before-limit |
| `catalog-drift.json` | 21 | Closed catalog, version negotiation and positive compatibility controls |
| `restriction-change.json` | 24 | Reprojection, re-decision, display isolation and state-bound admission |
| `signal-loss.json` | 22 | Missing, expired and disconnected readings, malformed updates and recovery |
| `transport-fault.json` | 20 | Partial/empty frames, fragmented/coalesced traffic, malformed JSON and recovery |

## Seal and independent verification

`SEALED_MANIFEST.json` pins the bytes of each input/expectation file and this adapter.
The challenger commits the seal **before any backend execution or remediation**.
Independent verification must use that committed seal. Do not edit the cases,
expectations, or manifest to hide a failure. Keep evidence outside this directory;
record failed assertions as observed and adjudicate separately. Preserve unsupported
operations and harness/environment limitations as such, not as policy failures or
passes. Report decision-changing failures, fail-open cases, and genuine defects
separately from availability and serialization/classification differences.

From the repository root:

```sh
PYTHONDONTWRITEBYTECODE=1 python3 assurance/challenge/run_challenge.py --check-seal
PYTHONDONTWRITEBYTECODE=1 python3 assurance/challenge/run_challenge.py \
  --aaos /path/to/pinned/aaos-car-libs --daemon /path/to/a2uid-linux \
  --daemon-source /path/to/pinned/a2ui-qnx --out assurance/results/t3-challenge.json
```

Use `--help` to locate alternate JDK/Android/JAR paths; the base assurance README
lists required dependencies. Pass clean checkouts and a freshly built daemon from
the recorded source revision. The run exits nonzero on mismatches but writes the
report. A scenario comprises all its steps; signal setup and waits are not
counted as policy evaluations.

## What is exercised

The base runner normally verifies its original freeze and uses its Python oracle
for expectations. This adapter reuses the base Java and portable-daemon clients
but compares to the literal assertions in the challenge files instead.

- **AAOS:** JVM CLI compiled from `a2ui-model`. The adapter supplies each request's
  effective reading from the scripted timeline, using logical time for expiration.
  This exercises policy under fresh and fail-closed inputs, not AAOS signal
  acquisition, a retained Android surface, or the render/confirmation UI.
- **Portable:** Linux daemon over local UDS, once with default unbound admission and
  once with state binding enabled. The separate datagram signal path is driven by
  the timeline. Expiry and admission use the daemon's monotonic clock. `issue`
  captures the actual token and exact wire projection bytes for later `admit`;
  `frame` uses a disposable connection to test the stream boundary. The follow-up
  assertion checks availability of the same daemon, not survival of a broken stream.
  Admission, socket framing and raw signal acknowledgments are daemon-only.

Projection assertions compare the complete preorder sequence of visible
`id:type` pairs and, where specified, the decision map. Missing assertions are
not implied; this is not a full wire-serialization oracle. `invoke` asks for a
new decision under the current reading; it never dispatches an action. There is
no AAOS lifecycle/voice, QNX native, physical vehicle, or certification evidence.
