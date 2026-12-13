#!/bin/bash
set -ex
hostname
git rev-parse HEAD
sbom=build/a2ui-qnx-sbom.cdx.json
omitted=build/a2ui-qnx-omitted.cdx.json
first=build/ports/a2uid-linux
second=build/ports/can_bridge
artifacts=(--artifact "$first" --artifact "$second")
script=scripts/generate-sbom.py
python3 "$script" --build-dir build --output "$sbom" "${artifacts[@]}"
python3 "$script" --verify "$sbom" "${artifacts[@]}"
sha256sum "$first" "$second" "$sbom"

python3 "$script" --build-dir build --output "$omitted" --artifact "$first"
rc=0
output=$(python3 "$script" --verify "$omitted" "${artifacts[@]}" 2>&1) || rc=$?
printf '%s\nomitted_artifact_exit=%s\n' "$output" "$rc"
test "$rc" -eq 1
test "$output" = 'generate-sbom: missing required artifact(s) from SBOM: ports/can_bridge'

mv "$second" "$second.hv-hidden"
trap 'mv "$second.hv-hidden" "$second"' EXIT
rc=0
output=$(python3 "$script" --verify "$sbom" "${artifacts[@]}" 2>&1) || rc=$?
printf '%s\nmissing_file_exit=%s\n' "$output" "$rc"
test "$rc" -eq 1
test "$output" = "generate-sbom: [Errno 2] No such file or directory: '$second'"
