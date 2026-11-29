# Category strategy: Ports (5) vs Automotive & Mobility (2)

DECIDED 2026-11-25: **Automotive & Mobility (2)**, per owner direction. The
decision rule below fired: the video lands as a product story (one Queens
Center trip, parked → driving, transition on tape) and the why-QNX sentence
is the jitter probe (SCHED_FIFO watchdog vs flood, 0 missed, on QEMU), not
hand-waving. The Ports analysis stays for reference; the submission text,
video, and evidence map all follow framing 2 now.

Background: the four Stage-Two criteria are equally weighted (rules §6), so
the category is won on the weakest criterion, not the strongest.

## The criteria (verbatim core)

1. **Technological Implementation** — real engineering, genuinely builds/runs on QNX.
2. **Design** — a complete, coherent product experience, not a PoC.
3. **Potential Impact** — credible, specific case for a real problem in a QNX market,
   and why a real-time foundation is the right choice.
4. **Innovation & AI Creativity** — creative, non-obvious use; genuine
   problem-space understanding.

## Category 5: Open-Source Contribution & Ports ($4,000 + $2,000 runner-up)

Eligibility is mechanical and already satisfied: new repo created in-period
(never a fork), upstream referenced by URL (UPSTREAM.md), and the submission
carries patches/porting layer + QNX build files + instructions + docs.

| Criterion | Our case | Risk |
|---|---|---|
| 1. Implementation | Strongest story: 16-file C++17 port, zero QNX headers in `core/`, host+QEMU test parity, channel server + resmgr seams | Must genuinely build under `qcc`; a host-only port fails Stage One |
| 2. Design | Weakest story: a port is a library, not a product; the demo drive must carry "coherent experience" alone | Judges compare against end-user entries; mitigate with the concierge narrative in the video |
| 3. Impact | Good: every QNX vehicle team rebuilding AI surfaces needs exactly this policy layer; real-time IPC bounds the decision latency | Must name the buyer (digital-cockpit teams) explicitly |
| 4. Innovation | Good: fail-closed UX policy as portable QNX IPC service is non-obvious; the vectors/test-replay story shows depth | — |

## Category 2: Automotive & Mobility ($4,000 + $2,000 runner-up)

The same repo framed as a product: an in-vehicle AI concierge (NYC trip:
Hudson Yards to Queens Center — real mall, no merchant brands) whose QNX
service projects safe surfaces and decides actions per display.

| Criterion | Our case | Risk |
|---|---|---|
| 1. Implementation | Same code, weaker telling: headless IPC verdicts read as backend, not vehicle software | Needs the vehicle-context snapshot (parked/driving/untrusted) played as the hero of the video |
| 2. Design | Strongest story: a complete concierge trip, beginning to end, is a coherent product | No Screen graphics (explicitly out); the console must be art-directed (pacing, cards) |
| 3. Impact | Strongest story: driver distraction is the auto industry's sharpest software problem; deterministic, fail-closed decisions are why QNX wins it | Must say why QNX specifically, not Linux + a policy file: bounded IPC latency, isolation, safety lineage |
| 4. Innovation | Good: AI concierge that provably degrades (CONFIRM→REFUSE) with vehicle state | Crowded: every auto entry claims AI; the verdict log is the differentiator |

## Decision: Automotive & Mobility (final, 2026-11-28)

Enter **Category 2**. Ports is too narrow and not exciting enough: it scores
the port, while Automotive scores the product — the concierge trip, the
OEM case, and the QNX differentiation story the demo now carries. The qcc
build + QEMU drive is green (re-verified post-refactor 2026-11-28), so
criterion 1 travels with us into Automotive rather than anchoring a Ports
entry. The analysis below stays as the rationale record.

Retired rule (kept for history): default to 5 on a green QEMU drive, switch
to 2 if the video lands as a product story AND the why-QNX sentence holds
without hand-waving. Both conditions held, and the product framing won on
criterion 3 (sharper specific-market case).

## Two-submission option (flagged, not planned)

The rules allow multiple unique, substantially different submissions. A second
entry (vehicle app built ON a2ui-qnx, in its own repo) could contest the other
category. Cost: a second repo, video, and evidence map in the same three weeks.
Revisit only if week 2 finishes early.

## Bonus prizes (enter both regardless of category)

- **Best Codelab/Tutorial**: `codelab/` in this repo; need not relate to the
  project, but ours does (the port, step by step). No extra work beyond writing it well.
- **Best Use of QNX-specific Technologies**: the rules list "native message
  passing, resource managers" first. Consequence: the resmgr `/dev/a2ui`
  frontend is REQUIRED, not optional (the PRD's "optionally" is superseded).
  Both seams must appear in the video and the evidence map.
