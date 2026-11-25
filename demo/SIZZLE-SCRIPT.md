# Sizzle v2: "Two screens, one decision" (under 3:00)

Consumer-facing cut. Persistent split-screen: AAOS headunit footage left
(real emulator recording), live QNX verdict rail right (real transcript),
state spine binding them. Ends with an enterprise beat (flow overlay) instead
of a longer console read.

## Sources (all real, nothing staged)

- Headunit: `demo/footage/poi-parked-drive.mp4` — Host A `poi_discovery_order`
  on AAOS_35 (1080x600), recorded 2026-11-25 via `record-demo.sh`. Parked
  window 8→12.5 s, driving window 12.5→20 s (transition at ~13 s).
- Verdict rail: `demo/transcript.txt` (verified QEMU tape), same four beats.
- Narration: `demo/audio/*.mp3` reused (title/problem/resmgr/evidence) plus
  `demo/sizzle-audio/*.mp3` (parked2/driving2/untrusted2/enterprise). Drive
  lines are venue-neutral on purpose: the headunit shows the Brooklyn coffee
  story while the rail shows the Queens verdicts — same policy, same moment
  type, different trip. The narration never claims they are the same surface.

## Beats

| # | Visual | Audio | ~s |
|---|---|---|---|
| 1 | Title card | title (reuse) | 8 |
| 2 | Problem card | problem (reuse) | 16 |
| 3 | SPLIT parked: headunit full surface + rail parked beat | parked2 (new) | 13 |
| 4 | SPLIT driving: headunit pruned + rail driving beat | driving2 (new) | 20 |
| 5 | SPLIT untrusted: headunit restricted + rail untrusted beat | untrusted2 (new) | 13 |
| 6 | Resmgr proof: rail resmgr beat full-width + `identical` stamp | resmgr (reuse) | 11 |
| 7 | ENTERPRISE: flow overlay (agent → a2uid → headunit, verdict stamps) | enterprise (new) | 26 |
| 8 | Evidence card | evidence (reuse) | 8 |

Total ≈ 115 s + pads. Build: `demo/render-sizzle.py` (needs
ELEVENLABS_API_KEY for the four new lines only; everything else cached).
Outputs `demo/a2ui-qnx-sizzle.mp4` (gitignored).
