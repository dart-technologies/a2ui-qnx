# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Interop test: the Python guest SDK against a live a2uid-linux.

Runs under ctest (see tests/CMakeLists.txt): framing unit checks first,
then spawns the daemon binary built by this tree, drives the parked ->
driving arc over real sockets, and asserts verdicts + audit lines. Any
failure exits nonzero with the reason on stdout.
"""
import json
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from a2ui_client import DriveClient, decode_length, encode_frame, post_signal

FAILURES = []


def check(name, cond, detail=""):
    print(("PASS " if cond else "FAIL ") + name, detail if not cond else "")
    if not cond:
        FAILURES.append(name)


def drive_vector():
    return {
        "surfaceId": "s",
        "version": "1.0",
        "catalogId": "automotive",
        "components": [
            {"id": "store", "component": "Button", "action": "purchase"},
            {"id": "root", "component": "Column", "children": ["store"]},
        ],
        "root": "root",
        "display": "driver",
    }


def main():
    daemon = os.environ.get("A2UI_DAEMON") or os.path.join(HERE, "..", "..", "..",
                                                            "ports", "a2uid-linux")
    # Unit: framing codec matches the C++ contract exactly.
    check("encode-shape", encode_frame(b'{"a":1}') == b"\x00\x00\x00\x07{\"a\":1}")
    check("decode-order", decode_length(b"\x01\x02\x03\x04") == 0x01020304)
    try:
        encode_frame(b"x" * (64 * 1024 + 1))
        check("encode-cap", False, "no raise")
    except ValueError:
        check("encode-cap", True)
    try:
        post_signal("/tmp/a2ui-py-nope.sock", {"display": "d", "mask": 0,
                                               "source": "delivered",
                                               "pad": "x" * 5000}, timeout=1)
        check("signal-cap", False, "no raise")
    except ValueError:
        check("signal-cap", True)

    # Live: spawn the daemon this tree built.
    tag = str(os.getpid())
    drive_sock, sig_sock = f"/tmp/a2ui-py-{tag}.sock", f"/tmp/a2ui-py-{tag}-sig.sock"
    log = f"/tmp/a2ui-py-{tag}.jsonl"
    for path in (drive_sock, sig_sock, log):
        try:
            os.unlink(path)
        except FileNotFoundError:
            pass
    proc = subprocess.Popen([daemon, "--socket", drive_sock, "--signal-dev", sig_sock,
                             "--verdict-log", log],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        deadline = time.time() + 10
        while not os.path.exists(drive_sock):
            if time.time() > deadline:
                check("daemon-bind", False, "no socket in 10s")
                return 1
            time.sleep(0.05)
        check("daemon-bind", True)
        with DriveClient(drive_sock) as client:
            before = client.drive(drive_vector())
            check("never-delivered",
                  before["source"] == "never-delivered"
                  and before["decisions"]["store"] == "REFUSE", json.dumps(before))
            ack = post_signal(sig_sock, {"display": "driver", "mask": 0,
                                         "source": "delivered"})
            check("signal-ack", ack == "ok\n", repr(ack))
            parked = client.drive(drive_vector())
            check("parked-confirm",
                  (parked["mask"], parked["source"]) == (0, "delivered")
                  and parked["decisions"]["store"] == "CONFIRM", json.dumps(parked))
            post_signal(sig_sock, {"display": "driver", "mask": 511, "source": "delivered"})
            driving = client.drive(drive_vector())
            check("driving-refuse",
                  (driving["mask"], driving["source"]) == (511, "delivered")
                  and driving["decisions"]["store"] == "REFUSE", json.dumps(driving))
            evil = dict(drive_vector())
            evil["snapshot"] = {"mask": 0, "trustworthy": True}
            refused = client.drive(evil)
            check("snapshot-rejected", "error" in refused
                  and "snapshots disabled" in refused["error"]["message"],
                  json.dumps(refused))
        with open(log, encoding="utf-8") as handle:
            lines = [line for line in handle if line.strip()]
        check("audit-lines", len(lines) == 4, f"{len(lines)} lines")
    finally:
        proc.terminate()
        proc.wait(timeout=10)
    print(f"{len(FAILURES)} failures" if FAILURES else "ALL PASS")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
