# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Interactive QNX test driver: boots the IFS on QEMU with a socket serial,
syncs with the guest shell, and runs selected staged unit suites.

Usage: python3 scripts/qnx-itest.py [path/to/x86_64-qemu.ifs] [--endpoint]

Covers pure core/ports suites. --endpoint also runs /proc/boot/test_endpoint. The
UDS loopback suites cross-compile but are not staged: AF_UNIX needs
io-sock + npm modules the minimal image omits (see docs/BENCH-RUNBOOK.md).

Protocol notes (learned the hard way): the shell mangles `$?` markers, so
each test runs bracketed between unique TAGnS/TAGnE lines and the region
between the last open tag and its close is scored; serial lags under TCG,
so every wait is generous and the shell is synced with bare newlines
before the first command.
"""
import argparse
import os
import re
import socket
import subprocess
import sys
import tempfile
import time

parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
parser.add_argument('ifs', nargs='?', default='images/x86_64-qemu.ifs')
parser.add_argument('--endpoint', action='store_true', help='also run test_endpoint')
args = parser.parse_args()
TESTS = ['test_signal_parse', 'test_framing', 'test_can_map',
         'test_someip_map', 'test_projection_registry', 'test_random_salt',
         'test_verdict_log', 'test_signal_registry', 'test_surface',
         'test_bounded_json', 'test_serve_guards', 'test_action_overlay',
         'test_rule_examples /proc/boot/can-example.json'
         ' /proc/boot/someip-example.json']
if args.endpoint:
    TESTS.append('/proc/boot/test_endpoint')


def recv_serial(conn):
    data = conn.recv(4096)
    if not data:
        raise ConnectionError('QEMU serial connection closed')
    return data


sock_dir = tempfile.TemporaryDirectory(prefix='qnx-itest-', dir='/tmp')
SOCK = os.path.join(sock_dir.name, 'serial.sock')
qemu = subprocess.Popen(
    ['qemu-system-x86_64', '-cpu', 'max', '-smp', '1', '-display', 'none',
     '-kernel', args.ifs, '-serial', f'unix:{SOCK},server,nowait'],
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
        buf += recv_serial(c)
    time.sleep(5)  # let the shell settle; serial lags under TCG
    c.settimeout(2)
    try:
        while True:
            recv_serial(c)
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
                probe += recv_serial(c)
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
                buf += recv_serial(c)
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
    if c is not None:
        c.close()
    qemu.terminate()
    qemu.wait()
    sock_dir.cleanup()
