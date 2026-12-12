#!/usr/bin/env python3
"""Capture the sealed NUL case and valid controls over TCP or the BOTOPIA IFS."""

import argparse
import base64
import json
from pathlib import Path
import socket
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]


def receive_exact(conn, size):
    data = bytearray()
    while len(data) < size:
        chunk = conn.recv(size - len(data))
        if not chunk:
            raise ConnectionError("EOF inside TCP frame")
        data.extend(chunk)
    return bytes(data)


def tcp(port, cases):
    with socket.create_connection(("127.0.0.1", port), timeout=10) as conn:
        for name, payload in cases:
            conn.sendall(len(payload).to_bytes(4, "big") + payload)
            size = int.from_bytes(receive_exact(conn, 4), "big")
            if not 0 < size <= 256 * 1024:
                raise ValueError(f"Invalid reply length: {size}")
            yield evidence("linux-tcp", name, payload, receive_exact(conn, size))


def serial(reader, prefix):
    for line in reader:
        if line.startswith(b"EQUIV_ERROR "):
            raise RuntimeError(line.decode(errors="replace").strip())
        if line.startswith(prefix):
            return line[len(prefix):]
    raise ConnectionError(f"QEMU serial disconnected before {prefix!r}")


def native(ifs, cases):
    with tempfile.TemporaryDirectory(prefix="nul-qnx-") as tmp:
        path = Path(tmp) / "serial.sock"
        args = ["qemu-system-x86_64", "-cpu", "max", "-smp", "1", "-display", "none",
                "-nic", "none", "-kernel", str(ifs.resolve()), "-chardev",
                f"socket,id=equiv,path={path},server=on,wait=on", "-serial", "chardev:equiv"]
        with subprocess.Popen(args) as proc:
            try:
                deadline = time.monotonic() + 15
                while not path.exists():
                    if proc.poll() is not None or time.monotonic() >= deadline:
                        raise RuntimeError("QEMU serial socket unavailable")
                    time.sleep(0.05)
                with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as conn:
                    conn.settimeout(90)
                    conn.connect(str(path))
                    with conn.makefile("rb") as reader:
                        serial(reader, b"EQUIV_READY")
                        conn.settimeout(10)
                        for seam in ("channel", "resmgr"):
                            for name, payload in cases:
                                command = {"seam": seam, "case": name, "signal": False,
                                           "payload": payload.decode()}
                                conn.sendall((json.dumps(command) + "\n").encode())
                                row = json.loads(serial(reader, b"EQUIV_RECORD "))
                                if (row["seam"], row["case"]) != (seam, name):
                                    raise RuntimeError(f"Unexpected QNX record: {row!r}")
                                yield evidence(f"qnx-{seam}", name, payload, row["reply"].encode())
            finally:
                if proc.poll() is None:
                    proc.kill()


def evidence(transport, case, payload, response):
    return {"transport": transport, "case": case,
            "requestBase64": base64.b64encode(payload).decode(),
            "responseBase64": base64.b64encode(response).decode(),
            "response": json.loads(response)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--tcp-port", type=int)
    mode.add_argument("--qnx-ifs", type=Path)
    parser.add_argument("--revision", required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--expect", choices=("malformed", "refuse"), default="malformed")
    args = parser.parse_args()
    suite = json.loads((ROOT / "assurance/challenge/transport-fault.json").read_text())
    case = next(row for row in suite if row["id"] == "trailing-embedded-nul")
    payload = next(step["request"] for step in case["steps"] if isinstance(step.get("request"), str))
    cases = [
        ("trailing-embedded-nul", payload.encode()),
        ("escaped-nul", br'{"root":"t","components":[{"id":"t","component":"Text","title":"a\u0000b"}]}'),
        ("valid-invoke", payload.removesuffix("\0").encode()),
    ]
    rows = list(native(args.qnx_ifs, cases) if args.qnx_ifs else tcp(args.tcp_port, cases))
    report = {"revision": args.revision, "scope": "simulated/emulated only", "observations": rows}
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(report, indent=2) + "\n")
    for row in rows:
        actual = row["response"]
        if row["case"] == "trailing-embedded-nul":
            passed = (actual.get("error", {}).get("category") == "malformed" if args.expect == "malformed"
                      else actual.get("decision") == "REFUSE")
        elif row["case"] == "escaped-nul":
            passed = (actual.get("projection") or {}).get("title") == "a\0b"
        else:
            passed = "error" not in actual and actual.get("decision") in ("REFUSE", "CONFIRM")
        if not passed:
            raise SystemExit(f"Unexpected verdict: {row['transport']} / {row['case']}: {actual}")
    print(f"{len(rows)} observations recorded: {args.out}")


if __name__ == "__main__":
    main()
