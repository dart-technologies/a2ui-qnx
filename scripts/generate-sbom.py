#!/usr/bin/env python3
# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Generate a CycloneDX 1.5 inventory of a2ui-qnx's vendored inputs."""

import argparse
import hashlib
import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
JSON_HEADER = "third-party/nlohmann/json.hpp"


def run(*command):
    return subprocess.run(command, cwd=ROOT, check=True, capture_output=True, text=True).stdout.strip()


def component(kind, name, version, license_id, bom_ref):
    return {
        "type": kind,
        "name": name,
        "version": version,
        "bom-ref": bom_ref,
        "licenses": [{"license": {"id": license_id}}],
    }


def vendored_components():
    notices = (ROOT / "THIRD-PARTY.md").read_text(encoding="utf-8")
    pin = re.search(
        r"^\| `third-party/nlohmann/json\.hpp` \| \[nlohmann/json\]\(([^)]+)\) "
        r"\| (MIT) \(header intact\) \| (\S+) \(`([0-9a-f]{64})`, single-include\) \|$",
        notices,
        re.MULTILINE,
    )
    if not pin:
        raise ValueError(f"missing {JSON_HEADER} pin in THIRD-PARTY.md")
    url, license_id, version, sha256 = pin.groups()
    if hashlib.sha256((ROOT / JSON_HEADER).read_bytes()).hexdigest() != sha256:
        raise ValueError(f"{JSON_HEADER} does not match its SHA-256 pin")
    library = component("library", "json", version, license_id, "nlohmann/json")
    library.update({
        "group": "nlohmann",
        "hashes": [{"alg": "SHA-256", "content": sha256}],
        "externalReferences": [{"type": "vcs", "url": url}],
    })

    upstream = (ROOT / "UPSTREAM.md").read_text(encoding="utf-8")
    source = re.search(r"^- Upstream: (https://\S+)", upstream, re.MULTILINE)
    commit = re.search(r"^- Pinned commit: `([0-9a-f]{40})`", upstream, re.MULTILINE)
    if not source or not commit:
        raise ValueError("missing vendored vector pin in UPSTREAM.md")
    vectors = component("data", "aaos-car-libs vectors", commit[1], "Apache-2.0", "vendored-vectors")
    vectors["externalReferences"] = [{"type": "vcs", "url": f"{source[1]}/tree/{commit[1]}"}]
    return [library, vectors]


def toolchain_properties(build_dir):
    cache = build_dir / "CMakeCache.txt"
    settings = {}
    for line in cache.read_text(encoding="utf-8").splitlines():
        key, _, value = line.partition("=")
        settings[key.partition(":")[0]] = value
    properties = []
    for name, key in (("cxx-compiler", "CMAKE_CXX_COMPILER"), ("cmake", "CMAKE_COMMAND")):
        if not settings.get(key):
            raise ValueError(f"{key} not found in {cache}")
        versions = run(settings[key], "--version").splitlines()
        if not versions:
            raise ValueError(f"{settings[key]} --version returned no output")
        properties.append({"name": f"a2ui-qnx:build:{name}", "value": versions[0]})
    return properties


def generate(build_dir):
    app = component("application", "a2ui-qnx", run("git", "rev-parse", "HEAD"), "Apache-2.0", "a2ui-qnx")
    components = vendored_components()
    return {
        "$schema": "http://cyclonedx.org/schema/bom-1.5.schema.json",
        "bomFormat": "CycloneDX",
        "specVersion": "1.5",
        "version": 1,
        "metadata": {"component": app, "properties": toolchain_properties(build_dir)},
        "components": components,
        "dependencies": [
            {"ref": app["bom-ref"], "dependsOn": [item["bom-ref"] for item in components]},
            *({"ref": item["bom-ref"], "dependsOn": []} for item in components),
        ],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build", help="configured CMake build directory")
    parser.add_argument("--output", type=Path, required=True, help="output CycloneDX JSON file")
    args = parser.parse_args()
    try:
        args.output.write_text(json.dumps(generate(args.build_dir), indent=2) + "\n", encoding="utf-8")
    except subprocess.CalledProcessError as error:
        print(f"generate-sbom: {error}: {error.stderr.strip()}", file=sys.stderr)
        return 1
    except (OSError, ValueError) as error:
        print(f"generate-sbom: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
