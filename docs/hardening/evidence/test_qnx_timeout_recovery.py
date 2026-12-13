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
                'if [ "$2" = "$DAEMON" ]; then\n'
                '    flags=$(awk \'/^State:.*T/ {print "80"}\' "/proc/$2/status")\n'
                '    printf "%s %s\\n" "$2" "${flags:-0}"\n'
                'else\n'
                '    printf "%s 1 REPLY %s\\n" "$2" "$DAEMON"\n'
                'fi\n'
            )
            pidin.chmod(0o700)
            client = r"""
while [ "$1" != --via ]; do shift; done
stopped() {
    awk '/^State:.*T/ { found=1 } END { exit !found }' "/proc/$DAEMON/status"
}
stopped || exit 0
case $2:$CHANNEL in
    channel:reply) exit 0 ;;
    channel:blocked)
        while stopped; do sleep 0.05; done
        exit 0
        ;;
    channel:stuck) exec sleep 30 ;;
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

    def test_native_deadline_and_hold_until_resume_are_distinguished(self):
        result = self.exercise("blocked")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("channel: REPLY held past deadline; released after resume (exit 0)", result.stdout)
        self.assertIn("/dev/a2ui: native ETIMEDOUT while stopped", result.stdout)
        self.assertEqual(result.stdout.count("first fresh request succeeded after resume"), 2)

    def test_successful_reply_while_stopped_fails_and_resumes_daemon(self):
        result = self.exercise("reply")
        self.assertEqual(result.returncode, 1)
        self.assertIn("channel: unexpected exit 0 while daemon stopped", result.stderr)

    def test_client_that_stays_stuck_after_resume_fails_without_hanging(self):
        result = self.exercise("stuck")
        self.assertEqual(result.returncode, 1)
        self.assertIn("channel: REPLY-blocked client did not release on resume", result.stderr)


if __name__ == "__main__":
    unittest.main()
