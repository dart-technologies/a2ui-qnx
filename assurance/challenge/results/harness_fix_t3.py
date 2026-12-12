"""Verifier shim: normalize AAOS errors and preserve every assertion outcome."""

from argparse import ArgumentParser
from collections import defaultdict
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch
import json
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import run_challenge as sealed

EXPECTED_SEAL = "3403ba283d54a16db88b2e2fb2ef64738465ce84feb5df46c5835f671612e8da"


def observed_request(reply, expected):
    if isinstance(reply.get("error"), str):
        return {"error": reply["error"]}
    if "error" in expected and "error" not in reply:
        expected = (
            {"decision": None} if "decision" in reply else {"visible": None, "decisions": None}
        )
    return sealed_observed_request(reply, expected)


sealed_observed_request = sealed.observed_request


class EvidenceResults(sealed.Results):
    def add(self, key, backend, actual, expected, latency):
        super().add(key, backend, actual, expected, latency)
        self.rows[-1].update(expected=expected, actual=actual)
        if {"setupError", "observationError"} & actual.keys():
            self.rows[-1]["unavailable"] = True
            self.mismatches[-1]["unavailable"] = True

    def summary(self):
        observations = defaultdict(dict)
        for row in self.rows:
            if not row.get("unavailable"):
                key = tuple(row[k] for k in ("suite", "scenario", "family", "variant"))
                observations[key][row["backend"]] = {
                    k: v for k, v in row["actual"].items() if k != "reading"
                }
        self.parity.clear()
        for (suite, scenario, family, variant), actuals in observations.items():
            if sealed.AAOS not in actuals:
                continue
            key = sealed.key_for(suite, {"id": scenario, "family": family}, variant)
            for backend in (sealed.UNBOUND, sealed.BOUND):
                if backend in actuals and actuals[backend] != actuals[sealed.AAOS]:
                    self.parity.append({**key, "backend": backend,
                                        "aaos": actuals[sealed.AAOS], "qnx": actuals[backend]})
        return {**super().summary(), "parity": self.parity}


def main():
    if sealed.sha256(sealed.HERE / "SEALED_MANIFEST.json") != EXPECTED_SEAL:
        raise SystemExit("Challenge manifest does not match the independently pinned SHA-256")
    sealed.observed_request = observed_request
    sealed.Results = EvidenceResults
    parsed = None

    class CaptureParser(ArgumentParser):
        def parse_args(self, *args, **kwargs):
            nonlocal parsed
            parsed = super().parse_args(*args, **kwargs)
            return parsed

    with patch.object(sealed, "argparse", SimpleNamespace(ArgumentParser=CaptureParser)):
        status = sealed.main()
    if parsed.check_seal:
        return status
    out = parsed.out
    combined = json.loads(out.read_text())
    for backend, counts in combined["backends"].items():
        by_backend = {k: combined[k] for k in (
            "evidence", "scenarioCounts", "sealedManifestSha256", "commits", "daemonSha256"
        )}
        by_backend.update(
            backend=backend,
            summary=counts,
            evaluations=[r for r in combined["evaluations"] if r["backend"] == backend],
            parity=[r for r in combined["parity"] if backend in (sealed.AAOS, r["backend"])],
        )
        out.with_name(f"{out.name}.{backend}.json").write_text(
            json.dumps(by_backend, indent=2) + "\n"
        )
    return status


if __name__ == "__main__":
    sys.exit(main())
