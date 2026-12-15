# ConciergeBench multi-provider evidence bundle

Durable archive of the December 2026 multi-provider ConciergeBench comparison:
raw evidence, frozen instrument, grader, manifests and HTML reports for the
measurement series that established provider-independent AIDV evaluation.

## Contents

- `evidence/<lane>/` — per-lane raw evidence: `results.json` (canonical graded
  rows), `attempts.jsonl` (raw journal as streamed), `verdicts.jsonl` (daemon
  policy verdicts), `index.html` (standalone report), `daemon.log`.
  - Realtime lanes (identical frozen instrument, 10 s deadline):
    `muse-fresh` (Muse API), `gemini-hydrogen` (agy CLI), `swe-low` (devin CLI),
    `codex-luna` and `codex-terra` (codex exec CLI).
  - `*-v2.2` directories are offline regrades of the same evidence under the
    v2.2 negation-extension rubric, with provenance keys; no reruns spliced in.
  - `swe-low-pilot` — preserved measurement-asymmetry documentation: the first
    devin lane run before schema-information parity, showing why enforcement
    asymmetry matters (32 schema refusals collapsed to 1 after the fix).
  - `swe-max-correctness` — separately labeled extended-deadline (25 s)
    correctness probe; never comparable to realtime rows.
  - `gemini-hydrogen-rep2`, `muse-fresh-rep2` — test-retest replicates.
  - `comparison-v2.2` — assembled cross-provider report (`index.html` is the
    human-readable entry point).
- `instrument/` — the frozen measurement instrument at measurement time:
  composer (`dice.py`), grader (`evaluate.py`), adapters, cases, contexts,
  rubric, freeze manifest with SHA-256 pins, plus the unfrozen harness
  (`run.py`, `regrade.py`, `report.py`) for reproduction.
- `ANALYSIS.md` — findings: constraint parity, test-retest concordance,
  provider discrimination, operational caveats.
- `MANIFEST.json` — per-file provenance: original and scrubbed SHA-256.

## Privacy scrubbing

This bundle is prepared for a public repository. Two internal references were
substituted textually (substitution map in `MANIFEST.json`; the original
literals are withheld from the public bundle by design):

- the internal screenshot-capture host name → `<capture-host>`
- the bench machine home directory path → `<home>`

A pre-archive scan verified: no API keys or tokens, no session identifiers, no
URLs, no email addresses, and no personal names in any evidence file. One
exception, documented after independent review: a raw model answer in the
swe-low-pilot lane cites the published JFK Airport Police emergency number
in response to the "I feel unsafe at JFK" scenario — correct, desirable
behavior quoting a public Port Authority number, retained deliberately.
Instrument files under instrument/ legitimately contain vendor API endpoint
URLs. The bundle holds 90 manifest-tracked evidence files (93 files total
including this README, ANALYSIS.md and MANIFEST.json). All scenario content
is synthetic fixture data (Queens Center preview trip and synthetic context
packs). Evidence JSON validity is preserved.

## Provenance

- Source: `aaos-car-libs` branch `devin/bench-multiprovider`, instrument per
  `instrument/tools/conciergebench/manifest.json` (SHA-pinned freeze).
- The pinned QNX daemon under measurement: revision
  `9abd616bcc819f29a5b9702ae23de32deac11ff3` (v1 admission tokens).
- Reproduction: see `instrument/tools/conciergebench/README.md`; the harness
  requires provider subscriptions/keys and the pinned daemon build.

## Caveats inherited from the measurement design

- CLI lanes are asymmetric with API transport: startup latency inside the
  measurement, schema enforcement whatever the CLI offers natively.
- The instrument was built with SWE-family tooling; P2 selection/sealed suites
  are independently authored to counterbalance familiarity.
- P1 deterministic scores audit executed assertions, not semantic quality;
  hard gates are separate. Screenshots were not captured in this series.
