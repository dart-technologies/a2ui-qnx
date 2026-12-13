# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
import subprocess
import sys
import tempfile
from pathlib import Path


def main(daemon):
    with tempfile.TemporaryDirectory(prefix="a2ui-hardened-") as tmp:
        root = Path(tmp)
        route, signals, verdicts = root / "drive", root / "signals", root / "verdicts"
        args = [daemon, "--socket", str(route), "--signal-dev", str(signals),
                "--verdict-log", str(verdicts)]
        for flag, *values in (("--demo-allow-client-snapshot",), ("--demo-tcp", "18788"),
                              ("--demo-tcp",)):
            result = subprocess.run([*args, flag, *values], capture_output=True,
                                    text=True, timeout=10)
            assert result.returncode != 0, flag
            assert f"hardened profile refuses {flag}" in result.stderr, result.stderr
            assert not any(path.exists() for path in (route, signals, verdicts))
    print("PASS: hardened daemon refuses both demo flags before starting")


if __name__ == "__main__":
    main(sys.argv[1])
