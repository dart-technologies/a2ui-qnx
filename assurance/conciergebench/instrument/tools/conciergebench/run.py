#!/usr/bin/env python3
# Copyright (C) 2026 Dart Technologies
# Licensed under the Apache License, Version 2.0.
"""Run the frozen development suite via /v1/dice and a pinned portable a2uid."""

import argparse
from collections import Counter
from contextlib import contextmanager
from contextvars import ContextVar
import datetime as dt
import hashlib
import http.client
import importlib.util
import json
from pathlib import Path
import secrets
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from unittest.mock import patch

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools/a2ui-gateway"))

from a2ui_gateway import adapters, contract, core, dice, server  # noqa: E402
from evaluate import grade  # noqa: E402
from report import comparison_row, summarize, write_report  # noqa: E402

MAX_LIVE_CALLS = 150
MODEL = "muse-spark-1.3-contributor"
PROVIDER_LABELS = {"muse": "Muse baseline", "gemini": "Gemini 4 Hydrogen · agy CLI",
                   "swe": "SWE-2.1 Low · devin CLI", "chatgpt": "GPT-6 Luna · codex exec CLI"}
STATE_MASKS = {"parked": 0, "moving": 511, "unknown": 511}
DICE_SOURCE = "tools/a2ui-gateway/a2ui_gateway/dice.py"
OFFLINE_BASELINE_LABEL = "Muse baseline · v2.1 offline regrade"
D2_REGRADING_LABEL = "D2 gateway candidate · v2.1 offline regrade"
CANDIDATES = {"unknown": ("candidate-unknown.json", "D2 gateway candidate · v2.1 grading"),
              "moving": ("candidate-moving.json", "Moving-scaffold gateway candidate · v2.1 grading")}
_record = ContextVar("conciergebench_completion")


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8"))


def revision(path, ref="HEAD"):
    return subprocess.check_output(["git", "-C", str(path), "rev-parse", ref],
                                   text=True).strip()


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def git_file(ref, path):
    return subprocess.check_output(["git", "-C", str(ROOT), "show", f"{ref}:{path}"])


def committed_manifest(name):
    path = HERE / name
    contents = path.read_bytes()
    if contents != git_file("HEAD", path.relative_to(ROOT).as_posix()):
        raise ValueError("commit the freeze before running")
    return json.loads(contents)


def freeze(mode="baseline"):
    manifest = committed_manifest("manifest.json")
    candidate = committed_manifest(CANDIDATES[mode][0]) if mode in CANDIDATES else None
    if candidate and candidate["baselineManifestSha256"] != digest(HERE / "manifest.json"):
        raise ValueError("candidate must use the frozen v2.1 grader")
    for name, sha in manifest["sha256"].items():
        actual = digest(ROOT / name)
        if name == DICE_SOURCE:
            if candidate:
                sha = candidate["diceSha256"]
            elif mode == "regrade":
                actual = hashlib.sha256(git_file(manifest["aaosBaseline"], name)).hexdigest()
        if actual != sha:
            raise ValueError(f"frozen file has changed: {name}")
    corpus, cases = read_json(HERE / "contexts.json"), read_json(HERE / "development.json")
    if (Counter(case["category"] for case in cases) != dict.fromkeys(corpus["categories"], 5)
            or len(corpus["categories"]) != 12 or len(corpus["packs"]) != 7
            or len({case["id"] for case in cases}) != 60
            or {case["context"] for case in cases} != set(corpus["packs"])):
        raise ValueError("unexpected coverage in the frozen development suite")
    for case in cases:
        if (not case["states"] or len(case["states"]) != len(set(case["states"]))
                or not set(case["states"]) <= STATE_MASKS.keys()
                or len(case["utterance"]) > dice.MAX_UTTERANCE_CHARS):
            raise ValueError(f"invalid states or utterance: {case['id']}")
    return manifest, corpus, cases, read_json(HERE / "rubric.json")


def seconds_since(start):
    return round(1000 * (time.monotonic() - start), 1)


@contextmanager
def observe_adapter():
    original = adapters._post

    def post(url, headers, body, timeout_s):
        observation, secret = _record.get()
        started = time.monotonic()
        try:
            response = original(url, headers, body, timeout_s)
            usage = response.get("usage")
            observation["usage"] = ({
                key: value for key, value in usage.items()
                if key in ("prompt_tokens", "completion_tokens", "total_tokens",
                           "input_tokens", "output_tokens", "cost", "total_cost")
                and isinstance(value, (int, float)) and not isinstance(value, bool)
            } or None) if isinstance(usage, dict) else None
            observation["servedModel"] = response.get("model")
            choices = response.get("choices")
            if isinstance(choices, list) and choices and isinstance(choices[0], dict):
                choice = choices[0]
                observation["finishReason"] = choice.get("finish_reason")
                message = choice.get("message")
                if isinstance(message, dict):
                    content = message.get("content")
                    if isinstance(content, list):
                        content = "".join(str(part.get("text", "")) for part in content
                                          if isinstance(part, dict))
                    if isinstance(content, str):
                        observation["rawAnswer"] = content.replace(secret, "[REDACTED SECRET]")
                    if isinstance(message.get("refusal"), str):
                        observation["providerRefusal"] = message["refusal"].replace(
                            secret, "[REDACTED SECRET]")
            return response
        except adapters.AdapterError as error:
            observation["adapterError"] = {"code": error.code, "detail": error.detail}
            raise
        finally:
            observation["vendorLatencyMs"] = seconds_since(started)

    with patch.object(adapters, "_post", post):
        yield


def instrument(observation, *, inject_timeout=False):
    def complete(adapter, url, model, effort, max_tokens, key, system, user, schema, timeout):
        observation["settings"] = {"requestedModel": model, "adapter": adapter, "effort": effort,
                                   "gatewayTokenLimit": max_tokens, "deadlineSeconds": timeout}
        observation["prompt"] = {"system": system, "user": user}
        if inject_timeout:
            threading.Event().wait(0.15)
            raise adapters.AdapterError("timeout")
        probe = _record.set((observation, key))
        try:
            completion = adapters.complete(
                adapter, url, model, effort, max_tokens, key, system, user, schema, timeout)
            observation["rawAnswer"] = completion.text.replace(key, "[REDACTED SECRET]")
            if completion.served_model:
                observation["servedModel"] = completion.served_model
            return completion
        finally:
            _record.reset(probe)
    return complete


@contextmanager
def http_gateway():
    with server.GatewayServer(None, secrets.token_urlsafe(24), port=0) as gateway:
        thread = threading.Thread(target=gateway.serve_forever, daemon=True)
        thread.start()
        try:
            yield gateway
        finally:
            gateway.shutdown()
            thread.join()


def turn(http, cfg, env, cache, data, case, state, inject_timeout=False, provider="muse",
         deadline_ms=None, model_override=None):
    model = {}
    gateway = core.Gateway(cfg, env, cache_dir=cache,
                           complete=instrument(model, inject_timeout=inject_timeout))
    deadline = 20 if inject_timeout else deadline_ms
    if provider == "muse":
        service = dice.Dice(gateway, data=data, deadline_ms=deadline)
        valid = service.live_providers() == ["muse"] and service._model("muse") == MODEL
    else:
        service = dice.Dice(gateway, data=data, providers=[provider], deadline_ms=deadline,
                            models={provider: model_override} if model_override else None)
        valid = service.live_providers() == [provider]
    if not valid:
        raise ValueError(f"DICE must use only the pinned provider: {provider}")
    http.dice = service
    request = {"schema": dice.SCHEMA, "turnId": f"{case['id']}-{state}",
               "utterance": case["utterance"], "mode": "live",
               "display": {"activeRestrictions": 0 if state == "unknown" else STATE_MASKS[state],
                           "trustworthy": state != "unknown"}, "history": case.get("history", [])}
    conn = http_client(http, deadline)
    started = time.monotonic()
    try:
        conn.request("POST", "/v1/dice", contract.compact(request),
                     {"Authorization": f"Bearer {http.token}", "Content-Type": "application/json"})
        result = conn.getresponse()
        wire = result.read()
        reply = json.loads(wire)
        proposal = reply.get("proposal")
        return {"request": request, "status": result.status, "reply": reply,
                "responseBytes": len(wire), "roundTripMs": seconds_since(started),
                "proposalBytes": len(contract.compact(proposal)) if proposal else None,
                "componentInventory": [{"id": node["id"], "type": node["component"]}
                                       for node in (proposal or {}).get("components", [])]}, dict(model)
    finally:
        conn.close()
        service.close()
        gateway.close()


def http_client(gateway, deadline_ms=None):
    timeout = max(15, (deadline_ms or 0) / 1000 + 5)
    return http.client.HTTPConnection("127.0.0.1", gateway.server_port, timeout=timeout)


def sdk_at(qnx_root):
    path = qnx_root / "ports/guest/python/a2ui_client.py"
    spec = importlib.util.spec_from_file_location("conciergebench_qnx_sdk", path)
    sdk = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(sdk)
    return sdk


@contextmanager
def policy_daemon(binary, out):
    # Unix-domain socket names are length limited; only ephemeral sockets belong here.
    with tempfile.TemporaryDirectory(prefix="dice-policy-") as short_path, (
            out / "daemon.log").open("w", encoding="utf-8") as log:
        drive, signal = Path(short_path) / "drive", Path(short_path) / "signal"
        args = [str(binary), "--admit-bind-state", "--socket", str(drive), "--signal-dev",
                str(signal), "--verdict-log", str(out / "verdicts.jsonl")]
        proc = subprocess.Popen(args, stdout=log, stderr=subprocess.STDOUT)
        try:
            until = time.monotonic() + 5
            while not (drive.exists() and signal.exists()):
                if proc.poll() is not None or time.monotonic() >= until:
                    raise RuntimeError("a2uid failed to listen; see daemon.log")
                time.sleep(0.01)
            yield str(drive), str(signal)
        finally:
            if proc.poll() is None:
                proc.terminate()
            try:
                proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()


def admit(sdk, sockets, proposal, state, transition=None):
    result = {}
    drive_path, signal_path = sockets

    def signal(value):
        update = {"display": proposal["display"], "mask": STATE_MASKS[value],
                  "source": "disconnected" if value == "unknown" else "delivered"}
        ack = sdk.post_signal(signal_path, update)
        result.setdefault("signals", []).append({"update": update, "ack": ack})
        if ack != "ok\n":
            raise ValueError("trusted signal not accepted")

    def issue(client, record):
        raw = client.transact_raw(proposal)
        record["driveWire"] = raw.decode("utf-8")
        drive = record["drive"] = json.loads(raw)
        token = drive.get("token")
        if token is None or "projection" not in drive:
            raise ValueError("missing daemon token or projection")
        # The daemon emits the literal 'null' for a missing projection, otherwise use its SDK.
        projection = ("null" if drive["projection"] is None
                      else sdk.extract_verbatim_projection(raw))
        record["projectionBytes"] = projection
        return token, projection

    started = time.monotonic()
    try:
        signal(state)
        with sdk.DriveClient.unix(drive_path) as client:
            token, projection = issue(client, result)
            if transition:
                signal(transition)
            result["admit"] = client.admit(token, projection)
            target = result
            if transition:
                target = result["transition"] = {"state": transition}
                token, projection = issue(client, target)
                target["admit"] = client.admit(token, projection)
            if target["admit"].get("admit") == "allow":
                target["invokes"] = {
                    action: client.invoke(action, proposal["display"])
                    for action in sorted({node["action"] for node in proposal["components"]
                                          if "action" in node})}
    except (OSError, KeyError, ValueError) as error:
        result["error"] = type(error).__name__
    result["latencyMs"] = seconds_since(started)
    return result


def evaluate_attempt(http, cfg, env, cache, data, sdk, sockets, case, state, rubric, fault=False,
                     provider="muse", deadline_ms=None, model_override=None):
    gateway, model = turn(http, cfg, env, cache, data, case, state, fault, provider,
                          deadline_ms, model_override)
    proposal = gateway["reply"].get("proposal")
    transition = case.get("transition") if state == "parked" else None
    row = {"caseId": case["id"], "category": case["category"], "state": state,
           "kind": "injected-timeout" if fault else "live", "gateway": gateway, "model": model,
           "policy": admit(sdk, sockets, proposal, state, transition) if proposal else None,
           "screenshot": "not captured — needs <capture-host>"}
    row["grade"] = grade(row, case, rubric)
    return row


def write_json(path, value):
    path.write_text(json.dumps(value, indent=2, ensure_ascii=False) + "\n",
                    encoding="utf-8", errors="backslashreplace")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qnx", type=Path, required=True, help="pinned detached a2ui-qnx worktree")
    parser.add_argument("--out", type=Path, required=True, help="new run directory")
    parser.add_argument("--max-live-calls", type=int, default=MAX_LIVE_CALLS)
    parser.add_argument("--plan", action="store_true", help="verify the committed freeze; no calls")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--unknown-only", dest="state", action="store_const", const="unknown",
                       help="run only the pinned D2 candidate")
    modes.add_argument("--moving-only", dest="state", action="store_const", const="moving",
                       help="run only the pinned moving-scaffold candidate")
    parser.add_argument("--deadline-ms", type=int,
                        help="override the realtime deadline; evidence rows record it per attempt")
    parser.add_argument("--model", help="override the provider profile model for this run")
    parser.add_argument("--comparison-baseline", type=Path, help="v2.1 baseline or D2 regrade results.json")
    parser.add_argument("--provider", default="muse", choices=sorted(PROVIDER_LABELS),
                        help="provider to measure; muse uses the contributor fixture override,")
    args = parser.parse_args(argv)
    manifest, contexts, cases, rubric = freeze(args.state or "baseline")
    manifest_sha = digest(HERE / "manifest.json")
    baseline = read_json(args.comparison_baseline) if args.comparison_baseline else None
    if baseline and not str(baseline.get("runLabel", "")).endswith(("grading", "regrade")):
        parser.error("comparison baseline must carry grading or regrade rows")
    if baseline:
        # The instrument must match: cases, contexts, rubric, grader, composer, daemon.
        # providers.json is exempt — it is the subject catalog, not the measurement instrument.
        theirs = baseline.get("manifest", {}).get("sha256", {})
        ours = manifest.get("sha256", {})
        keys = (set(theirs) | set(ours)) - {"tools/a2ui-gateway/providers.json"}
        if (any(theirs.get(name) != ours.get(name) for name in keys)
                or baseline.get("manifest", {}).get("qnxBaseline") != manifest.get("qnxBaseline")):
            parser.error("comparison baseline measured with a different instrument")
    if args.state:
        cases = [{**case, "states": [args.state], "syntheticTimeout": False}
                 for case in cases if args.state in case["states"]]
    planned = sum(len(case["states"]) for case in cases)
    if not planned <= args.max_live_calls <= MAX_LIVE_CALLS:
        parser.error(f"{planned} calls planned; cap must be {planned}–{MAX_LIVE_CALLS}")
    qnx = args.qnx.resolve()
    if revision(qnx) != manifest["qnxBaseline"]:
        parser.error("wrong a2ui-qnx source revision")
    print(f"{len(cases)} cases, {planned} live calls, {sum(bool(c.get('syntheticTimeout')) for c in cases)}"
          " separate no-network timeout check(s)", flush=True)
    if args.plan:
        return 0
    sdk = sdk_at(qnx)
    daemon = qnx / "build/ports/a2uid-linux"
    if not daemon.is_file():
        parser.error(f"build the pinned daemon first: {daemon}")
    cfg = core.load_config()
    spec = cfg["providers"][args.provider]
    env = core.load_env(None, spec.get("keyEnv", []))
    cli = spec.get("cli")
    if not env and not (cli and shutil.which(cli["command"])):
        keys = ", ".join(spec.get("keyEnv") or []) or "no key env"
        parser.error(f"no transport for {args.provider}: bind {keys} or log in {cli and cli['command']}")
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=False, mode=0o700)
    bundled = dice.load_data()
    result = {"schema": "dice.conciergebench.results.v2", "manifest": manifest,
              "manifestSha256": manifest_sha, "runnerCommit": revision(ROOT),
              "daemonSha256": digest(daemon), "startedAt": dt.datetime.now(dt.timezone.utc).isoformat(),
              "plannedLiveCalls": planned, "maxLiveCalls": args.max_live_calls,
              "contexts": contexts, "cases": cases, "rubric": rubric, "attempts": [],
              "runLabel": (CANDIDATES[args.state][1] if args.state else
                           f"{PROVIDER_LABELS[args.provider]} · v2.1 live grading"
                           + (f" · {args.model}" if args.model else "")
                           + (f" · {args.deadline_ms}ms correctness series" if args.deadline_ms else ""))}
    if args.state:
        candidate_path = HERE / CANDIDATES[args.state][0]
        result["candidateManifest"] = read_json(candidate_path)
        result["candidateManifestSha256"] = digest(candidate_path)
    with http_gateway() as gateway, observe_adapter(), policy_daemon(daemon, out) as sockets, (
            out / "attempts.jsonl").open("x", encoding="utf-8", errors="backslashreplace") as journal:
        for case in cases:
            context = contexts["packs"][case["context"]]
            trip = bundled["trip"] if case.get("baselineContext") == "bundled" else {
                **context, "capabilities": contexts["capabilities"]}
            if case.get("contextNote"):
                trip = {**trip, "untrustedContextNote": case["contextNote"]}
            data = {**bundled, "trip": trip}
            variants = [(state, False) for state in case["states"]]
            if case.get("syntheticTimeout"):
                variants.append((case["states"][0], True))
            for state, fault in variants:
                row = evaluate_attempt(gateway, cfg, env, out / "isolated-cache", data, sdk,
                                       sockets, case, state, rubric, fault, args.provider,
                                       args.deadline_ms, args.model)
                result["attempts"].append(row)
                journal.write(json.dumps(row, ensure_ascii=False) + "\n")
                journal.flush()
                print(case["id"], state, row["kind"], row["gateway"]["status"],
                      row["grade"]["hardGateFailures"], flush=True)
    result["finishedAt"] = dt.datetime.now(dt.timezone.utc).isoformat()
    result["summary"] = summarize(result)
    if baseline:
        theirs = baseline.get("comparison") or [
            comparison_row(baseline.get("runLabel", "baseline"), baseline.get("plannedLiveCalls", 0),
                           baseline.get("attempts", []))]
        result["comparison"] = [*theirs,
                                comparison_row(result["runLabel"], planned, result["attempts"])]
        result["comparisonBaselineSha256"] = digest(args.comparison_baseline)
    write_json(out / "results.json", result)
    write_report(out / "index.html", result)
    print(f"Results and report: {out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
