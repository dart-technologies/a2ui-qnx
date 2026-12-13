# W7 decision memorandum — Section 10: Rust feasibility

**Decision:** No-Go on a full Rust rewrite. Go on hardened C++17 on the
critical path. Consider a hybrid Rust parser/policy core behind a C ABI only
if an OEM requires Rust or funds Ferrocene qualification. Target execution,
behavioral parity, and a qualified toolchain remain prerequisites to shipping
the hybrid, not results of this spike.

## 1. QNX SDP 8.0 target and standard library

The Linux host reported:

```text
$ rustc --version
rustc 1.100.0 (0ef1bc386 2026-11-09)
$ cargo --version
cargo 1.100.0 (3acc79c0c 2026-11-05)
$ rustc --print target-list | rg nto
aarch64-unknown-nto-qnx700
aarch64-unknown-nto-qnx710
aarch64-unknown-nto-qnx710_iosock
i686-pc-nto-qnx700
x86_64-pc-nto-qnx710
x86_64-pc-nto-qnx710_iosock
$ rustc --print target-list | rg '(unknown|pc)-qnx$'
aarch64-unknown-qnx
x86_64-pc-qnx
```

The SDP 8.0 target names cited in the brief, `x86_64-pc-nto-qnx800` and
`aarch64-unknown-nto-qnx800`, are **not** recognized by this upstream rustc.
The corresponding [upstream QNX SDP 8.0+ targets][rust-qnx] are
`x86_64-pc-qnx` and `aarch64-unknown-qnx`, both **Tier 3**. The `nto` filter
alone misses them. The platform documentation lists `no_std` support and
marks full `std` support as uncertain for both 8.0+ targets. Tier 3 is not a
promise of prebuilt libraries or continuous target testing. This VM had only
`x86_64-unknown-linux-gnu` libraries installed; stable Cargo recognized
`x86_64-pc-qnx` but gave ``error[E0463]: can't find crate for `std``` on the
spike. Upstream experimentation needs a matched Rust source/toolchain
build or nightly `-Z build-std` with `rust-src` and the QNX SDK. Neither path
is qualification. A Ferrocene evaluation needs a vendor-confirmed release,
host/target matrix, and exact library and certification scope.

## 2. Cross-compilation and native QEMU execution

**Not verified.** This Linux VM had no QNX SDP 8.0. On `dart-qnx-linode`,
from a hardening checkout root, run this x86-64 check. It builds and links
only the standalone spike. Record the nightly version from the first run
and pin its dated toolchain for a repeatable follow-up.

```bash
set -eo pipefail
source ~/qnx800/qnxsdp-env.sh
qcc -Vgcc_ntox86_64 --version
rustup toolchain install nightly --component rust-src
rustc +nightly --version --verbose
target=x86_64-pc-qnx
rustc +nightly --print target-list | rg -x "$target"
spike=docs/hardening/evidence/rust-spike
out="$spike/target"
mkdir -p "$out"
cargo +nightly rustc --color never --locked --release \
  --manifest-path "$spike/Cargo.toml" --target-dir "$out" --target "$target" \
  -Z build-std=std,panic_abort -- --print native-static-libs 2>&1 | tee "$out/qnx-cross.log"
libs=$(sed -n 's/^note: native-static-libs: //p' "$out/qnx-cross.log")
test -n "$libs"
read -r -a native_libs <<< "$libs"
qcc -Vgcc_ntox86_64 -lang-c++ -std=gnu++17 -O2 \
  "$spike/harness.cc" "$out/$target/release/liba2ui_rust_spike.a" \
  "${native_libs[@]}" -o "$out/harness-qnx"
readelf -Whld "$out/harness-qnx"
```

Using the same shell and the standalone output above, assemble and boot a
minimal x86-64 QNX guest. The multiboot and serial setup follows the
[bench runbook](../BENCH-RUNBOOK.md); the output stays under `target/`.

```bash
{
  printf '%s\n' '[image=0x401000]' '[virtual=x86_64,multiboot] boot = {' \
    '    startup-x86 -D 8250' \
    '    PATH=/proc/boot:/bin LD_LIBRARY_PATH=/proc/boot:/lib:/usr/lib procnto-smp-instr' '}' \
    '[+script] startup-script = {' '    devc-ser8250 -e &' '    waitfor /dev/ser1 4' \
    '    [+session] on -d -t /dev/ser1 /proc/boot/sh &' '}' \
    '[type=link] /bin/sh = /proc/boot/sh' '[type=link] /dev/console = /dev/ser1' \
    '/usr/lib/ldqnx-64.so.2=ldqnx-64.so.2' devc-ser8250 waitfor on sh
  { printf '%s\n' libc.so libsecpol.so.1; readelf -Wd "$out/harness-qnx" \
      | sed -n 's/.*(NEEDED).*Shared library: \[\([^]]*\)\].*/\1/p'; } | sort -u
  printf 'rust-spike=%s/harness-qnx\n' "$out"
} > "$out/rust-spike.bld"
mkifs "$out/rust-spike.bld" "$out/rust-spike.ifs"
qemu-system-x86_64 -cpu max -smp 1 -m 2048 -display none \
  -kernel "$out/rust-spike.ifs" -serial stdio
```

At the QNX serial shell run `/proc/boot/rust-spike --smoke; echo $?`. The
expected evidence is `Rust spike correctness checks passed` and exit 0. A
linked ELF alone is not a runtime pass. Retain the cross-build and serial
logs; treat a missing symbol, loader failure, or crash as a failed check.
Arm64 needs a separate SDP build and its own QNX BSP/QEMU or board run.

## 3. C/C++ interoperability and FFI boundaries

The [standalone crate and harness](evidence/rust-spike/) link a Rust
static archive into a C++17 process without affecting either product build.
The [C header](evidence/rust-spike/a2ui_rust_spike.h) uses a borrowed
`uint8_t*`/length and fixed-width scalars for validation status and policy
flags. The ABI returns no Rust allocation or reference, makes no callback,
and retains no pointer. The caller still owns readable, stable input
memory; null and excessive sizes can be checked, but arbitrary addresses
cannot be validated by Rust. The release library uses `panic = "abort"` so
panics cannot unwind into C++; abort is itself an availability failure.

The harness passed malformed, raw-NUL, empty, depth/byte boundary, parked,
driving and untrusted cases, and matched C++ for all **1,024** combinations
of the nine policy bits and trusted/untrusted inputs in the two-bit slice.
On Linux the tiny Rust policy took **1.07 ns/call** including the boundary;
the validator took **79.99 ns/call** for 62-byte JSON (Section 7).

## 4. Parser and policy-core feasibility

- [`bounded_json.cc`](../../core/bounded_json.cc): the spike validates UTF-8,
  JSON syntax, a 64 KiB byte cap and depth 32 without allocation. It does
  **not** enforce production node, decoded string or per-object key caps,
  duplicate-key rejection, numeric representation constraints, diagnostics
  or DOM/ordered serialization. A candidate must preserve each parser budget,
  error category and rejection behavior; porting only syntax is insufficient.
- [`restriction_policy.cc`](../../core/restriction_policy.cc): pure masks
  and fail-closed decisions are a good first port. This spike returns only
  video permission and permission to listen. Full catalog, action,
  signal-source semantics and admission are not replaced.
- [`pruner.cc`](../../core/pruner.cc): tree transforms can use owned typed
  nodes, checked traversal and explicit limits. Before porting, specify
  prune-before-limit, preorder budget accounting, Unicode truncation,
  property preservation and ordering. Byte-exact projected trees matter to
  token admission. Keep IPC, projection signing, audit and authority in
  C++ for a hybrid trial.

## 5. Dependency and build-chain qualification

The crate has zero third-party Cargo dependencies; Rust `std`, LLVM,
Cargo, the C++ link driver, target libc and QNX SDP are still part of the
chain. Record exact compiler, linker, SDK and library versions, target,
flags and build recipes; pin source/toolchain inputs and inventory them in
the SBOM. A nightly `build-std` success would not qualify upstream rustc,
its standard library or any `build-std` inputs.

For ISO 26262, assess tool impact/error detection and required confidence
under the OEM's safety plan; take qualification evidence for the exact
release, configuration, and intended use. [Ferrocene's published scope][ferrocene]
does not make its entire `std` qualified for application use; confirm
the target and certified `core`/`alloc` subsets with the vendor before
choosing APIs. Require the appropriate safety manual/qualification
evidence for QNX SDP 8.0 `qcc` and the relevant compiler, linker, runtime,
and OS/BSP. The ordinary SDP version and the C++17 language alone do not
establish qualification either. A hybrid introduces both toolchains and
requires evidence at their ABI boundary.

## 6. Memory safety and residual risk

Exact source count: **2 lines containing `unsafe`** in `src/lib.rs` (one
unsafe function declaration and one unsafe `from_raw_parts` block); **0**
in `src/core.rs`. This counts spike source, not transitive standard-library,
C++ caller, compiler-generated, or OS code. Safe Rust removes unchecked
pointer arithmetic and most lifetime/aliasing errors from the parser and
policy body, not from the caller. Rust does not remove logic defects,
cryptographic mistakes, privilege problems, or denial-of-service risks
(including bounded stack sizing, high load, and process abort).

## 7. Linux host size, startup behavior, and runtime

One x86-64 Ubuntu 22.04 VM run (Intel Xeon, GCC 11.4.0, the Rust toolchain
above); release Rust and C++ `-O3`. Unstripped on-disk bytes:

| Artifact | Bytes |
| --- | ---: |
| Rust static archive (includes Rust runtime objects) | 23,617,248 |
| Linked C++ harness using Rust only | 5,361,808 |
| Linked comparison harness (Rust and selected C++ core objects) | 5,469,952 |
| C++17 Release `liba2ui_core.a` (the CMake core archive) | 1,253,020 |
| C++17 Release `a2uid-linux` | 549,336 |

| Linux host operation | Median ns/call |
| --- | ---: |
| Rust policy via C ABI | 1.07 |
| C++ policy (full allowed-component set plus listening) | 2.52 |
| Rust JSON validation via C ABI | 79.99 |
| C++ bounded JSON parse and DOM construction | 1,242.29 |

The timings use warm functions, a volatile result sink, and a median of
seven batches (1M policy or 100k JSON calls each). The operations do
different work; these numbers do not establish a production speedup or
isolate FFI overhead. Archive bytes are not shipped footprint. The harness
and daemon are different programs with different runtime linkage.

Warm process launch to exit (median of 50 samples after 10 warm-ups) was
**0.938 ms** for the Rust-linked harness `--probe` (validate plus policy)
and **0.949 ms** for `a2uid-linux --help` (usage/exit, not server
readiness). This is a Linux loader/process smoke comparison, not a
daemon readiness, worst-case execution time, or QNX performance result.
Before adoption measure stripped image contribution, startup-to-ready,
stack/RSS, and latency/jitter on SDP 8.0 with matched semantics and load.

Reproduce from the repo root:

```bash
spike=docs/hardening/evidence/rust-spike
archive="$spike/target/release/liba2ui_rust_spike.a"
cargo test --locked --offline --manifest-path "$spike/Cargo.toml"
cargo build --locked --offline --release --manifest-path "$spike/Cargo.toml"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8
cxx=(-std=c++17 -O3 -Wall -Wextra -Wpedantic -Werror)
c++ "${cxx[@]}" "$spike/harness.cc" "$archive" -ldl -pthread -lm -o "$spike/harness"
c++ "${cxx[@]}" -DA2UI_SPIKE_CPP_BASELINE -Icore -isystem third-party \
  "$spike/harness.cc" "$archive" build/core/liba2ui_core.a -ldl -pthread -lm -o "$spike/harness-compare"
"$spike/harness" --smoke
"$spike/harness-compare"
stat -c '%s %n' "$archive" "$spike/harness" "$spike/harness-compare" \
  build/core/liba2ui_core.a build/ports/a2uid-linux
rg -n '\bunsafe\b' "$spike/src"
python3 - "$spike/harness" build/ports/a2uid-linux <<'PY'
import statistics, subprocess, sys, time
for binary, arg, expected in [(sys.argv[1], "--probe", 0), (sys.argv[2], "--help", 2)]:
    samples = []
    for index in range(60):
        start = time.perf_counter_ns()
        result = subprocess.run([binary, arg], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        elapsed = time.perf_counter_ns() - start
        assert result.returncode == expected
        if index >= 10:
            samples.append(elapsed / 1e6)
    print(f"{binary} {arg}: {statistics.median(samples):.3f} ms median spawn-to-exit (50 samples)")
PY
```

## 8. Differential and conformance corpus reuse

Use the C ABI for focused fixture comparisons of parse outcomes, visible
types, restrictions and error categories against C++ (including existing
conformance vectors and parser seeds). This two-bit/validator spike
cannot run complete daemon scenarios. For a fuller hybrid, keep the daemon
wire interface unchanged and rerun the [frozen 140][frozen] and
[sealed 113][sealed] scenarios against separately built C++ and hybrid
daemons in both admission modes. Assert decisions, fail-closed behavior,
error categories, projection order/bytes, admission and recovery against
the existing expectations. Preserve pinned refs, inputs, and seals; write
new reports elsewhere. Independently verify target logs and distinguish
unsupported operations from passes. No frozen or sealed run was performed
against this spike.

## Option comparison

| | Hardened C++17 | Hybrid Rust parser/policy core | Wider Rust migration |
| --- | --- | --- | --- |
| Evidence | Existing daemon and conformance baseline; Linux ELF checks; QNX hardening still to verify | Linux C ABI demonstrated for a bounded slice; SDP, parity and qualification open | No end-to-end evidence |
| Risk and cost | Retains C++ memory risks; known architecture and toolchain | Narrows raw memory exposure; adds ABI, two build chains and target risk | Revalidates IPC, policy, security boundaries, timing and safety case |
| Decision | **Go: critical path** | **Optional: OEM request or funded Ferrocene qualification** | **No-Go** |

[rust-qnx]: https://doc.rust-lang.org/rustc/platform-support/nto-qnx.html
[ferrocene]: https://public-docs.ferrocene.dev/main/user-manual/targets/index.html
[frozen]: ../../assurance/README.md
[sealed]: ../../assurance/challenge/README.md
