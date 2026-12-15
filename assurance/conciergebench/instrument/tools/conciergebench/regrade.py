#!/usr/bin/env python3
# Copyright (C) 2026 Dart Technologies
# Licensed under the Apache License, Version 2.0.
"""Apply the committed rubric to saved baseline and D2 evidence without network I/O."""

import argparse
import datetime as dt
from pathlib import Path

from run import (D2_REGRADING_LABEL, HERE, OFFLINE_BASELINE_LABEL, ROOT, digest, freeze, read_json,
                 revision, write_json)
from evaluate import grade
from report import comparison_row, write_report


def regrade(source, manifest, contexts, cases, rubric):
    if (source.get("schema") != "dice.conciergebench.results.v1"
            or source.get("manifestSha256") != manifest["previousManifestSha256"]
            or source["manifest"]["qnxBaseline"] != manifest["qnxBaseline"]
            or source["contexts"] != contexts):
        raise ValueError("input is not the frozen v1 development evidence")
    planned = {(case["id"], state, "live") for case in cases for state in case["states"]}
    planned.update((case["id"], case["states"][0], "injected-timeout")
                   for case in cases if case.get("syntheticTimeout"))
    attempts = source["attempts"]
    if len(attempts) != len(planned) or {
            (row["caseId"], row["state"], row["kind"]) for row in attempts} != planned:
        raise ValueError("input evidence does not exactly cover the v1 development variants")
    by_id = {case["id"]: case for case in cases}
    rows = regrade_attempts(attempts, by_id, rubric, "v1Grade")
    return rows, [
        comparison_row("Muse baseline · original v1 grading", source["plannedLiveCalls"], attempts),
        comparison_row(OFFLINE_BASELINE_LABEL, 0, rows),
    ]


def regrade_attempts(attempts, cases, rubric, original_key):
    return [{**row, original_key: row["grade"], "grade": grade(row, cases[row["caseId"]], rubric)}
            for row in attempts]


def regrade_candidate(source, manifest, contexts, cases, rubric):
    pinned = read_json(HERE / "candidate-unknown.json")
    expected = {case["id"]: case for case in cases if "unknown" in case["states"]}
    attempts = source["attempts"]
    if (source.get("schema") != "dice.conciergebench.results.v2"
            or source.get("manifestSha256") != manifest["v2ManifestSha256"]
            or source["manifest"]["qnxBaseline"] != manifest["qnxBaseline"]
            or source["contexts"] != contexts
            or source["candidateManifest"]["diceSha256"] != pinned["diceSha256"]
            or source["plannedLiveCalls"] != len(expected) or len(attempts) != len(expected)
            or {(row["caseId"], row["state"], row["kind"]) for row in attempts}
            != {(case_id, "unknown", "live") for case_id in expected}):
        raise ValueError("input is not the saved D2 unknown-state run")
    return regrade_attempts(attempts, expected, rubric, "v2Grade")


def save_regrade(out, source_path, source, manifest, cases, rubric, rows, comparison):
    out.mkdir(parents=True, exist_ok=False, mode=0o700)
    result = {**source, "schema": "dice.conciergebench.results.v2",
              "manifest": manifest, "manifestSha256": digest(HERE / "manifest.json"),
              "runnerCommit": revision(ROOT), "sourceEvidenceRunnerCommit": source["runnerCommit"],
              "sourceEvidenceSha256": digest(source_path), "regradedAt": dt.datetime.now(
                  dt.timezone.utc).isoformat(), "runLabel": comparison[-1]["label"],
              "plannedLiveCalls": 0, "regradeLiveCalls": 0, "cases": cases, "rubric": rubric,
              "attempts": rows, "comparison": comparison, "summary": comparison[-1]["all"]}
    write_json(out / "results.json", result)
    write_report(out / "index.html", result)
    print(f"Regraded {len(rows)} saved attempts with 0 live calls: {out}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", type=Path, required=True, help="original v1 results.json")
    parser.add_argument("--candidate", type=Path, help="original D2 results.json")
    parser.add_argument("--out", type=Path, required=True, help="new output directory")
    args = parser.parse_args()
    manifest, contexts, cases, rubric = freeze("regrade")
    source = read_json(args.input)
    rows, comparison = regrade(source, manifest, contexts, cases, rubric)
    candidate = read_json(args.candidate) if args.candidate else None
    if candidate is not None:
        candidate_rows = regrade_candidate(candidate, manifest, contexts, cases, rubric)
    save_regrade(args.out, args.input, source, manifest, cases, rubric, rows, comparison)
    if candidate is not None:
        stage = comparison_row(D2_REGRADING_LABEL,
                               candidate["plannedLiveCalls"], candidate_rows)
        save_regrade(args.out / "d2", args.candidate, candidate, manifest, candidate["cases"],
                     rubric, candidate_rows, [*comparison, stage])


if __name__ == "__main__":
    main()
