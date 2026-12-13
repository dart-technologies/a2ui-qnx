# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Compare Linux daemon builds on private Unix sockets this script creates."""

import argparse
import json
import math
import multiprocessing
import os
from pathlib import Path
import socket
import struct
import subprocess
import tempfile
import threading
import time


def drive(display="driver"):
    return {
        "surfaceId": "audit-sentinel",
        "version": "1.0",
        "components": [{"id": "root", "component": "Column", "children": []}],
        "root": "root",
        "display": display,
    }


def connect(path):
    sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    sock.settimeout(0.25)
    try:
        sock.connect(path)
    except OSError:
        sock.close()
        raise
    return sock


def exact(sock, size):
    data = bytearray()
    while len(data) < size:
        part = sock.recv(size - len(data))
        if not part:
            raise ConnectionError("incomplete frame")
        data.extend(part)
    return data


def transact(sock, request):
    payload = json.dumps(request).encode()
    sock.sendall(struct.pack(">I", len(payload)) + payload)
    size = struct.unpack(">I", exact(sock, 4))[0]
    if size > 256 * 1024:
        raise ValueError("reply exceeds the wire budget")
    reply = json.loads(exact(sock, size))
    if "error" in reply:
        raise ValueError(reply["error"])
    return reply


def request(path, wire):
    with connect(path) as sock:
        return transact(sock, wire)


def slow_clients(path, ready, stop):
    sockets = []
    try:
        deadline = time.monotonic() + 2
        while len(sockets) < 32 and time.monotonic() < deadline:
            try:
                sock = connect(path)
                sockets.append(sock)
                sock.sendall(struct.pack(">I", 1024) + b"{")
            except OSError:
                time.sleep(0.01)
        ready.set()
        while not stop.wait(0.2):
            for sock in sockets:
                try:
                    sock.sendall(b" ")
                except OSError:
                    pass
    finally:
        for sock in sockets:
            sock.close()


def busy_clients(path, ready, stop):
    def run(worker):
        i = 0
        while not stop.is_set():
            try:
                with connect(path) as sock:
                    while not stop.is_set():
                        transact(sock, drive(f"bench-{worker}-{i % 256}"))
                        i += 1
            except OSError:
                stop.wait(0.01)

    threads = [threading.Thread(target=run, args=(i,)) for i in range(4)]
    for thread in threads:
        thread.start()
    ready.set()
    for thread in threads:
        thread.join()


def sample(pid, path):
    status = {}
    for line in Path(f"/proc/{pid}/status").read_text().splitlines():
        key, value = line.split(":", 1)
        if key in {"VmRSS", "Threads"}:
            status[key] = int(value.split()[0])
    stat = Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()
    cpu = (int(stat[11]) + int(stat[12])) / os.sysconf("SC_CLK_TCK")
    sockets = subprocess.check_output(["ss", "-xlnH"], text=True)
    queue = [
        int(fields[2])
        for line in sockets.splitlines()
        if (fields := line.split())[4] == path
    ]
    if len(queue) != 1:
        raise ValueError("could not identify the private drive listener in ss output")
    return status["VmRSS"], status["Threads"], cpu, queue[0]


def phase(proc, path, seconds, load):
    # Let the earlier short-lived foreground connections release their slots.
    time.sleep(0.15)
    context = multiprocessing.get_context("spawn")
    ready, stop = context.Event(), context.Event()
    worker = context.Process(target=load, args=(path, ready, stop))
    worker.start()
    latencies = []
    refused = 0
    try:
        if not ready.wait(timeout=5):
            raise RuntimeError("local load fixture did not start")
        time.sleep(0.1)
        start = time.monotonic()
        samples = [sample(proc.pid, path)]
        next_sample = start + 0.1
        while time.monotonic() < start + seconds:
            began = time.monotonic()
            try:
                request(path, drive())
                latencies.append((time.monotonic() - began) * 1000)
            except OSError:
                refused += 1
            if time.monotonic() >= next_sample:
                samples.append(sample(proc.pid, path))
                next_sample += 0.1
            time.sleep(0.01)
        samples.append(sample(proc.pid, path))
    finally:
        recovery_start = time.monotonic()
        stop.set()
        worker.join(timeout=5)
        if worker.is_alive():
            worker.kill()
            worker.join()
        if worker.exitcode != 0:
            raise RuntimeError(f"local load fixture exited {worker.exitcode}")
    retry(path, drive())
    latencies.sort()
    return {
        "foreground_replies": len(latencies),
        "foreground_refused_or_timed_out": refused,
        "latency_ms": {
            label: round(latencies[math.ceil(len(latencies) * p) - 1], 3)
            if latencies else None
            for label, p in (("p50", 0.50), ("p95", 0.95), ("p99", 0.99))
        },
        "peak_sampled_rss_kib": max(s[0] for s in samples),
        "peak_sampled_threads": max(s[1] for s in samples),
        "cpu_pct_one_core": round(100 * (samples[-1][2] - samples[0][2]) / seconds, 1),
        "peak_sampled_listen_recv_q": max(s[3] for s in samples),
        "first_reply_after_load_stop_ms": round((time.monotonic() - recovery_start) * 1000, 3),
    }


def retry(path, wire, expected=None):
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        try:
            reply = request(path, wire)
            if expected is None or expected(reply):
                return reply
        except OSError:
            pass
        time.sleep(0.01)
    raise TimeoutError("daemon did not return the expected reply")


def signal(path, source):
    with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as sock:
        sock.sendto(json.dumps({
            "display": "driver", "mask": 0, "source": source, "maxStalenessMs": 150,
        }).encode(), path)


def signal_state(reply):
    return {"trustworthy": reply["trustworthy"], "mask": reply["mask"]}


def guest_load(path, private, signals, uid, gid, worker, start, stop, report):
    os.setgroups([])
    os.setgid(gid)
    os.setuid(uid)
    for restricted, kind in ((private, socket.SOCK_STREAM), (signals, socket.SOCK_DGRAM)):
        with socket.socket(socket.AF_UNIX, kind) as sock:
            try:
                sock.connect(restricted)
            except PermissionError:
                pass
            else:
                raise AssertionError(f"guest {uid} could access {restricted}")
    start.wait()
    ok = refused = 0
    while not stop.is_set():
        try:
            with connect(path) as sock:
                if worker % 3 == 0:
                    sock.settimeout(0.3)
                    sock.sendall(struct.pack(">I", 1024) + b"{")
                    if sock.recv(1) != b"":
                        raise AssertionError("partial guest frame unexpectedly got a reply")
                    refused += 1
                else:
                    for i in range(8):
                        if stop.is_set():
                            break
                        transact(sock, drive(f"guest-{worker}-{i}"))
                        ok += 1
        except OSError:
            refused += 1
            stop.wait(0.005)
    report.put((uid, ok, refused))


def ack_signal(path, client, source):
    with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as sock:
        sock.settimeout(0.25)
        sock.bind(client)
        try:
            sock.sendto(json.dumps({
                "display": "driver", "mask": 0, "source": source, "maxStalenessMs": 350,
            }).encode(), path)
            assert sock.recv(64) == b"ok\n"
        finally:
            os.unlink(client)


def distribution(values):
    ordered = sorted(values)
    return {str(p): round(ordered[math.ceil(len(ordered) * p / 100) - 1], 3)
            for p in (50, 95, 99)} if ordered else {}


def isolation(daemon, seconds, uids, gid):
    with tempfile.TemporaryDirectory(prefix="a2ui-isolation-") as directory:
        os.chown(directory, -1, gid)
        os.chmod(directory, 0o710)
        path, guest, signals, ack = (str(Path(directory) / name)
                                     for name in ("drive", "guest", "signals", "ack"))
        command = [str(daemon.resolve()), "--socket", path, "--guest-socket", guest,
                   "--guest-gid", str(gid), "--signal-dev", signals, "--connections", "8",
                   "--connections-per-uid", "2", "--frame-timeout-ms", "150"]
        safe = {"trustworthy": False, "mask": 0x1FF}
        fresh = {"trustworthy": True, "mask": 0}

        def admit(reply):
            return {"op": "admit", "token": reply["token"],
                    "projection": json.dumps(reply["projection"], separators=(",", ":"),
                                             ensure_ascii=False)}

        def timed(values, fn):
            began = time.monotonic()
            result = fn()
            values.append((time.monotonic() - began) * 1000)
            return result

        ctx = multiprocessing.get_context("fork")
        start, stop, reports = ctx.Event(), ctx.Event(), ctx.Queue()
        with subprocess.Popen(command, stdout=subprocess.DEVNULL) as proc:
            workers = []
            try:
                assert signal_state(retry(path, drive())) == safe
                with connect(guest) as sock:
                    try:
                        transact(sock, drive())
                    except ValueError as exc:
                        assert "display reserved for renderer" in str(exc)
                    else:
                        raise AssertionError("guest could issue on driver display")
                ack_signal(signals, ack, "delivered")
                retry(path, drive(), lambda r: signal_state(r) == fresh)
                workers = [ctx.Process(target=guest_load, args=(
                    guest, path, signals, uid, gid, worker, start, stop, reports,
                )) for worker, uid in enumerate(uids * 4)]
                for worker in workers:
                    worker.start()
                start.set()
                samples = [sample(proc.pid, guest)]
                began = time.monotonic()
                next_signal = next_sample = began
                progress = {key: [] for key in ("drive", "admit", "signal_ack")}
                states = {"fresh": 0, "stale": 0, "recovered": 0}
                errors = dict.fromkeys(progress, 0)
                while (now := time.monotonic()) - began < seconds:
                    elapsed = now - began
                    publishing = elapsed < seconds / 3 or elapsed >= seconds * 2 / 3
                    if publishing and now >= next_signal:
                        try:
                            timed(progress["signal_ack"],
                                  lambda: ack_signal(signals, ack, "delivered"))
                        except OSError:
                            errors["signal_ack"] += 1
                        next_signal = now + 0.075
                    try:
                        reply = timed(progress["drive"], lambda: request(path, drive()))
                        state = signal_state(reply)
                        assert state in (fresh, safe)
                        if state == fresh:
                            states["fresh" if elapsed < seconds / 3 else "recovered"] += 1
                        elif not publishing:
                            states["stale"] += 1
                    except OSError:
                        errors["drive"] += 1
                    else:
                        try:
                            assert timed(progress["admit"], lambda: request(path, admit(reply)))[
                                "admit"
                            ] == "allow"
                        except OSError:
                            errors["admit"] += 1
                    if now >= next_sample:
                        samples.append(sample(proc.pid, guest))
                        next_sample = now + 0.05
                    time.sleep(0.01)
                samples.append(sample(proc.pid, guest))
                # Keep one lease through guest load without evicting it with the
                # renderer's own earlier per-display workload.
                lease = admit(request(path, drive()))
                stopped = time.monotonic()
                stop.set()
                assert request(path, lease)["admit"] == "allow"
                recovery_ms = (time.monotonic() - stopped) * 1000
                guest_results = [reports.get(timeout=5) for _ in workers]
                assert all(states.values()) and all(progress.values())
            finally:
                stop.set()
                start.set()
                for worker in workers:
                    worker.join(2)
                    if worker.is_alive():
                        worker.kill()
                        worker.join()
                proc.terminate()
                proc.wait(timeout=5)
        assert all(worker.exitcode == 0 for worker in workers)
        assert all(sum(ok for u, ok, _ in guest_results if u == uid) for uid in uids)
        started = time.monotonic()
        with subprocess.Popen(command, stdout=subprocess.DEVNULL) as proc:
            try:
                assert signal_state(retry(path, drive())) == safe
                assert request(path, lease)["admit"] == "unsigned-projection"
                ack_signal(signals, ack, "delivered")
                assert signal_state(retry(path, drive())) == fresh
                restart_ms = (time.monotonic() - started) * 1000
            finally:
                proc.terminate()
                proc.wait(timeout=5)
        print(json.dumps({
            "seconds": seconds,
            "guest_processes": len(workers),
            "guest_per_uid": {uid: {
                "replies": sum(ok for u, ok, _ in guest_results if u == uid),
                "refusals_or_timeouts": sum(n for u, _, n in guest_results if u == uid),
            } for uid in uids},
            "foreground_replies": {k: len(v) for k, v in progress.items()},
            "foreground_timeouts_or_refusals": errors,
            "latency_ms": {k: distribution(v) for k, v in progress.items()},
            "signal_state_observations": states,
            "peak_sampled_rss_kib": max(s[0] for s in samples),
            "peak_sampled_threads": max(s[1] for s in samples),
            "cpu_pct_one_core": round(100 * (samples[-1][2] - samples[0][2]) / seconds, 1),
            "peak_sampled_guest_listen_recv_q": max(s[3] for s in samples),
            "first_admit_after_load_stop_ms": round(recovery_ms, 3),
            "restart_to_fresh_ms": round(restart_ms, 3),
        }, indent=2))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("daemon", type=Path, help="local a2uid-linux executable")
    parser.add_argument("--seconds", type=int, default=3, choices=range(3, 11))
    parser.add_argument("--guest-uids", type=int, nargs="+", help="run Linux isolation probe")
    parser.add_argument("--guest-gid", type=int)
    args = parser.parse_args()
    if args.guest_uids:
        if (os.geteuid() != 0 or not args.guest_gid or len(set(args.guest_uids)) < 4
                or len(set(args.guest_uids)) != len(args.guest_uids)
                or any(uid <= 0 for uid in args.guest_uids)):
            parser.error("isolation probe needs root, >=4 distinct non-root UIDs and a guest GID")
        isolation(args.daemon, args.seconds, args.guest_uids, args.guest_gid)
        return
    with tempfile.TemporaryDirectory(prefix="a2ui-local-") as private:
        path = str(Path(private) / "drive")
        signals = str(Path(private) / "signals")
        audit = Path(private) / "audit"
        command = [str(args.daemon.resolve()), "--socket", path, "--signal-dev", signals,
                   "--verdict-log", str(audit)]
        with subprocess.Popen(command, stdout=subprocess.DEVNULL) as proc:
            try:
                missing = retry(path, drive())
                signal(signals, "delivered")
                fresh = retry(path, drive(), lambda r: r["trustworthy"])
                stale = retry(path, drive(), lambda r: not r["trustworthy"])
                signal(signals, "delivered")
                retry(path, drive(), lambda r: r["trustworthy"])
                signal(signals, "disconnected")
                disconnected = retry(path, drive(), lambda r: not r["trustworthy"])
                slow = phase(proc, path, args.seconds, slow_clients)
                busy = phase(proc, path, args.seconds, busy_clients)
                old_token = request(path, drive())["token"]
            finally:
                proc.terminate()
                proc.wait(timeout=5)
        started = time.monotonic()
        with subprocess.Popen(command, stdout=subprocess.DEVNULL) as proc:
            try:
                admit = retry(path, {"op": "admit", "token": old_token, "projection": "null"})
                restarted = retry(path, drive())
                restart_ms = round((time.monotonic() - started) * 1000, 3)
            finally:
                proc.terminate()
                proc.wait(timeout=5)
        states = {
            key: signal_state(reply)
            for key, reply in (("missing", missing), ("fresh", fresh), ("stale", stale),
                               ("disconnected", disconnected), ("restarted", restarted))
        }
        safe = {"trustworthy": False, "mask": 0x1FF}
        assert states["fresh"] == {"trustworthy": True, "mask": 0}
        assert all(states[key] == safe for key in states if key != "fresh")
        assert admit["admit"] == "unsigned-projection"
        print(json.dumps({
            "slow": slow, "busy": busy,
            "signals": states, "restart_ms": restart_ms, "old_admit": admit["admit"],
            "audit_contains_guest_identifier": "audit-sentinel" in audit.read_text(),
        }, indent=2))


if __name__ == "__main__":
    main()
