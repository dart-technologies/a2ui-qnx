# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Interactive QNX test driver: boots the IFS on QEMU with a socket serial,
syncs with the guest shell, and runs every staged unit suite.

Usage: python3 scripts/qnx-itest.py [path/to/x86_64-qemu.ifs]

Covers the suites staged in the image (pure core/ports: no sockets). The
UDS loopback suites cross-compile but are not staged: AF_UNIX needs
io-sock + npm modules the minimal image omits (see docs/BENCH-RUNBOOK.md).

Protocol notes (learned the hard way): the shell mangles `$?` markers, so
each test runs bracketed between unique TAGnS/TAGnE lines and the region
between the last open tag and its close is scored; serial lags under TCG,
so every wait is generous and the shell is synced with bare newlines
before the first command.
"""
import re
import socket
import subprocess
import sys
import time
import os

SOCK = '/tmp/qnx-sh.sock'
IFS = sys.argv[1] if len(sys.argv) > 1 else 'images/x86_64-qemu.ifs'
TESTS = ['test_signal_parse', 'test_framing', 'test_can_map',
         'test_someip_map', 'test_projection_registry', 'test_random_salt',
         'test_verdict_log', 'test_signal_registry', 'test_surface',
         'test_bounded_json', 'test_serve_guards', 'test_action_overlay',
         'test_rule_examples /proc/boot/can-example.json'
         ' /proc/boot/someip-example.json',
         'test_action_class', 'test_action_policy', 'test_component_type',
         'test_endpoint', 'test_handoff', 'test_message_processor',
         'test_pruner', 'test_restriction_policy', 'test_value_limits',
         'test_visible_tree',
         'test_conformance_vectors /proc/boot/conformance.json',
         'test_corpus_vectors /proc/boot/use-case-corpus.json']
try:
    os.unlink(SOCK)
except FileNotFoundError:
    pass
qemu = subprocess.Popen(
    ['qemu-system-x86_64', '-cpu', 'max', '-smp', '1', '-display', 'none',
     '-kernel', IFS, '-serial', f'unix:{SOCK},server,nowait'],
    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
c = None
try:
    deadline = time.time() + 30
    while not os.path.exists(SOCK) and time.time() < deadline:
        time.sleep(0.5)
    c = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    c.connect(SOCK)
    print('connected, waiting for boot...', flush=True)
    buf = b''
    c.settimeout(240)
    while b'verdict log recorded the run' not in buf:
        buf += c.recv(4096)
    time.sleep(5)  # let the shell settle; serial lags under TCG
    c.settimeout(2)
    try:
        while c.recv(4096):
            pass
    except socket.timeout:
        pass
    synced = False
    for _ in range(12):
        c.sendall(b'\n')
        c.settimeout(5)
        probe = b''
        end = time.time() + 10
        while time.time() < end:
            try:
                probe += c.recv(4096)
            except socket.timeout:
                continue
            if re.search(br'# $', probe):
                synced = True
                break
        if synced:
            break
    if not synced:
        print('SHELL SYNC TIMEOUT')
        sys.exit(2)
    print('shell synced', flush=True)
    results = {}
    for i, t in enumerate(TESTS):
        stag, etag = f'TAG{i}S'.encode(), f'TAG{i}E'.encode()
        c.sendall(f'echo {stag.decode()}; {t}; echo {etag.decode()}\n'.encode())
        buf = b''
        c.settimeout(5)
        end = time.time() + 60
        while time.time() < end and buf.count(etag) < 2:
            try:
                buf += c.recv(4096)
            except socket.timeout:
                continue
        text = buf.decode('utf-8', 'replace')
        start = text.rfind(stag.decode())
        stop = text.find(etag.decode(), start + 1) if start >= 0 else -1
        region = text[start:stop] if start >= 0 and stop > start else ''
        ok = '0 failures' in region and 'FAIL' not in region
        results[t] = 'PASS' if ok else 'FAIL'
        print(f'{t}: {results[t]}', flush=True)
    print('QNX-ITEST', 'PASS' if all(v == 'PASS' for v in results.values()) else 'FAIL')
    sys.exit(0 if all(v == 'PASS' for v in results.values()) else 1)
finally:
    try:
        c.close()
    except Exception:
        pass
    qemu.terminate()
