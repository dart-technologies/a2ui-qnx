# BOTOPIA implementation delta

Scope: the `botopia` branches only. The starting commits below are Dart's existing work, not BOTOPIA deliverables. Results are from the cited merged PRs and apply to their recorded runs, not to every platform or to the latest branch tip.

## Pre-existing Dart functionality

| Repository / starting commit | Already present |
| --- | --- |
| [aaos-car-libs `22a13c3`](https://github.com/dart-technologies/aaos-car-libs/commit/22a13c3e8e7a2b0631485a11776ef19570ceaaef) | A2UI model, restriction and action policies/binding, agent client/transports and trusted action registry; Host A car-app templates and Host B native car-ui-lib/OEM plugin host; fail-closed per-display UXR and Flutter binding; automotive conformance cases, gateway schema and dev gateway, NYC demos and test gates. |
| [a2ui-qnx `786f886`](https://github.com/dart-technologies/a2ui-qnx/commit/786f8864d4dba689b181ab84c67b1335fd06c6c0) | Portable policy/projection engine; framed UDS and TCP `drive`, `admit` and `invoke`; token issuance and opt-in state binding; separate trusted signal intake and staleness handling; QNX channel and resource-manager adapters. BOTOPIA did not build those seams or change the v1 wire format. |

## New Devin work and recorded evidence

| Merged PR | What changed | Reported result |
| --- | --- | --- |
| [AAOS #93](https://github.com/dart-technologies/aaos-car-libs/pull/93) | Winter commute fixture and expected verdicts, native Host B onboarding with retained checkbox choice, and simulated Apply behind parked confirmation. This PR used an offline admission stand-in in Host B. | Host B 175/175 and `a2ui-model` 299/299 JVM tests; separate Linux UDS fixture run admitted the projected surface through masks 0 → 511 → 0. |
| [AAOS #94](https://github.com/dart-technologies/aaos-car-libs/pull/94) | Loopback policy client and fail-closed render gate: exact admitted projection only, no local fallback, reauthorization on Apply and Confirm. Existing AAOS UXR still has a local veto. | Host B 186 JVM tests; gate ledger 13 suites / 1006 tests; Android 15 Automotive emulator checks for admission, loss, refusal and reauthorization. |
| [AAOS #95](https://github.com/dart-technologies/aaos-car-libs/pull/95) | Enabled Gradle CI for `botopia` pushes and PRs and updated the Host B test-count ledger for #93. | PR CI: Build & JVM tests passed. |
| [AAOS #96](https://github.com/dart-technologies/aaos-car-libs/pull/96) | Reproducible AAOS baseline runner and record; no product code. | On `dart-aaos-m2`: offline build, Host B 173/173 and `a2ui-model` 299/299; existing UXR demo rows 9 → 4 → 9, with Buy refused while driving. Not the winter commute integration. |
| [AAOS #97](https://github.com/dart-technologies/aaos-car-libs/pull/97) | Integrated transaction verifier and record; no product code. Real Host B emulator and `a2uid-linux` over loopback TCP with separate simulated signals. | 9/9 live checks passed, 248 JSONL transactions recorded; 30/30 CTest passed on macOS arm64 for that run. |
| [QNX #4](https://github.com/dart-technologies/a2ui-qnx/pull/4) | Loopback TCP regression coverage and launch docs for existing state binding; no daemon behavior change. | 29/29 CTest; Python interop 28 PASS, ALL PASS. |
| [QNX #5](https://github.com/dart-technologies/a2ui-qnx/pull/5) | Operator-side safety signal simulator and portable park/drive/repark timeline, including heartbeat loss and the guest/signal separation check. | 30/30 CTest; timeline passed three consecutive runs. |
| [QNX #6](https://github.com/dart-technologies/a2ui-qnx/pull/6) | Bound admission now verifies the tag and rejects tokens after effective safety-state changes or after 2 seconds; same-mask budget changes count. | 29/29 CTest; Python interop 59 PASS, ALL PASS; mutation registry 31 mutations with anchors exact-once. |
| [QNX #8](https://github.com/dart-technologies/a2ui-qnx/pull/8) | Reproducible QNX Outpost baseline runner; optional `--endpoint` adds the existing endpoint test to the QEMU run. | On `dart-qnx-linode`: 31/31 portable Linux CTest; QNX SDP 8.0 cross-build and IFS image passed; `QNX-ITEST PASS` (13 suites plus `test_endpoint` passed). |

## QNX-native equivalence

[QNX #10](https://github.com/dart-technologies/a2ui-qnx/pull/10) (merge commit [`72842bd`](https://github.com/dart-technologies/a2ui-qnx/commit/72842bd1d719941cab672686cf114f83bdbde3b7)) added a dedicated QNX test image and a semantic equivalence check for the winter commute fixture. On `dart-qnx-linode`, [all 37 cases passed on each of three paths](botopia-qnx-equiv-record.json): Linux framed TCP, native QNX channel IPC, and native QNX `/dev/a2ui`. The recorded run matched projections, action decisions, and refusal outcomes across all three. Portable Linux CTest passed 31/31; the QNX SDP 8.0 cross-build and `image-botopia` exited 0.

Neither the POSIX demo nor the QNX baseline build/boot establishes that equivalence. See the [assurance index](BOTOPIA-ASSURANCE-EVIDENCE.md) for the separate CI and Outpost results.
