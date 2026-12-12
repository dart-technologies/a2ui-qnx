"""Gate recorded BOTOPIA assurance evidence (simulated/emulated only)."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import re

from render_report import load

ROOT = Path(__file__).resolve().parent
FROZEN_MANIFEST_SHA = "aaad78d90a7170043e3a8a61831b868e3e74998c73685528fb1852f2944b1af6"
FROZEN_FILES = {"oracle.py", "scenarios/main_suite.json", "scenarios/heldout_suite.json"}
PORTABLE_PINS = {
    "aaos": "8205e0ed86ed62adc6a333929535a3de7d236172",
    "qnx": "d0cd497c503cbcf7cf58e9f7a129fd6c4aaa5e78",
}
NATIVE_PIN = "7b4b44a6d8172af4e27bc87cde37d2f0c1cf8ed6"
REVIEW_SUITE_SHA = "19cdbd8bc6b52491389c5cfca31934763a352ea839f43c8d7d895d12beed9e69"
ROW_KEYS = ("suite", "scenario", "variant", "backend", "family")
QNX_BACKENDS = ("qnx-linux-bound", "qnx-linux-unbound")
PORTABLE_BACKENDS = ("aaos-model", *QNX_BACKENDS)
NATIVE_SCENARIOS = {
    "action-select", "catalog-TextField", "dice-Video-purchase", "ho-unicode-7",
    "reject-child-shape", "value-string-1",
}
SCOPE = "Simulated/emulated evidence only; not real-vehicle validation or certification."


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def require(condition, message):
    if not condition:
        raise ValueError(message)


def frozen_manifest():
    path = ROOT / "FROZEN_MANIFEST.json"
    require(digest(path) == FROZEN_MANIFEST_SHA, "Frozen manifest SHA-256 does not match the release pin")
    manifest = load(path)
    require(manifest["sha256"].keys() == FROZEN_FILES, "Unexpected frozen manifest entries")
    for name, expected in manifest["sha256"].items():
        require(digest(ROOT / name) == expected, f"Frozen SHA-256 mismatch: {name}")
    return manifest


def projection_structure(tree):
    if tree is None:
        return None
    return {
        key: [projection_structure(child) for child in value] if key == "children" else value
        for key, value in tree.items() if key not in {"title", "subtitle", "voicePhrase"}
    }


def parity_class(value):
    # The frozen oracle profiles generic AAOS unknown actions as consequential
    # and trusted daemon unknown actions as destructive.
    if value in ("CONSEQUENTIAL", "DESTRUCTIVE"):
        return "CONFIRMABLE"
    return value


def safety_fields(verdict, parity):
    fields = dict(verdict)
    if "projection" in fields:
        fields["projection"] = projection_structure(fields["projection"])
    if parity:
        if "class" in fields:
            fields["class"] = parity_class(fields["class"])
        if "classes" in fields:
            fields["classes"] = {key: parity_class(value) for key, value in fields["classes"].items()}
    return fields


class Gate:
    def __init__(self):
        self.checks = []
        self.safety = []
        self.conformance = []

    def check(self, name, action):
        failures = len(self.safety)
        try:
            action()
        except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
            self.safety.append({"source": name, "kind": "integrity", "detail": str(error)})
        self.checks.append({"source": name, "pass": len(self.safety) == failures})

    def compare(self, source, kind, row, expected, actual):
        require(isinstance(expected, dict) and isinstance(actual, dict), f"{kind}: verdicts must be objects")
        if expected == actual:
            return
        parity = kind == "parity"
        findings = self.conformance if safety_fields(expected, parity) == safety_fields(actual, parity) else self.safety
        findings.append({
            "source": source, "kind": kind, **{key: row[key] for key in ROW_KEYS if key in row},
            "expected": expected, "actual": actual,
        })


def identity(row):
    key = tuple(row[name] for name in ROW_KEYS)
    require(all(isinstance(value, str) and value for value in key), "Invalid evaluation identity")
    return key


def required_identities(suite, cases, backends, qnx_only):
    keys = set()
    for case in cases:
        if "probe" in case:
            variants = ((str(variant), qnx_only) for variant in case["variants"])
        elif "steps" in case:
            variants = ((f"step-{index}", qnx_only if "admit" in step else backends)
                        for index, step in enumerate(case["steps"], 1)
                        if "signal" not in step and "waitMs" not in step)
        else:
            variants = (("untrusted" if reading is None else hex(reading["mask"]), backends)
                        for reading in case["readings"])
        keys.update((suite, case["id"], variant, backend, case["family"])
                    for variant, targets in variants for backend in targets)
    return keys


def portable(gate, source, report, manifest, required, pins):
    require(report["frozenManifest"] == manifest, "Evidence frozen manifest does not match local inputs")
    require(report["baseCommits"] == pins,
            f"Pinned commit mismatch: expected {pins}, got {report['baseCommits']}")
    rows = {}
    for row in report["evaluations"]:
        key = identity(row)
        require(key not in rows and type(row["pass"]) is bool, f"Duplicate or malformed evaluation: {key}")
        rows[key] = row["pass"]
    require(rows.keys() == required and report["totalEvaluations"] == len(rows),
            "Missing or unexpected portable evaluations")

    failed = {key for key, passed in rows.items() if not passed}
    oracle_actuals = {}
    for row in report["mismatches"]:
        key = identity(row)
        require(key in failed and key not in oracle_actuals and row["pass"] is False
                and row["expected"] != row["actual"], f"Inconsistent mismatch record: {key}")
        gate.compare(source, "oracle", row, row["expected"], row["actual"])
        # Signal-accounting metadata is added only to the oracle record.
        oracle_actuals[key] = {field: value for field, value in row["actual"].items()
                               if field != "unexpectedReading"}
    require(oracle_actuals.keys() == failed and report["oracleMismatches"] == len(oracle_actuals),
            "Missing oracle mismatch details")

    seen = set()
    for row in report["parity"]:
        key = identity(row)
        aaos_key = (*key[:3], "aaos-model", key[4])
        require(key in rows and aaos_key in rows and key != aaos_key
                and key not in seen and row["aaos"] != row["qnx"], f"Inconsistent parity record: {key}")
        for evaluation, verdict in ((aaos_key, row["aaos"]), (key, row["qnx"])):
            require(evaluation not in oracle_actuals or oracle_actuals[evaluation] == verdict,
                    f"Oracle and parity actual verdicts disagree: {evaluation}")
        seen.add(key)
        gate.compare(source, "parity", row, row["aaos"], row["qnx"])
    require(report["parityDivergences"] == len(seen), "Missing parity divergence details")


def verify_raw_logs(report, directory, required):
    logs = report["environment"]["rawLogSha256"]
    require(isinstance(logs, dict) and logs, "Missing native raw log hashes")
    missing = required.difference(logs)
    require(not missing, f"Missing required native raw log hashes: {', '.join(sorted(missing))}")
    for name, expected in logs.items():
        path = (directory / name).resolve()
        require(path.is_relative_to(directory), f"Native raw log path escapes evidence directory: {name}")
        require(path.is_file(), f"Missing native raw log: {name}")
        require(digest(path) == expected, f"Native raw log SHA-256 mismatch: {name}")


def native(gate, report, manifest, suites, pin, raw_log_directory, required_logs):
    source = "QNX/QEMU"
    require(report["baseCommit"] == pin,
            f"Pinned commit mismatch: expected {pin}, got {report['baseCommit']}")
    if raw_log_directory is not None:
        verify_raw_logs(report, raw_log_directory, required_logs)
    subset = report["frozenSubset"]
    require(subset["manifest"] == manifest, "Native frozen manifest does not match local inputs")
    require(subset["evaluations"].keys() == {"channel", "resmgr"}, "Missing or unexpected QNX seams")
    for seam, rows in subset["evaluations"].items():
        seen = set()
        for row in rows:
            row = {**row, "backend": seam}
            key = identity(row)
            require(key not in seen and row["pass"] is (row["expected"] == row["actual"]),
                    f"Duplicate or inconsistent native evaluation: {key}")
            seen.add(key)
            gate.compare(source, "oracle", row, row["expected"], row["actual"])
        required = set().union(*(required_identities(
            suite, (case for case in cases if case["id"] in NATIVE_SCENARIOS), (seam,), (seam,))
            for suite, cases in suites.items()))
        require(seen == required, f"Missing or unexpected evaluations for {seam}")

    stock = report["stockQnxIntegration"]
    require(stock["suitePass"] == 14 and stock["suiteFail"] == 0, "QNX integration failure or missing evidence")
    require(stock["endpointTests"]["pass"] == 27 and stock["endpointTests"]["fail"] == 0,
            "QNX endpoint failure or missing evidence")
    for fixture, count in (("dice-errand", 37), ("dice-chapters", 30)):
        evidence = report["diceEquivalence"][fixture]
        require(evidence["fixture"] == fixture, f"{fixture}: native fixture identity mismatch")
        paths = evidence["paths"]
        require(evidence["exitCode"] == 0 and evidence["result"] == "PASS" and evidence["cases_per_path"] == count
                and paths.keys() == {"linux-framed", "qnx-channel", "qnx-resmgr"},
                f"{fixture}: QNX equivalence failure or missing evidence")
        baseline = paths["linux-framed"]
        require(len(baseline) == count and all(rows.keys() == baseline.keys() for rows in paths.values()),
                f"{fixture}: missing or unexpected QNX equivalence cases")
        for backend in ("qnx-channel", "qnx-resmgr"):
            for case, expected in baseline.items():
                actual = paths[backend][case]
                if expected != actual:
                    gate.safety.append({"source": source, "kind": "native-equivalence", "scenario": fixture,
                                        "backend": backend, "variant": case, "expected": expected, "actual": actual})


def run(args):
    gate = Gate()
    manifests = []
    suites = {}
    pins = PORTABLE_PINS if args.rc1 else None
    native_pin = NATIVE_PIN if args.rc1 else None
    evidence = ROOT / "results"
    required_logs = None

    def candidate_pins():
        nonlocal pins, native_pin, evidence, required_logs
        selected = load(ROOT / "RELEASE_CANDIDATE.json")
        require(isinstance(selected, dict) and selected.keys() == PORTABLE_PINS.keys() | {"requiredNativeRawLogs"}
                and all(isinstance(selected.get(name), str) and re.fullmatch(r"[0-9a-f]{40}", selected[name])
                        for name in PORTABLE_PINS), "Invalid release candidate commit pins")
        logs = selected.get("requiredNativeRawLogs")
        require(isinstance(logs, list) and logs
                and all(isinstance(name, str) and name for name in logs)
                and len(set(logs)) == len(logs), "Invalid required native raw log list")
        required_logs = set(logs)
        pins = {name: selected[name] for name in PORTABLE_PINS}
        native_pin = pins["qnx"]
        evidence /= native_pin

    if not args.rc1:
        gate.check("Candidate pins", candidate_pins)

    def frozen_inputs():
        manifest = frozen_manifest()
        for suite in ("main", "heldout"):
            suites[suite] = load(ROOT / f"scenarios/{suite}_suite.json")
        manifests.append(manifest)

    gate.check("Frozen inputs", frozen_inputs)
    if manifests and not gate.safety:
        manifest = manifests[0]
        gate.check("Portable frozen suites", lambda: portable(gate, "Portable frozen suites",
            load(args.portable or evidence / "final_results.json"),
            manifest, set().union(*(required_identities(suite, cases, PORTABLE_BACKENDS, QNX_BACKENDS)
                                    for suite, cases in suites.items())), pins))

        def review():
            report = load(args.review or evidence / "final_review_adversarial.json")
            path = ROOT / "scenarios/review_adversarial.json"
            require(digest(path) == REVIEW_SUITE_SHA
                    and report["reviewSuiteSha256"] == REVIEW_SUITE_SHA, "Review suite SHA-256 mismatch")
            portable(gate, "Portable review probes", report, manifest, required_identities(
                "review-adversarial", load(path), PORTABLE_BACKENDS, QNX_BACKENDS), pins)

        gate.check("Portable review probes", review)
        native_report = args.native or evidence / "final_qnx_native.json"
        gate.check("QNX/QEMU", lambda: native(gate, load(native_report), manifest, suites, native_pin,
                                            None if args.rc1 else native_report.parent.resolve(), required_logs))
    return {"result": "FAIL" if gate.safety else "PASS", "scope": SCOPE,
            "pins": {"portable": pins, "native": native_pin} if pins is not None else None,
            "checks": gate.checks, "safetyFailures": gate.safety, "conformanceDiffs": gate.conformance}


def markdown(report):
    lines = ["# BOTOPIA release gate", "", f"**{report['result']}** — {report['scope']}", "", "## Checks", ""]
    for check in report["checks"]:
        lines.append(f"- {'PASS' if check['pass'] else 'FAIL'}: {check['source']}")
    for key, heading in (("safetyFailures", "Safety failures"), ("conformanceDiffs", "Conformance diffs (non-blocking)")):
        lines.extend(("", f"## {heading} ({len(report[key])})", ""))
        for finding in report[key]:
            label = " / ".join(finding[key] for key in ("source", "kind", "suite", "scenario", "variant", "backend")
                               if key in finding)
            detail = finding.get("detail")
            lines.append(f"- {label}" + (f": {detail}" if detail else ""))
        if not report[key]:
            lines.append("None.")
    lines.extend(("", "See the JSON report for expected and actual verdicts.", ""))
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rc1", action="store_true", help="check the original rc.1 evidence and pins")
    for name in ("portable", "review", "native"):
        parser.add_argument(f"--{name}", type=Path)
    parser.add_argument("--out-dir", type=Path, required=True)
    args = parser.parse_args()
    report = run(args)
    args.out_dir.mkdir(parents=True, exist_ok=True)
    (args.out_dir / "release-gate.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    (args.out_dir / "release-gate.md").write_text(markdown(report), encoding="utf-8")
    print(f"BOTOPIA release gate: {report['result']} ({len(report['safetyFailures'])} safety failures, "
          f"{len(report['conformanceDiffs'])} conformance diffs)")
    return int(report["result"] != "PASS")


if __name__ == "__main__":
    raise SystemExit(main())
