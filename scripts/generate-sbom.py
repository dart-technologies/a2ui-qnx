#!/usr/bin/env python3
# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Generate a CycloneDX 1.5 inventory and verify its built artifact hashes."""

import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
JSON_HEADER = "third-party/nlohmann/json.hpp"
ARTIFACT_PATH = "a2ui-qnx:artifact:path"
ARTIFACT_SIZE = "a2ui-qnx:artifact:size-bytes"


def run(*command):
    return subprocess.run(command, cwd=ROOT, check=True, capture_output=True, text=True).stdout.strip()


def component(kind, name, version, license_id, bom_ref):
    entry = {
        "type": kind,
        "name": name,
        "version": version,
        "bom-ref": bom_ref,
    }
    if license_id is not None:
        entry["licenses"] = [{"license": {"id": license_id}}]
    return entry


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

    monocypher_pin = re.search(
        r"^\| `third-party/monocypher/` \| \[Monocypher\]\(([^)]+)\) "
        r"\| (CC0-1\.0 OR BSD-2-Clause) \(`LICENCE\.md` intact\) "
        r"\| (\S+) \(tarball `[0-9a-f]{64}`; `monocypher\.c` `([0-9a-f]{64})`; "
        r"`monocypher\.h` `([0-9a-f]{64})`\) \|$",
        notices,
        re.MULTILINE,
    )
    if not monocypher_pin:
        raise ValueError("missing third-party/monocypher pin in THIRD-PARTY.md")
    mc_url, mc_license, mc_version, mc_c_sha, mc_h_sha = monocypher_pin.groups()
    for relative, expected in (("third-party/monocypher/monocypher.c", mc_c_sha),
                               ("third-party/monocypher/monocypher.h", mc_h_sha)):
        if hashlib.sha256((ROOT / relative).read_bytes()).hexdigest() != expected:
            raise ValueError(f"{relative} does not match its SHA-256 pin")
    monocypher = component("library", "monocypher", mc_version, None, "monocypher")
    monocypher["licenses"] = [{"expression": mc_license}]
    monocypher.update({
        "description": "BLAKE2b-256 keyed admission MAC (hash-pinned per THIRD-PARTY.md)",
        "hashes": [{"alg": "SHA-256", "content": mc_c_sha}],
        "externalReferences": [{"type": "vcs", "url": mc_url}],
    })

    upstream = (ROOT / "UPSTREAM.md").read_text(encoding="utf-8")
    source = re.search(r"^- Upstream: (https://\S+)", upstream, re.MULTILINE)
    commit = re.search(r"^- Pinned commit: `([0-9a-f]{40})`", upstream, re.MULTILINE)
    if not source or not commit:
        raise ValueError("missing vendored vector pin in UPSTREAM.md")
    vectors = component("data", "aaos-car-libs vectors", commit[1], "Apache-2.0", "vendored-vectors")
    vectors["externalReferences"] = [{"type": "vcs", "url": f"{source[1]}/tree/{commit[1]}"}]
    return [library, monocypher, vectors]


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


def artifact_digest(path):
    with path.open("rb") as artifact:
        digest = hashlib.file_digest(artifact, "sha256").hexdigest()
        return digest, os.fstat(artifact.fileno()).st_size


def artifact_components(paths, output):
    seen = set()
    for path in paths:
        if path.resolve() == output.resolve():
            raise ValueError(f"{path}: an artifact cannot be the SBOM output")
        relative = os.path.relpath(path.absolute(), output.parent.absolute())
        if relative in seen:
            raise ValueError(f"{path}: duplicate artifact")
        seen.add(relative)
        digest, size = artifact_digest(path)
        yield {
            "type": "file",
            "name": path.name,
            "bom-ref": f"artifact:{relative}",
            "hashes": [{"alg": "SHA-256", "content": digest}],
            "properties": [
                {"name": ARTIFACT_PATH, "value": relative},
                {"name": ARTIFACT_SIZE, "value": str(size)},
            ],
        }


def verify(sbom, required_artifacts):
    bom = json.loads(sbom.read_text(encoding="utf-8"))
    if not isinstance(bom, dict) or bom.get("bomFormat") != "CycloneDX" or bom.get("specVersion") != "1.5":
        raise ValueError("expected a CycloneDX 1.5 SBOM")
    components = bom.get("components")
    if not isinstance(components, list) or not all(isinstance(item, dict) for item in components):
        raise ValueError("invalid SBOM components")
    verified = set()
    for item in components:
        if item.get("type") != "file":
            continue
        try:
            props = {entry["name"]: entry["value"] for entry in item["properties"]}
            relative = Path(props[ARTIFACT_PATH])
            size = int(props[ARTIFACT_SIZE])
            hashes = [entry["content"] for entry in item["hashes"] if entry["alg"] == "SHA-256"]
        except (KeyError, TypeError, ValueError) as error:
            raise ValueError(f"invalid artifact record: {item.get('name')}") from error
        if (relative.is_absolute() or relative.name != item.get("name") or size < 0
                or len(hashes) != 1 or not isinstance(hashes[0], str)
                or not re.fullmatch(r"[0-9a-f]{64}", hashes[0])):
            raise ValueError(f"invalid artifact record: {item.get('name')}")
        path = sbom.parent / relative
        if relative in verified:
            raise ValueError(f"{path}: duplicate artifact")
        actual_hash, actual_size = artifact_digest(path)
        if actual_hash != hashes[0] or actual_size != size:
            raise ValueError(f"{path}: SHA-256 or size mismatch")
        verified.add(relative)
    if not verified:
        raise ValueError("SBOM contains no built artifacts")
    required = {Path(os.path.relpath(path, sbom.parent)) for path in required_artifacts}
    if missing := required - verified:
        raise ValueError(f"missing required artifact(s) from SBOM: {', '.join(map(str, sorted(missing)))}")
    print(f"Verified SHA-256 and size for {len(verified)} artifact(s)")


def generate(build_dir, artifacts, output):
    app = component("application", "a2ui-qnx", run("git", "rev-parse", "HEAD"), "Apache-2.0", "a2ui-qnx")
    components = vendored_components()
    return {
        "$schema": "http://cyclonedx.org/schema/bom-1.5.schema.json",
        "bomFormat": "CycloneDX",
        "specVersion": "1.5",
        "version": 1,
        "metadata": {"component": app, "properties": toolchain_properties(build_dir)},
        "components": [*components, *artifact_components(artifacts, output)],
        "dependencies": [
            {"ref": app["bom-ref"], "dependsOn": [item["bom-ref"] for item in components]},
            *({"ref": item["bom-ref"], "dependsOn": []} for item in components),
        ],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build", help="configured CMake build directory")
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--output", type=Path, help="output CycloneDX JSON file")
    mode.add_argument("--verify", type=Path, metavar="SBOM", help="verify artifacts relative to an existing SBOM")
    parser.add_argument("--artifact", type=Path, action="append", default=[], metavar="PATH",
                        help="record a built binary with --output or require its recorded path with --verify")
    args = parser.parse_args()
    try:
        if args.verify:
            verify(args.verify, args.artifact)
        else:
            bom = generate(args.build_dir, args.artifact, args.output)
            args.output.write_text(json.dumps(bom, indent=2) + "\n", encoding="utf-8")
    except subprocess.CalledProcessError as error:
        print(f"generate-sbom: {error}: {error.stderr.strip()}", file=sys.stderr)
        return 1
    except (OSError, ValueError) as error:
        print(f"generate-sbom: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
