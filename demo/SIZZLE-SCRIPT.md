# Sizzle v4: "The safety guard for AI-designed dashboards" (163.4 s)

Seven chapters with interstitial cards, a cold open that plays one request
against fixed template cards vs the composed surface, the differentiation
thesis as on-screen footers, an Automotive-framed title card, and a closing
QR to the codelab. All v3 audio reused; only the cold-open line is new
voice — a `say` placeholder until the Dec 4 ElevenLabs reset (swap
`sizzle-audio/coldopen.mp3` and re-render). No enterprise trim was needed:
163.4 s leaves headroom under 3:00.

## v4 chapters

| # | Chapter | Beats |
|---|---|---|
| 1 | THE REQUEST | cold open: fixed cards vs composed surface |
| 2 | PARKED | title + problem contrast + parked split |
| 3 | DRIVING | driving + untrusted splits |
| 4 | ONE ENGINE | 2x2 grid + architecture loop |
| 5 | PROOF | resmgr + enterprise + SO WHAT + evidence/audit |
| 6 | UNDER ATTACK | red-team spike over frozen headunit |
| 7 | BUILD IT | QR to the codelab |

Build: `demo/render-sizzle-v4.py` (imports v3's frame builders; needs v3's
cached audio + `say` for the cold open). Output
`demo/a2ui-qnx-sizzle-v4.mp4` (gitignored).

TTS note (Dec 4 batch): QNX is pronounced "Qunix" — spell it "Qunix" in
TTS input text and verify in the preview (engines default to "Q N X").
Re-verify the existing title line ("running on QNX") if budget allows.

---

# Sizzle v3: "Two screens, one decision" (under 3:00, 136.6 s)

Automotive product cut: one Queens Center trip, told parked → driving.
Problem/solution contrast first, then split-screen (Host B headunit left,
live QNX verdict rail right) with the driving beat spanning the actual
parked-to-driving transition, a 2x2 comparison grid, resmgr byte-identity
proof, animated flow overlay, SO WHAT distillation, evidence card with
jitter numbers, red-team spike, architecture loop, QR close.

Supersedes v2 (`render-sizzle.py` kept reproducible): Host B Queens footage
replaces the Fifth House coffee story, and the story lands on SO WHAT for
drivers and OEMs.

## Sources (all real, nothing staged)

- Headunit: `demo/footage/queens-hostb-raw.mp4` — Host B `nyc_queens`
  (Hudson Yards → Queens Center) on AAOS_35 (1080x600), recorded
  2026-11-25 via `run-nyc-demo.py`. Parked window 22→33.5 s, driving
  window 54→62 s (spans the transition strip), untrusted 58→66 s.
- Verdict rail: `demo/transcript.txt` — QEMU serial capture regenerated
  2026-11-25 after the `samsung_run` → `queens_run` source rename, plus
  the `jitter_probe` chunk (unused by the rails, cited on the evidence
  card: 100Hz x 1000, 19.4k flood txns, max 0.6ms, 0 missed).
- Narration: all v1/v2 audio reused; five v3 lines are new
  (`demo/sizzle3-narration.txt`: grid 107 + sowhat 121 + cta 85 + arch 84
  + redteam 125 = 522 chars). No new TTS after the Dec-4 deferral:
  Queens-specific narration waits for the ElevenLabs reset; the shipped
  lines stay venue-neutral and true of the Queens pixels.
- Brand: QNX Brand Guidelines v2.0 per `docs/DESIGN-PRINCIPLES.md` —
  Onest cards (bundled `demo/fonts/`), Coral product moments, Gain /
  Orange / Loss verdict hues, Dark `#181C1E` base, mono rails. Headunit
  footage carries the matching in-app QNX theme pack (aaos).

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
| 11 | Red-team spike: forged surface refused | redteam (new) | 9 |
| 12 | Architecture loop (animated data flows) | arch (new) | 6 |
| 13 | QR close: repo | cta (reuse) | 6 |

Build: `demo/render-sizzle-v4.py` (needs ELEVENLABS_API_KEY for new lines only:
grid, sowhat, cta, arch, redteam). Outputs `demo/a2ui-qnx-sizzle-v4.mp4`
(gitignored).
