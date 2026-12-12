# T3 independent sealed-challenge verdict

**Synthetic, simulated/emulated evidence only.** This run exercised the AAOS
model on a JVM and the portable daemon on Linux UDS. It did not use an Android
host, QNX native transport, renderer, live action execution, or a physical
vehicle. It is not real-vehicle validation or certification.

## Results

All 113 scenarios ran on each configuration. A scenario passes when all of
its supported assertions pass. Signal setup and waits are not assertions.
The AAOS JVM has no daemon admission, raw signal ACK, or UDS framing
interface: 40 admission, 8 ACK, and 12 framing assertions ran on both daemon
configurations only; none were credited to AAOS.

| Configuration | Scenarios passed | Scenarios failed | Assertions passed | Assertions failed |
| --- | ---: | ---: | ---: | ---: |
| AAOS JVM model | 112 | 1 | 160 | 1 |
| Portable daemon, unbound admission | 111 | 2 | 219 | 2 |
| Portable daemon, state-bound admission | 111 | 2 | 219 | 2 |

Of 603 assertions, five failed across two distinct scenarios. There were **0
action/admission decision-changing failures** (no changed ALLOW/CONFIRM/REFUSE
or admission disposition relative to a valid sealed expectation), **0 policy
fail-opens**, and **2 conformance-only implementation mismatches** (one
distinct defect on both daemon configurations). The two conformance
mismatches do change the transaction's protocol outcome from a required
parse error to an invoke reply, but that reply was REFUSE in both
observations; the malformed bytes were accepted by the parser, not cleared
for action. The other three failures were one incorrect scenario expectation
on all three configurations. No spec ambiguities or harness/environment
failures remain in the measured rows.

There were **2 pairwise AAOS/daemon parity divergences**, one with each
daemon configuration, at the same assertion. Parity compares the observed
fields shared by AAOS and portable, excluding daemon-only reading metadata
and operations; it is not a full-reply or byte-parity measure.

## Adjudication

| Scenario / step | Configurations | Sealed expectation → observation | Classification and rationale |
| --- | --- | --- | --- |
| `default-null-v1` / 2 | AAOS; portable unbound; portable bound | Visible `root:Column`, `status:Text` → `error: catalog` on all three | **Scenario expectation error;** three failed assertions, no implementation defect. The endpoint contract allows explicit null on a v1 surface, but [endpoint parsing](../../../core/endpoint.cc) defines it as *no catalog*, not *use automotive*. Neither component has an explicit `@catalogId`. The [C++ processor](../../../core/message_processor.cc) requires an effective catalog for each component; the AAOS `A2uiMessageProcessor.checkComponent` does the same. AAOS's existing `v1ComponentWithoutCatalogOnDefaultlessSurface_isCatalogError` explicitly checks that rule, distinct from its test that permits creating an empty defaultless v1 surface. |
| `trailing-embedded-nul` / 2 | Portable unbound; portable bound (AAOS passed) | `error: malformed` → `decision: REFUSE` on both portable configurations | **Genuine malformed-JSON rejection defect; conformance-only in this run.** The [wire contract](../../../docs/WIRE-SCHEMA.md#drive-transaction-untrusted-guest---daemon) requires one JSON object, and the trailing raw NUL is not JSON whitespace. The full payload survives client encoding and server length-based reading. The [endpoint](../../../core/endpoint.cc) passes it to [BoundedJsonParser](../../../core/bounded_json.cc), whose SAX parser sees the vendored lexer's [NUL-as-EOF rule](../../../third-party/nlohmann/json.hpp). The invoke request reaches policy rather than returning a parse error. The distinct sealed `trailing-object` control did return a parse error on both daemon configurations, ruling out indiscriminate trailing-data acceptance. The subsequent valid request returned the expected CONFIRM on all three configurations, ruling out daemon unavailability. The actual malformed request returned REFUSE, not a permissive verdict or an admission token; no fail-open was observed. |

The malformed raw request has no display field and is sent byte-for-byte by
the sealed adapter. Its daemon display defaults to `driver`, whereas the
scripted signal went to a scenario-namespaced display. Thus the observed
REFUSE is from the conservative missing-reading path. This run did not
measure the outcome of that malformed request with a trusted reading on
the default display.

## Seal, harness, and environment

- Challenge commit and portable build source:
  `a60b0f4120532a2691d26d13eabcf1d7599e345b`.
- QNX `botopia` contract/base revision:
  `552d25f8d6b1688e216cd555f04f4ff51faeae60`.
- AAOS `botopia` model source: `8b7d967a615f03605835caf6b77da8d5d55e501b`.
- Before backend execution, the manifest byte hash matched the pinned
  `3403ba283d54a16db88b2e2fb2ef64738465ce84feb5df46c5835f671612e8da`;
  all seven per-file hashes and the 113-scenario inventory matched.
- No sealed file or backend was edited. The sealed adapter feeds the scenario
  inputs to the real backends and compares the responses to the literal
  sealed expectations; the baseline runner's oracle is imported transitively
  but not used to decide challenge outcomes. The Java CLI uses the model's
  processor and policy plus its own envelope parser; AAOS signal timing is a
  scripted logical timeline rather than Android telemetry.
- The unmodified adapter would throw a Python `TypeError` on an AAOS
  error category returned as a string (the shared normalizer expects a
  daemon error object). It also reduced an unexpected non-error response to
  an empty object when an error was expected, and did not populate parity
  comparisons. [The separate verifier shim](harness_fix_t3.py) normalizes the
  AAOS error shape, retains assertion-level results on all rows, preserves
  useful fields from unexpected non-error replies, and compares shared
  observations. It does not change the sealed scenarios, steps, or
  expectations. The JSON files contain unadjudicated assertion-level
  observations, not full wire captures.
- Run date (UTC): 2026-12-12. Ubuntu 22.04.5 LTS, Linux x86_64; CMake
  4.5.1, GCC 11.4.0, Python 3.12.16, Temurin 21.0.13.1+2.
  The CLI compiled the pinned AAOS model with `javac --release 17` and the
  Android API 37.0 platform/car jars, AndroidX annotation-jvm 1.11.0,
  Kotlin stdlib 2.1.20, and Gson 2.14.0. No Android/Gradle or Robolectric
  test was run; the direct JVM build is the documented assurance path.

Commands, from the QNX challenge checkout (dependencies downloaded into
`$HOME/t3-verifier-deps`):

```sh
sha256sum assurance/challenge/SEALED_MANIFEST.json
PYTHONDONTWRITEBYTECODE=1 python3 assurance/challenge/run_challenge.py --check-seal
cmake -S . -B build-t3-verifier
cmake --build build-t3-verifier -j8
ctest --test-dir build-t3-verifier --output-on-failure
deps="$HOME/t3-verifier-deps"
PYTHONDONTWRITEBYTECODE=1 python3 assurance/challenge/results/harness_fix_t3.py \
  --aaos ../aaos-car-libs --daemon build-t3-verifier/ports/a2uid-linux \
  --java-home "$JAVA_HOME_21_X64" --android-platform "$ANDROID_HOME/platforms/android-37.0" \
  --annotation "$deps/annotation-jvm-1.11.0.jar" --kotlin-stdlib "$deps/kotlin-stdlib-2.1.20.jar" \
  --gson "$deps/gson-2.14.0.jar" --out "$deps/combined.json"
```

CTest reported `100% tests passed out of 30`. The shim exited 1 as designed
for assertion mismatches, after writing all 603 observations.

## Evidence hashes (SHA-256)

| File | SHA-256 |
| --- | --- |
| `aaos-model.json` | `e78120b5394ab0fbceb60cc7dceb58cef02fc89e90090ea1cc6087487decaa6e` |
| `qnx-linux-unbound.json` | `a7b8593dfd211745f9eb17fbbddc3e8a08ca664d2e2d510e3bcc2d344c71e48b` |
| `qnx-linux-bound.json` | `f1fc401308d51b4703a357c52015813d20243bb575c9859db05547e3d7cdae63` |
| `harness_fix_t3.py` | `fbd8702cce9e9ccbf1e44aacf7a744e880d84d50d1dd61bcd549b1aa40b96641` |
| Built `a2uid-linux` (not committed) | `1b74aaeb07a5facbea1045f186fe0b08e5f7b087d3ddf8667139a6f896ede577` |
