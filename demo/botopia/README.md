# BOTOPIA demo timeline (simulated safety signals)

`scripts/safety_signal_sim.py` is the operator-side simulator: it owns the
daemon's owner-only signal socket (`--signal-dev`), posts `park` (mask 0) /
`drive` (mask 511) readings with `source:"delivered"`, waits for `ok`, and
heartbeats well inside `maxStalenessMs`. `silence` stops the heartbeat so the
daemon's staleness check takes the display untrusted (mask 0x1ff) on its own.
Readings are **simulated**, not vehicle data. The simulator never opens the
drive seam; guests never write signals.

```sh
build/ports/a2uid-linux --demo-tcp 8788 --admit-bind-state \
    --signal-dev /tmp/a2ui_signals.sock --verdict-log /tmp/a2ui-verdicts.jsonl &
scripts/safety_signal_sim.py --signal-dev /tmp/a2ui_signals.sock \
    --timeline park:5,drive:8,park:5,silence:4 --heartbeat-ms 500 --stale-ms 2000
```

Add `--manual` to advance one step per Enter on stdin (live presenting), and
`--aaos-uxr [--adb-serial S]` to also run
`adb shell cmd car_service emulate-driving-state park|drive` so the AAOS
emulator's local UXR veto follows the same timeline. Each event prints as one
JSON line on stdout.

`winter-commute.json` is the proposal the guest submits unchanged at every
step: summary `Text`, setup `CheckBox` (pruned by NO_SETUP while driving) and a
confirmable `Button` (`applyWinterSetup`: CONFIRM parked, REFUSE driving).
`scripts/test_safety_signal_sim.py` (ctest `safety_signal_sim_timeline`)
asserts that arc, token supersession at each transition, and heartbeat loss.
