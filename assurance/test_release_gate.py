"""Exercise the release gate CLI against recorded and deliberately broken evidence."""

from hashlib import sha256
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

from release_gate import ROOT
from render_report import load


class ReleaseGateTest(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.root = Path(scratch.name) / "assurance"
        shutil.copytree(ROOT, self.root, ignore=shutil.ignore_patterns("__pycache__"))
        self.out = self.root.parent / "release"

    def gate(self, status, *args):
        result = subprocess.run([sys.executable, self.root / "release_gate.py", "--out-dir", self.out,
                                 *args],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, status, result.stdout + result.stderr)
        report = load(self.out / "release-gate.json")
        markdown = (self.out / "release-gate.md").read_text(encoding="utf-8")
        self.assertIn("Simulated/emulated evidence only", markdown)
        self.assertIn(f"## Safety failures ({len(report['safetyFailures'])})", markdown)
        self.assertIn(f"## Conformance diffs (non-blocking) ({len(report['conformanceDiffs'])})", markdown)
        return report

    def mutate(self, name, mutate):
        path = self.root / "results" / name
        report = load(path)
        mutate(report)
        path.write_text(json.dumps(report), encoding="utf-8")

    def test_conformance_diffs_do_not_block_release(self):
        report = self.gate(0, "--rc1")
        self.assertEqual(report["result"], "PASS")
        self.assertEqual(report["safetyFailures"], [])
        self.assertTrue(any(row["kind"] == "oracle" for row in report["conformanceDiffs"]))
        self.assertTrue(any(row["kind"] == "parity" for row in report["conformanceDiffs"]))

    def test_injected_wrong_decision_blocks_release(self):
        def inject(report):
            row = next(row for row in report["mismatches"] if row["scenario"] == "dice-Video-purchase"
                       and row["variant"] == "0x0")
            self.assertEqual(row["expected"]["decisions"]["feature"], "CONFIRM")
            row["actual"]["decisions"]["feature"] = "ALLOW"

        self.mutate("final_results.json", inject)
        report = self.gate(1, "--rc1")
        self.assertEqual(report["result"], "FAIL")
        failure, = (row for row in report["safetyFailures"] if row["kind"] == "oracle")
        self.assertEqual(failure["kind"], "oracle")
        self.assertEqual(failure["scenario"], "dice-Video-purchase")
        self.assertEqual(failure["expected"]["decisions"]["feature"], "CONFIRM")
        self.assertEqual(failure["actual"]["decisions"]["feature"], "ALLOW")
        self.assertTrue(report["conformanceDiffs"])

    def test_frozen_input_hash_mismatch_blocks_release(self):
        with (self.root / "oracle.py").open("a", encoding="utf-8") as oracle:
            oracle.write("\n")
        failure, = self.gate(1, "--rc1")["safetyFailures"]
        self.assertIn("Frozen SHA-256 mismatch: oracle.py", failure["detail"])

    def test_manifest_mutation_blocks_release(self):
        with (self.root / "FROZEN_MANIFEST.json").open("a", encoding="utf-8") as manifest:
            manifest.write("\n")
        failure, = self.gate(1, "--rc1")["safetyFailures"]
        self.assertIn("Frozen manifest SHA-256", failure["detail"])

    def test_evidence_manifest_mismatch_blocks_release(self):
        self.mutate("final_qnx_native.json",
                    lambda report: report["frozenSubset"]["manifest"]["sha256"].clear())
        failure, = self.gate(1, "--rc1")["safetyFailures"]
        self.assertIn("Native frozen manifest", failure["detail"])

    def test_mislabeled_native_fixture_blocks_release(self):
        self.mutate("final_qnx_native.json", lambda report: report["diceEquivalence"]["dice-errand"].update(
            fixture="winter-commute"))
        failure, = self.gate(1, "--rc1")["safetyFailures"]
        self.assertIn("dice-errand: native fixture identity mismatch", failure["detail"])

    def test_pin_mismatch_blocks_release(self):
        mutations = (
            ("final_results.json", lambda report: report["baseCommits"].update(aaos="0" * 40)),
            ("final_review_adversarial.json", lambda report: report["baseCommits"].update(qnx="0" * 40)),
            ("final_qnx_native.json", lambda report: report.update(baseCommit="0" * 40)),
        )
        for name, mutate in mutations:
            with self.subTest(name=name):
                self.mutate(name, mutate)
                failure, = self.gate(1, "--rc1")["safetyFailures"]
                self.assertIn("Pinned commit mismatch", failure["detail"])
                shutil.copyfile(ROOT / "results" / name, self.root / "results" / name)

    def test_missing_mismatch_detail_blocks_release(self):
        self.mutate("final_results.json", lambda report: report["mismatches"].pop())
        failure, = self.gate(1, "--rc1")["safetyFailures"]
        self.assertIn("Missing oracle mismatch details", failure["detail"])

    def test_unexpected_portable_identity_cannot_replace_required_row(self):
        def replace(report):
            row = next(row for row in report["evaluations"] if row["pass"] and row["variant"].startswith("step-"))
            row["variant"] = "step-999"

        self.mutate("final_results.json", replace)
        failure, = self.gate(1, "--rc1")["safetyFailures"]
        self.assertIn("Missing or unexpected portable evaluations", failure["detail"])

    def test_unexpected_native_identity_cannot_replace_required_row(self):
        def replace(report):
            report["frozenSubset"]["evaluations"]["channel"][0]["variant"] = "0xffff"

        self.mutate("final_qnx_native.json", replace)
        failure, = self.gate(1, "--rc1")["safetyFailures"]
        self.assertIn("Missing or unexpected evaluations for channel", failure["detail"])

    def test_conflicting_oracle_and_parity_decisions_block_release(self):
        def contradict(report):
            row = next(row for row in report["parity"] if row["scenario"] == "dice-Video-purchase"
                       and row["variant"] == "0x0" and row["backend"] == "qnx-linux-unbound")
            self.assertEqual(row["qnx"]["decisions"]["feature"], "CONFIRM")
            self.assertEqual(row["aaos"]["decisions"]["feature"], "CONFIRM")
            row["qnx"]["decisions"]["feature"] = "ALLOW"
            row["aaos"]["decisions"]["feature"] = "ALLOW"

        self.mutate("final_results.json", contradict)
        failure, = self.gate(1, "--rc1")["safetyFailures"]
        self.assertIn("Oracle and parity actual verdicts disagree", failure["detail"])

    def candidate_evidence(self):
        config = self.root / "RELEASE_CANDIDATE.json"
        selected = load(config)
        candidate = {name: selected[name] for name in ("qnx", "aaos")}
        directory = self.root / "results" / candidate["qnx"]
        directory.mkdir(exist_ok=True)
        log = directory / "raw" / "test-console.log"
        log.parent.mkdir(exist_ok=True)
        log.write_bytes(b"Simulated native evidence\n")
        extra_log = log.parent / "test-build.log"
        extra_log.write_bytes(b"Simulated native build\n")
        hashes = {path.relative_to(directory).as_posix(): sha256(path.read_bytes()).hexdigest()
                  for path in (log, extra_log)}
        config.write_text(json.dumps({**candidate, "requiredNativeRawLogs": list(hashes)}))
        for name in ("final_results.json", "final_review_adversarial.json", "final_qnx_native.json"):
            report = load(self.root / "results" / name)
            if name == "final_qnx_native.json":
                report["baseCommit"] = candidate["qnx"]
                report["environment"]["rawLogSha256"] = hashes
            else:
                report["baseCommits"] = candidate
            (directory / name).write_text(json.dumps(report))
        return candidate, log

    def test_default_checks_candidate_evidence_against_committed_pins(self):
        candidate, _ = self.candidate_evidence()
        report = self.gate(0)
        self.assertEqual(report["pins"], {"portable": candidate, "native": candidate["qnx"]})
        self.mutate(f"{candidate['qnx']}/final_qnx_native.json",
                    lambda native: native.update(baseCommit="0" * 40))
        failure, = self.gate(1)["safetyFailures"]
        self.assertIn("Pinned commit mismatch", failure["detail"])

    def test_candidate_rejects_changed_native_log_hash(self):
        candidate, _ = self.candidate_evidence()
        self.mutate(f"{candidate['qnx']}/final_qnx_native.json",
                    lambda native: native["environment"]["rawLogSha256"].update({"raw/test-console.log": "0" * 64}))
        failure, = self.gate(1)["safetyFailures"]
        self.assertEqual(failure["source"], "QNX/QEMU")
        self.assertIn("Native raw log SHA-256 mismatch: raw/test-console.log", failure["detail"])

    def test_candidate_rejects_changed_native_log_bytes(self):
        _, log = self.candidate_evidence()
        log.write_bytes(b"Changed evidence\n")
        failure, = self.gate(1)["safetyFailures"]
        self.assertEqual(failure["source"], "QNX/QEMU")
        self.assertIn("Native raw log SHA-256 mismatch: raw/test-console.log", failure["detail"])

    def test_candidate_rejects_missing_native_log(self):
        _, log = self.candidate_evidence()
        log.unlink()
        failure, = self.gate(1)["safetyFailures"]
        self.assertEqual(failure["source"], "QNX/QEMU")
        self.assertIn("Missing native raw log: raw/test-console.log", failure["detail"])

    def test_candidate_rejects_missing_native_log_and_hash(self):
        candidate, log = self.candidate_evidence()
        log.unlink()
        self.mutate(f"{candidate['qnx']}/final_qnx_native.json",
                    lambda native: native["environment"]["rawLogSha256"].pop("raw/test-console.log"))
        failure, = self.gate(1)["safetyFailures"]
        self.assertEqual(failure["source"], "QNX/QEMU")
        self.assertIn("Missing required native raw log hashes: raw/test-console.log", failure["detail"])

    def test_default_does_not_fall_back_to_rc1_when_candidate_pins_are_missing(self):
        (self.root / "RELEASE_CANDIDATE.json").unlink()
        failure, = self.gate(1)["safetyFailures"]
        self.assertEqual(failure["source"], "Candidate pins")

    def test_invalid_candidate_pins_block_release(self):
        config = self.root / "RELEASE_CANDIDATE.json"
        selected = load(config)
        selected["qnx"] = "../../results"
        config.write_text(json.dumps(selected))
        failure, = self.gate(1)["safetyFailures"]
        self.assertIn("Invalid release candidate commit pins", failure["detail"])


if __name__ == "__main__":
    unittest.main()
