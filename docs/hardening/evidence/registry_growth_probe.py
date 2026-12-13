"""Projection-registry growth from guest-chosen display strings (risk R-06).

Starts a local a2uid-linux on sockets in a private 0700 directory with no signal producer,
sends N drives that each name a distinct ~2 KiB display, and reports daemon
RSS before and after. Linux only (reads /proc).

Usage: A2UI_DAEMON=build/ports/a2uid-linux python3 registry_growth_probe.py 30000
"""

import json
import os
import shutil
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "..", "ports", "guest", "python"))

from a2ui_client import DriveClient  # noqa: E402


def rss_kib(pid):
    with open(f"/proc/{pid}/status") as status:
        for line in status:
            if line.startswith("VmRSS"):
                return int(line.split()[1])
    return -1


def main():
    drives = int(sys.argv[1]) if len(sys.argv) > 1 else 30000
    rundir = tempfile.mkdtemp(prefix="a2ui-growth-")  # 0700, owned by us
    sock = os.path.join(rundir, "drive.sock")
    daemon = os.environ.get("A2UI_DAEMON", "build/ports/a2uid-linux")
    proc = subprocess.Popen(
        [daemon, "--socket", sock, "--signal-dev", sock + ".sig"],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    try:
        for _ in range(100):
            if os.path.exists(sock):
                break
            time.sleep(0.05)
        before = rss_kib(proc.pid)
        client = DriveClient.unix(sock)
        issued = 0
        start = time.time()
        for i in range(drives):
            reply = client.transact(
                {
                    "surfaceId": "s",
                    "version": "1.0",
                    "catalogId": "automotive",
                    "components": [
                        {"id": "root", "component": "Column", "children": []}
                    ],
                    "root": "root",
                    "display": f"d{i:06d}" + "x" * 2000,
                }
            )
            issued += "token" in reply
        result = {
            "drives": drives,
            "tokens_issued": issued,
            "rss_kib_before": before,
            "rss_kib_after": rss_kib(proc.pid),
            "seconds": round(time.time() - start, 2),
        }
        print(json.dumps(result))
    finally:
        proc.kill()
        proc.wait()
        shutil.rmtree(rundir, ignore_errors=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
