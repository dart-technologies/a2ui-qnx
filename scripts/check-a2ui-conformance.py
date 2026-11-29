#!/usr/bin/env python3
# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Validates the vendored upstream vectors this repo's tests replay.

Port of aaos-car-libs/scripts/check-a2ui-conformance.py, pointed at
vectors/a2ui-automotive/: the conformance YAML must validate under both
pinned schemas, the v1 basic catalog against the catalog definition, and
the gateway schema must accept/reject the pinned envelope shapes.

Exit codes: 0 valid, 1 invalid, 2 could not be determined (deps missing
or files unreadable) — which is not a pass.
"""

import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
VECTORS = ROOT / "vectors" / "a2ui-automotive"
SUBJECT = VECTORS / "conformance" / "automotive.yaml"
SCHEMA_DIR = VECTORS / "upstream-schemas"
SCHEMAS = [
    ("legacy main 44a420b", SCHEMA_DIR / "conformance_schema-legacy-main-44a420b.json"),
    ("v1 HEAD    294dacce", SCHEMA_DIR / "conformance_schema-v1-294dacce.json"),
]
BASIC_CATALOG_V1 = SCHEMA_DIR / "basic-catalog-v1-294dacce.json"
CATALOG_DEFINITION_V1 = SCHEMA_DIR / "catalog-definition-v1-294dacce.json"
GATEWAY_SCHEMA = VECTORS / "agent-gateway-v1.schema.json"


def main() -> int:
    try:
        import yaml
        import jsonschema
    except ImportError as e:
        print(f"INDETERMINATE: {e.name} is not installed, so conformance was NOT checked. "
              "Install the pinned set from scripts/requirements-conformance-py312-linux.txt",
              file=sys.stderr)
        return 2

    if not SUBJECT.is_file():
        print(f"INDETERMINATE: {SUBJECT.relative_to(ROOT)} is missing", file=sys.stderr)
        return 2
    try:
        data = yaml.safe_load(SUBJECT.read_text())
    except yaml.YAMLError as e:
        print(f"FAIL: {SUBJECT.name} is not valid YAML: {e}", file=sys.stderr)
        return 1
    if not isinstance(data, list) or not data:
        print(f"INDETERMINATE: {SUBJECT.name} parsed to {type(data).__name__}, expected a "
              "non-empty list of test cases — nothing was checked", file=sys.stderr)
        return 2

    failed = False
    for label, path in SCHEMAS:
        if not path.is_file():
            print(f"INDETERMINATE: vendored schema missing: {path.name}", file=sys.stderr)
            return 2
        schema = json.loads(path.read_text())
        try:
            jsonschema.validate(instance=data, schema=schema)
            print(f"  OK   {label}: {len(data)} case(s) validate")
        except jsonschema.ValidationError as e:
            failed = True
            where = "/".join(str(p) for p in e.absolute_path) or "<root>"
            print(f"  FAIL {label}: {e.message}", file=sys.stderr)
            print(f"       at: {where}", file=sys.stderr)

    for path in (BASIC_CATALOG_V1, CATALOG_DEFINITION_V1):
        if not path.is_file():
            print(f"INDETERMINATE: vendored v1 catalog file missing: {path.name}",
                  file=sys.stderr)
            return 2
    try:
        catalog = json.loads(BASIC_CATALOG_V1.read_text())
        catalog_definition = json.loads(CATALOG_DEFINITION_V1.read_text())
        jsonschema.validate(instance=catalog, schema=catalog_definition)
        components = sorted(catalog.get("components", {}))
        print(f"  OK   v1 basic catalog: {len(components)} components validate "
              f"({', '.join(components)})")
    except json.JSONDecodeError as e:
        print(f"INDETERMINATE: vendored v1 catalog file is not valid JSON: {e}",
              file=sys.stderr)
        return 2
    except jsonschema.ValidationError as e:
        failed = True
        print(f"  FAIL v1 basic catalog: {e.message}", file=sys.stderr)

    if not GATEWAY_SCHEMA.is_file():
        print(f"INDETERMINATE: gateway schema missing: {GATEWAY_SCHEMA.name}", file=sys.stderr)
        return 2
    try:
        gateway_schema = json.loads(GATEWAY_SCHEMA.read_text())
        jsonschema.Draft202012Validator.check_schema(gateway_schema)
    except (json.JSONDecodeError, jsonschema.SchemaError) as e:
        print(f"FAIL: {GATEWAY_SCHEMA.name} is not a valid Draft 2020-12 schema: {e}",
              file=sys.stderr)
        return 1

    gateway_samples = [
        {
            "schema": "a2ui.gateway.v1", "type": "turn", "provider": "claude",
            "executionProfile": "quality_cached",
            "sessionId": "session", "turnId": "turn", "inputText": "Show albums",
            "capabilities": {"versions": ["1.0"], "catalogs": ["automotive"]},
            "display": {"id": 0, "activeRestrictions": 0, "trustworthy": True},
        },
        {
            "schema": "a2ui.gateway.v1", "type": "actionResult", "provider": "chatgpt",
            "sessionId": "session", "turnId": "turn", "surfaceId": "surface",
            "componentId": "button", "actionId": "media.play", "outcome": "ALLOWED",
        },
        {
            "schema": "a2ui.gateway.v1", "provider": "muse", "turnId": "turn",
            "error": {"code": "invalid_output", "detail": "generation_schema"},
        },
    ]
    gateway_rejects = [
        dict(gateway_samples[0], provider="llama"),
        dict(gateway_samples[2], error={"code": "upstream", "detail": "vendor said: hello"}),
    ]
    for sample in gateway_samples:
        try:
            jsonschema.validate(instance=sample, schema=gateway_schema)
        except jsonschema.ValidationError as e:
            failed = True
            print(f"  FAIL gateway {sample.get('type', sample.get('ack', 'response'))}: "
                  f"{e.message}", file=sys.stderr)
    for sample in gateway_rejects:
        if jsonschema.Draft202012Validator(gateway_schema).is_valid(sample):
            failed = True
            print(f"  FAIL gateway accepted an invalid envelope: {sorted(sample)}",
                  file=sys.stderr)
    if not failed:
        print(f"  OK   gateway v1: {len(gateway_samples)} envelope shape(s) validate, "
              f"{len(gateway_rejects)} invalid one(s) rejected")

    # The demo corpus the corpus-vector suite replays must at least parse.
    corpus = VECTORS / "demo" / "use-case-corpus.json"
    scenarios = VECTORS / "demo" / "nyc-scenarios-v1.json"
    for path in (corpus, scenarios):
        try:
            json.loads(path.read_text())
            print(f"  OK   {path.name} parses")
        except (OSError, json.JSONDecodeError) as e:
            failed = True
            print(f"  FAIL {path.name}: {e}", file=sys.stderr)

    if failed:
        print("\nVectors are vendored and pinned; refresh with "
              "scripts/revendor-upstream.py at a newer SHA — do not edit by hand.",
              file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
