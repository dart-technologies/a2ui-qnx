# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""BOTOPIA demo timeline against a live a2uid-linux (bound admission on).

Two processes, two channels: scripts/safety_signal_sim.py owns the trusted
signal socket; this test plays the guest over the framed TCP demo seam with
the SAME winter-commute proposal at every step. Asserts 0 -> 511 -> 0
(setup absent while driving, summary always present), token supersession
on each transition, heartbeats keeping a reading alive past maxStalenessMs,
and heartbeat loss taking the display untrusted with no guest involvement.
Guest snapshots and signal-shaped RPCs must fail. Runs under ctest as
safety_signal_sim_timeline; any failure exits nonzero.
"""
import json
import os
import socket
import stat
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(ROOT, "ports", "guest", "python"))
from a2ui_client import DriveClient, extract_verbatim_projection  # noqa: E402

SIM = os.path.join(HERE, "safety_signal_sim.py")
FIXTURE = os.path.join(ROOT, "demo", "botopia", "winter-commute.json")
DICE_VECTORS = os.path.join(ROOT, "vectors", "botopia")
HEARTBEAT_MS = 150
STALE_MS = 800
ACTION = "applyWinterSetup"
FAILURES = []


def check(name, cond, detail=""):
    print(("PASS " if cond else "FAIL ") + name, detail if not cond else "")
    if not cond:
        FAILURES.append(name)


def child_ids(projection):
    return [child["id"] for child in (projection or {}).get("children", [])]


def wait_for(path, seconds=10.0):
    deadline = time.time() + seconds
    while not os.path.exists(path):
        if time.time() > deadline:
            return False
        time.sleep(0.05)
    return True


class Sim:
    """Manual-mode simulator subprocess: one stdin line advances one step."""

    def __init__(self, signal_dev, timeline):
        self.proc = subprocess.Popen(
            [sys.executable, SIM, "--signal-dev", signal_dev, "--timeline", timeline,
             "--manual", "--heartbeat-ms", str(HEARTBEAT_MS), "--stale-ms", str(STALE_MS)],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)

    def advance(self):
        self.proc.stdin.write("\n")
        self.proc.stdin.flush()
        return self.next_event()

    def next_event(self):
        line = self.proc.stdout.readline()
        return json.loads(line) if line else {}

    def finish(self):
        events = []
        try:
            self.proc.stdin.write("\n")
            self.proc.stdin.flush()
            out, _ = self.proc.communicate(timeout=10)
            events = [json.loads(line) for line in out.splitlines() if line.strip()]
        except (OSError, subprocess.TimeoutExpired):
            self.proc.kill()
        return events


class Guest:
    """The proposal side: framed TCP, the same fixture every time."""

    def __init__(self, port, fixture=FIXTURE):
        self.client = DriveClient.tcp("127.0.0.1", port)
        with open(fixture, encoding="utf-8") as handle:
            self.fixture = json.load(handle)

    def drive(self):
        raw = self.client.transact_raw(self.fixture)
        reply = json.loads(raw)
        reply["_pair"] = (reply.get("token"), extract_verbatim_projection(raw))
        return reply

    def admit(self, pair):
        token, projection = pair
        return self.client.admit(token, projection).get("admit")


def assert_phase(name, reply, mask, trusted, setup_present, decision):
    projection = reply.get("projection")
    ids = child_ids(projection)
    check(f"{name}-mask", reply.get("mask") == mask and reply.get("trustworthy") is trusted,
          json.dumps({k: reply.get(k) for k in ("mask", "trustworthy", "source")}))
    check(f"{name}-summary", "summary" in ids, str(ids))
    check(f"{name}-setup", ("setup" in ids) is setup_present, str(ids))
    removed = [item["id"] for item in reply.get("removed", [])]
    check(f"{name}-removed", ("setup" in removed) is (not setup_present), str(removed))
    check(f"{name}-apply", reply.get("decisions", {}).get("apply") == decision,
          json.dumps(reply.get("decisions")))
    check(f"{name}-apply-projected", ("apply" in ids) is (decision is not None), str(ids))


def run_timeline(daemon, tmp):
    drive_sock, sig_sock = f"{tmp}.sock", f"{tmp}-sig.sock"
    log = f"{tmp}.jsonl"
    port = 30000 + (os.getpid() % 10000)
    proc = subprocess.Popen([daemon, "--socket", drive_sock, "--signal-dev", sig_sock,
                             "--verdict-log", log, "--demo-tcp", str(port),
                             "--admit-bind-state"],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    sim = None
    try:
        check("daemon-bind", wait_for(drive_sock) and wait_for(sig_sock))
        mode = stat.S_IMODE(os.stat(sig_sock).st_mode)
        check("signal-owner-only", mode & 0o077 == 0, oct(mode))
        guest = Guest(port)

        before = guest.drive()
        assert_phase("unset", before, 0x1FF, False, False, None)

        sim = Sim(sig_sock, "park,drive,park,silence")
        event = sim.advance()
        check("sim-park-ack", event.get("phase") == "park" and event.get("ack") == "ok\n",
              json.dumps(event))
        parked = guest.drive()
        assert_phase("park", parked, 0, True, True, "CONFIRM")
        park_pair = parked["_pair"]
        check("park-admit", guest.admit(park_pair) == "allow")
        check("park-invoke", guest.client.invoke(ACTION).get("decision") == "CONFIRM")

        event = sim.advance()
        check("sim-drive-ack", event.get("phase") == "drive" and event.get("mask") == 511
              and event.get("ack") == "ok\n", json.dumps(event))
        # Before any new issue: the parked pair cannot first admit at speed.
        check("drive-old-park-token", guest.admit(park_pair) == "superseded-state")
        driving = guest.drive()
        assert_phase("drive", driving, 511, True, False, None)
        drive_pair = driving["_pair"]
        check("drive-admit-fresh", guest.admit(drive_pair) == "allow")
        check("drive-invoke", guest.client.invoke(ACTION).get("decision") == "REFUSE")

        event = sim.advance()
        check("sim-repark-ack", event.get("phase") == "park" and event.get("mask") == 0
              and event.get("ack") == "ok\n", json.dumps(event))
        reparked = guest.drive()
        assert_phase("repark", reparked, 0, True, True, "CONFIRM")
        check("repark-old-drive-token", guest.admit(drive_pair) == "superseded-state")
        check("repark-admit-fresh", guest.admit(reparked["_pair"]) == "allow")

        # Heartbeats alone keep the reading trusted well past maxStalenessMs.
        time.sleep(STALE_MS * 2.5 / 1000.0)
        alive = guest.drive()
        assert_phase("heartbeat-alive", alive, 0, True, True, "CONFIRM")
        live_pair = alive["_pair"]

        event = sim.advance()
        check("sim-silence", event.get("phase") == "silence"
              and event.get("heartbeat") == "stopped", json.dumps(event))
        time.sleep(STALE_MS * 2.0 / 1000.0)
        # Privileged approval is lost by the daemon's clock alone.
        check("lost-old-park-token", guest.admit(live_pair) == "superseded-state")
        check("lost-invoke", guest.client.invoke(ACTION).get("decision") == "REFUSE")
        lost = guest.drive()
        assert_phase("heartbeat-lost", lost, 0x1FF, False, False, None)
        check("heartbeat-lost-source", lost.get("source") == "never-delivered",
              str(lost.get("source")))

        # The guest channel cannot restore trust or carry safety state.
        evil = dict(guest.fixture)
        evil["snapshot"] = {"display": "driver", "mask": 0, "trustworthy": True}
        for name, request in (
                ("guest-snapshot", evil),
                ("guest-signal-shape", {"display": "driver", "mask": 0, "source": "delivered"}),
                ("guest-op-signal", {"op": "signal", "display": "driver", "mask": 0,
                                     "source": "delivered"}),
                ("guest-op-state", {"op": "state", "display": "driver"})):
            reply = guest.client.transact(request)
            check(f"{name}-refused", "error" in reply, json.dumps(reply))
        after = guest.drive()
        assert_phase("still-lost", after, 0x1FF, False, False, None)
        guest.client.close()

        events = sim.finish()
        sim = None
        done = [item for item in events if item.get("event") == "done"]
        check("sim-done", bool(done) and done[0].get("ok") is True
              and done[0].get("heartbeats", 0) > 0, json.dumps(events))
        missing = [item for item in events if item.get("event") == "heartbeat-ack-missing"]
        check("sim-no-missed-acks", not missing, json.dumps(missing))
    finally:
        if sim is not None:
            sim.proc.kill()
        proc.terminate()
        proc.wait(timeout=10)
        for path in (drive_sock, sig_sock, log):
            try:
                os.unlink(path)
            except FileNotFoundError:
                pass


def run_dice(daemon, tmp):
    sig_sock = f"{tmp}-dice-sig.sock"
    drive_sock = f"{tmp}-dice.sock"
    with socket.socket() as reservation:
        reservation.bind(("127.0.0.1", 0))
        port = reservation.getsockname()[1]
    with open(os.path.join(DICE_VECTORS, "dice-errand-verdicts.json"), encoding="utf-8") as data:
        expected = json.load(data)
    proc = subprocess.Popen([daemon, "--socket", drive_sock, "--signal-dev", sig_sock,
                             "--demo-tcp", str(port), "--admit-bind-state"],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    sim = guest = None
    try:
        if not wait_for(drive_sock) or not wait_for(sig_sock):
            check("dice-daemon-bind", False)
            return
        guest = Guest(port, os.path.join(DICE_VECTORS, "dice-errand.json"))
        action = next(node["action"] for node in guest.fixture["components"]
                      if node["id"] == expected["invokeId"])
        sim = Sim(sig_sock, "park,drive,park,silence")
        latest = None
        for step in expected["steps"]:
            name = f"dice-{step['step']}"
            event = sim.advance()
            check(name + "-signal", event.get("ack") == "ok\n"
                  and event.get("mask") == step["mask"], json.dumps(event))
            if latest is not None:
                check(name + "-old-token", guest.admit(latest) == "superseded-state")
            reply = guest.drive()
            latest = reply["_pair"]
            check(name + "-reading", (reply["mask"], reply["source"], reply["trustworthy"])
                  == (step["mask"], expected["source"], True))
            check(name + "-children", child_ids(reply["projection"]) == step["children"])
            for key in ("decisions", "classes", "removed"):
                check(name + "-" + key, reply[key] == step[key], json.dumps(reply[key]))
            check(name + "-admit", guest.admit(latest) == step["admit"])
            check(name + "-invoke", guest.client.invoke(action)["decision"]
                  == step["decisions"].get(expected["invokeId"], "REFUSE"))
        sim.advance()
        time.sleep(STALE_MS * 2 / 1000.0)
        check("dice-silence-old-token", guest.admit(latest) == "superseded-state")
        lost = guest.drive()
        check("dice-silence-summary-only", not lost["trustworthy"]
              and child_ids(lost["projection"]) == ["summary"])
        check("dice-silence-invoke", guest.client.invoke(action)["decision"] == "REFUSE")
        sim.finish()
        sim = None
    finally:
        if guest is not None:
            guest.client.close()
        if sim is not None:
            sim.proc.kill()
            sim.proc.wait(timeout=5)
        proc.terminate()
        proc.wait(timeout=10)
        for path in (drive_sock, sig_sock):
            try:
                os.unlink(path)
            except FileNotFoundError:
                pass


def run_timed(daemon, tmp):
    """Timed mode end to end: phases in order, every step acknowledged."""
    drive_sock, sig_sock = f"{tmp}-t.sock", f"{tmp}-t-sig.sock"
    proc = subprocess.Popen([daemon, "--socket", drive_sock, "--signal-dev", sig_sock,
                             "--admit-bind-state"],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        check("timed-daemon-bind", wait_for(sig_sock))
        done = subprocess.run(
            [sys.executable, SIM, "--signal-dev", sig_sock,
             "--timeline", "park:0.3,drive:0.3,park:0.3,silence:0.1",
             "--heartbeat-ms", "100", "--stale-ms", "500"],
            capture_output=True, text=True, timeout=20, check=False)
        events = [json.loads(line) for line in done.stdout.splitlines() if line.strip()]
        phases = [(item["phase"], item.get("mask")) for item in events
                  if item["event"] == "phase"]
        check("timed-rc", done.returncode == 0, done.stderr)
        check("timed-order", phases == [("park", 0), ("drive", 511), ("park", 0),
                                        ("silence", None)], str(phases))
        check("timed-acks", all(item.get("ack") == "ok\n" for item in events
                                if item["event"] == "phase" and "mask" in item))
        # The simulator refuses a socket that is not owner-only.
        os.chmod(sig_sock, 0o666)
        refused = subprocess.run([sys.executable, SIM, "--signal-dev", sig_sock,
                                  "--timeline", "park:0"],
                                 capture_output=True, text=True, timeout=10, check=False)
        check("timed-refuses-open-socket", refused.returncode == 2
              and "owner-only" in refused.stderr, refused.stderr)
    finally:
        proc.terminate()
        proc.wait(timeout=10)
        for path in (drive_sock, sig_sock):
            try:
                os.unlink(path)
            except FileNotFoundError:
                pass


def main():
    daemon = os.environ.get("A2UI_DAEMON") or os.path.join(ROOT, "build", "ports",
                                                           "a2uid-linux")
    tmp = f"/tmp/a2ui-sim-{os.getpid()}"
    fixtures = ["touch-voice"]
    if os.environ.get("A2UI_DEMO_TCP", "1") == "1":
        run_timeline(daemon, tmp)
        run_dice(daemon, tmp)
        fixtures.extend(("dice-chapters", "winter-commute"))
    for fixture in fixtures:
        replay = subprocess.run(
            [sys.executable, os.path.join(HERE, "botopia-qnx-equiv.py"), "--fixture",
             fixture, "--linux-bin", daemon, "--linux-only", "--out", os.devnull],
            timeout=20, check=False)
        check(fixture, replay.returncode == 0)
    run_timed(daemon, tmp)
    print(f"{len(FAILURES)} failures" if FAILURES else "ALL PASS")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    socket.setdefaulttimeout(10)
    sys.exit(main())
