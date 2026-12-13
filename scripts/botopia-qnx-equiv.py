#!/usr/bin/env python3
# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Compare BOTOPIA policy verdicts across Linux framed TCP and both QNX native seams."""

import argparse
from contextlib import contextmanager
import json
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "ports/guest/python"))
from a2ui_client import DriveClient, extract_verbatim_projection, post_signal  # noqa: E402

FIXTURES = ROOT / "vectors/botopia"
HARDENING_FIXTURES = ROOT / "vectors/hardening"
DICE_CHAPTERS = ("dice-chapter-route", "dice-chapter-arrival", "dice-chapter-charge")
FIELDS = ("projection", "removed", "decisions", "classes", "admit",
          "decision", "class", "action", "mask", "display", "source", "trustworthy", "execute")


def expect(case, actual, wanted):
    if actual != wanted:
        raise ValueError(f"{case}: expected {wanted!r}, got {actual!r}")


def semantic(reply):
    result = {key: reply[key] for key in FIELDS if key in reply}
    if "error" in reply:
        result["error"] = {"category": reply["error"]["category"]}
    if not result:
        raise ValueError("empty semantic reply")
    return result


def exercise(transact, fixture, verdicts, *, chapter=False):
    records = {}
    display = fixture["display"]
    source = verdicts["source"]
    invoke_id = verdicts.get("invokeId", None if chapter else "apply")
    if invoke_id is not None:
        action = next(node["action"] for node in fixture["components"] if node["id"] == invoke_id)
        parked_class = verdicts["steps"][0]["classes"][invoke_id]

    def request(case, payload):
        raw = transact(case, payload, False)
        response = json.loads(raw)
        records[case] = semantic(response)
        return raw, response

    def signal(case, mask=0, **fields):
        update = {"display": display, "mask": mask, "source": source, **fields}
        expect(case, transact(case, update, True), b"ok\n")

    def issue(case, proposal=fixture):
        raw, response = request(case, proposal)
        return response["token"], extract_verbatim_projection(raw)

    def admit(case, pair, wanted="allow"):
        token, projection = pair
        _, response = request(case, {"op": "admit", "token": token, "projection": projection})
        expect(case, response, {"admit": wanted})

    def invoke(case, decision):
        _, response = request(case, {"op": "invoke", "action": action, "display": display})
        expect(case, response["decision"], decision)
        expect(case, response["class"], parked_class)

    expect("fixture display", display, verdicts["display"])
    expect("fixture surface", fixture["surfaceId"], verdicts["surfaceId"])
    expect("fixture steps", [step["step"] for step in verdicts["steps"]],
           ["park", "drive", "repark"])
    issued = {}
    for step in verdicts["steps"]:
        name = step["step"]
        signal(f"{name}/signal", step["mask"])
        if name == "drive":
            # Do not issue a driving token before checking the parked one.
            admit(f"{name}/stale-park-token", issued["park"], "superseded-state")
        if chapter and name == "repark":
            admit("repark/stale-drive-token", issued["drive"], "superseded-state")
            admit("repark/stale-park-token", issued["park"], "superseded-state")
        case = f"{name}/projection"
        pair = issue(case)
        issued[name] = pair
        row = records[case]
        expect(case + "/root", row["projection"]["id"], fixture["root"])
        expect(case + "/children", [node["id"] for node in row["projection"]["children"]],
               step["children"])
        expect(case + "/trusted-state", (row["mask"], row["source"], row["trustworthy"]),
               (step["mask"], source, True))
        for key in ("removed", "decisions", "classes"):
            expect(case + "/" + key, row[key], step[key])
        if "applyEnabled" in step:
            expect(case + "/apply-available", row["decisions"].get("apply", "REFUSE") != "REFUSE",
                   step["applyEnabled"])
        admit(f"{name}/admit", pair, step["admit"])
        if invoke_id is not None:
            invoke(f"{name}/invoke", step["decisions"].get(invoke_id, "REFUSE"))
        if name == "park" and not chapter:
            token, projection = pair
            admit("park/duplicate-current", pair)
            signal("park/heartbeat")
            admit("park/admit-after-heartbeat", pair)
            admit("forged-id", (dict(token, id="4242"), projection), "unsigned-projection")
            tag = token["tag"]
            changed = f"{int(tag, 16) ^ 1:064x}" if token.get("v") == 2 else str(int(tag) ^ 1)
            admit("wrong-tag", (dict(token, tag=changed), projection), "projection-tampered")
            admit("changed-projection-byte", (token, projection[:-1] + " "),
                  "projection-tampered")

    if chapter:
        return records

    newer = issue("repark/reissue")
    admit("superseded-issued-token", issued["repark"], "superseded-state")
    admit("repark/admit-newer", newer)

    # Leave and return to the same mask without issuing an intervening token.
    signal("revision/driving", 511)
    signal("revision/reparked")
    admit("revision/stale-park-token-after-repark", newer, "superseded-state")

    _, response = request("guest-snapshot", dict(fixture, snapshot={"mask": 0, "trustworthy": True}))
    expect("guest-snapshot/category", response["error"]["category"], "malformed")

    signal("budget/initial", 511, maxString=60)
    limited = issue("budget/projection")
    admit("budget/admit", limited)
    signal("budget/tightened", 511, maxString=30)
    admit("budget/old-token", limited, "superseded-state")

    signal("loss/parked")
    before_loss = issue("loss/projection")
    signal("loss/disconnected", source="disconnected")
    admit("loss/old-token", before_loss, "superseded-state")
    invoke("loss/invoke", "REFUSE")
    signal("loss/reconnected")
    admit("loss/reconnected-old-token", before_loss, "superseded-state")

    before_stale = issue("signal-expiry/projection")
    signal("signal-expiry/short-lifetime", maxStalenessMs=50)
    time.sleep(0.15)
    admit("signal-expiry/old-token", before_stale, "superseded-state")
    invoke("signal-expiry/invoke", "REFUSE")
    signal("signal-expiry/refreshed")
    admit("signal-expiry/refreshed-old-token", before_stale, "superseded-state")

    fresh = issue("token-expiry/projection")
    admit("token-expiry/before-timeout", fresh)
    time.sleep(2.25)
    invoke("token-expiry/still-parked-invoke", verdicts["steps"][0]["decisions"][invoke_id])
    admit("token-expiry/expired-token", fresh, "superseded-state")
    admit("token-expiry/reissued", issue("token-expiry/reissued-projection"))
    return records


@contextmanager
def run_process(command, log):
    with log.open("w+") as output:
        proc = subprocess.Popen(command, stdout=output, stderr=subprocess.STDOUT)
        try:
            yield proc
        except (OSError, ValueError, KeyError, RuntimeError, TypeError) as error:
            output.seek(0)
            tail = output.read()[-1500:].strip()
            raise RuntimeError(f"{error}" + (f"\nProcess output:\n{tail}" if tail else "")) from error
        finally:
            proc.terminate()
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()


def wait_for_socket(path, proc):
    deadline = time.monotonic() + 10
    while not path.exists():
        if proc.poll() is not None:
            raise RuntimeError(f"process exited ({proc.returncode}) before creating {path.name}")
        if time.monotonic() >= deadline:
            raise TimeoutError(f"timed out waiting for {path.name}")
        time.sleep(0.02)


def load_fixture(name, profile):
    drive = FIXTURES / f"{name}.json"
    verdict = f"{name}-verdicts.json"
    expected = HARDENING_FIXTURES / verdict
    if profile == "botopia" or not expected.is_file():
        expected = FIXTURES / verdict
    return tuple(json.loads(path.read_text(encoding="utf-8")) for path in (drive, expected))


def exercise_touch_voice(transact):
    fixture = json.loads((HARDENING_FIXTURES / "touch-voice.json").read_text(encoding="utf-8"))
    drive = fixture["drive"]
    display = drive["display"]
    invoke = {"op": "invoke", "display": display, "action": "open"}
    voice = dict(invoke, op="voice-invoke")
    execution = fixture["execution"]
    records = {}

    def request(case, payload, signal=False):
        reply = json.loads(transact(case, payload, signal))
        records[case] = semantic(reply)
        return reply

    def signal(mask, source="delivered"):
        update = {"display": display, "mask": mask, "source": source}
        expect(f"{mask}/{source}", transact(f"{mask}/{source}", update, True), b"ok\n")

    def execute(case, token, trusted=False):
        op = "voice-execute" if trusted else "execute"
        return request(case, dict(invoke, op=op, actionToken=token), trusted)["execute"]

    signal(0)
    parked = request("park/drive", drive)
    expect("park/children", [n["id"] for n in parked["projection"]["children"]],
           fixture["parkedChildren"])
    expect("park/decisions", parked["decisions"], {"button": "ALLOW", "action-text": "ALLOW"})
    parked_invoke = request("park/invoke", invoke)
    expect("park/invoke", parked_invoke["decision"], "ALLOW")
    for mask in (64, 511):
        signal(mask)
        moving = request(f"{mask}/drive", drive)
        expect(f"{mask}/mask", moving["mask"], mask)
        expect(f"{mask}/children", [n["id"] for n in moving["projection"]["children"]],
               fixture["movingChildren"])
        expect(f"{mask}/removed", moving["removed"], fixture["movingRemoved"])
        expect(f"{mask}/decisions", moving["decisions"], {})
        expect(f"{mask}/classes", moving["classes"], {})
        expect(f"{mask}/parked-token", execute(f"{mask}/old-token", parked_invoke["actionToken"]),
               "superseded-state")
        denied = request(f"{mask}/guest-invoke", invoke)
        expect(f"{mask}/guest-invoke", (denied["decision"], "actionToken" in denied),
               ("REFUSE", False))
        for name, claim in (("fake-op", voice), ("fake-origin", dict(invoke, origin="voice"))):
            reply = request(f"{mask}/{name}", claim)
            expect(f"{mask}/{name}", reply["error"]["category"], "malformed")
        allowed = request(f"{mask}/trusted-invoke", voice, True)
        expect(f"{mask}/trusted-invoke", (allowed["mask"], allowed["decision"]), (mask, "ALLOW"))
        token = allowed["actionToken"]
        expect(f"{mask}/guest-execute", execute(f"{mask}/guest-execute", token), execution["guest"])
        fake_execute = request(f"{mask}/fake-execute", dict(voice, op="voice-execute",
                                                            actionToken=token))
        expect(f"{mask}/fake-execute", fake_execute["error"]["category"], "malformed")
        expect(f"{mask}/trusted-execute", execute(f"{mask}/trusted-execute", token, trusted=True),
               execution["trusted"])
        expect(f"{mask}/replay", execute(f"{mask}/replay", token, trusted=True), execution["replay"])
        expect(f"{mask}/not-latched", request(f"{mask}/guest-retry", invoke)["decision"], "REFUSE")
    outstanding = request("moving/voice-before-park", voice, True)["actionToken"]
    signal(0)
    expect("repark/guest-voice-token", execute("repark/guest-voice-token", outstanding),
           execution["afterPark"])
    expect("repark/trusted-voice-token", execute("repark/trusted-voice-token", outstanding, trusted=True),
           execution["afterPark"])
    parked_token = request("repark/invoke", invoke)["actionToken"]
    expect("repark/guest-execute", execute("repark/guest-execute", parked_token), "allow")
    signal(511, "disconnected")
    expect("lost/voice", request("lost/voice", voice, True)["decision"], "REFUSE")
    return records


def exercise_fixture(transact, name, profile):
    if name == "touch-voice":
        return exercise_touch_voice(transact)
    if name != "dice-chapters":
        return exercise(transact, *load_fixture(name, profile))
    rows = {}
    for fixture in DICE_CHAPTERS:
        def transact_chapter(case, payload, signal):
            return transact(f"{fixture}/{case}", payload, signal)

        chapter = exercise(transact_chapter, *load_fixture(fixture, profile), chapter=True)
        rows.update((f"{fixture}/{case}", verdict) for case, verdict in chapter.items())
    return rows


def linux_records(binary, tmp, name, profile):
    with socket.socket() as reservation:
        reservation.bind(("127.0.0.1", 0))
        port = reservation.getsockname()[1]
    drive_sock, sig_sock = tmp / "drive.sock", tmp / "signals.sock"
    command = [str(binary), "--socket", str(drive_sock), "--signal-dev", str(sig_sock)]
    use_tcp = name != "touch-voice"
    if use_tcp:
        command.extend(("--demo-tcp", str(port), "--admit-bind-state"))
    with run_process(command, tmp / "linux.log") as proc:
        wait_for_socket(drive_sock, proc)
        wait_for_socket(sig_sock, proc)
        connection = (DriveClient.tcp("127.0.0.1", port) if use_tcp
                      else DriveClient.unix(str(drive_sock)))
        with connection as client:
            def transact(_case, payload, signal):
                if signal:
                    return post_signal(str(sig_sock), payload).encode()
                return client.transact_raw(payload)

            return exercise_fixture(transact, name, profile)


def serial_line(reader, prefix):
    for raw in reader:
        line = raw.rstrip(b"\r\n")
        if line.startswith(b"EQUIV_ERROR "):
            raise RuntimeError(line.decode(errors="replace"))
        if line.startswith(prefix):
            return line[len(prefix):]
    raise ConnectionError(f"QEMU serial disconnected before {prefix.decode()}")


def qnx_records(ifs, tmp, name, profile):
    serial_path = tmp / "serial.sock"
    command = ["qemu-system-x86_64", "-cpu", "max", "-smp", "1", "-display", "none",
               "-nic", "none", "-kernel", str(ifs), "-chardev",
               f"socket,id=equiv,path={serial_path},server=on,wait=on", "-serial", "chardev:equiv"]
    records = {}
    with run_process(command, tmp / "qemu.log") as proc:
        wait_for_socket(serial_path, proc)
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as conn:
            conn.settimeout(90)
            conn.connect(str(serial_path))
            with conn.makefile("rb") as reader:
                serial_line(reader, b"EQUIV_READY")
                conn.settimeout(10)
                for seam in ("channel", "resmgr"):
                    def transact(case, payload, signal):
                        command = {"seam": seam, "case": case, "signal": signal,
                                   "payload": json.dumps(payload, ensure_ascii=False)}
                        conn.sendall((json.dumps(command) + "\n").encode())
                        try:
                            record = json.loads(serial_line(reader, b"EQUIV_RECORD "))
                        except TimeoutError as error:
                            raise RuntimeError(f"{seam}/{case}: no QNX verdict before timeout") from error
                        expect("QNX record identity", (record["seam"], record["case"]), (seam, case))
                        return record["reply"].encode()

                    records["qnx-" + seam] = exercise_fixture(transact, name, profile)
    return records


def compare(linux, qnx):
    for seam in ("qnx-channel", "qnx-resmgr"):
        rows = qnx[seam]
        expect(seam + "/cases", sorted(rows), sorted(linux))
        for case, wanted in linux.items():
            expect(f"{seam}/{case}", json.dumps(rows[case], sort_keys=True).encode(),
                   json.dumps(wanted, sort_keys=True).encode())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--linux-bin", type=Path, required=True)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--qnx-ifs", type=Path)
    mode.add_argument("--linux-only", action="store_true")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--fixture",
                        choices=("winter-commute", "dice-errand", "dice-chapters", "touch-voice"),
                        default="winter-commute")
    parser.add_argument("--policy-profile", choices=("hardening", "botopia"), default="hardening",
                        help="use botopia only with a daemon built from the frozen release")
    args = parser.parse_args()
    report = {"fixture": args.fixture, "result": "FAIL", "paths": {}}
    try:
        with tempfile.TemporaryDirectory(prefix="botopia-equiv-", dir="/tmp") as temp:
            tmp = Path(temp)
            linux = linux_records(args.linux_bin.resolve(strict=True), tmp,
                                  args.fixture, args.policy_profile)
            report["paths"]["linux-framed"] = linux
            if not args.linux_only:
                qnx = qnx_records(args.qnx_ifs.resolve(strict=True), tmp,
                                  args.fixture, args.policy_profile)
                report["paths"].update(qnx)
                compare(linux, qnx)
        report.update(result="PASS", cases_per_path=len(linux))
    except (OSError, ValueError, KeyError, RuntimeError, TypeError) as error:
        report["error"] = str(error)
        print(f"BOTOPIA QNX equivalence: FAIL ({error})", file=sys.stderr)
    args.out.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    if report["result"] != "PASS":
        return 1
    if args.linux_only:
        print(f"BOTOPIA Linux policy vectors: PASS ({len(linux)} cases)")
    else:
        print(f"BOTOPIA QNX equivalence: PASS ({len(linux)} cases × 3 paths)")
    if args.fixture == "touch-voice":
        print("Fixture: touch stripped at 64/511; restricted voice invoke and execute stay trusted")
    else:
        print("Fixture: park -> drive -> repark PASS; bound admission and action reauthorization PASS")
    print(f"Record: {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
