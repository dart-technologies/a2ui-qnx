"""Run verified frozen scenarios against AAOS and the Linux portable daemon."""

import argparse
from collections import Counter, defaultdict
from contextlib import ExitStack, contextmanager
import json
import math
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time

from generate_scenarios import FROZEN, ROOT, write_json
from oracle import AdmissionOracle, digest, evaluate

REPO = ROOT.parent
OUTPOST = REPO.parent.parent
sys.path.insert(0, str(REPO / "ports/guest/python"))
from a2ui_client import _read_exact, encode_frame  # noqa: E402
from review_probes import (  # noqa: E402
    REQUEST_CAP, bound_titles, projection_admit, reply_frame, request_frame,
)

AAOS = "aaos-model"
UNBOUND = "qnx-linux-unbound"
BOUND = "qnx-linux-bound"
BACKENDS = (AAOS, UNBOUND, BOUND)


def compact(data):
    return json.dumps(data, ensure_ascii=False, separators=(",", ":"))


def semantic(reply):
    if "error" in reply:
        return {"error": reply["error"]["category"]}
    if "admit" in reply:
        return {"admit": reply["admit"]}
    if "decision" in reply:
        return {"class": reply["class"], "decision": reply["decision"]}
    return {key: reply[key] for key in ("projection", "classes", "decisions")}


def projection_bytes(raw):
    # Daemon objects serialize with sorted keys, so nested strings cannot
    # precede the outer projection key. Decode only to find its end offset.
    wire = raw.decode()
    start = wire.index('"projection":') + len('"projection":')
    _, count = json.JSONDecoder().raw_decode(wire[start:])
    return wire[start:start + count]


def json_text(request):
    return request if isinstance(request, str) else compact(request)


def mapped(request, namespace):
    if isinstance(request, str):
        return request
    return {**request, "display": f"{namespace}.{request.get('display', 'driver')}"}


def revision(root):
    return subprocess.check_output(["git", "-C", root, "rev-parse", "HEAD"], text=True).strip()


def verify_frozen():
    manifest = json.loads((ROOT / "FROZEN_MANIFEST.json").read_text())
    if manifest["sha256"] != {name: digest(ROOT / name) for name in FROZEN}:
        raise SystemExit("Frozen manifest hash verification failed; baseline was not run")
    return manifest


@contextmanager
def child(command, **options):
    process = subprocess.Popen(command, **options)
    try:
        yield process
    finally:
        if process.poll() is None:
            process.terminate()
        try:
            process.wait(timeout=3)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()


class Portable:
    def __init__(self, stack, executable, work, bound):
        name = "b" if bound else "u"
        self.drive_path = work / f"{name}d"
        self.signal_path = work / f"{name}s"
        log = stack.enter_context((work / f"{name}.log").open("w+"))
        args = [executable, "--socket", self.drive_path, "--signal-dev", self.signal_path]
        process = stack.enter_context(child(
            args + (["--admit-bind-state"] if bound else []),
            stdout=log, stderr=subprocess.STDOUT,
        ))
        end = time.monotonic() + 5
        while not (self.drive_path.exists() and self.signal_path.exists()):
            if process.poll() is not None or time.monotonic() >= end:
                log.seek(0)
                raise RuntimeError(f"Daemon failed startup: {log.read()}")
            time.sleep(0.01)
        self.stream = stack.enter_context(socket.socket(socket.AF_UNIX, socket.SOCK_STREAM))
        self.stream.settimeout(3)
        self.stream.connect(str(self.drive_path))
        self.datagram = stack.enter_context(socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM))
        self.datagram.settimeout(3)
        self.datagram.bind(str(work / f"{name}c"))

    def signal(self, update):
        self.datagram.sendto(compact({"source": "delivered", **update}).encode(), str(self.signal_path))
        ack = self.datagram.recv(512)
        if ack != b"ok\n":
            raise RuntimeError(f"Safety intake rejected setup: {ack!r}: {update!r}")

    def request(self, request):
        self.stream.sendall(encode_frame(json_text(request).encode()))
        length = int.from_bytes(_read_exact(self.stream, 4), "big")
        if not 0 < length <= 256 * 1024:
            raise RuntimeError(f"Invalid daemon reply length: {length}")
        raw = _read_exact(self.stream, length)
        return raw, json.loads(raw)


class Java:
    def __init__(self, stack, options, work):
        classes = work / "classes"
        classes.mkdir()
        android = options.android_platform
        dependencies = [
            options.annotation, options.kotlin_stdlib, options.gson,
            android / "android.jar", android / "optional/android.car.jar",
        ]
        for path in dependencies:
            if not path.is_file():
                raise SystemExit(f"Missing Java classpath dependency: {path}; see assurance/README.md")
        cp = ":".join(map(str, dependencies))
        sources = sorted((options.aaos / "a2ui-model/src/main/java").rglob("*.java"))
        if not sources:
            raise SystemExit(f"No a2ui-model sources in {options.aaos}")
        subprocess.run([
            options.java_home / "bin/javac", "--release", "17", "-cp", cp, "-d", classes,
            *sources, ROOT / "aaos_eval_cli/AaosPolicyEval.java",
        ], check=True)
        self.process = stack.enter_context(child(
            [options.java_home / "bin/java", "-cp", f"{classes}:{cp}", "AaosPolicyEval"],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, encoding="utf-8",
        ))

    def request(self, request, reading):
        self.process.stdin.write(compact({"request": json_text(request), "reading": reading}) + "\n")
        self.process.stdin.flush()
        line = self.process.stdout.readline()
        if not line:
            raise RuntimeError(f"AAOS CLI closed output (exit {self.process.poll()})")
        return json.loads(line)


def timed(call):
    start = time.perf_counter_ns()
    result = call()
    return result, (time.perf_counter_ns() - start) / 1_000_000


def measure(slices):
    values = sorted(slices)
    return {key: round(values[math.ceil(len(values) * percentile) - 1], 4)
            for key, percentile in (("p50", .5), ("p95", .95), ("max", 1))}


class Results:
    def __init__(self):
        self.rows = []
        self.mismatches = []
        self.parity = []
        self.keys = set()

    def add(self, key, backend, actual, expected, latency):
        row = {**key, "backend": backend, "latencyMs": round(latency, 6), "pass": actual == expected}
        identity = (key["scenario"], key["variant"], backend)
        if identity in self.keys:
            raise RuntimeError(f"Duplicate evaluation {identity}")
        self.keys.add(identity)
        self.rows.append(row)
        if not row["pass"]:
            self.mismatches.append({**row, "expected": expected, "actual": actual})

    def compare(self, key, actuals):
        if AAOS in actuals:
            for backend in (UNBOUND, BOUND):
                if actuals[AAOS] != actuals[backend]:
                    self.parity.append({**key, "backend": backend,
                                        "aaos": actuals[AAOS], "qnx": actuals[backend]})

    def summary(self):
        by_backend = defaultdict(list)
        for row in self.rows:
            by_backend[row["backend"]].append(row)
        return {
            "totalEvaluations": len(self.rows),
            "oracleMismatches": len(self.mismatches),
            "parityDivergences": len(self.parity),
            "evaluationsBySuite": dict(Counter(row["suite"] for row in self.rows)),
            "backends": {
                name: {
                    "pass": sum(row["pass"] for row in rows),
                    "fail": sum(not row["pass"] for row in rows),
                    "latencyMs": measure([row["latencyMs"] for row in rows]),
                }
                for name, rows in by_backend.items()
            },
        }


def key_for(suite, scenario, variant):
    return {"suite": suite, "scenario": scenario["id"], "family": scenario["family"],
            "variant": variant}


def record_request(results, key, request, reading, java, portable, namespace):
    verdict, latency = timed(lambda: java.request(request, reading))
    actuals = {AAOS: verdict}
    results.add(key, AAOS, verdict, evaluate(request, reading, AAOS), latency)
    replies = {}
    for backend, daemon in portable.items():
        (raw, reply), latency = timed(lambda: daemon.request(mapped(request, namespace)))
        replies[backend] = raw, reply
        actuals[backend] = semantic(reply)
        actual = actuals[backend]
        if "trustworthy" in reply:
            reported = (reply["trustworthy"], reply["mask"])
            desired = (reading is not None, 0x1ff if reading is None else reading["mask"])
            if reported != desired:
                actual = {**actual, "unexpectedReading": reported}
        results.add(key, backend, actual, evaluate(request, reading, backend), latency)
    results.compare(key, actuals)
    return replies


def regular(results, suite, case, java, portable):
    for reading in case["readings"]:
        tag = "untrusted" if reading is None else hex(reading["mask"])
        namespace = case["id"]
        request = case["request"]
        display = request.get("display", "driver") if isinstance(request, dict) else "default"
        for daemon in portable.values():
            daemon.signal({"display": f"{namespace}.{display}", **(
                {"mask": 0, "source": "disconnected"} if reading is None else reading)})
        record_request(results, key_for(suite, case, tag), request, reading, java, portable, namespace)


def temporal(results, suite, case, java, portable):
    oracles = {backend: AdmissionOracle(backend == BOUND) for backend in portable}
    issued = {backend: {} for backend in portable}
    namespace = case["id"]
    for index, step in enumerate(case["steps"], 1):
        key = key_for(suite, case, f"step-{index}")
        if "signal" in step:
            update = step["signal"]
            for backend, daemon in portable.items():
                oracles[backend].signal(update["display"], update)
                daemon.signal({**update, "display": f"{namespace}.{update['display']}"})
        elif "waitMs" in step:
            for oracle in oracles.values():
                oracle.now += step["waitMs"]
            time.sleep(step["waitMs"] / 1000)
        elif "admit" in step:
            label, change = step["admit"], step.get("change")
            for backend, daemon in portable.items():
                token, projection = issued[backend].get(label, ({"id": "0", "tag": "0"}, "null"))
                if change == "tag":
                    token = {**token, "tag": str(int(token["tag"]) ^ 1)}
                if change == "bytes":
                    projection += " "
                (_, reply), latency = timed(lambda: daemon.request(
                    {"op": "admit", "token": token, "projection": projection}))
                expected = oracles[backend].admit(
                    label, tag_matches=change != "tag", bytes_match=change != "bytes")
                results.add(key, backend, semantic(reply), {"admit": expected}, latency)
        else:
            request = step["request"]
            display = request.get("display", "driver")
            reading = oracles[BOUND].reading(display)
            replies = record_request(results, key, request, reading, java, portable, namespace)
            if "issue" in step:
                for backend, (raw, reply) in replies.items():
                    label = step["issue"]
                    oracles[backend].issue(display, label)
                    if "token" in reply:
                        issued[backend][label] = reply["token"], projection_bytes(raw)


def review_boundary(results, suite, case, portable):
    probe = case["probe"]
    for backend, daemon in portable.items():
        if probe != "request-frame":
            daemon.signal({"display": case["id"], "mask": case.get("mask", 0)})
        if probe == "projection":
            request = case.get("request")
            if request is None:
                size = case["boundTitles"]
                request = bound_titles(size["count"], size["titleBytes"])
            raw, issue = daemon.request({**request, "display": case["id"]})
            if "token" not in issue or "projection" not in issue:
                raise RuntimeError(f"{case['id']}/{backend}: issue did not return a projection token")
            projection = projection_bytes(raw)
        for variant in case["variants"]:
            if probe == "projection":
                actual, latency = timed(lambda: projection_admit(
                    daemon, issue["token"], projection, variant))
                if variant != "verbatim" or "boundTitles" in case:
                    expected = {"error": "malformed"}
                else:
                    expected = {"admit": "allow"}
            elif probe == "reply-frame":
                request = bound_titles(variant, case["titleBytes"])
                (actual, expected), latency = timed(lambda: reply_frame(
                    daemon, {**request, "display": case["id"]}, variant, case["titleBytes"]))
            elif probe == "request-frame":
                actual, latency = timed(lambda: request_frame(daemon, variant))
                expected = ({"error": "request exceeds 64KiB", "closed": True} if variant > REQUEST_CAP
                            else {"class": "NAVIGATION", "decision": "ALLOW"})
            else:
                raise ValueError(f"Unknown probe: {probe}")
            results.add(key_for(suite, case, str(variant)), backend, actual, expected, latency)


def main():
    tools = OUTPOST / "tools"
    deps = tools / "assurance-jvm-deps"
    gson = sorted((tools / "assurance-gradle-home/caches").glob("**/gson-2.14.0.jar"))
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    suite_group = parser.add_mutually_exclusive_group()
    suite_group.add_argument("--extra-suite", type=Path,
                             help="run a supplementary JSON suite instead of the frozen suites")
    suite_group.add_argument("--review-adversarial", dest="extra_suite", action="store_const",
                             const=ROOT / "scenarios/review_adversarial.json",
                             help="shorthand for the supplementary review suite")
    parser.add_argument("--aaos", "--aaos-repo", type=Path, default=REPO.parent / "aaos-car-libs")
    parser.add_argument("--daemon", "--daemon-bin", type=Path, default=REPO / "build/ports/a2uid-linux")
    parser.add_argument("--daemon-source", type=Path, default=REPO,
                        help="Git checkout used to build the daemon binary")
    parser.add_argument("--java-home", type=Path, default=tools / "jdk-21")
    parser.add_argument("--android-platform", type=Path,
                        default=tools / "assurance-android-sdk/platforms/android-37.0")
    parser.add_argument("--annotation", type=Path, default=deps / "annotation-jvm-1.11.0.jar")
    parser.add_argument("--kotlin-stdlib", type=Path, default=deps / "kotlin-stdlib-2.1.20.jar")
    parser.add_argument("--gson", type=Path, default=gson[0] if gson else deps / "gson-2.14.0.jar")
    parser.add_argument("--strict", action="store_true", help="exit nonzero on oracle mismatches")
    options = parser.parse_args()
    options.daemon = options.daemon.resolve()
    manifest = verify_frozen()
    start = time.perf_counter()
    results = Results()
    counts, families = {}, {}
    # Short socket names keep sockaddr_un below its platform limit. The
    # work directory is scratch; the manifest and report are persistent.
    with tempfile.TemporaryDirectory(prefix=".a2as-", dir=OUTPOST) as tmp, ExitStack() as stack:
        work = Path(tmp)
        java = Java(stack, options, work)
        portable = {name: Portable(stack, options.daemon, work, name == BOUND)
                    for name in BACKENDS if name != AAOS}
        if options.extra_suite is not None:
            suites = (("review-adversarial", options.extra_suite.resolve()),)
        else:
            suites = zip(("main", "heldout"), FROZEN[1:], strict=True)
        for suite, path in suites:
            cases = json.loads((ROOT / path).read_text())
            counts[suite] = len(cases)
            families[suite] = dict(Counter(case["family"] for case in cases))
            for case in cases:
                if "probe" in case:
                    review_boundary(results, suite, case, portable)
                else:
                    (temporal if "steps" in case else regular)(results, suite, case, java, portable)

    report = {
        **results.summary(),
        "uniqueScenarios": sum(counts.values()),
        "scenariosBySuite": counts,
        "familiesBySuite": families,
        "baseCommits": {"qnx": revision(options.daemon_source), "aaos": revision(options.aaos)},
        "daemonSha256": digest(options.daemon),
        "frozenManifest": manifest,
        "elapsedSeconds": round(time.perf_counter() - start, 3),
        "mismatches": results.mismatches,
        "parity": results.parity,
        "evaluations": results.rows,
    }
    if options.extra_suite is not None:
        report["reviewSuiteSha256"] = digest(options.extra_suite)
    options.out.parent.mkdir(parents=True, exist_ok=True)
    write_json(options.out, report)
    print(compact({key: value for key, value in report.items()
                   if key not in ("mismatches", "parity", "evaluations", "frozenManifest")}))
    for mismatch in results.mismatches:
        print("MISMATCH", compact(mismatch))
    for difference in results.parity:
        print("PARITY", compact(difference))
    print(f"Report written: {options.out}")
    return int(options.strict and bool(results.mismatches))


if __name__ == "__main__":
    sys.exit(main())
