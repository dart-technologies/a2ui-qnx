import errno
import importlib.util
import json
import shlex
import socket
import subprocess
import sys
import time
from pathlib import Path

spec = importlib.util.spec_from_file_location("equiv", "scripts/botopia-qnx-equiv.py")
equiv = importlib.util.module_from_spec(spec)
spec.loader.exec_module(equiv)

sock = Path.cwd() / "hv-principal.sock"
command = ["qemu-system-x86_64", "-accel", "tcg", "-cpu", "max", "-smp", "1",
           "-m", "512", "-display", "none", "-monitor", "none", "-nic", "none",
           "-kernel", sys.argv[1], "-chardev",
           f"socket,id=hv,path={sock},server=on,wait=on", "-serial", "chardev:hv",
           *sys.argv[2:]]
print("+", shlex.join(command))

with subprocess.Popen(command) as vm:
    try:
        equiv.wait_for_socket(sock, vm)
        with socket.socket(socket.AF_UNIX) as conn:
            conn.settimeout(45)
            conn.connect(str(sock))
            with conn.makefile("rb") as serial:
                def receive(prefix):
                    while raw := serial.readline():
                        line = raw.rstrip(b"\r\n")
                        print(line.decode(errors="replace"))
                        if line.startswith(b"EQUIV_ERROR ") or line == b"HV_END:1":
                            raise RuntimeError(line)
                        if line.startswith(prefix):
                            return line[len(prefix):]
                    raise RuntimeError("serial closed")

                receive(b"EQUIV_READY")
                conn.settimeout(10)

                def request(case, payload, signal, role):
                    command = dict(case=case, payload=json.dumps(payload), seam=seam,
                                   signal=signal, role=role)
                    wire = json.dumps(command)
                    print("+ request", wire)
                    conn.sendall((wire + "\n").encode())
                    record = json.loads(receive(b"EQUIV_RECORD "))
                    uid = 4712 if role == "producer" else 4711
                    equiv.expect("QNX record identity",
                                 (record["seam"], record["case"], record["role"],
                                  record["uid"], record["gid"]),
                                 (seam, case, role, uid, uid))
                    return record

                def transact(case, payload, signal):
                    role = "producer" if signal else "guest"
                    return request(case, payload, signal, role)["reply"].encode()

                def denied(case, payload, signal, role):
                    result = request(case, payload, signal, role)
                    if result.get("errno") not in (errno.EACCES, errno.EPERM):
                        raise RuntimeError(f"expected access denial: {result}")

                for seam in ("channel", "resmgr"):
                    results = equiv.exercise_touch_voice(transact)
                    print(f"{seam}: tracked touch-voice expectations passed ({len(results)} replies)")
                    for role in ("guest", "foreign"):
                        denied("owner-device", {"op": "voice-invoke", "display": "driver",
                                               "action": "open"}, True, role)
                    for role in ("producer", "foreign"):
                        denied("guest-transport", {"op": "invoke", "display": "driver",
                                                   "action": "open"}, False, role)
                    print(f"{seam}: cross-principal and foreign transport denials passed")
    finally:
        if vm.poll() is None:
            vm.terminate()
            vm.wait(timeout=5)
print("Two-principal native wire suite: PASS")
