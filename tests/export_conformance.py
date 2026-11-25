#!/usr/bin/env python3
# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Converts the automotive conformance YAML to the JSON the C++ vector test reads.

Build-time only (core/ stays JSON-only so the QNX target needs no YAML
parser). Also enforces the fixture contract Java pins in
A2uiCatalogContractTest#eachFixturesExpectedCatalogMatchesItsAllowedInput:
every case's expected schema must list exactly its allowed components.

Usage: export_conformance.py automotive.yaml conformance.json
"""
import json
import sys

import yaml


def main() -> None:
    with open(sys.argv[1], encoding="utf-8") as handle:
        suite = yaml.safe_load(handle)
    out_cases = []
    for case in suite:
        name = case["name"]
        allowed = list(case["args"]["allowed_components"])
        catalog = list(case["catalog"]["catalogSchema"]["components"].keys())
        expected = list(case["expect"]["catalogSchema"]["components"].keys())
        if set(allowed) != set(expected):
            raise SystemExit(f"{name}: expected schema != allowed_components")
        if len(catalog) != 18:
            raise SystemExit(f"{name}: catalog has {len(catalog)} entries, want 18")
        out_cases.append({"name": name, "allowed": allowed, "catalog": catalog})
    with open(sys.argv[2], "w", encoding="utf-8") as handle:
        json.dump({"cases": out_cases}, handle, indent=1)
        handle.write("\n")
    print(f"exported {len(out_cases)} cases")


if __name__ == "__main__":
    main()
