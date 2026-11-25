# Sizzle v3: "Two screens, one decision" (under 3:00, 114.9 s)

Consumer-facing cut. Problem/solution contrast first, then split-screen
(Host B headunit left, live QNX verdict rail right), a 2x2 parked-vs-driving
comparison grid, resmgr byte-identity proof, animated flow overlay, SO WHAT
distillation, evidence card.

Supersedes v2 (`render-sizzle.py` kept reproducible): Host B footage replaces
Host A templates, the problem beat is visual contrast instead of a paragraph,
and the story lands on SO WHAT for drivers and OEMs.

## Sources (all real, nothing staged)

- Headunit: `demo/footage/poi-hostb-raw.mp4` — Host B `nyc_poi_order` on
  AAOS_35 (1080x600), recorded 2026-11-25 via `run-nyc-demo.py` after the
  tap-text fix. Parked window 20→30 s, driving window 55→59 s.
- Verdict rail: `demo/transcript.txt` (verified QEMU tape), same four beats.
- Narration: all v1/v2 audio reused; only `grid` + `sowhat` are new
  (`demo/sizzle3-narration.txt`, 228 chars). Drive lines stay venue-neutral:
  the headunit shows the Brooklyn coffee story while the rail shows the
  Queens verdicts — same policy, same moment type, different trip.

## Beats

| # | Visual | Audio | ~s |
|---|---|---|---|
| 1 | Title card | title (reuse) | 8 |
| 2 | TODAY UNGOVERNED vs WITH a2ui-qnx contrast | problem (reuse) | 16 |
| 3 | SPLIT parked | parked2 (reuse) | 12 |
| 4 | SPLIT driving | driving2 (reuse) | 10 |
| 5 | SPLIT untrusted | untrusted2 (reuse) | 8 |
| 6 | 2x2 grid: parked/driving × headunit/verdicts | grid (new) | 8 |
| 7 | Resmgr proof + identical stamp | resmgr (reuse) | 10 |
| 8 | ENTERPRISE flow overlay | enterprise (reuse) | 25 |
| 9 | SO WHAT (drivers + OEMs) | sowhat (new) | 9 |
| 10 | Evidence card | evidence (reuse) | 8 |
| 11 | Architecture loop (animated data flows) | arch (new) | 6 |
| 12 | QR close: repo + pilot | cta (reuse) | 6 |

Build: `demo/render-sizzle-v3.py` (needs ELEVENLABS_API_KEY for new lines only:
grid, sowhat, cta, arch). Outputs `demo/a2ui-qnx-sizzle-v3.mp4`
(gitignored).
