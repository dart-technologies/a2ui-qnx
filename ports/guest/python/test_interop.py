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
from a2ui_client import (  # noqa: E402 -- path setup must precede the import
    DriveClient,
    decode_length,
    encode_frame,
    extract_verbatim_projection,
    post_signal,
)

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


def issue(client, request):
    raw = client.transact_raw(request)
    return json.loads(raw)["token"], extract_verbatim_projection(raw)


def check_tcp_binding(client, sig_sock):
    signal = {"display": "driver", "mask": 0, "source": "delivered"}
    check("tcp-bind-park", post_signal(sig_sock, signal) == "ok\n")
    first = issue(client, drive_vector())
    admitted = client.admit(*first)
    check("tcp-bind-allow", admitted.get("admit") == "allow", json.dumps(admitted))
    latest = issue(client, drive_vector())
    replay = client.admit(*first)
    check("tcp-bind-superseded", replay.get("admit") == "superseded-state",
          json.dumps(replay))
    admitted = client.admit(*latest)
    check("tcp-bind-latest", admitted.get("admit") == "allow", json.dumps(admitted))
    signal["mask"] = 511
    check("tcp-bind-drive", post_signal(sig_sock, signal) == "ok\n")
    stale = client.admit(*latest)
    check("tcp-bind-state-changed", stale.get("admit") == "superseded-state",
          json.dumps(stale))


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
    tcp_port = 20000 + (os.getpid() % 10000)
    proc = subprocess.Popen([daemon, "--socket", drive_sock, "--signal-dev", sig_sock,
                             "--verdict-log", log, "--demo-tcp", str(tcp_port),
                             "--admit-bind-state"],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        deadline = time.time() + 10
        while not os.path.exists(drive_sock):
            if time.time() > deadline:
                check("daemon-bind", False, "no socket in 10s")
                return 1
            time.sleep(0.05)
        check("daemon-bind", True)

        with DriveClient.unix(drive_sock) as client:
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
            # Admit the parked token over verbatim bytes, then a forgery.
            raw = client.transact_raw(drive_vector())
            parsed = json.loads(raw)
            check("token-issued", "token" in parsed
                  and parsed["token"]["id"] == "4", json.dumps(parsed)[:120])
            token = parsed["token"]
            projection = extract_verbatim_projection(raw)
            check("verbatim-extract", bool(projection))
            admitted = client.admit(token, projection)
            check("admit-allow", admitted.get("admit") == "allow", json.dumps(admitted))
            forged = client.admit({"id": "4242", "tag": token["tag"]}, projection)
            check("admit-forged", forged.get("admit") == "unsigned-projection",
                  json.dumps(forged))
            asked = client.invoke("purchase")
            check("invoke-refuse", asked.get("decision") == "REFUSE"
                  and asked.get("mask") == 511, json.dumps(asked))
        with DriveClient.tcp("127.0.0.1", tcp_port) as tcp:
            ping = tcp.drive(drive_vector())
            check("tcp-drive", ping["decisions"]["store"] == "REFUSE"
                  and "token" in ping, json.dumps(ping)[:120])
            check_tcp_binding(tcp, sig_sock)
            # TCP fault paths: refused port + oversize prefix, no hangs.
            try:
                DriveClient.tcp("127.0.0.1", 1, timeout=1.0)
                check("tcp-refused", False, "connected to nothing")
            except (ConnectionError, OSError):
                check("tcp-refused", True)
            import socket as _socket
            import struct as _struct

            def read_exact(sock, count):
                out = b""
                while len(out) < count:
                    chunk = sock.recv(count - len(out))
                    if not chunk:
                        raise ConnectionError("EOF mid-frame")
                    out += chunk
                return out

            raw_sock = _socket.create_connection(("127.0.0.1", tcp_port), timeout=5)
            raw_sock.settimeout(5)
            try:
                raw_sock.sendall(_struct.pack(">I", 300 * 1024))
                prefix = read_exact(raw_sock, 4)
                (error_len,) = _struct.unpack(">I", prefix)
                body = read_exact(raw_sock, error_len)
                check("tcp-oversize-shape", b'"error"' in body and b'malformed' in body,
                      body[:80])
                check("tcp-oversize-closed", raw_sock.recv(1) == b"")
            finally:
                raw_sock.close()
        with open(log, encoding="utf-8") as handle:
            lines = [line for line in handle if line.strip()]
        check("audit-lines", len(lines) == 16, f"{len(lines)} lines")
        malformed = sum(1 for line in lines if '"error":"malformed"' in line)
        check("audit-oversize", malformed == 2, f"{malformed} malformed lines")
        admits = [json.loads(line) for line in lines
                  if json.loads(line).get("op") == "admit"]
        check("audit-admits", [line["admit"] for line in admits] ==
              ["allow", "unsigned-projection", "allow", "superseded-state",
               "allow", "superseded-state"], json.dumps(admits))
    finally:
        proc.terminate()
        proc.wait(timeout=10)
    print(f"{len(FAILURES)} failures" if FAILURES else "ALL PASS")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
