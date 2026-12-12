"""Render the BOTOPIA assurance report from recorded JSON evidence."""

import argparse
from hashlib import sha256
import json
import math
from pathlib import Path

ROOT = Path(__file__).resolve().parent
MISSING = "Not recorded"
DEFECTS = [
    {
        "defect": "Unbound admission accepts a mismatched projection tag",
        "rootCause": "The registry compared the recomputed checksum to the stored tag, not the supplied tag.",
    },
    {
        "defect": "AAOS does not consistently reject malformed child references",
        "rootCause": "The model skipped non-list children and coerced list entries to strings.",
    },
]


def load(path):
    return json.loads(path.read_text(encoding="utf-8"))


def fraction(passed, total):
    return f"{passed:,}/{total:,} ({passed / total:.1%})" if total else "No evaluations"


def heldout(report):
    rows = [row for row in report["evaluations"] if row["suite"] == "heldout"]
    return fraction(sum(row["pass"] for row in rows), len(rows))


def latency(report):
    samples = sorted(row["latencyMs"] for row in report["evaluations"])
    if not samples:
        return "No evaluations"
    return " / ".join(f"{samples[math.ceil(len(samples) * p) - 1]:.3f}" for p in (.5, .95))


def native_fraction(segments):
    segments = list(segments)
    if not segments:
        return MISSING
    passed = sum(row["pass"] for row in segments)
    return f"{passed:,}/{passed + sum(row['fail'] for row in segments):,}"


def native(report):
    dice = [row for fixture in report.get("diceEquivalence", {}).values()
            for path, row in fixture.get("countedByPath", {}).items()
            if path in ("qnx-channel", "qnx-resmgr")]
    subset = report.get("frozenSubset", {}).get("countedBySeam", {})
    endpoint = report.get("stockQnxIntegration", {}).get("endpointTests")
    return (f"DICE {native_fraction(dice)}; frozen subset {native_fraction(subset.values())}; "
            f"endpoint {native_fraction([endpoint] if endpoint is not None else [])}")


def cell(value):
    return str(value if value is not None else MISSING).replace("|", r"\|").replace("\n", " ")


def table(headers, rows):
    return [
        "| " + " | ".join(headers) + " |",
        "| " + " | ".join("---" for _ in headers) + " |",
        *("| " + " | ".join(cell(value) for value in row) + " |" for row in rows),
    ]


def verified_manifest(*reports):
    manifest = load(ROOT / "FROZEN_MANIFEST.json")
    names = ("oracle.py", "scenarios/main_suite.json", "scenarios/heldout_suite.json")
    hashes = {name: sha256((ROOT / name).read_bytes()).hexdigest() for name in names}
    if manifest["sha256"] != hashes or any(report["frozenManifest"] != manifest for report in reports):
        raise ValueError("Evidence or local inputs disagree with the frozen SHA-256 manifest")
    return manifest


def render(baseline, final, qnx_baseline, qnx_final, extra, metadata):
    manifest = verified_manifest(baseline, final, extra)
    defects = metadata.get("defects", DEFECTS)
    baseline_activity = metadata.get("baseline", {})
    final_activity = metadata.get("final", {})
    same_policy, same_native = baseline == final, qnx_baseline == qnx_final
    fixed = sum(defect.get("fixed") is True for defect in defects)
    rows = [
        ("Unique frozen scenarios", baseline["uniqueScenarios"], final["uniqueScenarios"]),
        ("Held-out scenarios", baseline["scenariosBySuite"]["heldout"], final["scenariosBySuite"]["heldout"]),
        ("Automated evaluations (frozen)", f"{baseline['totalEvaluations']:,}", f"{final['totalEvaluations']:,}"),
        ("Genuine defects found / fixed", f"{len(defects)} / 0",
         f"{len(defects)} / {fixed}" if not same_policy and all("fixed" in d for d in defects)
         else f"{len(defects)} / {MISSING}"),
        ("Held-out pass rate", heldout(baseline), heldout(final)),
        ("p50 / p95 latency (ms)", latency(baseline), latency(final)),
        ("Native QNX in QEMU (pass/total)", native(qnx_baseline), native(qnx_final)),
        ("Manual interventions during execution", baseline_activity.get("humanInterventions"),
         final_activity.get("humanInterventions")),
        ("Credits", baseline_activity.get("credits"), final_activity.get("credits")),
    ]
    lines = ["# BOTOPIA | DICE continuous assurance", "", "## 15-second summary", ""]
    if same_policy or same_native:
        reused = "portable and native" if same_policy and same_native else "portable" if same_policy else "native"
        lines += [f"**Dry run:** Final reuses baseline {reused} evidence; no improvement is claimed for it.", ""]
    lines += table(("Measure", "Baseline", "Final"), rows)
    extra_total = extra["totalEvaluations"]
    extra_pass = extra_total - extra["oracleMismatches"]
    lines += [
        "",
        f"Supplementary review: **{extra['uniqueScenarios']} scenarios, {fraction(extra_pass, extra_total)}**; "
        "not included in the frozen totals. Latency is nearest-rank over pooled JVM/Linux RPCs, "
        "not vehicle or native IPC latency.",
        "Interventions count manual execution of the assurance steps, not requester direction or PR approvals.",
        "",
        "## Defect & independent fix ledger",
        "",
    ]
    if defects:
        keys = ("defect", "rootCause", "fixPr", "independentReview", "regression", "heldout")
        lines += table(("Defect", "Root cause", "Fix PR", "Independent review", "Regression", "Held-out"),
                       ([defect.get(key) for key in keys] for defect in defects))
    else:
        lines.append("No genuine defects recorded in the supplied ledger.")
    lines += [
        "",
        "## Cross-backend parity & limitations",
        "",
        f"- Frozen oracle mismatches: **{baseline['oracleMismatches']} → {final['oracleMismatches']}**; "
        f"AAOS vs daemon parity divergences: **{baseline['parityDivergences']} → {final['parityDivergences']}**. "
        "A mismatch is not automatically a policy defect.",
        "- `voicePhrase`: the daemon can serialize the effective title fallback; Java and the oracle can "
        "report only the declared field. That wire-field delta need not change the action decision.",
        "- Unicode: Java counts UTF-16 code units; the daemon counts Unicode scalar values in UTF-8. "
        "The published contract does not settle the unit. Generic JVM and daemon unknown-action classes "
        "can also differ without changing the decision.",
        "- Assurance uses JVM and portable Linux runs plus native QNX binaries in QEMU. "
        "**Simulated/emulated evidence only; not real-vehicle validation or ASIL certification.**",
    ]
    native_commit = qnx_final.get("baseCommit")
    portable_commit = final.get("baseCommits", {}).get("qnx")
    if native_commit and portable_commit and native_commit != portable_commit:
        lines.append(f"- Final native evidence used `{native_commit[:8]}`; "
                     f"the final portable daemon used `{portable_commit[:8]}`.")
    lines += [
        "",
        "## Reproduce",
        "",
        "From `assurance/`, render from the saved evidence:",
        "",
        "```sh",
        "python3 render_report.py --baseline results/baseline_results.json --final results/final_results.json \\",
        "  --qnx-baseline results/baseline_qnx_native.json --qnx-final results/final_qnx_native.json \\",
        "  --review-extra results/baseline_review_adversarial.json \\",
        "  --defects-json results/defects_metadata.json",
        "```",
        "",
        "Run instructions: [assurance harness](README.md). Frozen input SHA-256 hashes "
        f"([manifest](FROZEN_MANIFEST.json), `{manifest['frozenAtUtc']}`):",
        "",
        *(f"- `{name}`: `{value}`" for name, value in sorted(manifest["sha256"].items())),
        "",
    ]
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__, epilog=(
        "Metadata JSON: defects[] entries accept defect, rootCause, fixPr, independentReview, "
        "regression, heldout and boolean fixed; baseline and final objects can each record "
        "credits and humanInterventions. Missing evidence is printed as Not recorded."
    ))
    for name in ("baseline", "final", "qnx-baseline", "qnx-final", "review-extra"):
        parser.add_argument(f"--{name}", type=Path, required=True)
    parser.add_argument("--defects-json", type=Path)
    parser.add_argument("--out", type=Path, default=ROOT / "ASSURANCE_REPORT.md")
    args = parser.parse_args()
    try:
        metadata = load(args.defects_json) if args.defects_json is not None else {}
        report = render(load(args.baseline), load(args.final), load(args.qnx_baseline),
                        load(args.qnx_final), load(args.review_extra), metadata)
        args.out.write_text(report, encoding="utf-8")
    except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
        parser.exit(1, f"Cannot render assurance report: {error}\n")
    print(f"Report written: {args.out}")


if __name__ == "__main__":
    main()
