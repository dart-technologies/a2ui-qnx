# Story v4 treatment: show the differentiation, not just the guard

> Implemented 2026-11-28 as `demo/render-sizzle-v4.py` (163.4 s) with changes:
> no enterprise trim (headroom allowed), 7 chapter cards added, QR retargeted
> to the codelab, title card reframed for Automotive. Cold-open voice is a
> `say` placeholder pending the Dec 4 reset.

## Diagnosis (v3)

v3 answers "why a guard?" (parked/driving splits, red-team, audit) but never
"why A2UI instead of what ships today?". The title says "AI is coming to the
dashboard" and the problem beat describes our mechanism — no incumbent, no
contrast. A viewer can leave thinking: nice guard for a problem I don't have;
our built-in assistant already shows cards.

## The three layers (say all three, in order)

- L1 — composition: built-in assistants put AI data into fixed template
  slots (one card per slot, vendor-controlled). A2UI lets the agent compose
  layout from the OEM's own catalog: route + pickup + video + order in one
  surface. Freedom.
- L2 — guardrails: composition freedom ships with static safety guardrails
  (catalogs, allowed parents/children, ALLOW/CONFIRM/REFUSE verdicts).
  Governance.
- L3 — enforcement location: a2ui-qnx enforces those guardrails in the QNX
  safety OS, below the hypervisor line. A compromised Android guest cannot
  bypass, mute, or re-skin them. Teeth.

Thesis line (on-screen text, zero TTS cost): "AI-driven layout —
guardrails Android can't bypass."

## v4 beat changes (target <= 175 s; v3 is 136.6 s)

1. NEW cold open, "THE REQUEST" (~12 s, ~200 chars new TTS): the Queens
   voice request plays once; split screen shows LEFT a generic fixed-card
   column (one slot each: nav card, media card, truncated POI — visibly
   unable to compose the trip) vs RIGHT the real composed Queens surface
   from existing footage. Draft: "Ask today's built-in assistant for the
   whole trip — route, pickup, video, dinner. Fixed cards can't compose it.
   Watch the same request as one composed surface — then watch it behave
   at speed."
2. Title (reuse, 8 s): keep; add the thesis line as footer text.
3. Beats 3–7 parked/driving/untrusted/grid/resmgr (reuse, 48 s): unchanged.
4. Enterprise overlay (reuse, TRIM 25 s -> ~15 s): the weakest consumer
   beat; funds the cold open. Cut the second half of the flow list.
5. SO WHAT -> evidence -> redteam -> arch -> QR (reuse, ~40 s): unchanged
   visuals; add the thesis line as footer text on arch.
6. Docs, not video: the named Gemini-vs-A2UI table goes in SUBMISSION.md
   (judges read). The video never names vendors (Devpost trademark hygiene).

## Fairness guardrails (no fabricated claims)

- Video says "fixed template cards" (generic, true of template systems);
  never claims Gemini API internals we haven't verified.
- No vendor logos, names, or trademarks on screen or in narration.
- Maturity ("shipping now" vs "next-gen") stays out of the video; docs
  frame A2UI as the next-gen path without conceding the demo.

## Build plan vs TTS budget

- v3's new lines (~555 chars) already spent the pre-reset budget (~93 chars
  left). v4's ~200 new chars wait for the Dec 4 ElevenLabs reset.
- Before then: build the cold-open visuals + on-screen text with `say`
  placeholders (macOS, free) for review cuts; swap real voice Dec 4+.
- Static mock of the fixed-card column can be built now (no footage needed).

## Open questions

- Trim enterprise to 15 s, or cut a different beat to fund the open?
- Name the incumbent in narration ("built-in assistants") or stay fully
  generic ("fixed cards")?
