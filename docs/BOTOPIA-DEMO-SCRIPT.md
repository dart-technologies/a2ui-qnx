# BOTOPIA demo: DICE errand concierge

**Run DICE:** On AAOS, build and install the Host B debug APK and use
`python3 scripts/botopia-integrated-transaction.py <out> --scenario dice --a2ui-qnx <qnx-checkout>`
from the AAOS repo. The verifier starts the portable daemon with `--admit-bind-state` and runs
the separate operator simulator. No phone, live speech, network model, VHAL permissions or vehicle
writes are needed. ETA and arrival are simulated; Start trip shows route context, not turn-by-turn
navigation.

| Beat | Show and explain |
| --- | --- |
| Plan (parked) | “I'm at Hudson Yards and need to run an errand at Queens Center.” DICE assembles native route and store rows from bundled errand data and the A2UI catalog; the driver can open store details and add a stop. |
| Depart | Tap **Start trip**; the proposal changes to “En route” and is admitted again. The operator, not the proposal, supplies the driving signal. |
| Drive | Only the brief trip summary remains. Show the mask and admit verdict: the Dart Automotive Agent Policy Runtime pruned the same rich proposal before Host B rendered it. |
| Repark | Show **Arrived: Queens Center** after fresh admission. Open **Target**, add the stop, and save the list with fresh confirmation; all actions are local demo intents. |
| Assurance | Show the stale-signal and service-loss verdicts and the reduced/withdrawn UI. Dart Continuous Assurance records the trace; this AAOS run uses the portable daemon, not the QNX runtime. The separate [DICE equivalence record](botopia-qnx-equiv-dice-record.json) verifies backend policy parity, not the AAOS UI on QNX. |

Portable regression: `ctest --test-dir build -V -R '^(guest_python_interop|safety_signal_sim_timeline)$'`.
On `dart-qnx-linode`, the DICE fixture passed 37 cases on each of Linux framed TCP, QNX
channel IPC, and QNX `/dev/a2ui`, including the park → drive → repark arc and fail-closed admission.
To reproduce, build the Linux daemon and `image-botopia` as described in
[Assurance Evidence](BOTOPIA-ASSURANCE-EVIDENCE.md), then run from the repository root:

```bash
python3 scripts/botopia-qnx-equiv.py --fixture dice-errand \
  --linux-bin build/ports/a2uid-linux --qnx-ifs images/x86_64-qemu-botopia.ifs \
  --out /tmp/botopia-qnx-equiv-dice-record.json
```

The [contextual chapter equivalence record](botopia-qnx-equiv-dice-chapters-record.json)
covers Route, Arrival and Charge on those same three backends. The fixtures pair the
[AAOS recording beats](https://github.com/dart-technologies/aaos-car-libs/blob/cad8f2f52d108f0e45ae26c813c6b81fe12a7c99/docs/botopia/dice-contextual-beats.json)
with the host-expanded local `DiceChapter.compose(true, false)` proposals (before any
reservation). The raw voice handoff is not a daemon request. Route and Charge have no
checkout; Arrival checkout requires confirmation parked and is refused while driving.
On repark, previously issued tokens are superseded and a new drive → admit succeeds
for all three chapters.

The record compares the serialized policy verdicts, not per-registry admission tokens.
The policy projection can retain a driving-safe Divider or a refused Button, which
Host B does not render in its driving layout. The Charge media components are pruned
while driving; this is not a playback or AAOS UI test.

```bash
python3 scripts/botopia-qnx-equiv.py --fixture dice-chapters \
  --linux-bin build/ports/a2uid-linux --qnx-ifs images/x86_64-qemu-botopia.ifs \
  --out /tmp/botopia-qnx-equiv-dice-chapters-record.json
```

## Archived winter regression (3 minutes)

**Before the clock:** Stage the AAOS Host B debug app and `a2uid-linux` with loopback TCP and `--admit-bind-state`, using the [merged integration runbook](https://github.com/dart-technologies/aaos-car-libs/blob/6f98d694e13675271bfcde28eb6072df0fb4a3e4/docs/BOTOPIA-INTEGRATED-TRANSACTION.md). Put Host B and the daemon verdict log side by side. Run the [separate operator simulator](../demo/botopia/README.md) with `--timeline park,drive,park,silence --manual --aaos-uxr`; do not enable guest snapshots. No real vehicle actions or live model are needed.

**Queue the cutaways:** Capture `ctest --test-dir build -V -R '^(guest_python_interop|safety_signal_sim_timeline)$'`. The interop output shows PASS and the check name; use the asserted verdicts below as captions, not as verbatim log lines.

| Time | Show | Say |
| --- | --- | --- |
| 0:00–0:20 | Title and driver display. Point to the separate operator timeline and the daemon log. | “It's a cold morning. The app asks to show a winter setup. It doesn't get to say whether the car is parked. That comes from a separate, simulated safety signal.” |
| 0:20–0:55 | **Park** (mask 0): show **Winter commute**, **Preheat cabin** and enabled **Apply**. Check **Preheat cabin**, then open **Apply?** and leave it open. Point to fresh `admit=allow` and `apply=CONFIRM`. | “While parked, I can choose preheat. Apply is simulated and requires confirmation. The app checks policy again when I confirm.” |
| 0:55–1:25 | **Drive** (mask 511): the open dialog closes, **Preheat cabin** disappears, **Apply** is disabled, and the summary remains. Show fresh `admit=allow` for the reduced surface and `apply=REFUSE`. | “We started moving before I confirmed. The summary stays, but setup is gone. Admitting this reduced screen does not authorize Apply.” |
| 1:25–1:50 | **Repark** (mask 0): show the checkbox and enabled **Apply** returning after fresh admission. The fixture's expected repark state retains the earlier selection. | “Back in park, a fresh projection restores the controls. The earlier choice is kept by the host, not by reusing a parked approval.” |
| 1:50–2:10 | **Tamper** — cut to the portable interop output: `tcp-bind-changed-byte` / `tcp-bind-wrong-tag`, expected `projection-tampered`. | “Change the projection or its tag and admission refuses it.” |
| 2:10–2:35 | **Stale** — stop the heartbeat with `silence` while AAOS stays parked. Show **Preheat cabin** pruned and **Apply** disabled. Pair with `tcp-bind-signal-expired`: `superseded-state`, and the corresponding invoke refusal. | “When the signal goes quiet, the daemon falls back to restrictions even though the emulator still says parked.” |
| 2:35–3:00 | **Replay** — show the portable `tcp-bind-repark-before-new-issue` and `tcp-bind-repark-fresh` results: old parked pair `superseded-state`, freshly issued pair `allow`. See [QNX #10](https://github.com/dart-technologies/a2ui-qnx/pull/10) for the separate native check. | “Parking again doesn't make an old approval valid. A fresh projection is required. This live demo uses the portable daemon; separate tests matched its policy results on both native QNX paths.” |

**Evidence to use:** [AAOS #97](https://github.com/dart-technologies/aaos-car-libs/pull/97) verified the live park/drive/repark UI, reauthorization and heartbeat-loss behavior. Checkbox retention is asserted in the fixture and Host B tests in [AAOS #93](https://github.com/dart-technologies/aaos-car-libs/pull/93), not a separate #97 live assertion. Show tamper and token replay as portable regression evidence from [QNX #4](https://github.com/dart-technologies/a2ui-qnx/pull/4), [#5](https://github.com/dart-technologies/a2ui-qnx/pull/5) and [#6](https://github.com/dart-technologies/a2ui-qnx/pull/6), not as AAOS UI tests. Replay here means a superseded pair, not an immediate duplicate of a fresh pair (which can still admit).
