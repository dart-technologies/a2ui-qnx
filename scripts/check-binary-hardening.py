#!/usr/bin/env python3
# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Inspect linked ELF executables with GNU readelf."""

import argparse
import json
import os
import re
import subprocess
import sys
from pathlib import Path

CHECKS = {
    "pie": "PIE",
    "relro": "GNU_RELRO",
    "bind_now": "BIND_NOW",
    "nx": "NX stack",
    "stack_canary": "Stack canary",
    "fortify": "Fortify symbols",
}
REQUIRED = tuple(key for key in CHECKS if key != "fortify")


def inspect_binary(path):
    output = subprocess.run(
        ["readelf", "-W", "-h", "-l", "-d", "-s", "--", str(path)],
        check=True,
        capture_output=True,
        text=True,
        env={**os.environ, "LC_ALL": "C"},
    ).stdout
    flags = re.findall(r"^\s*0x[0-9a-f]+\s+\(FLAGS(?:_1)?\)\s+(.*)$", output, re.MULTILINE)
    flags = set(" ".join(flags).split())
    segments = {
        fields[0]: fields
        for line in output.splitlines()
        if (fields := line.split()) and fields[0] in {"GNU_RELRO", "GNU_STACK", "INTERP"}
    }
    stack_flags = "".join(segments.get("GNU_STACK", [])[6:-1])
    symbols = {
        name.split("@", 1)[0]
        for name in re.findall(r"^\s*\d+:\s+(?:\S+[^\S\n]+){6}([^\s]+)", output, re.MULTILINE)
    }
    return {
        "binary": str(path),
        "pie": bool(re.search(r"^\s*Type:\s+DYN\b", output, re.MULTILINE))
        and ("PIE" in flags or "INTERP" in segments),
        "relro": "GNU_RELRO" in segments,
        "bind_now": bool(re.search(r"^\s*0x[0-9a-f]+\s+\(BIND_NOW\)", output, re.MULTILINE))
        or bool({"BIND_NOW", "NOW"} & flags),
        "nx": "R" in stack_flags and "W" in stack_flags and "E" not in stack_flags,
        "stack_canary": bool({"__stack_chk_fail", "__stack_chk_fail_local"} & symbols),
        "fortify": sorted(name for name in symbols if name.endswith("_chk")),
    }


def markdown(results):
    print("| Binary | " + " | ".join(CHECKS.values()) + " |")
    print("|" + " --- |" * (len(CHECKS) + 1))
    for result in results:
        binary = result["binary"].replace("|", r"\|")
        checks = ["yes" if result[key] else "no" for key in REQUIRED]
        fortify = ", ".join(f"`{name}`" for name in result["fortify"]) or "none"
        if reason := result.get("fortify_exception"):
            fortify += " (exception: " + reason.replace("|", r"\|") + ")"
        print("| " + " | ".join([f"`{binary}`", *checks, fortify]) + " |")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--format", choices=("markdown", "json"), default="markdown")
    parser.add_argument("--strict", action="store_true", help="fail on any missing required protection")
    parser.add_argument("--require-fortify", action="append", default=[], metavar="NAME",
                        help="require fortify symbols in this binary basename in strict mode")
    parser.add_argument("--fortify-exception", action="append", default=[], metavar="NAME:REASON",
                        help="record a reviewed exception to a fortify requirement")
    parser.add_argument("binaries", nargs="+", type=Path)
    args = parser.parse_args()
    required_fortify = set(args.require_fortify)
    if unmatched := required_fortify - {path.name for path in args.binaries}:
        parser.error(f"no input binary matches --require-fortify: {', '.join(sorted(unmatched))}")
    exceptions = {}
    for item in args.fortify_exception:
        name, _, reason = item.partition(":")
        if name not in required_fortify or not reason.strip() or len(reason.splitlines()) != 1:
            parser.error("--fortify-exception requires a matching --require-fortify NAME and a one-line reason")
        if name in exceptions:
            parser.error(f"duplicate fortify exception for {name}")
        exceptions[name] = reason.strip()

    try:
        results = [inspect_binary(path) for path in args.binaries]
    except subprocess.CalledProcessError as error:
        print(f"{error.cmd[-1]}: {error.stderr.strip()}", file=sys.stderr)
        return 2
    except OSError as error:
        print(f"readelf: {error}", file=sys.stderr)
        return 2

    for path, result in zip(args.binaries, results):
        if path.name in exceptions:
            result["fortify_exception"] = exceptions[path.name]

    if args.format == "json":
        print(json.dumps(results, indent=2))
    else:
        markdown(results)

    failed = False
    if args.strict:
        for path, result in zip(args.binaries, results):
            missing = [CHECKS[key] for key in REQUIRED if not result[key]]
            if path.name in required_fortify and path.name not in exceptions and not result["fortify"]:
                missing.append(CHECKS["fortify"])
            if missing:
                print(f"{result['binary']}: missing {', '.join(missing)}", file=sys.stderr)
                failed = True
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
