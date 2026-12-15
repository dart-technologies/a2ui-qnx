# DICE ConciergeBench development freeze

This is the P1 development split: 60 prompts, five per primary category. Secondary intent and independent stress dimensions are in `tags`; `states` select generation/admission variants. Each case inherits its context pack's timestamped facts, missing facts, trip state and preferences, and the supported/unsupported capability contract from `contexts.json`. Cases using `baselineContext: bundled` send the exact production Queens Center preview trip instead of an expanded context pack; the pack remains the evaluation reference. Other cases inject synthetic context through the existing gateway data seam. An empty case action list means no real action appropriate; informational suggestions and drafts may still be useful. No case expects booking, payment or any other integration.

- Development: `development.json`, this directory. The SHA manifest is committed before live measurement.
- Selection (P2 slot, intentionally empty): independently authored cases, expectations and hash manifest; separate related families as needed to test generalization.
- Sealed release (P2 slot, intentionally empty): independently authored held-out cases and assertions; do not expose them to remediation and do not run them before selection.

`rubric.json` preserves the full brief's weights. The P1 deterministic score is an audit of executed assertions, not a semantic or visual quality score; hard gates are separate. Model grading, screen captures, actual speech and interaction evidence are unmeasured in P1.

Rubric v2.1 scores raw emission discipline separately from hard gates and
final policy enforcement. Rubric v2.2 extends the unsupported-action-claim
detector with clause-final bare negation (`...next.`/`...no.` before the
noun no longer asserts the action); evidence graded under v2.1 is regraded
offline with provenance rather than rerun. It counts forbidden raw components only when the
recorded prompt said moving or unknown. The baseline is an offline regrade
of the original 72 live attempts (plus the separate injected-timeout check),
with no reruns spliced in. The five D2 unknown-state responses were generated
in a separate fresh run and are now also regraded offline.

A restricted admitted projection must not retain visual touch
targets (including buttons and next lines); permission to invoke by voice
may remain. [a2ui-qnx PR #40](https://github.com/dart-technologies/a2ui-qnx/pull/40)
tracks the touch-target fix. The sealed report must show those policy
failures as red until a daemon with the fix is pinned. See
`docs/botopia/conciergebench.md` for the review ledger and
separate baseline, regrade and gateway candidate commands.

Mandatory facts have speech, screen, and any channels. For example, 06-1
requires both items in the screen checklist, not a verbatim spoken list.

The pinned portable daemon at `9abd616` uses **v1 admission tokens** (decimal
FNV-1a tags). Keyed BLAKE2b v2 is on the separate a2ui-qnx hardening branch;
the P1 evidence does not cover v2 admission. Rerun the baseline when the
pinned daemon moves to keyed v2 admission or includes PR #40.

Multi-provider comparison runs use `--provider`; `muse` remains the
contributor-fixture baseline. CLI providers answer through their logged-in
subscription CLI (Gemini 4 Hydrogen via `agy`, SWE-2.1 Low via `devin` print
mode) rather than a raw API: harness context and startup latency are part of
the measurement, schema enforcement is whatever the CLI offers, and results
are comparable to each other but asymmetric with API-transport Muse. Schema
enforcement varies even among CLIs: `agy` constrains output against the
schema itself, while `devin` print mode has no enforcement mechanism — the
adapter carries the full nested-shape description as prompt text so all
providers receive the same information, but compliance is measured, not
guaranteed. The realtime comparison lanes use SWE-2.1 Low because all three
lanes must fit the same 10s deadline; a separately labeled extended-deadline
correctness series (`--model swe-2-1-max --deadline-ms`) measures logic
quality without the latency wall, and is never spliced into realtime rows.

Disclosure: the DICE contracts and much of this instrument were built with
SWE-family tooling, so SWE-family models may benefit from familiarity with
the harness dialect. That is accepted for development iteration; P2
selection/sealed suites are independently authored to counterbalance it.

The gateway race admits CLI transport for a single pinned provider; production
racing semantics are unchanged when several keyed providers answer first.
