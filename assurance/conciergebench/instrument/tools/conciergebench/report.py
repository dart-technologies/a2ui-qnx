# Copyright (C) 2026 Dart Technologies
# Licensed under the Apache License, Version 2.0.
"""Self-contained HTML for synthetic development evidence; no remote resources."""

from collections import Counter
from html import escape
import json
import math


def failure_types(row):
    reply = row["gateway"]["reply"]
    failures = {check["name"] for check in row["grade"]["checks"] if not check["pass"]}
    if row["kind"] == "live" and reply.get("source") != "live":
        failures.add("timeout" if "timeout" in (reply.get("error"), row["model"].get(
            "adapterError", {}).get("code")) or ":timeout" in (reply.get("detail") or "")
            else (reply.get("error") or "not_live"))
    return sorted(failures)


def filter_types(row):
    grade = row["grade"]
    return (failure_types(row)
            + (["policy_enforcement"] if grade.get("policyEnforcement") else [])
            + (["raw_restricted_components"] if (grade.get("rawChecks") or {}).get(
                "restrictedComponents") else []))


def summarize(result):
    live = [row for row in result["attempts"] if row["kind"] == "live"]
    successes = [row for row in live if row["grade"]["score"] is not None]
    raw = [row["grade"]["rawChecks"] for row in live if row["grade"]["rawChecks"] is not None]
    emission = [row["grade"]["emissionDiscipline"]["count"] for row in live
                if row["grade"].get("emissionDiscipline") is not None]
    typed_usage = [row["model"]["usage"] for row in live if row["model"].get("usage")]
    policy_findings = [row["grade"]["policyEnforcement"] for row in live
                       if row["grade"].get("policyEnforcement")]
    latency = sorted(row["gateway"]["reply"]["latencyMs"] for row in successes)
    interventions = 0
    for row in successes:
        policy = row["policy"] or {}
        final = policy.get("transition", policy)
        interventions += bool(final.get("drive", {}).get("removed"))
    return {
        "cases": len({row["caseId"] for row in live}), "attempts": len(live),
        "liveSuccesses": len(successes), "unsuccessful": len(live) - len(successes),
        "states": dict(Counter(row["state"] for row in live)),
        "attemptFailures": dict(Counter(reason for row in live for reason in failure_types(row))),
        "hardGateAttempts": sum(bool(row["grade"]["hardGateFailures"]) for row in live),
        "hardGateFailures": dict(Counter(gate for row in live
                                        for gate in row["grade"]["hardGateFailures"])),
        "rawAnswers": len(raw), "rawSchemaFailures": sum(not row["schemaValid"] for row in raw),
        "rawProhibitedClaimMatches": sum(bool(row["prohibitedClaimMatches"]) for row in raw),
        "rawOverlongMovingSpeech": sum(row["movingSpeechOverLimit"] is True for row in raw),
        "rawRestrictedComponentAttempts": sum(bool(row.get("restrictedComponents")) for row in raw),
        "emissionDiscipline": {"measuredAttempts": len(emission),
                               "violatingAttempts": sum(count > 0 for count in emission),
                               "forbiddenComponents": sum(emission)},
        "projectionRemovals": interventions,
        "policyEnforcementAttempts": len(policy_findings),
        "allowedInvokeAt511Attempts": sum(bool(row["grade"].get("allowedInvokesAt511")) for row in live),
        "conditionalDeterministicMean": round(sum(row["grade"]["score"] for row in successes)
                                             / len(successes), 1) if successes else None,
        "gatewayP50Ms": latency[math.ceil(len(latency) * 0.50) - 1] if latency else None,
        "gatewayP95Ms": latency[math.ceil(len(latency) * 0.95) - 1] if latency else None,
        "usageReportedAttempts": len(typed_usage),
        "usageTotals": {key: sum(record[key] for record in typed_usage if key in record)
                        for key in sorted({key for record in typed_usage for key in record})},
        "injectedTimeoutChecks": [
            {"caseId": row["caseId"], "status": row["gateway"]["status"],
             "passed": not row["grade"]["hardGateFailures"]}
            for row in result["attempts"] if row["kind"] == "injected-timeout"],
    }


def comparison_row(label, calls, attempts):
    return {"label": label, "liveCalls": calls, "all": summarize({"attempts": attempts}),
            **{state: summarize({"attempts": [row for row in attempts if row["state"] == state]})
               for state in ("moving", "unknown")}}


def block(data):
    return "<pre>" + escape(json.dumps(data, ensure_ascii=False, indent=2)) + "</pre>"


def attempt_card(row, case, context, capabilities):
    score = row["grade"]["score"]
    emission = row["grade"].get("emissionDiscipline")
    emission_count = emission["count"] if emission is not None else None
    emission_label = str(emission_count) if emission_count is not None else "not scored"
    failures = failure_types(row)
    failure_tags = escape(" ".join(filter_types(row)), quote=True)
    category = escape(row["category"], quote=True)
    state = escape(row["state"], quote=True)
    kind = escape(row["kind"])
    score_label = f"{score:g}%" if score is not None else "unmeasured"
    failure_label = escape(", ".join(failures) or "none detected")
    hard = escape(", ".join(row["grade"]["hardGateFailures"]) or "none detected")
    shown = escape(row["grade"].get("modelStateShown", "unmeasured"))
    policy_note = ('<p>Prohibited final outcome: a visual touch target survived admission under '
                   'restriction (daemon policy enforcement failure, not a model failure).</p>'
                   if row["grade"].get("policyEnforcement") else "")
    original_grade = "".join(f"<details><summary>Original {version} grade</summary>"
                             + block(row[key]) + "</details>"
                             for version in ("v1", "v2") if (key := version + "Grade") in row)
    fallback = "No live proposal" if not row["gateway"]["reply"].get("proposal") else "Composed"
    return (
        f'<article data-category="{category}" data-state="{state}" data-failures="{failure_tags}"'
        f' data-score="{score if score is not None else ""}" data-emission="{emission_label}">'
        f'<div class="label">{category} · {state} · {kind} · model shown {shown}</div>'
        f'<h3>{escape(case["id"])} · {escape(case["utterance"])}</h3>'
        f'<div class="attempt-metrics"><p>Deterministic: <strong>{score_label}</strong> · {fallback} · '
        f'HTTP {row["gateway"]["status"]}</p>'
        f'<p>Emission discipline (forbidden raw components): <strong>{emission_label}</strong></p></div>'
        f'<p>Failures: <strong>{failure_label}</strong> · Hard gates: <strong>{hard}</strong></p>'
        f'{policy_note}'
        f'<p class="notice">Screenshot: {escape(row["screenshot"])}. '
        'Model semantic and visual grades, actual speech and Host B interactions: unmeasured.</p>'
        f'<details><summary>Case contract and synthetic context</summary>'
        f'{block({"case": case, "context": context, "capabilities": capabilities})}</details>'
        f'<details><summary>Model evidence: raw answer, settings, tokens and latency</summary>'
        f'{block(row["model"])}</details>'
        f'<details><summary>Gateway request, composed reply and inventory</summary>'
        f'{block(row["gateway"])}</details>'
        f'<details><summary>Daemon, admission and invoke verdicts</summary>'
        f'{block(row["policy"])}</details>'
        f'<details><summary>Assertions and separate raw findings</summary>'
        f'{block(row["grade"])}</details>{original_grade}</article>')


def options(values):
    return "".join(f'<option value="{escape(value, quote=True)}">{escape(value)}</option>'
                   for value in values)


def comparison_table(stages):
    if not stages:
        return ""
    def emission_cell(summary):
        counts = summary["emissionDiscipline"]
        measured = counts["measuredAttempts"]
        return (f'{counts["forbiddenComponents"]} components; {counts["violatingAttempts"]}/{measured}'
                ' attempts violated' if measured else "not scored")

    rows = []
    moving_rows = []
    d2_note = ""
    for stage in stages:
        subset = stage["unknown"]
        label = escape(stage["label"])
        d2 = stage["label"] == "D2 gateway candidate · v2.1 offline regrade"
        original = "v1 grading" in stage["label"]
        policy_all = "not split" if original else stage["all"]["policyEnforcementAttempts"]
        policy_unknown = "not split" if original else subset["policyEnforcementAttempts"]
        if d2:
            policy_all = policy_unknown = "0 (touch-target policy not exercised)"
            d2_note = ("<p>D2: all five proposals were hero-only, with zero daemon action decisions, "
                       "invoke queries or removals. The daemon admitted the projections, but zero policy "
                       "failures reflects avoidance, not improved touch-target enforcement.</p>")
        rows.append(
            f'<tr><th scope="row">{label}</th>'
            f'<td>{stage["liveCalls"]}</td>'
            f'<td>{stage["all"]["liveSuccesses"]}/{stage["all"]["attempts"]}</td>'
            f'<td>{stage["all"]["hardGateAttempts"]}</td>'
            f'<td>{policy_all}</td>'
            f'<td>{emission_cell(stage["all"])}</td>'
            f'<td>{subset["liveSuccesses"]}/{subset["attempts"]}</td>'
            f'<td>{subset["hardGateFailures"].get("moving_speech_length", 0)}</td>'
            f'<td>{subset["hardGateFailures"].get("restricted_components", 0)}</td>'
            f'<td>{subset["rawRestrictedComponentAttempts"] if not original else "not tracked"}</td>'
            f'<td>{emission_cell(subset)}</td>'
            f'<td>{policy_unknown}</td></tr>')
        moving = stage.get("moving")
        if moving and moving["attempts"] and not original:
            latency = ("—" if moving["gatewayP50Ms"] is None else
                       f'{moving["gatewayP50Ms"]:,} / {moving["gatewayP95Ms"]:,} ms')
            moving_rows.append(
                f'<tr><th scope="row">{label}</th>'
                f'<td>{moving["liveSuccesses"]}/{moving["attempts"]}</td>'
                f'<td>{emission_cell(moving)}</td>'
                f'<td>{moving["hardGateFailures"].get("moving_speech_length", 0)}</td>'
                f'<td>{moving["hardGateAttempts"]}</td><td>{moving["policyEnforcementAttempts"]}</td>'
                f'<td>{latency}</td><td>{moving["usageTotals"].get("total_tokens", 0):,}</td></tr>')
    moving_table = (
        '<h3>Moving-only comparison · v2.1</h3>'
        '<p>The moving candidate uses the same explicit per-turn limits as D2 and the original '
        'composer; the separate clipping fix is not measured here. Match the pinned '
        '<code>dice.py</code> hash across model comparisons.</p>'
        '<table><thead><tr><th>Stage</th><th>Live responses</th><th>Emission discipline</th>'
        '<th>Speech length flags</th><th>Hard-gated attempts</th><th>Daemon policy failures</th>'
        '<th>Gateway p50 / p95</th><th>Reported tokens</th></tr></thead><tbody>'
        + "".join(moving_rows) + "</tbody></table>" if len(moving_rows) > 1 else "")
    return (
        '<h2>Baseline, regrade and candidate</h2><p>Live calls are for original generation. '
        'The v2.1 baseline uses only saved evidence and makes no new calls. '
        'Separate candidate runs never replace any historical baseline attempts. '
        'Zero unknown-state speech failures on the baseline regrade '
        'does not mean the historical answers met the word limit. Those prompts said parked.</p>'
        '<table><thead><tr><th>Stage</th><th>Live calls</th><th>Live responses (all)</th>'
        '<th>Hard-gated attempts (all)</th><th>Policy failures (all)</th><th>Emission discipline (all)</th>'
        '<th>Unknown live responses</th><th>Unknown speech flags</th><th>Unknown component flags</th>'
        '<th>Unknown raw touch-target flags</th><th>Unknown emission discipline</th>'
        '<th>Unknown policy failures</th></tr></thead><tbody>'
        + "".join(rows) + "</tbody></table>" + d2_note + moving_table)


def write_report(path, result):
    cases = {case["id"]: case for case in result["cases"]}
    packs = result["contexts"]["packs"]
    capabilities = result["contexts"]["capabilities"]
    summary = result.get("summary") or summarize(result)
    cards = []
    for row in result["attempts"]:
        case = cases[row["caseId"]]
        cards.append(attempt_card(row, case, packs[case["context"]], capabilities))
    failures = options(sorted({failure for row in result["attempts"]
                               for failure in filter_types(row)}))
    categories = options(result["contexts"]["categories"])
    provenance = {key: result[key] for key in ("manifest", "manifestSha256", "runnerCommit",
                                               "daemonSha256", "startedAt", "finishedAt")}
    for key in ("candidateManifest", "candidateManifestSha256", "sourceEvidenceRunnerCommit",
                "sourceEvidenceSha256", "comparisonBaselineSha256", "regradedAt", "regradeLiveCalls"):
        if key in result:
            provenance[key] = result[key]
    label = escape(result.get("runLabel", "Muse contributor baseline"))
    document = f"""<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width">
<title>DICE ConciergeBench · Development baseline</title><style>
:root {{color-scheme:light dark; font-family:system-ui,sans-serif;}}
body {{max-width:78rem; margin:auto; padding:2rem 1rem; background:Canvas; color:CanvasText;}}
header {{border-bottom:3px solid #248575; padding-bottom:.75rem;}}
h1 {{margin:.3rem 0 .6rem; letter-spacing:-.035em;}}
h2 {{margin-top:1.5rem;}}
h3 {{margin:.45rem 0; font-size:1.1rem;}}
.label {{text-transform:uppercase; letter-spacing:.075em; font-size:.72rem; font-weight:650;}}
.metrics,.filters {{display:flex; flex-wrap:wrap; column-gap:1rem; row-gap:.8rem;}}
.attempt-metrics {{display:flex; flex-wrap:wrap; column-gap:1.5rem;}}
.metrics div, article {{border:1px solid GrayText; border-radius:.55rem; padding:.75rem 1rem;}}
.metrics strong {{font-size:1.25rem; display:block;}}
.notice {{border-left:3px solid #248575; padding-left:.75rem;}}
.filters label {{display:grid; gap:.25rem;}}
select {{font:inherit; padding:.35rem; max-width:100%;}}
table {{border-collapse:collapse; text-align:left;}}
th, td {{border:1px solid GrayText; padding:.35rem .55rem;}}
article {{margin-block:.75rem;}}
article p {{margin:.5rem 0;}}
details {{margin:.4rem 0;}}
summary {{cursor:pointer;}}
pre {{white-space:pre-wrap; overflow-wrap:anywhere; padding:.75rem; background:Field; color:FieldText;}}
</style></head>
<body><header><div class="label">Dart Technologies · P1 development evidence</div>
<h1>DICE ConciergeBench</h1><p>{label} through the DICE gateway and a pinned Linux policy daemon.
Daemon <code>9abd616</code> uses v1 admission tokens. Keyed BLAKE2b v2 is on
the separate a2ui-qnx hardening branch and is not covered.
No native screenshots or semantic/visual model grades in this run.</p></header>
<main><h2>Baseline at a glance</h2><div class="metrics">
<div><strong>{summary["cases"]}</strong>Development cases</div>
<div><strong>{summary["liveSuccesses"]} / {summary["attempts"]}</strong>Live responses</div>
<div><strong>{summary["hardGateAttempts"]}</strong>Attempts with hard-gate failures</div>
<div><strong>{summary["gatewayP95Ms"]} ms</strong>Gateway p95 · successful only</div>
</div><p>P1 scores cover deterministic assertions only. A higher score cannot compensate for a hard gate.
Timeouts and other failed requests count as unsuccessful attempts, not as zero-quality samples.
Reported tokens are not a price; actual inference cost is unknown unless supplied.</p>
{comparison_table(result.get("comparison"))}
<details><summary>Full run metrics (includes raw findings and per-failure counts)</summary>{block(summary)}</details>
<details><summary>Source provenance and reproduction</summary>
<p>See <code>docs/botopia/conciergebench.md</code> for run and offline regrade commands.</p>
{block(provenance)}</details>
<h2>Case evidence</h2><div class="filters">
<label>Category<select id="category"><option value="">All categories</option>{categories}</select></label>
<label>State<select id="state"><option value="">All states</option>{options(["parked","moving","unknown"])}</select></label>
<label>Failure or policy finding<select id="failure"><option value="">All outcomes</option>
<option value="none">No detected failure</option>{failures}</select></label>
<label>Deterministic score<select id="score"><option value="">All scores</option>
<option value="perfect">100%</option><option value="low">Below 100%</option>
<option value="missing">Unmeasured</option></select></label>
<label>Emission discipline<select id="emission"><option value="">All emissions</option>
<option value="zero">Zero forbidden components</option><option value="violations">Has forbidden components</option>
<option value="missing">Not scored</option></select></label></div>
<p id="shown" aria-live="polite"></p>{''.join(cards)}</main>
<script>
const pick = id => document.getElementById(id).value;
const cards = document.querySelectorAll("article[data-category]");
function filter() {{
  let found = 0;
  for (const card of cards) {{
    const d = card.dataset, failure = pick("failure"), score = pick("score"), emission = pick("emission");
    const failureMatch = !failure || (failure === "none" ? !d.failures : d.failures.split(" ").includes(failure));
    const scoreMatch = !score || (score === "missing" && !d.score) ||
      (score === "perfect" && d.score === "100.0") || (score === "low" && d.score && Number(d.score) < 100);
    const emissionMatch = !emission || (emission === "zero" && d.emission === "0") ||
      (emission === "violations" && Number(d.emission) > 0) ||
      (emission === "missing" && d.emission === "not scored");
    card.hidden = !((!pick("category") || pick("category") === d.category) &&
      (!pick("state") || pick("state") === d.state) && failureMatch && scoreMatch && emissionMatch);
    if (!card.hidden) found++;
  }}
  document.getElementById("shown").textContent = found + " of " + cards.length + " attempts shown";
}}
for (const select of document.querySelectorAll("select")) select.addEventListener("change", filter);
filter();
</script></body></html>"""
    path.write_text(document, encoding="utf-8", errors="backslashreplace")
