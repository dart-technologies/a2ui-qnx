# BOTOPIA DICE implementation delta

Scope: `botopia` only. The original baselines below are pre-existing Dart work. BOTOPIA’s active candidate is DICE; Winter Commute and the earlier DICE errand scenario remain historical regressions in the [assurance index](BOTOPIA-ASSURANCE-EVIDENCE.md).

## Pre-existing Dart functionality

| Baseline | Already present |
| --- | --- |
| [a2ui-qnx `786f8864`](https://github.com/dart-technologies/a2ui-qnx/commit/786f8864d4dba689b181ab84c67b1335fd06c6c0) | Portable policy and projection engine, framed UDS/TCP `drive` / `admit` / `invoke`, opt-in state-bound admission, trusted-signal intake and staleness handling, QNX channel and resource-manager seams. The hackathon submission and stock QNX image are unchanged. |
| [aaos-car-libs `8c6b4c2`](https://github.com/dart-technologies/aaos-car-libs/commit/8c6b4c2336d2c7235ecec9d59706f8419c899b6b) | Original [QNX vector pin](../UPSTREAM.md). Core A2UI model and restriction/action policy, agent/gateway tooling, native Host B, per-display UXR and existing automotive conformance data predate DICE. The actual AAOS BOTOPIA branch started later at [`22a13c3e`](https://github.com/dart-technologies/aaos-car-libs/commit/22a13c3e8e7a2b0631485a11776ef19570ceaaef); changes between the pin and that branch point are not BOTOPIA contributions. |

## BOTOPIA additions

| Area | New work |
| --- | --- |
| AAOS Host B policy | The BOTOPIA loopback client gates render on exact admitted bytes, retains the local UXR veto and rechecks actions. DICE adds neutral pending vs. unavailable states; loss never falls back to a local dashboard. |
| AAOS DICE | Bundled data and Host B layouts grew into three contextual chapters: route preview, Samsung booking, and parked media/charging. Cached voice beats expand into host-owned read-only chapters. The host case picker enables simulated checkout with policy before the dialog and again on confirmation; movement dismisses confirmation and stops video. |
| Voice and gateway | DICE adds `/v1/dice`, cached beats, host speech input and pause detection, and the optional live contributor path with bounded output and a spoken holding line. The release demo uses cached beats, not a live-model benchmark. |
| QNX assurance | BOTOPIA hardened opt-in admission with tag verification, effective-state revision and a two-second lifetime; added a separate signal simulator and repeatable baseline harnesses. DICE adds chapter vectors, Linux regression coverage and a three-path verifier. Its larger serial buffer is only in the BOTOPIA QEMU image; it does not change v1 framing or policy rules. |

The [DICE chapter record](botopia-qnx-equiv-dice-chapters-record.json) verifies projections, admission, and policy outcomes across the portable and two native seams; see the [assurance index](BOTOPIA-ASSURANCE-EVIDENCE.md) for actual results and limits.
