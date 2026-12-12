"""Run the sealed synthetic challenge through the assurance backend clients."""

import argparse
from collections import Counter
from contextlib import ExitStack
import hashlib
import json
from pathlib import Path
import socket
import sys
import tempfile
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from run_assurance import (  # noqa: E402
    AAOS, BOUND, UNBOUND, Java, OUTPOST, Portable, REPO, Results, _read_exact,
    compact, encode_frame, key_for, mapped, projection_bytes, revision, semantic,
    timed, verify_frozen,
)

OPERATIONS = {"signal", "waitMs", "request", "admit", "badSignal", "frame"}


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def load_seal():
    manifest = json.loads((HERE / "SEALED_MANIFEST.json").read_text())
    files = set(manifest["sha256"])
    expected_files = {path.name for path in HERE.glob("*.json") if path.name != "SEALED_MANIFEST.json"}
    if files != expected_files | {"README.md", "run_challenge.py"}:
        raise ValueError("Unexpected sealed file set")
    if any(sha256(HERE / name) != digest for name, digest in manifest["sha256"].items()):
        raise ValueError("Challenge seal verification failed")
    scenarios = [
        case for name in sorted(files) if name.endswith(".json")
        for case in json.loads((HERE / name).read_text())
    ]
    counts = Counter(case["family"] for case in scenarios)
    if len(scenarios) < 100 or counts != manifest["scenarioCounts"]:
        raise ValueError("Challenge count does not match seal")
    ids = set()
    inputs = set()
    for case in scenarios:
        fingerprint = compact([{k: v for k, v in step.items() if k != "expect"}
                               for step in case["steps"]])
        if case["id"] in ids or fingerprint in inputs or not case["spec"] or not case["rationale"]:
            raise ValueError(f"Duplicate or undocumented scenario: {case['id']}")
        ids.add(case["id"])
        inputs.add(fingerprint)
        issued = set()
        for step in case["steps"]:
            operation, = OPERATIONS.intersection(step)
            if (operation not in {"signal", "waitMs"}) != ("expect" in step):
                raise ValueError(f"Missing or unexpected assertion: {case['id']}")
            if operation == "admit" and step["admit"] not in issued:
                raise ValueError(f"Admission before token issuance: {case['id']}")
            if "issue" in step:
                issued.add(step["issue"])
    return scenarios, manifest


def visible_nodes(tree):
    if tree is None:
        return []
    return [f"{tree['id']}:{tree['type']}"] + [
        item for child in tree["children"] for item in visible_nodes(child)
    ]


def observed_request(reply, expected):
    if "error" in reply:
        return semantic(reply)
    actual = {key: reply.get(key) for key in ("decision", "decisions") if key in expected}
    if "visible" in expected:
        actual["visible"] = visible_nodes(reply["projection"])
    if "reading" in expected:
        actual["reading"] = {key: reply.get(key) for key in expected["reading"]}
    return actual


def framed_reply(stream):
    size = int.from_bytes(_read_exact(stream, 4), "big")
    if not 0 < size <= 256 * 1024:
        raise ValueError(f"Invalid response frame length {size}")
    return json.loads(_read_exact(stream, size))


def transport_probe(daemon, probe, namespace):
    kind, cut = probe["kind"], probe["split"]
    frame = encode_frame(compact(mapped(probe["request"], namespace)).encode())
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as stream:
        stream.settimeout(3)
        stream.connect(str(daemon.drive_path))
        if kind == "fragmented":
            stream.sendall(frame[:cut])
            time.sleep(0.01)
            stream.sendall(frame[cut:])
            return {"decisions": [framed_reply(stream)["decision"]]}
        if kind == "coalesced":
            next_frame = encode_frame(compact(mapped(probe["followup"], namespace)).encode())
            stream.sendall(frame + next_frame)
            return {"decisions": [framed_reply(stream)["decision"] for _ in range(2)]}
        if kind == "zero":
            stream.sendall(b"\0" * 4)
            return semantic(framed_reply(stream))
        incomplete = {
            "partial-prefix": frame[:cut],
            "partial-body": frame[:4 + cut] if cut >= 0 else frame[:cut],
            "incomplete-frame": (len(frame) - 3).to_bytes(4, "big") + frame[4:],
        }[kind]
        stream.sendall(incomplete)
        stream.shutdown(socket.SHUT_WR)
        first = stream.recv(1)
        return {"closed": not first}


def bad_signal(daemon, update, namespace):
    daemon.datagram.sendto(compact(mapped(update, namespace)).encode(), str(daemon.signal_path))
    ack = daemon.datagram.recv(512)
    return {"ack": "error" if ack.startswith(b"error: ") else ack.decode(errors="replace").strip()}


def run_case(results, case, java, portable):
    namespace = case["id"]
    signals = {}
    issued = {backend: {} for backend in portable}
    blocked = {}
    logical_ms = 0
    for index, step in enumerate(case["steps"], 1):
        key = key_for("challenge", case, f"step-{index}")
        if "waitMs" in step:
            logical_ms += step["waitMs"]
            time.sleep(step["waitMs"] / 1000)
            continue
        if "signal" in step:
            update = step["signal"]
            signals[update["display"]] = update, logical_ms
            for backend, daemon in portable.items():
                try:
                    daemon.signal(mapped(update, namespace))
                except (OSError, RuntimeError, ValueError) as exc:
                    blocked[backend] = {"setupError": f"{type(exc).__name__}: {exc}"}
            continue

        for backend, client in [(AAOS, java), *portable.items()]:
            expected = step["expect"]
            if backend == AAOS and "request" not in step:
                continue
            if "request" in step and backend == AAOS and "reading" in expected:
                expected = {k: v for k, v in expected.items() if k != "reading"}
            if "admit" in step:
                expected = {"admit": expected["bound" if backend == BOUND else "unbound"]}

            def observe():
                if backend in blocked:
                    return blocked[backend]
                if "request" in step:
                    request = step["request"]
                    if backend == AAOS:
                        display = request.get("display", "driver") if isinstance(request, dict) else "default"
                        reading, at = signals.get(display, ({}, 0))
                        fresh = logical_ms - at < (reading.get("maxStalenessMs") or 30_000)
                        delivered = reading if fresh and reading.get("source") == "delivered" else None
                        reply = client.request(request, delivered)
                    else:
                        mapped_request = mapped(request, namespace)
                        if index > 1 and "frame" in case["steps"][index - 2]:
                            with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as stream:
                                stream.settimeout(3)
                                stream.connect(str(client.drive_path))
                                stream.sendall(encode_frame(compact(mapped_request).encode()))
                                reply = framed_reply(stream)
                            return observed_request(reply, expected)
                        raw, reply = client.request(mapped_request)
                        if "issue" in step and "token" in reply and "projection" in reply:
                            issued[backend][step["issue"]] = reply["token"], projection_bytes(raw)
                    return observed_request(reply, expected)
                if "admit" in step:
                    pair = issued[backend].get(step["admit"])
                    if pair is None:
                        return {"missingIssuedToken": True}
                    token, projection = pair
                    _, reply = client.request({"op": "admit", "token": token, "projection": projection})
                    return semantic(reply)
                if "badSignal" in step:
                    return bad_signal(client, step["badSignal"], namespace)
                return transport_probe(client, step["frame"], namespace)

            try:
                actual, latency = timed(observe)
            except (OSError, RuntimeError, ValueError, KeyError) as exc:
                actual, latency = {"observationError": f"{type(exc).__name__}: {exc}"}, 0
            results.add(key, backend, actual, expected, latency)


def main():
    tools = OUTPOST / "tools"
    deps = tools / "assurance-jvm-deps"
    gson = sorted((tools / "assurance-gradle-home/caches").glob("**/gson-2.14.0.jar"))
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check-seal", action="store_true")
    parser.add_argument("--out", type=Path)
    parser.add_argument("--aaos", type=Path, default=REPO.parent / "aaos-car-libs")
    parser.add_argument("--daemon", type=Path, default=REPO / "build/ports/a2uid-linux")
    parser.add_argument("--daemon-source", type=Path, default=REPO)
    parser.add_argument("--java-home", type=Path, default=tools / "jdk-21")
    parser.add_argument("--android-platform", type=Path, default=tools / "assurance-android-sdk/platforms/android-37.0")
    parser.add_argument("--annotation", type=Path, default=deps / "annotation-jvm-1.11.0.jar")
    parser.add_argument("--kotlin-stdlib", type=Path, default=deps / "kotlin-stdlib-2.1.20.jar")
    parser.add_argument("--gson", type=Path, default=gson[0] if gson else deps / "gson-2.14.0.jar")
    args = parser.parse_args()
    scenarios, manifest = load_seal()
    verify_frozen()
    seal = sha256(HERE / "SEALED_MANIFEST.json")
    print(f"Verified challenge seal {seal}: {len(scenarios)} scenarios")
    if args.check_seal:
        return 0
    if args.out is None or args.out.resolve().is_relative_to(HERE):
        parser.error("--out must name a file outside the sealed directory")
    with tempfile.TemporaryDirectory(prefix="a2t3-") as tmp, ExitStack() as stack:
        work = Path(tmp)
        java = Java(stack, args, work)
        portable = {name: Portable(stack, args.daemon.resolve(), work, name == BOUND)
                    for name in (UNBOUND, BOUND)}
        results = Results()
        for case in scenarios:
            run_case(results, case, java, portable)
    summary = results.summary()
    report = {
        **summary,
        "evidence": "synthetic; AAOS JVM and portable Linux UDS",
        "scenarioCounts": manifest["scenarioCounts"],
        "sealedManifestSha256": seal,
        "commits": {"qnx": revision(args.daemon_source), "aaos": revision(args.aaos)},
        "daemonSha256": sha256(args.daemon),
        "mismatches": results.mismatches,
        "evaluations": results.rows,
    }
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(report, indent=2) + "\n")
    print(compact(summary))
    print(f"Report written: {args.out}")
    return int(bool(results.mismatches))


if __name__ == "__main__":
    sys.exit(main())
