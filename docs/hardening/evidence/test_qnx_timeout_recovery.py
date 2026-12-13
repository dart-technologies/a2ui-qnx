"""Exercise the QNX shell probe's orchestration with Linux processes."""

import os
from pathlib import Path
import subprocess
import tempfile
import unittest


class TimeoutRecoveryTest(unittest.TestCase):
    def exercise(self, channel):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            pidin = root / "pidin"
            pidin.write_text(
                "#!/bin/sh\n"
                'flags=$(awk \'/^State:.*T/ {print "80"}\' "/proc/$2/status")\n'
                'printf "%s %s\\n" "$2" "${flags:-0}"\n'
            )
            pidin.chmod(0o700)
            client = r"""
while [ "$1" != --via ]; do shift; done
if ! awk '/^State:.*T/ { found=1 } END { exit !found }' "/proc/$DAEMON/status"; then
    exit 0
fi
case $2:$CHANNEL in
    channel:reply) exit 0 ;;
    channel:blocked) exec sleep 30 ;;
    *) exit 3 ;;
esac
"""
            with subprocess.Popen(["sleep", "30"]) as daemon:
                try:
                    outcome = subprocess.run(
                        ["sh", str(Path(__file__).with_name("qnx_timeout_recovery.sh")),
                         str(daemon.pid), "sh", "-c", client, "client"],
                        env=dict(os.environ, PATH=f"{root}:{os.environ['PATH']}",
                                 DAEMON=str(daemon.pid), CHANNEL=channel),
                        capture_output=True, text=True, timeout=10, check=False,
                    )
                    status = Path(f"/proc/{daemon.pid}/status").read_text()
                    self.assertNotIn("State:\tT", status)
                finally:
                    daemon.kill()
            return outcome

    def test_native_and_wall_deadlines_are_distinguished(self):
        result = self.exercise("blocked")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("channel: wall watchdog killed blocked client (not ETIMEDOUT)", result.stdout)
        self.assertIn("/dev/a2ui: native ETIMEDOUT while stopped", result.stdout)
        self.assertEqual(result.stdout.count("recovered on first request after resume"), 2)

    def test_successful_reply_while_stopped_fails_and_resumes_daemon(self):
        result = self.exercise("reply")
        self.assertEqual(result.returncode, 1)
        self.assertIn("channel: expected deadline while stopped, got exit 0", result.stderr)


if __name__ == "__main__":
    unittest.main()
