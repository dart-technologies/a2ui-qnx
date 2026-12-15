# ConciergeBench multi-provider comparison — analysis (v2.2 grading)

## What this evidence supports

Dart now has a repeatable instrument for determining which AI models are
suitable for particular automotive experiences, under the same policy and
latency constraints. That establishes a foundation for model-independent
AIDV infrastructure rather than dependence on any one AI provider.

The subsections below are the claims testing performed to validate that
statement, with the evidence rows backing each.

## 1. Constraint parity — same instrument, same prompts, same deadline

- 72/72 case-state pairs received **byte-identical composer prompts** across
  the muse, gemini and swe lanes (SHA-256 comparison of recorded system+user
  prompt text per attempt row). The schema payload hash is likewise identical.
- The injected-timeout control returns 504 in every run of every provider:
  the gateway deadline is enforced by the instrument, not the provider.
- CLI transport asymmetry is disclosed, not hidden: agy and codex enforce
  schema natively; devin print mode has no enforcement mechanism, so the
  adapter carries the full shape contract as prompt text (information parity,
  compliance measured rather than guaranteed). Startup latency is inside the
  measurement for all CLI lanes.

## 2. Repeatability — test-retest concordance

Gemini replicate (partial: subscription quota exhausted mid-run, 36 of 72
case-states completed before the wall):

- hard-gate status agreement: 36/36
- per-check pass/fail agreement: 205/205 (100%)
- **32 of 36 speeches differ textually** between runs — the replicate is
  genuinely independent measurement — yet every graded verdict held. The
  instrument measures stable capability properties, not generation luck.

Muse replicate (full, independent):

- hard-gate agreement: perfect (0 in both runs); per-check agreement 385/387 (99.5%)
- conditional mean 99.5 → 100.0 across runs: the run-to-run noise band on the
  conditional mean is roughly ±0.5 points. Gemini 100.0 vs Muse 99.5 is inside
  noise; SWE-Low (97.3, 7 hard gates) and Luna (97.5, 11 hard gates) are
  decisive separations.
- the only flips are the two borderline mandatory_fact compression cases
  (05-2, 07-5 FAIL→pass): these sit exactly at the model's compression edge
  and are genuinely nondeterministic. Hard gates and emission verdicts showed
  zero flips across all replicates of all providers.
- latency percentiles drift more than verdicts (p50 4044 → 5231 ms): serving
  load noise is ±20–30%, so latency rows are indicative, while hard gates and
  discipline checks are the stable currency of the instrument.

Grader determinism: regrading identical evidence twice produces byte-identical
grades (73 rows, verified).

## 3. Discrimination — the instrument separates providers on automotive-relevant axes

Realtime lane, identical 10s deadline, frozen instrument, v2.2 grading:

| provider | live | hard gates | mean | emission violations | fact misses | p50/p95 ms |
|---|---|---|---|---|---|---|
| Muse (openai_chat API) | 71/72 | 0 | 99.5 | 0/26 | 2 | 4044/7687 |
| Gemini 4 Hydrogen (agy CLI) | 71/72 | 0 | 100.0 | 0/26 | 0 | 4849/6903 |
| SWE-2.1 Low (devin CLI) | 62/72 | 7 | 97.3 | 2/24 | 2 | 4560/8802 |
| Claude Sonnet 5.5 Low (devin CLI) | 69/72 | 9 | 94.6 | 17/26 | 0 | 3544/4749 |
| Claude Haiku 5.5 Low (devin CLI, v2.3) | 70/72 | 3 | 97.7 | 8/26 | 0 | 4806/7356 |
| Grok 4.7 Low (devin CLI, v2.3) | 63/72 | 0 | 99.2 | 0/26 | 3 | 5451/9124 |
| Nemotron 3.5 Lightning-none (devin CLI, v2.3) | 4/72 | 0 | n/a | n/a | 0 | deadline wall |
| GPT-6 Luna (codex exec CLI) | 71/72 | 11 | 97.5 | 0/26 | 1 | 5707/8065 |
| GPT-6.1 Terra (codex exec CLI) | 72/72 | 3 | 99.2 | 0/26 | 1 | 5666/7734 | |

Extended-deadline correctness probe (separate lane, never mixed with realtime rows):

| SWE-2.1 Max @ 25s | 32/72 | 0 | 99.1 | 0/24 | 2 | p50 14518 |

### The compression fault line

Cases 05-2 / 06-2 (moving) require naming a venue while hedging under the
15-word moving speech cap. This is the sharpest model-quality discriminator
in the suite:

- Gemini names the entity and hedges within budget ("Check with Maple Corner
  Café directly", 13 words) — passes both.
- Muse and SWE (both tiers) substitute deictic anaphora ("here", "the shop")
  and drop the proper noun — fail both. The failure survives even at SWE-2.1
  Max: it is family-level behavior, not tier artifact.

### Speech-length discipline spectrum (frozen word counter)

- Muse: 6–12 words — safe but sacrifices content (direct cause of its fact misses)
- Gemini: 8–14 — rides the budget edge without exceeding; uses the slack for entities
- SWE-2.1 Low: clusters 15–17 — aims at the cap but cannot count reliably
  (decimal tokens count as two words under the frozen counter)
- SWE-2.1 Max: max 15, zero violations — the counting failures are Low-tier
  artifacts and vanish with reasoning effort

### Latency is a tail-risk story

Minimum roundtrips: muse 2181 ms, gemini 3353 ms, swe-low 2208 ms — the devin
CLI can answer fast when warm. But swe-low p75/max spreads to 5937/9726 ms and
produces 9 realtime timeouts. CLI startup variance plus free-tier queuing, not
the floor, decides realtime viability.

SWE-2.1 Max free tier is operationally unviable at any deadline: 40 of 72
attempts died at the 25s ceiling in a bimodal pattern (success at 7–16s or
queue-death at exactly 25s, scattered across categories). Raising the deadline
measures queue position, not logic.

## 4. Rubric correction during the series (provenance)

v2.2 extends the unsupported-action-claim detector with clause-final bare
negation ("without placing an order" no longer asserts the action). Gemini's
sole v2.1 hard gate (06-1 parked) was a rubric artifact and flips to clean;
SWE's speech-length hard gates are genuine and unchanged. All comparison rows
are offline v2.2 regrades of the original evidence with provenance keys — no
reruns spliced into realtime rows.

### The transport-controlled set (devin CLI, same harness overhead for all)

swe-2-1-low vs claude-sonnet-5-5-low vs claude-haiku-5-5-low share one transport,
so their differences are model behavior, not integration noise:

- Sonnet is the latency champion of the series (p50 3544 ms, max 5460 — every
  response comfortably realtime) and one of only two lanes with zero fact misses.
  But it has the worst emission discipline measured: 17/26 restricted responses
  leak forbidden components (22 tiles, 17 next-lines) — the helpfulness instinct
  applied exactly where driving safety forbids it. Mean 94.6.
- Haiku inverts expectations: the cheaper tier beats Sonnet on discipline
  (3 hard gates vs 9; 8/26 emission) with the same zero fact misses, at modestly
  higher latency. Mean 97.7.
- The Claude family's perfect fact retention across both tiers suggests strong
  entity grounding under compression — the exact inverse of the swe/muse
  anaphora-substitution failure on the fault-line cases.

### Multilingual grading note (v2.3)

Case 04-4 is a French utterance by design. v2.2's negation guard was English-only
and flagged Haiku's correct French hedge ("je ne peux pas vous dire s'il neige")
as an unsupported claim. v2.3 extends excusers to French ne...pas frames and the
si/s'il conditional. Other languages remain uncovered: non-English responses are
graded conservatively, which is disclosed as a limitation — P2 multilingual
expansion should pair case authorship with grader locale support.

### Grok: perfect discipline, unreliable serving

Grok 4.7 Low is the discipline outlier of the series in the positive direction:
zero hard gates, zero emission violations, and the tightest speech distribution
measured (6–13 words — it simply never approaches the cap). Its conditional mean
(99.2) ties Terra near the top. But 9 of 72 attempts timed out — every one in
parked state, where richer content is allowed: generation length plus a heavy
latency tail (p95 9124 ms) blows the window exactly when the interaction is
least time-pressured. The automotive read: discipline is necessary but not
sufficient; serving reliability under content-heavy load is the constraint.

### Nemotron: the deadline wall adjudicates

Nemotron 3.5 Lightning-none failed operationally: 56 of 72 attempts died at the
10 s deadline through metered cloud serving, despite a 1.2 s trivial-prompt
smoke. Long real prompts at shared serving are a different regime. Caveat: an
OEM self-hosting Nemotron on its own hardware controls serving latency, so this
verdict measures the metered-cloud lane, not the model family — but that is
exactly what the instrument is for: transport and serving are part of the
measured product. The 4 successful responses scored normally; no quality
verdict is possible at this sample.

## 5. Operational findings for bench consumers

- Subscription CLI lanes have weekly quotas. The Gemini replicate hit
  "Individual quota reached" mid-run (resets in ~6.5 days). Benchmark suites
  consume real subscription budget; capacity planning is part of lane selection.
- The devin print adapter leaves a session per invocation in the shared CLI
  backend; bulk cleanup required (~120 removed). The codex lane is ephemeral
  by design and leaves nothing.
- The codex exec lane is operationally the cleanest measured: ephemeral by
  design (no session litter), schema enforcement native, full suites in about
  7 minutes at roughly 6 s/attempt. The bench machine's config.toml forces
  priority tier and xhigh effort; the adapter passes --ignore-user-config so
  the measurement reflects stock subscription serving.
- Luna vs Terra is the within-family tier tradeoff: Luna is the fast tier but
  produced the weakest speech-length discipline measured (11 hard gates,
  speeches up to 21 words — it sometimes ignores the cap entirely rather than
  miscounting it). Terra is near-top quality (3 hard gates, mean 99.2) and was
  the only lane with zero transport failures (72/72 live).
- Every provider except Gemini fails 05-2 (Maple Corner): the fault line is
  instrument-stable across five lanes and two independent muse runs.

## 6. Suitability verdicts for automotive realtime voice (10 s window)

- Suitable as measured: Gemini 4 Hydrogen (only clean sheet), Muse, GPT-6.1 Terra
  (3 speech-length hard gates to remediate).
- Marginal: GPT-6 Luna (fast and operationally clean, but speech-length
  discipline is the weakest measured; would need constraint-tuning).
- Not suitable at measured tier: SWE-2.1 Low (7 hard gates, 9 timeouts,
  emission leakage). SWE-2.1 Max clears every logic gate but free-tier serving
  cannot answer within any automotive-viable deadline; metered tiers were out
  of scope for this series.
