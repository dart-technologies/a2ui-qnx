# BOTOPIA DICE — release candidate 2

**Proposed tag:** `botopia-rc.2` on `a2ui-qnx` `botopia`, after review and Mike’s approval. This package creates no tag or release and makes no external submission.

| Repository | Product snapshot |
| --- | --- |
| `a2ui-qnx` | [`466979136fdfb569356b036161014712edb88fb3`](https://github.com/dart-technologies/a2ui-qnx/commit/466979136fdfb569356b036161014712edb88fb3) |
| `aaos-car-libs` | [`cad8f2f52d108f0e45ae26c813c6b81fe12a7c99`](https://github.com/dart-technologies/aaos-car-libs/commit/cad8f2f52d108f0e45ae26c813c6b81fe12a7c99) |

## What ships in this candidate

- **DICE replaces the Winter Commute demo.** Host B presents a route map, Samsung appointment and checkout preview, and parked video followed by EV charger comparison. Bundled voice beats work without a live model and are read-only. The host case picker enables simulated checkout and playback; checkout needs fresh policy on tap and confirm, and motion closes the dialog and stops video.
- **Policy-gated rendering and actions.** The daemon admits only a valid projection for the current state; the app renders that projection without a local fallback. It shows a neutral updating state while admission is pending and an unavailable state on service loss or stalled refresh. Bound admission rejects stale state as well as tampering; AAOS retains its own restrictions veto.
- **Recorded DICE assurance.** [The chapter record](botopia-qnx-equiv-dice-chapters-record.json) contains 30 matching normalized policy cases on each of Linux framed TCP, QNX channel IPC and `/dev/a2ui`. This is separate from the AAOS cached voice take and does not test the AAOS UI on QNX.

## Review packet

- [Implementation delta](BOTOPIA-DELTA.md): pre-existing Dart work at the original pins vs. BOTOPIA additions.
- [Three-minute demo script](BOTOPIA-DEMO-SCRIPT.md): route map → Samsung booking → parked video and EV charging.
- [Continuous-assurance index](BOTOPIA-ASSURANCE-EVIDENCE.md): actual merged PR CI, historical and current records, [cached voice take](BOTOPIA-ASSURANCE-EVIDENCE.md#external-artifacts), and [one-command checks](BOTOPIA-ASSURANCE-EVIDENCE.md#reproduce).

All safety readings and trip, booking and charging data shown here are simulated or illustrative. The package makes no ASIL or certification claim.
