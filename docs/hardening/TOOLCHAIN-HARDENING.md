# W7 Phase 1: toolchain hardening and dependency inventory

## Linux ELF evidence (R-13)

Measured on x86-64 Ubuntu 22.04 with GCC
`11.4.0 (Ubuntu 11.4.0-1ubuntu1~22.04.4)`, CMake 4.5.1 and GNU readelf
2.38. The Release and default (no build type) builds each passed all 32
CTest tests. The source was HEAD `cd204b95bdd7c447336952ffd8e59fda893db6bf`
plus the W7 Phase 1 changes in the working tree. CI regenerates the evidence
for its checked-out commit.

```bash
c++ --version
cmake --version
readelf --version
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8
ctest --test-dir build --output-on-failure
mapfile -d '' binaries < <(find build/ports build/tests -type f -executable -print0 | sort -z)
python3 scripts/check-binary-hardening.py --strict \
  --require-fortify a2uid-linux --require-fortify can_bridge "${binaries[@]}"
cmake -S . -B build-default
cmake --build build-default -j8
ctest --test-dir build-default --output-on-failure
```

`A2UI_HARDENING` defaults to ON for Linux/GCC or Clang, independent of
distribution defaults. `_FORTIFY_SOURCE=2` is applied only when the effective
configuration flags enable optimization, and omitted for address/thread
sanitizer and fuzz builds. Strict checks require PIE, both RELRO and BIND_NOW,
a non-executable read/write stack and a stack-check failure symbol. The last
check is binary-level evidence, not a guarantee that every function gets a
canary. Strict Release CI additionally passes `--require-fortify NAME` for
the deployment binaries: `a2uid-linux`, `can_bridge`, and `someip_bridge` if
built. Each named binary must be present and have a fortify `*_chk` symbol.
Fortify remains informational for tests and the SOME/IP stub: eligible libc
calls vary and may be optimized away. If a deployment binary needs an
exception, document a reviewed reason with
`--fortify-exception NAME:REASON`; it is shown in the report and does not waive
other checks. CI uses no exceptions. For machine-readable output use
`--format json`.

`python3 scripts/test_hardening_gates.py` runs in CI. It compiles the same
optimized fixture twice and checks that the strict deployment gate rejects
the build without fortify while accepting the fortified build. It also checks
that SBOM verification rejects missing or tampered artifacts.

The Linux build produces no `a2ui-drive-linux` target; the Linux/guest tests
exercise `a2uid-linux`, and `a2ui-drive` is a separate QNX target.
`vsomeip3` was absent, so its optional bridge and stub were not built.
Qt 6.2.4 was present.

| Binary | PIE | GNU_RELRO | BIND_NOW | NX stack | Stack canary | Fortify symbols |
| --- | --- | --- | --- | --- | --- | --- |
| `build/ports/a2uid-linux` | yes | yes | yes | yes | yes | `__fprintf_chk`, `__memcpy_chk`, `__printf_chk`, `__snprintf_chk` |
| `build/ports/can_bridge` | yes | yes | yes | yes | yes | `__fprintf_chk`, `__memcpy_chk`, `__printf_chk`, `__snprintf_chk` |
| `build/ports/guest/qt/test_qt_interop` | yes | yes | yes | yes | yes | none |
| `build/tests/test_action_class` | yes | yes | yes | yes | yes | none |
| `build/tests/test_action_overlay` | yes | yes | yes | yes | yes | `__snprintf_chk` |
| `build/tests/test_action_policy` | yes | yes | yes | yes | yes | none |
| `build/tests/test_bounded_json` | yes | yes | yes | yes | yes | `__snprintf_chk` |
| `build/tests/test_can_map` | yes | yes | yes | yes | yes | `__snprintf_chk` |
| `build/tests/test_component_type` | yes | yes | yes | yes | yes | none |
| `build/tests/test_conformance_vectors` | yes | yes | yes | yes | yes | `__snprintf_chk` |
| `build/tests/test_corpus_vectors` | yes | yes | yes | yes | yes | `__snprintf_chk` |
| `build/tests/test_endpoint` | yes | yes | yes | yes | yes | `__snprintf_chk` |
| `build/tests/test_framing` | yes | yes | yes | yes | yes | none |
| `build/tests/test_handoff` | yes | yes | yes | yes | yes | none |
| `build/tests/test_message_processor` | yes | yes | yes | yes | yes | `__snprintf_chk` |
| `build/tests/test_projection_registry` | yes | yes | yes | yes | yes | none |
| `build/tests/test_pruner` | yes | yes | yes | yes | yes | none |
| `build/tests/test_random_salt` | yes | yes | yes | yes | yes | none |
| `build/tests/test_restriction_policy` | yes | yes | yes | yes | yes | none |
| `build/tests/test_rule_examples` | yes | yes | yes | yes | yes | `__snprintf_chk` |
| `build/tests/test_serve_guards` | yes | yes | yes | yes | yes | `__memcpy_chk`, `__snprintf_chk` |
| `build/tests/test_signal_intake` | yes | yes | yes | yes | yes | `__fprintf_chk`, `__memcpy_chk`, `__printf_chk`, `__snprintf_chk` |
| `build/tests/test_signal_parse` | yes | yes | yes | yes | yes | `__snprintf_chk` |
| `build/tests/test_signal_registry` | yes | yes | yes | yes | yes | none |
| `build/tests/test_someip_map` | yes | yes | yes | yes | yes | `__snprintf_chk` |
| `build/tests/test_surface` | yes | yes | yes | yes | yes | `__snprintf_chk` |
| `build/tests/test_uds_drive` | yes | yes | yes | yes | yes | `__fprintf_chk`, `__memcpy_chk`, `__printf_chk`, `__snprintf_chk` |
| `build/tests/test_value_limits` | yes | yes | yes | yes | yes | none |
| `build/tests/test_verdict_log` | yes | yes | yes | yes | yes | `__snprintf_chk` |
| `build/tests/test_visible_tree` | yes | yes | yes | yes | yes | none |

## QNX SDP 8.0 (qcc 12.2.0): not verified

This Linux VM has no SDP. A Make dry run on the combined #31/#32 source
verified flag placement for legacy and hardened recipes, not qcc support or
emitted mitigations. Native QNX SDP 8.0 inspection is being produced on
`dart-qnx-linode`. Run this from the root of the combined **hardening**
candidate, not a frozen checkout. The `image-botopia` recipe on `hardening`
uses the hardening checkout's artifacts and is **not** a substitute for the
frozen `botopia` build:

```bash
set -eo pipefail
source ~/qnx800/qnxsdp-env.sh
git rev-parse HEAD
command -v qcc
qcc -Vgcc_ntox86_64 --version
readelf --version
make -C qnx -f Makefile.qnx clean
make -C qnx -f Makefile.qnx -j8 all tests secpol_probe 2>&1 | tee qnx-build-hardening.log
mapfile -d '' binaries < <(find qnx -maxdepth 1 -type f -executable \
  \( -name a2uid -o -name a2uid-hardened -o -name a2ui-drive -o -name secpol_probe \
     -o -name jitter_probe -o -name fault_probe -o -name 'test_*' \) -print0 | sort -z)
sha256sum -- "${binaries[@]}" > qnx-SHA256SUMS
python3 scripts/check-binary-hardening.py --strict --require-fortify a2uid-hardened \
  "${binaries[@]}" | tee qnx-binary-hardening.md
```

Retain the commit and SDP/compiler versions with the build and ELF reports.
Do not treat accepted flags as evidence of QNX libc fortification, loader
behavior or stack policy; record missing flags/symbols rather than silently
relaxing the gate. QNX verification remains open.

## C++17 modernization audit

```bash
rg -n '\b(memcpy|memmove|memset|strcpy|sprintf|reinterpret_cast|const_cast)\b|\b(new|delete) ' \
  core/ ports/ -g '*.[ch]*'
rg -n '\b(try|catch|throw|dynamic_cast|typeid)\b' core/ ports/ -g '*.[ch]*'
cmake -S . -B build-conversion -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_FLAGS="-Wconversion -Wsign-conversion -Wno-error=conversion -Wno-error=sign-conversion"
cmake --build build-conversion -j4 --target a2uid-linux can_bridge test_qt_interop
cmake -S . -B build-no-rtti -DCMAKE_CXX_FLAGS=-fno-rtti
cmake --build build-no-rtti -j4 --target a2ui_core
cmake -S . -B build-no-exceptions -DCMAKE_CXX_FLAGS=-fno-exceptions
cmake --build build-no-exceptions -j4 --target a2ui_core
```

- **Memory operations.** No `strcpy`, `sprintf`, `memmove` or `const_cast`
  matches. Raw copies/zeroing are in the POSIX ports. Socket and interface-name
  copies check bounds before copying the NUL; the shutdown path clamps the
  length and terminates explicitly. Most casts adapt socket structs to the C
  API or access an object's bytes (`bootSalt`). Prioritize
  `ports/adapters/can_bridge.cc`: the received byte count is validated, but
  reading a byte array via `can_frame*`/`canfd_frame*` relies on alignment and
  object lifetime not established by the array declaration. A follow-up can
  copy the exact-size record into a corresponding typed local.
- **Conversions.** The probe built all three targets with three warnings:
  `core/bounded_json.cc:23` converts possibly signed `char` to an unsigned
  byte while sanitizing parser diagnostics (intentional byte semantics; an
  explicit cast would document it). `ports/guest/qt/qa2uiclient.cpp:123,127`
  narrow `QByteArray::indexOf`'s `qsizetype` result to `int`. Keep indexing
  in `qsizetype` in a follow-up. The probe did not cover optional vsomeip
  binaries or QNX.
- **RAII and ownership.** The portable core mostly uses value types, STL
  containers and smart pointers. The fallback reader's raw `new` is
  immediately wrapped in a `shared_ptr`; it can use `make_shared`. The Qt
  factories manually delete sockets on failure and transfer ownership via
  QObject parenting on success. The daemon owns its verdict log, and
  `serve_transaction.cc` guards the connection slot with a destructor.
  POSIX socket/file-descriptor paths still pair acquisition with explicit
  `close` calls; prefer scoped handles when these paths are next changed.
- **Error paths and exceptions.** The bounded parser throws on size, raw NUL
  and parser-budget failures; `driveTransaction` converts protocol, JSON
  parse and other standard exceptions to malformed/typed error replies.
  Do not replace these with process aborts. The `-fno-exceptions` core
  build failed at existing throws (`bounded_json.cc:173`,
  `display_binder.cc:18` and `endpoint.cc:110`). A standalone nlohmann/json
  probe with `-fno-exceptions` compiled; malformed input returned a discarded
  value with `allow_exceptions=false`, but the default throwing parse aborted
  (exit 134). The vendored header maps `JSON_THROW` to `std::abort()` in this
  configuration. Disabling exceptions requires redesigning error propagation
  and validating conformance rather than just setting a compiler flag.
- **RTTI.** No explicit `dynamic_cast` or `typeid` matches in the scan.
  GCC built `a2ui_core` with `-fno-rtti`; this checks compilation, not ABI
  compatibility with arbitrary clients or support on QNX. No default RTTI or
  exception setting was changed.

## Dependency inventory and SBOM (R-16)

| Input | Pin / provenance | License |
| --- | --- | --- |
| a2ui-qnx | Checked-out Git commit | Apache-2.0 |
| nlohmann/json single header | 3.12.0; SHA-256 `aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63` | MIT |
| aaos-car-libs fixture/schema data | `8c6b4c2336d2c7235ecec9d59706f8419c899b6b`; file hashes in [UPSTREAM.md](../../UPSTREAM.md) | Apache-2.0 |

```bash
python3 scripts/generate-sbom.py --build-dir build --output build/a2ui-qnx-sbom.cdx.json \
  --artifact build/ports/a2uid-linux --artifact build/ports/can_bridge
python3 scripts/generate-sbom.py --verify build/a2ui-qnx-sbom.cdx.json \
  --artifact build/ports/a2uid-linux --artifact build/ports/can_bridge
```

Use a clean checkout and the same CMake build directory used for the artifacts.
The generator verifies the nlohmann/json pin against the header and records
the Git SHA and compiler/CMake versions selected by the CMake cache.
Repeat `--artifact` for each deployment binary; the BOM records its name,
path relative to the BOM, exact SHA-256, and byte size. `--verify` refuses
an empty artifact inventory, missing files, and hash or size mismatches.
Pass the expected deployment paths with `--verify --artifact` to also reject
a BOM that omits any of them. Paths passed on the command line are relative
to the working directory unless absolute; matching uses the full path, not
just the filename. Release CI passes its deployment list explicitly.
CI publishes the exact deployment binaries, artifact-bound CycloneDX 1.5
SBOM, ELF report and `SHA256SUMS` together in `release-hardening-evidence`,
so integrity can be checked after download. A hash check is not a signature;
obtain the evidence bundle from a trusted build.

This inventories vendored inputs, CMake build provenance, and explicitly
listed deployment binaries, not system libc/C++ runtime packages, optional system Qt/vsomeip,
the Python conformance-tool environment (see
[`requirements-conformance-py312-linux.txt`](../../scripts/requirements-conformance-py312-linux.txt)),
or QNX SDP/image contents. Record those separately for any deployment that
includes them. The [bounded Rust feasibility spike](RUST-FEASIBILITY.md)
is covered separately in Phase 2.
