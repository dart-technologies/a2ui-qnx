# BOTOPIA submission — Dart Technologies

**For Mike’s Sunday 1 PM ET review. Mike submits externally.** The requester declared the current `botopia` heads final and authorized verification before the originally scheduled Saturday 10 PM ET freeze. Every result below is simulated or emulated; none establishes performance or safety on a physical vehicle or constitutes certification.

## 15-second assurance summary

> Across 140 frozen scenarios and 2,312 evaluations, held-out matches rose from 234/287 to 235/287. Three defects were fixed. Final heads passed with an in-process pin override. Last counted: $46.83 of $5,000. Simulated and emulated only.

### Baseline vs. final verification

The assurance baseline is the first run of the frozen suite, not the older Git implementation baseline. Its portable sources were [QNX `241a4a6`](https://github.com/dart-technologies/a2ui-qnx/commit/241a4a65e3189acb8e514936bcfa1ca4046a2ec8) and [AAOS `b73411b`](https://github.com/dart-technologies/aaos-car-libs/commit/b73411bf2130c4f759c25cc5e14b512474a933f0).

| Measure | Recorded assurance baseline | Declared-final `botopia` |
| --- | --- | --- |
| Exact source commits and run time (UTC) | See linked baseline [portable](../assurance/results/baseline_results.json) and [native](../assurance/results/baseline_qnx_native.json) evidence | [QNX `9e57132d96cf72df11415a9beb592dd0945e8b41`](https://github.com/dart-technologies/a2ui-qnx/commit/9e57132d96cf72df11415a9beb592dd0945e8b41) · [AAOS `8b7d967a615f03605835caf6b77da8d5d55e501b`](https://github.com/dart-technologies/aaos-car-libs/commit/8b7d967a615f03605835caf6b77da8d5d55e501b) · portable/JVM run started 2026-12-12 23:36:23 UTC |
| Frozen main: 110 scenarios; 2,025 evaluations | 1,973/2,025 oracle matches | 1,975/2,025 oracle matches |
| Frozen held-out: 30 scenarios; 287 evaluations | 234/287 (81.5%) oracle matches | 235/287 (81.9%) oracle matches |
| Frozen total: 140 scenarios; 2,312 evaluations | 2,207/2,312 oracle matches; 118 pairwise parity divergences | 2,210/2,312 oracle matches (102 raw mismatches); 114 pairwise parity divergences |
| Supplementary review: 11 scenarios; 69 evaluations | Separate from frozen totals | 69/69 oracle matches |
| Native QNX binaries in QEMU | DICE 134/134; frozen subset 58/64; endpoint 27/27 | DICE errand 37/37 and chapters 30/30 on each of Linux framed TCP, QNX channel IPC and `/dev/a2ui`; frozen subset 29/32 on each native seam; stock integration 14/14 and endpoint 27/27. Outpost Linux CTest: 32/32. |
| T3: independent 113-scenario sealed challenge; 603 supported assertions | 598/603 assertions before the trailing-NUL fix; 0 observed decision-changing failures and 0 policy fail-opens | 600/603 assertions; 112/113 scenarios on each backend. AAOS JVM: 160/161 assertions; portable bound and unbound: 220/221 each. Three assertion failures from one known expectation error; zero pairwise parity divergences. |
| Release gate (pin, manifest, portable and native checks) | Not a baseline rerun | **Final heads, in-process pin override:** `BOTOPIA release gate: PASS (0 safety failures, 222 conformance diffs)`. **Committed RC pin with final native report:** `BOTOPIA release gate: FAIL (1 safety failures, 216 conformance diffs)`. |
| AAOS JVM gate | Not a baseline rerun | PASS: 14 suites, 1,047/1,047 tests executed and passed, 0 failures/errors/skips; executed counts agree with the ledger. |
| Manual interventions during assurance execution | 0 recorded | No human edits to expectations or verdicts. Mike authorized the early final run; Devin staged the native report and selected the final source pins in process. |
| Credits | No separate baseline figure recorded | $46.83 of $5,000 last counted; not a final telemetry total |

An evaluation is one supported scenario step compared against the oracle on one backend. An AAOS JVM policy evaluation does not exercise daemon admission or framing. T3 uses literal sealed assertions, separate from the frozen oracle. The release gate distinguishes blocking policy/evidence failures from non-blocking conformance differences; a gate pass does not mean all raw oracle assertions matched. Portable regression CTest also passed 31/31.

The [committed RC configuration](../assurance/RELEASE_CANDIDATE.json) still pins QNX to `9abd616`. When supplied with the native report from `9e57132d`, the unmodified command failed only on the commit mismatch. The final-head run selected `9e57132d` in process and checked the fresh portable and QNX/QEMU reports, including all 21 required raw log hashes. No repository pin or frozen/sealed file was changed; bumping the committed pin is Mike’s call.

The QNX binary digests match the archived `9abd616` build. The same three `dice-Video-purchase` oracle differences reproduced on each native seam and were non-blocking. [Native report and raw-log bundle](https://app.devin.ai/attachments/b78ca69d-6284-4a33-910c-05ff5505384f/qnx-native-9e57132d.tar.gz) (Devin sign-in).

### Defects, fixes, and human involvement

| Genuine defect | Fix |
| --- | --- |
| Unbound QNX admission did not compare the supplied projection tag. | [QNX #20](https://github.com/dart-technologies/a2ui-qnx/pull/20) verifies it. |
| AAOS projection accepted malformed child shapes and IDs. | [AAOS #113](https://github.com/dart-technologies/aaos-car-libs/pull/113) rejects them; the frozen held-out child-ID case improved. |
| The portable parser accepted a trailing raw NUL instead of rejecting malformed JSON (T3). Both affected observations were REFUSE, not policy fail-opens. | [QNX #25](https://github.com/dart-technologies/a2ui-qnx/pull/25) rejects raw NULs. The [historical QEMU replay](../assurance/results/9abd616bcc819f29a5b9702ae23de32deac11ff3/nul-native-replay.json) covers both native seams and valid recovery controls. |

T3’s sealed `default-null-v1` assertion expects a projection without an effective catalog; the documented v1 contract instead requires a catalog for each component and both runtimes return `catalog`. All three raw failures reproduced. The repository’s verifier shim normalized JVM errors and retained every assertion, leaving the seal untouched. See the [T3 adjudication](../assurance/challenge/results/VERDICT.md) and [frozen discrepancy ledger](../assurance/DISCREPANCY_LEDGER.md), including title-derived `voicePhrase`, class-profile and Unicode-counting differences.

Manual assurance interventions are separate from product direction and approvals. Mike redirected the demo from VHAL-dependent preheat to a no-privileged-permissions errand and chose a contextual, voice-led native UI. Devin contributed the BOTOPIA integration and assurance work below on top of Dart’s existing libraries. Mike reviews and submits; no external submission is authorized here.

**Limits:** The cached clip demonstrates staged voice and emulator UI, not live model reliability, vendor bookings/charging transactions, or a production deployment. JVM/Linux assurance tests the model and portable daemon, not an Android renderer. Native evidence exercises QNX binaries under QEMU, not a physical vehicle. No claim about real-world driving safety, certification, or production latency.

## Implementation delta

| Repository and initial Git baseline | Pre-existing Dart functionality | BOTOPIA additions |
| --- | --- | --- |
| [a2ui-qnx `786f8864`](https://github.com/dart-technologies/a2ui-qnx/commit/786f8864d4dba689b181ab84c67b1335fd06c6c0) | Portable C++ policy/projection engine, framed UDS/TCP, opt-in state-bound admission, signal path, and QNX channel/resource-manager seams. The shipped vectors were pinned separately to AAOS `8c6b4c2`. | Hardened admission (tag, effective-state revision, and short TTL); operator-side signal simulation and park/drive/repark checks; DICE errand and three chapter fixtures across portable/native seams; frozen and independent sealed suites, discrepancy ledger, raw-NUL rejection, and candidate evidence pin/hash gate. |
| [aaos-car-libs `22a13c3e`](https://github.com/dart-technologies/aaos-car-libs/commit/22a13c3e8e7a2b0631485a11776ef19570ceaaef) | A2UI model, restriction/action policy, trusted actions, Host A and Host B renderers, car-ui-lib per-display restrictions, Flutter binding, gateway and conformance assets. | Host B daemon-backed render admission with local UXR veto, neutral pending/unavailable states and action rechecks; DICE contextual catalog UI, cached voice, optional live gateway, and replay tooling; stricter model input handling; imported guest-client work hardened for bounded reply framing and exact projection extraction, with JVM count/coverage gates ([AAOS #114](https://github.com/dart-technologies/aaos-car-libs/pull/114)). |

QNX stretch PRs: [#22 release gate](https://github.com/dart-technologies/a2ui-qnx/pull/22), [#23 discrepancy ledger](https://github.com/dart-technologies/a2ui-qnx/pull/23), [#24 T3](https://github.com/dart-technologies/a2ui-qnx/pull/24), [#25 NUL fix](https://github.com/dart-technologies/a2ui-qnx/pull/25), [#26 candidate evidence](https://github.com/dart-technologies/a2ui-qnx/pull/26), [#27 required raw logs](https://github.com/dart-technologies/a2ui-qnx/pull/27). See also the [implementation detail](BOTOPIA-DELTA.md) and [recorded evidence by PR](BOTOPIA-ASSURANCE-EVIDENCE.md).

## Demo links

- [Cached three-chapter DICE voice demo](https://app.devin.ai/attachments/ddf5db59-89f8-497e-830e-7d85419e23ce/dice-voice-three-chapters-v2.mp4) (Devin sign-in). Hudson Yards → Queens Center route, Samsung appointment/checkout preview, then parked video and nearby EV charging.
- [Three-minute presenter script](BOTOPIA-DEMO-SCRIPT.md): show the drive-state transition and action gating separately from the cached voice clip.
- [DICE chapter verdicts](botopia-qnx-equiv-dice-chapters-record.json): historical parity by scenario across Linux TCP, QNX channel IPC, and `/dev/a2ui`; separate from final verification.

## Tally form answers

The supplied [Tally form](https://tally.so/r/gb0LjK) is an application form, not a demo/evidence upload form. It contains no separate demo or verification fields. Keep this package separately available for Mike’s final submission channel.

**Company name:** Dart Technologies. **Company website:** https://dart.art/.

**What will your Bot do?** (limit: 2,000 characters)

- **Goal:** Build DICE, a standalone in-car concierge that turns voice into native, context-aware Android Automotive UI without a smartphone. Use a Queens Center errand to show a route, a booking preview and parked media/charging options.
- **Scope:** Extend Dart’s existing A2UI libraries. Use a QNX policy daemon to check generated surfaces and actions against changing driving restrictions, and make the AAOS host withhold content when it cannot obtain an admissible projection. Replay cached voice for the demo and verify policy with frozen, held-out and independently sealed scenarios on JVM/Linux and with selected QNX binaries in QEMU.
- **Business impact:** Give OEMs a way to prototype visual assistants beyond voice-only projections, with policy decisions and reproducible assurance evidence they can review independently. This is an emulator/simulator prototype, not a production safety claim.

| Remaining form field | Answer for Mike’s review |
| --- | --- |
| Your name; work email | Mike supplies submitter’s full name and company email. |
| Current job title | Mike confirms his title. |
| Years of full-time work experience; LinkedIn profile URL | Mike supplies. |
| X handle; teammates (names and work emails) | Optional; Mike supplies if desired. |
| Funding raised | Mike selects the applicable published bracket. |
| US-based? Which city? | Mike confirms; the NYC demo setting does not establish applicant location. |
| How did you hear about BOTOPIA? | Mike selects. |
| Age (18+); CAPTCHA | Mike completes these himself. |
