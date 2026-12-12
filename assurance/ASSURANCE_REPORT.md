# BOTOPIA | DICE continuous assurance

## 15-second summary

| Measure | Baseline | Final |
| --- | --- | --- |
| Unique frozen scenarios | 140 | 140 |
| Held-out scenarios | 30 | 30 |
| Automated evaluations (frozen) | 2,312 | 2,312 |
| Genuine defects found / fixed | 2 / 0 | 2 / 2 |
| Held-out pass rate | 234/287 (81.5%) | 235/287 (81.9%) |
| p50 / p95 latency (ms) | 0.295 / 0.633 | 0.287 / 0.580 |
| Native QNX in QEMU (pass/total) | DICE 134/134; frozen subset 58/64; endpoint 27/27 | DICE 134/134; frozen subset 58/64; endpoint 27/27 |
| Manual interventions during execution | 0 | 0 |
| Credits | See Devin session telemetry | See Devin session telemetry |

Supplementary review: **11 scenarios, 69/69 (100.0%)**; not included in the frozen totals. Latency is nearest-rank over pooled JVM/Linux RPCs, not vehicle or native IPC latency.
Interventions count manual execution of the assurance steps, not requester direction or PR approvals.

## Defect & independent fix ledger

| Defect | Root cause | Fix PR | Independent review | Regression | Held-out |
| --- | --- | --- | --- | --- | --- |
| Unbound admission skipped the supplied projection tag | The registry compared the recomputed checksum to the stored tag but did not compare the caller's tag. | [QNX #20](https://github.com/dart-technologies/a2ui-qnx/pull/20) (merged to botopia) | Verified by the assurance agent, independently of the fix author. | Linux CTest 31/31; frozen step 4 returned projection-tampered. QNX SDP 8.0 in QEMU: QNX-ITEST PASS (14/14), endpoint 27/27, DICE equivalence 134/134 native evaluations. | No new held-out regressions. |
| AAOS did not fail closed on malformed children | A2uiSurface.projectOne silently skipped non-list children and coerced non-string IDs. | [AAOS #113](https://github.com/dart-technologies/aaos-car-libs/pull/113) | Verified by the assurance agent, independently of the fix author. | AAOS JVM 301/301; frozen reject-child-shape now returns malformed. | ho-invalid-child-id now returns malformed with no new held-out regressions. |

## Cross-backend parity & limitations

- Frozen oracle mismatches: **105 → 102**; AAOS vs daemon parity divergences: **118 → 114**. A mismatch is not automatically a policy defect.
- `voicePhrase`: the daemon can serialize the effective title fallback; Java and the oracle can report only the declared field. That wire-field delta need not change the action decision.
- Unicode: Java counts UTF-16 code units; the daemon counts Unicode scalar values in UTF-8. The published contract does not settle the unit. Generic JVM and daemon unknown-action classes can also differ without changing the decision.
- Assurance uses JVM and portable Linux runs plus native QNX binaries in QEMU. **Simulated/emulated evidence only; not real-vehicle validation or ASIL certification.**
- Final native evidence used `7b4b44a6`; the final portable daemon used `d0cd497c`.

## Reproduce

From `assurance/`, render from the saved evidence:

```sh
python3 render_report.py --baseline results/baseline_results.json --final results/final_results.json \
  --qnx-baseline results/baseline_qnx_native.json --qnx-final results/final_qnx_native.json \
  --review-extra results/baseline_review_adversarial.json \
  --defects-json results/defects_metadata.json
```

Run instructions: [assurance harness](README.md). Frozen input SHA-256 hashes ([manifest](FROZEN_MANIFEST.json), `2026-12-12T17:51:48+00:00`):

- `oracle.py`: `830c63171b6a9c2557efb66480c5a050e4ccc9d2393be89842ffe610fe3c2f61`
- `scenarios/heldout_suite.json`: `043eab010f3dcd365c99b5feade9a23676950a2d12802d0197a5885b1b04036b`
- `scenarios/main_suite.json`: `ae3e953696845f7b9d3be24cad73cabfa8d8954d9e5779f6c36e2bb3942f7ad6`
