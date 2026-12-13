# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Interop test: the Python guest SDK against a live a2uid-linux.

Runs under ctest (see tests/CMakeLists.txt): framing unit checks first,
then spawns the daemon binary built by this tree, drives the parked ->
driving arc over real sockets, and asserts verdicts + audit lines. Any
failure exits nonzero with the reason on stdout.
"""
import hashlib
import json
import os
import socket
import struct
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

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


def changed_tag(tag):
    return ("1" if tag[0] == "0" else "0") + tag[1:]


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


def expect_reply(name, response, key, expected):
    check(name, response.get(key) == expected, json.dumps(response))


def check_transport():
    token = {"v": "transport-only", "tag": "ASNFZ4mrze8BI0VniavN7w==",
             "extension": {"enabled": True}}
    projection = '{ "title":"Hiver ❄" }'
    exact_request = {"pad": "x" * (64 * 1024 - len(json.dumps({"pad": ""})))}
    body = json.dumps(exact_request).encode()
    exact_reply = b"{}" + b" " * (256 * 1024 - 2)

    def serve(peer):
        with peer, peer.makefile("rb") as stream:
            def request():
                return stream.read(decode_length(stream.read(4)))

            def reply(payload):
                peer.sendall(len(payload).to_bytes(4, "big") + payload)

            expect_reply("mock-drive", json.loads(request()), "op", "drive")
            reply((json.dumps({"token": token})[:-1] + ', "projection":'
                   + projection + "}").encode())
            check("mock-admit-opaque", json.loads(request()) == {
                "op": "admit", "token": token, "projection": projection,
            })
            reply(b'{"admit":"allow"}')
            check("mock-admit-once", json.loads(request()) == {
                "op": "admit", "token": token, "projection": projection,
            })
            reply(b'{"error":{"category":"malformed"}}')
            check("request-at-cap", request() == body and len(body) == 64 * 1024)
            reply(exact_reply)
            expect_reply("mock-oversize-reply-request", json.loads(request()),
                         "op", "drive")
            peer.sendall((256 * 1024 + 1).to_bytes(4, "big"))
            check("no-oversize-local-request", stream.read(1) == b"")

    guest, peer = socket.socketpair()
    guest.settimeout(5)
    peer.settimeout(5)
    with ThreadPoolExecutor(max_workers=1) as pool:
        server = pool.submit(serve, peer)
        with DriveClient(guest) as client:
            pair = issue(client, {"op": "drive"})
            expect_reply("opaque-admit-allow", client.admit(*pair), "admit", "allow")
            expect_reply("opaque-admit-no-downgrade", client.admit(*pair),
                         "error", {"category": "malformed"})
            try:
                client.transact_raw({"pad": exact_request["pad"] + "x"})
                check("oversize-local-request", False)
            except ValueError:
                check("oversize-local-request", True)
            check("reply-at-cap", client.transact_raw(exact_request) == exact_reply)
            try:
                client.drive({"op": "drive"})
                check("oversize-reply", False)
            except ConnectionError as error:
                check("oversize-reply", "exceeds" in str(error), str(error))
            check("oversize-reply-closes", guest.fileno() == -1)
        server.result()


def check_kat_vectors():
    """Verify docs/hardening/vectors/admission-mac-v2.json using Python hashlib.blake2b."""
    kat_path = os.path.join(HERE, "..", "..", "..", "docs", "hardening",
                            "vectors", "admission-mac-v2.json")
    with open(kat_path, encoding="utf-8") as handle:
        data = json.load(handle)

    def lp(val):
        raw = val.encode("utf-8") if isinstance(val, str) else val
        return struct.pack("<I", len(raw)) + raw

    for vec in data["vectors"]:
        key = bytes.fromhex(vec["keyHex"])
        if vec["kind"] == "nonce":
            msg = (lp(vec["domain"]) + struct.pack("<Q", vec["id"]) +
                   lp(vec["display"]) + lp(vec["action"]))
            got = hashlib.blake2b(msg, digest_size=data["nonceBytes"], key=key).hexdigest()
            check("kat-" + vec["name"], got == vec["expectedNonceHex"],
                  f"got {got} != {vec['expectedNonceHex']}")
            continue
        binding = vec["binding"]
        if vec["kind"] == "projection":
            msg = (lp(vec["domain"]) + struct.pack("<IQ", vec["version"], vec["id"]) +
                   lp(vec["display"]))
            if binding is not None:
                msg += b"\x01" + struct.pack("<Qq", binding["revision"], binding["timeNs"])
            else:
                msg += b"\x00"
            msg += lp(vec["projection"])
        else:
            nonce = bytes.fromhex(vec["nonceHex"])
            msg = (lp(vec["domain"]) + struct.pack("<IQ", vec["version"], vec["id"]) +
                   nonce + lp(vec["display"]) + lp(vec["action"]) +
                   lp(vec["actionClass"]) + lp(vec["decision"]))
            if binding is not None:
                msg += b"\x01" + struct.pack("<Qq", binding["revision"], binding["timeNs"])
            else:
                msg += b"\x00"
        got = hashlib.blake2b(msg, digest_size=32, key=key).hexdigest()
        check("kat-" + vec["name"], got == vec["expectedTagHex"],
              f"got {got} != {vec['expectedTagHex']}")


def check_tcp_hardening(client, sig_sock):
    def post(mask=0, source="delivered", **limits):
        ack = post_signal(sig_sock, {"display": "driver", "mask": mask,
                                     "source": source, **limits})
        if ack != "ok\n":
            raise RuntimeError(f"signal rejected: {ack!r}")

    def admit(name, pair, expected="allow"):
        expect_reply("tcp-bind-" + name, client.admit(*pair), "admit", expected)

    def invoke(name, expected):
        expect_reply("tcp-invoke-" + name, client.invoke("purchase"), "decision", expected)

    request = drive_vector()
    post()
    parked = issue(client, request)
    admit("parked", parked)
    admit("duplicate", parked)
    invoke("parked", "CONFIRM")
    post()
    admit("heartbeat", parked)
    passenger = issue(client, dict(request, display="passenger"))
    admit("passenger", passenger)
    admit("driver-after-passenger", parked)
    token, projection = parked
    check("tcp-token-v2", token.get("v") == 2 and len(token.get("tag", "")) == 64,
          json.dumps(token))
    admit("wrong-id", (dict(token, id="4242"), projection), "unsigned-projection")
    admit("wrong-tag", (dict(token, tag=changed_tag(token["tag"])), projection),
          "projection-tampered")
    admit("changed-byte", (token, projection[:-1] + " "), "projection-tampered")
    # Cross-display admission must be refused; matching display allowed.
    expect_reply("tcp-bind-display-match",
                 client.admit(token, projection, display="driver"), "admit", "allow")
    expect_reply("tcp-bind-display-mismatch",
                 client.admit(token, projection, display="passenger"), "admit",
                 "projection-tampered")
    # Legacy v1 tokens (no v field) must be rejected as malformed (no downgrade).
    v1_resp = client.admit({"id": token["id"], "tag": "12345"}, projection)
    check("tcp-reject-legacy-v1", "error" in v1_resp
          and v1_resp["error"]["category"] == "malformed", json.dumps(v1_resp))

    # Action execution is distinct from repeated projection admission:
    # CONFIRM requires verified confirmation evidence (never executes to allow on guest seam);
    # ALLOW executes once and rejects duplicate execution.
    inv = client.invoke("purchase", "driver")
    check("tcp-action-token-issued",
          inv.get("decision") == "CONFIRM" and "actionToken" in inv
          and inv["actionToken"].get("v") == 2, json.dumps(inv))
    expect_reply("tcp-execute-confirm-required",
                 client.execute("purchase", inv["actionToken"], "driver"),
                 "execute", "confirmation-required")
    inv_allow = client.invoke("dismiss", "driver")
    check("tcp-allow-action-token-issued",
          inv_allow.get("decision") == "ALLOW" and "actionToken" in inv_allow
          and inv_allow["actionToken"].get("v") == 2, json.dumps(inv_allow))
    expect_reply("tcp-execute-allow",
                 client.execute("dismiss", inv_allow["actionToken"], "driver"),
                 "execute", "allow")
    expect_reply("tcp-execute-duplicate",
                 client.execute("dismiss", inv_allow["actionToken"], "driver"),
                 "execute", "duplicate-action")

    post(mask=511)
    admit("at-speed", parked, "superseded-state")
    invoke("after-motion", "REFUSE")
    post()
    admit("repark-before-new-issue", parked, "superseded-state")
    admit("repark-fresh", issue(client, request))
    invoke("new-parked-intent", "CONFIRM")

    post(mask=511, maxString=60)
    driving = issue(client, request)
    admit("driving-fresh", driving)
    post(mask=511, maxString=30)
    admit("tighter-budget", driving, "superseded-state")

    post()
    parked = issue(client, request)
    post(source="disconnected")
    admit("disconnected", parked, "superseded-state")
    invoke("after-disconnect", "REFUSE")
    post()
    admit("reconnected-old-token", parked, "superseded-state")
    parked = issue(client, request)
    post(maxStalenessMs=50)
    time.sleep(0.1)
    admit("signal-expired", parked, "superseded-state")
    invoke("after-signal-expiry", "REFUSE")
    post()
    admit("signal-refreshed-old-token", parked, "superseded-state")

    fresh = issue(client, request)
    admit("fresh-after-loss", fresh)
    time.sleep(2.05)
    invoke("after-token-expiry-still-parked", "CONFIRM")
    admit("token-expired", fresh, "superseded-state")
    admit("reissued-after-expiry", issue(client, request))


def wait_for_daemon(proc, drive_sock):
    deadline = time.monotonic() + 10
    while not os.path.exists(drive_sock):
        if proc.poll() is not None or time.monotonic() > deadline:
            return False
        time.sleep(0.05)
    return True


def check_bound_uds(daemon):
    fixture = json.loads((Path(HERE).parent / "bound-interop.json").read_text())
    pairs = {}
    with tempfile.TemporaryDirectory(prefix="a2ui-bound-") as directory:
        drive_sock = os.path.join(directory, "drive")
        sig_sock = os.path.join(directory, "signal")
        proc = None
        client = None

        def start():
            nonlocal proc, client
            proc = subprocess.Popen([daemon, "--socket", drive_sock, "--signal-dev",
                                     sig_sock, "--admit-bind-state", "--verdict-log",
                                     os.path.join(directory, "verdicts.jsonl")])
            if not wait_for_daemon(proc, drive_sock) or not wait_for_daemon(proc, sig_sock):
                raise RuntimeError("bound UDS daemon did not start")
            client = DriveClient.unix(drive_sock)

        try:
            start()
            for step in fixture["steps"]:
                if "signal" in step:
                    name = step["signal"]
                    check("uds-signal-" + name,
                          post_signal(sig_sock, fixture["signals"][name]) == "ok\n")
                elif "issue" in step:
                    raw = client.transact_raw(fixture["drive"])
                    parsed = json.loads(raw)
                    token = parsed["token"]
                    check("uds-issued-v2-" + step["issue"], token.get("v") == 2)
                    pairs[step["issue"]] = token, extract_verbatim_projection(raw)
                    expect_reply("uds-drive-" + step["issue"], parsed["decisions"],
                                 "store", step["decision"])
                elif "admit" in step:
                    token, projection = pairs[step["admit"]]
                    if "error" in step:
                        token = token.copy()
                        if "legacyToken" in step:
                            token = step["legacyToken"]
                        elif step["version"] is None:
                            token.pop("v", None)
                        else:
                            token["v"] = step["version"]
                        refused = client.admit(token, projection)
                        case = step.get("version", "legacy")
                        check(f"uds-v2-refusal-{case}", "admit" not in refused
                              and refused.get("error", {}).get("category") == step["error"])
                        continue
                    if step.get("tamper") == "tag":
                        token = dict(token, tag=changed_tag(token["tag"]))
                    if step.get("tamper") == "projection":
                        projection += " "
                    expect_reply("uds-admit-" + step["admit"], client.admit(token, projection),
                                 "admit", step["expect"])
                elif step["restart"]:
                    proc.terminate()
                    proc.wait(timeout=10)
                    try:
                        client.admit(*pairs["reparked"])
                        check("uds-loss-no-admission", False)
                    except OSError:
                        check("uds-loss-no-admission", client._sock.fileno() == -1)
                    for path in (drive_sock, sig_sock):
                        Path(path).unlink(missing_ok=True)
                    start()
        finally:
            if client is not None:
                client.close()
            if proc is not None and proc.poll() is None:
                proc.terminate()
                proc.wait(timeout=10)


def check_bad_replies():
    for name, wire in [("truncated", b"\x00\x00\x00\x08{"),
                       ("malformed", encode_frame(b'{"admit":"allow"'))]:
        guest, peer = socket.socketpair()
        guest.settimeout(5)
        peer.settimeout(5)
        with DriveClient(guest) as client, peer:
            peer.sendall(wire)
            peer.shutdown(socket.SHUT_WR)
            try:
                client.admit({}, "{}")
                check(name + "-no-admission", False)
            except (OSError, ValueError):
                check(name + "-no-admission", guest.fileno() == -1)
            try:
                client.drive({"op": "drive"})
                check(name + "-no-reuse", False)
            except OSError:
                check(name + "-no-reuse", True)


def check_projection_extraction():
    projection = '[ {"label": "café [ }", "items": [true, null]}, -1.25e+3 ]'
    for name, decoy in (
        ("escaped-value", r'"message":"literal \"projection\":{}"'),
        ("escaped-name", r'"other\"projection":{"decoy":1}'),
        ("nested-name", '"nested":[{"projection":{"decoy":2}}]'),
    ):
        reply = '{' + decoy + ',\n "projection" \t:\r\n ' + projection + ' }'
        check("projection-ignore-" + name,
              extract_verbatim_projection(reply.encode()) == projection)
    check("projection-escaped-key",
          extract_verbatim_projection(br'{"project\u0069on":{ }}') == "{ }")
    check("projection-after-token", extract_verbatim_projection(
        br'{"token":{"projection":{}},"project\u0069on" : [ ], "other":{"projection":[]}}'
    ) == "[ ]")

    for name, reply in (
        ("nested-only", b'{"nested":{"projection":{}}}'),
        ("root-array", b'[{"projection":{}}]'),
        ("scalar", b'{"projection":true}'),
        ("duplicate", br'{"projection":{},"project\u0069on":[]}'),
        ("wrong-end", b'{"projection":[1}}'),
        ("trailing-comma", b'{"projection":[1,]}'),
        ("trailing-data", b'{"projection":{}} extra'),
        ("malformed-sibling", b'{"projection":{},"other":NaN}'),
        ("invalid-utf8", b'{"projection":{"text":"\xff"}}'),
    ):
        try:
            extract_verbatim_projection(reply)
        except ValueError:
            check("projection-refuse-" + name, True)
        else:
            check("projection-refuse-" + name, False, "no raise")


def check_tcp_framing(tcp_port):
    # TCP fault paths: refused port + oversize prefix, no hangs.
    try:
        DriveClient.tcp("127.0.0.1", 1, timeout=1.0)
        check("tcp-refused", False, "connected to nothing")
    except (ConnectionError, OSError):
        check("tcp-refused", True)
    def read_exact(sock, count):
        out = b""
        while len(out) < count:
            chunk = sock.recv(count - len(out))
            if not chunk:
                raise ConnectionError("EOF mid-frame")
            out += chunk
        return out

    raw_sock = socket.create_connection(("127.0.0.1", tcp_port), timeout=5)
    raw_sock.settimeout(5)
    try:
        raw_sock.sendall(struct.pack(">I", 300 * 1024))
        prefix = read_exact(raw_sock, 4)
        (error_len,) = struct.unpack(">I", prefix)
        body = read_exact(raw_sock, error_len)
        check("tcp-oversize-shape", b'"error"' in body and b'malformed' in body,
              body[:80])
        check("tcp-oversize-closed", raw_sock.recv(1) == b"")
    finally:
        raw_sock.close()


def main():
    check_bad_replies()
    check_transport()
    daemon = os.environ.get("A2UI_DAEMON") or os.path.join(HERE, "..", "..", "..",
                                                            "ports", "a2uid-linux")
    check_bound_uds(daemon)
    # Unit: framing codec and cross-language BLAKE2b KAT vectors.
    check_kat_vectors()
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
    check_projection_extraction()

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
    demo_tcp = os.environ.get("A2UI_DEMO_TCP", "1") == "1"
    args = [daemon, "--socket", drive_sock, "--signal-dev", sig_sock,
            "--verdict-log", log, "--admit-bind-state"]
    if demo_tcp:
        args += ["--demo-tcp", str(tcp_port)]

    def connect():
        return DriveClient.tcp("127.0.0.1", tcp_port) if demo_tcp else DriveClient.unix(drive_sock)

    proc = subprocess.Popen(args,
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        if not wait_for_daemon(proc, drive_sock):
            check("daemon-bind", False, "no socket in 10s")
            return 1
        check("daemon-bind", True)

        with DriveClient.unix(drive_sock) as client:
            raw_before = client.transact_raw(drive_vector())
            before = json.loads(raw_before)
            old_boot = before["token"], extract_verbatim_projection(raw_before)
            check("never-delivered",
                  before["source"] == "never-delivered"
                  and before["decisions"] == {}
                  and before["projection"]["children"] == [], json.dumps(before))
            ack = post_signal(sig_sock, {"display": "driver", "mask": 0,
                                         "source": "delivered"})
            check("signal-ack", ack == "ok\n", repr(ack))
            parked = client.drive(drive_vector())
            check("parked-confirm",
                  (parked["mask"], parked["source"]) == (0, "delivered")
                  and parked["decisions"]["store"] == "CONFIRM", json.dumps(parked))
            post_signal(sig_sock, {"display": "driver", "mask": 511, "source": "delivered"})
            driving = client.drive(drive_vector())
            check("driving-strips-button",
                  (driving["mask"], driving["source"]) == (511, "delivered")
                  and driving["decisions"] == {}
                  and driving["projection"]["children"] == [], json.dumps(driving))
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
                  and parsed["token"].get("v") == 2
                  and parsed["token"]["id"] == "4"
                  and len(parsed["token"]["tag"]) == 64, json.dumps(parsed)[:160])
            token = parsed["token"]
            projection = extract_verbatim_projection(raw)
            check("verbatim-extract", bool(projection))
            admitted = client.admit(token, projection)
            check("admit-allow", admitted.get("admit") == "allow", json.dumps(admitted))
            forged = client.admit(dict(token, id="4242"), projection)
            check("admit-forged", forged.get("admit") == "unsigned-projection",
                  json.dumps(forged))
            asked = client.invoke("purchase")
            check("invoke-refuse", asked.get("decision") == "REFUSE"
                  and asked.get("mask") == 511, json.dumps(asked))
        with connect() as tcp:
            ping = tcp.drive(drive_vector())
            check("tcp-drive", ping["decisions"] == {}
                  and ping["projection"]["children"] == []
                  and "token" in ping, json.dumps(ping)[:120])
            check_tcp_binding(tcp, sig_sock)
        if demo_tcp:
            check_tcp_framing(tcp_port)
        with open(log, encoding="utf-8") as handle:
            lines = [line for line in handle if line.strip()]
        deadline = time.monotonic() + 2
        expected_lines = 16 if demo_tcp else 15
        while len(lines) < expected_lines and time.monotonic() < deadline:
            time.sleep(0.01)
            with open(log, encoding="utf-8") as handle:
                lines = [line for line in handle if line.strip()]
        check("audit-lines", len(lines) == expected_lines, f"{len(lines)} lines")
        malformed = sum(1 for line in lines if '"error":"malformed"' in line)
        check("audit-oversize", malformed == (2 if demo_tcp else 1), f"{malformed} malformed lines")
        admits = [json.loads(line) for line in lines
                  if json.loads(line).get("op") == "admit"]
        check("audit-admits", [line["admit"] for line in admits] ==
              ["allow", "unsigned-projection", "allow", "superseded-state",
               "allow", "superseded-state"], json.dumps(admits))

        with connect() as tcp:
            check_tcp_hardening(tcp, sig_sock)
            proc.terminate()
            proc.wait(timeout=10)
            try:
                tcp.invoke("purchase")
                check("tcp-invoke-service-loss", False, "received a verdict after shutdown")
            except OSError:
                check("tcp-invoke-service-loss", True)

        proc = subprocess.Popen(proc.args, stdout=subprocess.DEVNULL,
                                stderr=subprocess.DEVNULL)
        if not wait_for_daemon(proc, drive_sock):
            check("daemon-restart-bind", False, "no socket in 10s")
            return 1
        with connect() as tcp:
            expect_reply("tcp-bind-restart-empty", tcp.admit(*old_boot), "admit",
                         "unsigned-projection")
            new_boot = issue(tcp, drive_vector())
            check("tcp-bind-restart-same-id-and-projection",
                  new_boot[0]["id"] == old_boot[0]["id"] and new_boot[1] == old_boot[1])
            expect_reply("tcp-bind-restart-old-tag", tcp.admit(*old_boot), "admit",
                         "projection-tampered")
            expect_reply("tcp-bind-restart-fresh", tcp.admit(*new_boot), "admit", "allow")
    finally:
        proc.terminate()
        proc.wait(timeout=10)
    print(f"{len(FAILURES)} failures" if FAILURES else "ALL PASS")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
