# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
import os
import time
import subprocess
import sys
import tempfile
from pathlib import Path

from test_interop import DriveClient, drive_vector, issue, wait_for_daemon

TEST_KEY = b"runtime-key-test-only-0123456789"


def main(daemon, fault_daemon):
    with tempfile.TemporaryDirectory(prefix="a2ui-key-") as tmp:
        root = Path(tmp)
        route = str(root / "drive")
        signals = root / "signals"
        verdicts = root / "verdicts"
        args = ["--socket", route, "--signal-dev", str(signals),
                "--verdict-log", str(verdicts)]
        rejected = subprocess.run(
            [daemon, *args, "--salt", "1234567890abcdef"],
            capture_output=True, timeout=10,
        )
        assert rejected.returncode == 2
        assert b"1234567890abcdef" not in rejected.stderr
        assert b"--salt" not in rejected.stderr
        binary = Path(daemon).read_bytes()
        assert b"--salt" not in binary and TEST_KEY not in binary

        failure = subprocess.run(
            [fault_daemon, *args], env=dict(os.environ, A2UI_TEST_ENTROPY_FAIL="1"),
            capture_output=True, timeout=10,
        )
        assert failure.returncode == 1
        assert b"trusted runtime key unavailable; refusing to start" in failure.stderr
        assert TEST_KEY[:8] not in failure.stdout + failure.stderr
        assert not any(path.exists() for path in (Path(route), signals, verdicts))

        proc = subprocess.Popen([fault_daemon, *args], stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE)
        try:
            assert wait_for_daemon(proc, route), "test daemon failed to bind"
            with DriveClient.unix(route) as client:
                pair = issue(client, drive_vector())
                assert client.admit(*pair)["admit"] == "allow"
            assert TEST_KEY not in Path(f"/proc/{proc.pid}/cmdline").read_bytes()
            deadline = time.monotonic() + 3
            while time.monotonic() < deadline:
                if b'"admit":"allow"' in verdicts.read_bytes():
                    break
                time.sleep(0.01)
        finally:
            proc.terminate()
            stdout, stderr = proc.communicate(timeout=10)
        audit = verdicts.read_bytes()
        assert b'"admit":"allow"' in audit
        for representation in (TEST_KEY, TEST_KEY.hex().encode()):
            assert representation not in stdout + stderr + audit
    print("PASS: key input rejected; entropy failure refused; key absent from argv, logs and artifact")


if __name__ == "__main__":
    main(*sys.argv[1:])
