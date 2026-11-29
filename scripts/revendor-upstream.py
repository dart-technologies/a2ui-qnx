#!/usr/bin/env python3
# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Vendor pinned upstream files byte-for-byte, or verify the vendored copies.

Replaces the UPSTREAM.md shell/sed one-liner (BSD sed cannot split `s///`
commands with `;`, so the old snippet silently misbehaved on macOS).

  scripts/revendor-upstream.py check
      Verify every vectors/ file matches the sha256 in UPSTREAM.md.
  scripts/revendor-upstream.py sync --aaos /path/to/aaos-car-libs --pin <sha>
      Copy the tabled paths from an aaos-car-libs checkout at <sha>,
      then rewrite the pin line and hash table in UPSTREAM.md.
"""
import argparse
import hashlib
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
UPSTREAM = ROOT / "UPSTREAM.md"
PIN_RE = re.compile(r"^- Pinned commit: `([0-9a-f]+)`", re.M)
ROW_RE = re.compile(r"^\| (a2ui-[^ |]+) \| ([0-9a-f]{64}) \|$", re.M)


def table() -> list[tuple[str, str]]:
    return ROW_RE.findall(UPSTREAM.read_text(encoding="utf-8"))


def check() -> int:
    failures = 0
    for path, want in table():
        target = ROOT / "vectors" / path
        if not target.is_file():
            print(f"FAIL: missing {target.relative_to(ROOT)}")
            failures += 1
            continue
        got = hashlib.sha256(target.read_bytes()).hexdigest()
        if got != want:
            print(f"FAIL: {path} hash drift\n  want {want}\n  got  {got}")
            failures += 1
    if not failures:
        print(f"OK: {len(table())} vendored files match UPSTREAM.md")
    return 1 if failures else 0


def sync(aaos: pathlib.Path, pin: str) -> int:
    head = subprocess.run(["git", "-C", str(aaos), "rev-parse", "HEAD"],
                          capture_output=True, text=True, check=True).stdout.strip()
    if not head.startswith(pin) and not pin.startswith(head):
        print(f"FAIL: aaos checkout is at {head[:9]}, not {pin}")
        return 1
    rows = []
    for path, _ in table():
        data = subprocess.run(["git", "-C", str(aaos), "show", f"{pin}:{path}"],
                              capture_output=True, check=True).stdout
        target = ROOT / "vectors" / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
        rows.append((path, hashlib.sha256(data).hexdigest()))
    text = UPSTREAM.read_text(encoding="utf-8")
    text, count = PIN_RE.subn(f"- Pinned commit: `{pin}`", text, count=1)
    assert count == 1
    for (path, _), (_, digest) in zip(table(), rows):
        text = ROW_RE.sub(lambda m: m.group(0) if m.group(1) != path
                          else f"| {path} | {digest} |", text)
    UPSTREAM.write_text(text)
    print(f"OK: vendored {len(rows)} files at {pin}")
    return check()


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    sub.add_parser("check")
    sync_parser = sub.add_parser("sync")
    sync_parser.add_argument("--aaos", type=pathlib.Path, required=True)
    sync_parser.add_argument("--pin", required=True)
    args = parser.parse_args(argv)
    if args.command == "check":
        return check()
    return sync(args.aaos, args.pin)


if __name__ == "__main__":
    sys.exit(main())
