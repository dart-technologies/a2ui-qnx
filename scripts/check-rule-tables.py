#!/usr/bin/env python3
# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Validate adapter rule tables against schemas/ (CI gate + program tooling).

Usage:
  python3 scripts/check-rule-tables.py --can can.json [--can ...]
      --someip someip.json [--someip ...]

Rule files carry bare {"rules": []} (what the C++ parsers take), so the
caller names the schema explicitly. Shipped examples live in
ports/adapters/examples/. Exit 0 when every file validates.
"""
import argparse
import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
SCHEMAS = HERE.parent / "schemas"

try:
    import jsonschema
except ImportError:
    print("check-rule-tables: jsonschema missing (pip install jsonschema)")
    sys.exit(2)


def check_one(path, schema):
    try:
        data = json.loads(Path(path).read_text())
    except (OSError, json.JSONDecodeError) as error:
        print(f"FAIL {path}: {error}")
        return False
    validator = jsonschema.Draft202012Validator(schema)
    errors = sorted(validator.iter_errors(data), key=lambda e: list(e.path))
    if errors:
        for error in errors:
            where = ".".join(str(p) for p in error.absolute_path) or "<root>"
            print(f"FAIL {path} [{where}]: {error.message}")
        return False
    print(f"OK   {path}")
    return True


def main(argv):
    parser = argparse.ArgumentParser()
    parser.add_argument("--can", action="append", default=[])
    parser.add_argument("--someip", action="append", default=[])
    args = parser.parse_args(argv)
    if not args.can and not args.someip:
        parser.print_usage(sys.stderr)
        return 2
    can_schema = json.loads((SCHEMAS / "can-rules-v1.json").read_text())
    someip_schema = json.loads((SCHEMAS / "someip-rules-v1.json").read_text())
    ok = True
    for path in args.can:
        ok = check_one(path, can_schema) and ok
    for path in args.someip:
        ok = check_one(path, someip_schema) and ok
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
