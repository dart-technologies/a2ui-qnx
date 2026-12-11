#!/usr/bin/env python3
# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Operator-side safety-signal simulator for the BOTOPIA demo timeline.

Owns the trusted signal socket of a running a2uid (--signal-dev): posts
one unframed JSON reading per datagram, waits for the daemon's ``ok``
acknowledgment, and re-posts the current reading as a heartbeat well
inside ``maxStalenessMs``. It walks an ordered park -> drive -> park
timeline; ``silence`` stops the heartbeat so the daemon's own staleness
check takes the display untrusted (mask 0x1ff) with no help from a guest.

This process never opens the drive seam and the guest SDK never writes
signals: safety state and guest proposals stay on separate channels.
Readings use source "delivered" and are SIMULATED, not vehicle data.

Each event is printed to stdout as one JSON line, flushed, so a demo
harness or test can follow the timeline:
  {"event": "phase", "step": 0, "phase": "park", "mask": 0, "ack": "ok\\n", "t": 0.01}

Usage:
  safety_signal_sim.py --signal-dev /tmp/a2ui_signals.sock \\
      --timeline park:5,drive:8,park:5,silence:4
  safety_signal_sim.py --signal-dev PATH --timeline park,drive,park,silence --manual
    (--manual: advance one step per line read on stdin)
"""
import argparse
import json
import os
import shutil
import socket
import stat
import subprocess
import sys
import tempfile
import threading
import time

SIGNAL_CAP = 4 * 1024
DRIVING_MASK = 0x1FF
PHASES = {"park": 0, "drive": DRIVING_MASK}
SILENT_PHASES = ("silence",)


def parse_timeline(text):
    """'park:5,drive:8,silence' -> [("park", 5.0), ("drive", 8.0), ("silence", None)]."""
    steps = []
    for item in text.split(","):
        item = item.strip()
        if not item:
            continue
        name, _, seconds = item.partition(":")
        if name not in PHASES and name not in SILENT_PHASES:
            raise ValueError(f"unknown phase {name!r} (park, drive, silence)")
        steps.append((name, float(seconds) if seconds else None))
    if not steps:
        raise ValueError("empty timeline")
    return steps


def check_owner_only(path):
    """The trusted socket must exist, be a socket, belong to us and be 0600-ish."""
    info = os.stat(path)
    if not stat.S_ISSOCK(info.st_mode):
        raise PermissionError(f"{path} is not a socket")
    if info.st_uid != os.getuid():
        raise PermissionError(f"{path} is owned by uid {info.st_uid}, not us")
    if info.st_mode & 0o077:
        raise PermissionError(f"{path} mode {oct(info.st_mode & 0o777)} is not owner-only")


class SignalPoster:
    """One bound datagram socket reused for every post (heartbeats included)."""

    def __init__(self, signal_dev, timeout):
        self._signal_dev = signal_dev
        self._dir = tempfile.mkdtemp(prefix="a2ui-sim-")
        self._sock = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
        self._sock.settimeout(timeout)
        self._sock.bind(os.path.join(self._dir, "sock"))
        self._lock = threading.Lock()

    def post(self, reading):
        """Send one reading; return the ack text, or None on timeout/error."""
        payload = json.dumps(reading, separators=(",", ":")).encode()
        if len(payload) > SIGNAL_CAP:
            raise ValueError(f"reading {len(payload)} B exceeds {SIGNAL_CAP}")
        with self._lock:
            try:
                self._sock.sendto(payload, self._signal_dev)
                ack, _ = self._sock.recvfrom(512)
                return ack.decode(errors="replace")
            except OSError:
                return None

    def close(self):
        self._sock.close()
        shutil.rmtree(self._dir, ignore_errors=True)


class Simulator:
    def __init__(self, args, out=sys.stdout):
        self.args = args
        self.out = out
        self.poster = SignalPoster(args.signal_dev, args.ack_timeout_ms / 1000.0)
        self.started = time.monotonic()
        self.reading = None  # None: heartbeat silent
        self.state_lock = threading.Lock()
        self.stop = threading.Event()
        self.heartbeats = 0
        self.thread = threading.Thread(target=self._heartbeat, daemon=True)
        self.out_lock = threading.Lock()

    def emit(self, event, **fields):
        record = {"event": event, **fields, "t": round(time.monotonic() - self.started, 3)}
        with self.out_lock:
            self.out.write(json.dumps(record) + "\n")
            self.out.flush()

    def reading_for(self, phase):
        return {"display": self.args.display, "mask": PHASES[phase], "source": "delivered",
                "maxStalenessMs": self.args.stale_ms}

    def enter(self, step, phase):
        if phase in SILENT_PHASES:
            with self.state_lock:
                self.reading = None
            self.emit("phase", step=step, phase=phase, heartbeat="stopped",
                      staleAfterMs=self.args.stale_ms)
            return True
        reading = self.reading_for(phase)
        # Post under state_lock so a heartbeat holding the previous reading
        # cannot land after (and override) this phase change.
        with self.state_lock:
            ack = self.poster.post(reading)
            self.reading = reading
        self.emit("phase", step=step, phase=phase, mask=reading["mask"], ack=ack)
        ok = ack == "ok\n"
        if self.args.aaos_uxr:
            ok = self.emulate_uxr(phase) and ok
        return ok

    def emulate_uxr(self, phase):
        """Optional: align the AAOS emulator's local UXR veto (operator path, not guest)."""
        cmd = ["adb"]
        if self.args.adb_serial:
            cmd += ["-s", self.args.adb_serial]
        cmd += ["shell", "cmd", "car_service", "emulate-driving-state", phase]
        try:
            done = subprocess.run(cmd, capture_output=True, timeout=10, check=False)
            self.emit("aaos-uxr", phase=phase, rc=done.returncode)
            return done.returncode == 0
        except (OSError, subprocess.TimeoutExpired) as exc:
            self.emit("aaos-uxr", phase=phase, error=str(exc))
            return False

    def _heartbeat(self):
        interval = self.args.heartbeat_ms / 1000.0
        while not self.stop.wait(interval):
            with self.state_lock:
                reading = self.reading
                if reading is None:
                    continue
                ack = self.poster.post(reading)
            self.heartbeats += 1
            if ack != "ok\n":
                self.emit("heartbeat-ack-missing", mask=reading["mask"], ack=ack)
            elif self.args.verbose:
                self.emit("heartbeat", mask=reading["mask"])

    def run(self, steps):
        self.thread.start()
        ok = True
        try:
            for index, (phase, seconds) in enumerate(steps):
                if self.args.manual:
                    if not sys.stdin.readline():
                        break
                ok = self.enter(index, phase) and ok
                if not self.args.manual:
                    time.sleep(seconds if seconds is not None else self.args.default_seconds)
            if self.args.manual:
                sys.stdin.readline()  # hold the last phase until told to finish
        finally:
            self.stop.set()
            self.thread.join(timeout=5)
            self.emit("done", heartbeats=self.heartbeats, ok=ok)
            self.poster.close()
        return ok


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--signal-dev", default="/tmp/a2ui_signals.sock",
                        help="a2uid trusted signal socket (owner-only AF_UNIX datagram)")
    parser.add_argument("--display", default="driver")
    parser.add_argument("--timeline", default="park:5,drive:8,park:5,silence:4",
                        help="comma list of park|drive|silence[:seconds]")
    parser.add_argument("--default-seconds", type=float, default=5.0)
    parser.add_argument("--heartbeat-ms", type=int, default=500)
    parser.add_argument("--stale-ms", type=int, default=2000,
                        help="maxStalenessMs sent with each reading")
    parser.add_argument("--ack-timeout-ms", type=int, default=250)
    parser.add_argument("--manual", action="store_true",
                        help="advance one step per stdin line instead of timing")
    parser.add_argument("--aaos-uxr", action="store_true",
                        help="also run adb 'cmd car_service emulate-driving-state'")
    parser.add_argument("--adb-serial", default="")
    parser.add_argument("--verbose", action="store_true", help="print every heartbeat")
    args = parser.parse_args(argv)
    if args.heartbeat_ms <= 0 or args.stale_ms <= 0:
        parser.error("--heartbeat-ms and --stale-ms must be positive")
    if args.heartbeat_ms * 2 > args.stale_ms:
        parser.error("--heartbeat-ms must be at most half of --stale-ms")
    try:
        steps = parse_timeline(args.timeline)
        check_owner_only(args.signal_dev)
    except (ValueError, OSError) as exc:
        print(f"safety_signal_sim: {exc}", file=sys.stderr)
        return 2
    return 0 if Simulator(args).run(steps) else 1


if __name__ == "__main__":
    sys.exit(main())
