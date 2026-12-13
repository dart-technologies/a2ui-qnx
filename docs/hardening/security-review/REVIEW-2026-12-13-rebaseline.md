# Independent security review — hardening rebaseline

**Disposition: baseline reviewed; not ready for a hardened OEM evaluation.**
The main release blockers are optional, non-cryptographic admission (R-01/R-02),
QNX key reuse and lack of verified privilege separation (R-04/R-09), and
guest-controlled registry growth (R-06). No remediation is accepted by this
review. The intended security property is that the trusted renderer uses an
issued projection for the intended context and current safety state. Admission
does not authenticate the daemon or transport, authenticate a signal producer,
or authorize an actuator. An OEM executor retains separate authorization and
duplicate-execution responsibilities.

## Scope and source evidence

Source citations in this review are `file:line @ cd204b95bdd7` unless marked
AAOS. The reviewed QNX commit is
[`cd204b95bdd7c447336952ffd8e59fda893db6bf`](https://github.com/dart-technologies/a2ui-qnx/tree/cd204b95bdd7c447336952ffd8e59fda893db6bf)
on `hardening` (PR #29); only `docs/hardening/` differs from the register's
`9e57132` reference. AAOS had no remote `hardening` head. The AAOS references
are read-only source at the register's pinned
[`8b7d967a615f03605835caf6b77da8d5d55e501b`](https://github.com/dart-technologies/aaos-car-libs/tree/8b7d967a615f03605835caf6b77da8d5d55e501b),
not evidence from an AAOS hardened candidate. Below, **ServiceClient** and
**RenderGate** refer to `PolicyServiceClient.java` and `PolicyRenderGate.java`
under `a2ui-host-carui/src/main/java/art/dart/a2ui/carui/`; **AdmitGate** is
`a2ui-guest-client/src/main/java/art/dart/a2ui/guest/AdmitGate.java`. B1–B5
and severity use the register's definitions. A source gap is not a demonstrated
native failure. No exploit reproduction, production access, or actuator traffic
was used for this review.

## Register review and proposed corrections

| Risk | Severity / boundary | Independent assessment and requested correction |
| --- | --- | --- |
| R-01 | High · B1/B3 | Retain. `core/projection_registry.cc:9–25,27–40,61–71,83–101` implements a non-cryptographic checksum (also stated in `docs/WIRE-SCHEMA.md:78`); `core/endpoint.cc:512–524` exposes the tag and its known context in a drive reply. Stored-id and stored-tag checks constrain impact; the source establishes lack of cryptographic authentication, not successful admission of modified bytes. Retain the documented distinction and require a reviewed MAC. |
| R-02 | High · B1/B3 | Retain optional binding: `core/endpoint.h:75`, `core/endpoint.cc:412–425`, Linux flag handling at `ports/linux/a2uid_linux.cc:131–135`, and QNX image opt-in at `images/x86_64-qemu-botopia.bld.in:11`. Correct the AAOS claim: **AdmitGate:41–68** offers explicit pass-through, not an instantiated default; the pinned tree only calls `disabled()` in its unit test. Host B independently enforces drive/admit (**ServiceClient:94–131**, **RenderGate:86–124**). Inventory actual renderer call sites, not just API availability. |
| R-03 | Medium · B1/B3 | Retain, scoped to binding enabled and to a policy verdict, not actual execution. `core/projection_registry.cc:83–101` rejects expired or superseded tokens but does not consume a valid token; the interval is two seconds (`core/projection_registry.h:40`). `core/endpoint.cc:223–236,311–317,396–425` evaluates invoke on resolved state, with no proof of prior admission. **RenderGate:140–162** enforces a single in-flight request and compares returned readings, not replay protection. Require separate authorization and end-to-end deduplication for consequential actions. |
| R-04 | High · B4/B5, with B1/B3 impact | Retain. `qnx/a2uid.cc:132–133,162–171` requires a parsed CLI salt; `qnx/Makefile.qnx:108–124` interpolates it into both image templates as applicable. Actual argv visibility depends on OS policy and was not tested. Same-image restart clears registry entries but does not rotate the salt; `core/projection_registry.cc:27–39,92–98` gives no independent boot binding once an identical token is reissued. Require restart isolation even after new state is populated, not just a cold empty registry test. |
| R-05 | Medium · B4/B5 | Retain. `ports/linux/a2uid_linux.cc:131–132,158–172` allows a deterministic override; the fallback is a full read from `/dev/urandom`, refusing open errors, EOF and non-retryable read errors (`ports/random_salt.cc:10–35`). This is not a claim that the existing OS random source is weak; require explicit platform readiness/failure semantics and no deployed deterministic path. |
| R-06 | High · B1/B4 | Retain. Guest display accepted at `core/endpoint.cc:275–279` is resolved without an allowlist and used at issue (`:396–408,512–523`), even with missing signals. Each admitted parser string is bounded, and each ring is capped, but `core/projection_registry.cc:27–58,61–88` has no partition cap and scans under a mutex. The separate signals map's capacity does not cap this registry. Treat the register's RSS figures as historical, not newly measured. Add per-display fairness: guest selection can also affect which token is latest for that partition. |
| R-07 | Medium · B1/B4; also B2 availability | Retain and distinguish the two seams: `qnx/channel_server.cc:18–61` serializes receives on its own thread; `qnx/resmgr_frontend.cc:31–54,56–69,106–136,225–263` retains transactions per open and dispatches guest and signal devices on **one** worker. Individual input/output caps and OCB cleanup are real; they do not bound all OCB memory or prove trusted-signal progress. Measure signal latency under guest traffic, including with logging enabled. |
| R-08 | Medium · B1 | Retain. UDS and demo TCP share 32 connection slots, not a worker pool (`ports/serve_transaction.cc:22–23,64–117`; `ports/linux/uds_server.cc:69–88`; `ports/linux/tcp_server.cc:60–80`). The timeout is per poll wait, not an absolute frame deadline (`ports/fd_stream.cc:13–68`). No per-peer quotas or coordinated drain were found. |
| R-09 | High · B1/B2/B4 | Retain and include the native channel explicitly. Startup invokes the daemon without switching identities (`images/x86_64-qemu-botopia.bld.in:8–14`); `qnx/a2uid.cc:187–203` starts serving without a visible policy transition. `qnx/resmgr_frontend.cc:216–243` configures mode 0660/0600 and default connect handling; `qnx/channel_server.cc:18–49` attaches by name and does not use peer identity for authorization. Device modes are not evidence for channel policy. Actual credentials, channel reachability and restricted abilities require native tests. |
| R-10 | Medium · B1/B2/B4 | Retain but distinguish startup sequencing: drive stream chmod precedes listen (`ports/linux/uds_server.cc:39–60`); signal datagrams bind before chmod, with no listening phase and no sender credential check (`ports/linux/signal_intake.cc:82–122`). The source establishes a mode window, not that an unauthorized drive connection was accepted. Check path ownership and stale-node handling, and prove same-UID clients are not assumed to be separate identities. |
| R-11 | Medium · B2 | Retain and correct A-5: 30 seconds is **the default**, not a ceiling. The trusted sender can provide `maxStalenessMs` up to a signed 32-bit value (`ports/signal_parse.cc:24–28,52–76`); `core/signal_registry.cc:39–55,85–98` uses receiver arrival time and the override, and an identical valid update refreshes freshness. Capacity is 64 displays total, not per display. Internal generation tracks effective state, not producer message ordering. Document a ceiling and restart/order policy. |
| R-12 | Medium · B1/B3 | Correct client behavior and rollout. **ServiceClient:94–129,261–269** accepts two decimal u64s and reconstructs the token from those fields. Python `ports/guest/python/a2ui_client.py:91–95`, Qt `ports/guest/qt/qa2uiclient.cpp:114–121`, and generic **AdmitGate:60–68** forward token objects; they are not all strict v1 token validators. Test each caller's compatibility and refusal path. Any compatibility window must be isolated from the hardened listener/profile; no fallback there. |
| R-13 | Medium · B5 | Retain, but `qnx/Makefile.qnx:10–13` also selects the target and GNU C++17. `CMakeLists.txt:5–11` does not request binary security features. Compiler defaults are not a property of every produced artifact; keep Ubuntu observations scoped to the compiler, build type and ELF inspected. Do not infer QNX settings from either Makefile flags or host evidence. |
| R-14 | Medium · B1/B4 | Correct materially: `ports/verdict_log.cc:161–206` parses bounded inputs and logs **selected fields**, not full requests/replies; the projection/token are not copied. Guest-derived surface/action and decision identifiers still need a privacy policy. Writes and fsync are synchronous; `:42–88,93–157` shows create mode 0600 (not validated for an existing file), soft rotation, partial-write risk and silent failure. Add the integrity requirements below. |
| R-15 | Medium · all | Retain. `.github/workflows/ci.yml:35–74,94–102,153–159,193–197`, `.clang-tidy:1–14`, and `assurance/README.md` support five 30-second fuzz harnesses, host sanitizers and existing assurance, not full hardened/native coverage. Existing bound-state tests (`tests/test_endpoint.cc:378–465`) and registry tests are baseline protections, not substitutes for hardened suites. |
| R-16 | Low · B5 | Retain. `THIRD-PARTY.md:5` identifies the hashed JSON header; the baseline QNX workflows do not publish an SBOM or an artifact-bound SDP version. AAOS `.github/workflows/ci.yml:361–404 @ 8b7d967a6` publishes CycloneDX for the two shippable host modules; don't generalize that to every artifact. |
| R-17 | Medium · B1/B3 | Retain as a deployment/configuration risk, not an enabled-by-default path. `ports/linux/a2uid_linux.cc:98–99,124–130,228–239` exposes both switches; `qnx/a2uid.cc:110–111,143–145,187–191` exposes the guest-snapshot switch, **not** demo TCP. `core/endpoint.cc:343–350` rejects snapshots without the switch. Verify the hardened artifact and packaged startup profile, not just the banner. |

## Gaps worth tracking independently

- **High (conditional on the required freshness contract), B1/B2/B3: state
  consistency at admission, render and execution (W1/W3/W5).** The bound path
  resolves signal state and then separately locks the token registry
  (`core/endpoint.cc:201–211`, `core/signal_registry.cc:39–55,73–82`,
  `core/projection_registry.cc:83–101`). A signal update can complete after
  the sampled revision and before the admission verdict; the per-registry
  mutexes protect their own data, not the combined decision. This is a source
  ordering concern, not an observed unsafe render. Define the decision's
  linearization point, renderer lease/revocation contract, and execution-time
  reauthorization. Also test intended renderer/display context: the baseline
  resolves display from the issued id, not an independently authenticated
  renderer identity. Don't infer renderer isolation from per-display rings.
- **Medium · B1/B3: an issuable projection may not be admissible (W1/W4/W5).**
  The daemon serializes the projection and issues before enforcing the transport
  reply cap (`core/endpoint.cc:512–535`, `ports/serve_transaction.cc:103–109`).
  At admit, the verbatim projection is one JSON string with a 4,096-byte
  decoded limit (`core/endpoint.cc:175–181,532–535`,
  `core/bounded_json.h:16–21`, `core/bounded_json.cc:61–65`); AAOS checks
  the same ceiling in characters **and** UTF-8 bytes (**ServiceClient:37–39,
  105–108**). Output frame caps (64 KiB request / 256 KiB reply;
  `ports/transaction_server.h:20–22`) do not close this mismatch. Specify a
  mutually admissible limit including escaping and frame overhead, and test
  exact boundaries on all clients. Retain rejection of duplicate keys, raw
  NUL and oversized frames (`core/bounded_json.cc:85,175–177`;
  `ports/serve_transaction.cc:84–102`).
- **Medium · B2/B4: startup and shutdown of serving threads (W3/W4).**
  Linux has startup readiness for signals but returns without coordinating
  detached workers (`ports/linux/a2uid_linux.cc:195–239`). QNX's detached
  resource-manager worker can return on attach failure while the main channel
  loop runs (`qnx/a2uid.cc:43–47,193–203`;
  `qnx/resmgr_frontend.cc:225–247`). Audit ownership/drain and report
  readiness of every mandatory seam before guest intake; stale fallback is
  not detection of a missing signal device. No shutdown lifetime failure was
  asserted from inspection alone.
- **Medium · B4/B5: audit integrity vs. local diagnostics (W4/W6).**
  The logger uses ordinary append and copy/truncate rotation with no sequence,
  drop accounting or authenticity mechanism (`ports/verdict_log.cc:42–88,
  98–157,181–206`); the log attempt precedes the reply
  (`ports/serve_transaction.cc:110–115`, `qnx/channel_server.cc:56–61`).
  A record is not proof the client received a verdict. Require approved
  directory/ownership and existing-file checks, bounded rotation/retention even
  under errors, durability/error accounting, data minimization, and separation
  of local diagnostics from assurance evidence with independently verifiable
  provenance. Inject write, fsync, rotation and disconnect failures to verify
  exactly what each evidence stream promises.

## Independent acceptance gates by workstream

For every candidate: record exact QNX and AAOS commits (where applicable),
build profile, target/toolchain, commands, raw output and binary/evidence hashes.
Require an independent review of targeted regression or mutation evidence and
updated threat-model documentation. Hold regressions or compatibility decisions
for the program owner; do not declare native or OEM readiness on portable
results alone.

| Workstream | Required evidence before acceptance |
| --- | --- |
| W1 · Crypto/admission | Reviewed standard MAC/library, pinned release/hash/license, 256-bit key and ≥128-bit tag, reviewed constant-time verification and unambiguous domain-separated encoding. Independent KATs and negatives for malformed/versioned tokens, tag/input mutations, unissued ids, wrong display/context, stale/superseded/evicted tokens and restart after reissue; check race linearization. Verify the hardened build has no unbound or legacy fallback; document idempotent admission separately from action authorization and executor deduplication. |
| W2 · Entropy/keys | Verify startup readiness, complete reads and injected entropy failures on Linux/macOS and QNX SDP 8.0; fail before serving. Boot the same native image twice and show old tokens fail after new issuance without exposing keys. Inspect argv, build records, image and logs for absence of key material; verify reviewed key lifetime/erasure and test-only deterministic sources. State BSP/hypervisor assumptions. |
| W3 · Least privilege | On native QNX, record process type, identity, ability sets and transition ordering. Test legitimate/unauthorized principals separately on the named channel, guest device and signal device; verify restricted filesystem/services and privilege reacquisition fail after drop, while drive/admit/render, trusted updates and audit still work. Test Linux private path/peer enforcement and hardened rejection of all demo flags. If QEMU cannot exercise policy faithfully, leave the gate open with an OEM bench plan. |
| W4 · Resource isolation | Verify global plus per-client/per-display bounds for retained state and transient parsing, replies, OCBs, workers/queues and logs. Publish memory/CPU/queue peaks, latency distributions, legitimate and signal progress, stale behavior and recovery under authorized local load for Linux and QNX. Include exact frame/parser bounds, deterministic concurrency tests and audit fault injection. QEMU timings are host-observed only. |
| W5 · Clients | One set of wire vectors across AAOS, Python and Qt, including exact UTF-8 projection bytes, size/escaping boundaries and version mismatch. Show old/hardened incompatibilities fail closed without fallback; verify hardened clients refuse malformed replies, transport loss, expired leases and stale actions. Provide JVM/Robolectric, Python/Qt interop and exact-artifact AAOS emulator integration; show actual renderer paths do not bypass the gate. |
| W6 · Assurance | Preserve the frozen 140 and sealed 113 scenario assets and their expectations. Independently seal a versioned hardened suite before integration; cover admission, state/lease and lifecycle, execution, resource/framing/concurrency, privilege and evidence failures. Extend port mutations, fuzz campaigns and targeted static analysis; archive reproducible results, raw outputs, hashes and SBOM; independently verify release gate behavior on missing or mismatched evidence. |
| W7 · Toolchain/Rust | Inspect Linux and SDP 8.0 binaries for PIE, RELRO/BIND_NOW, stack protector, fortified calls and justified target exceptions; report compiler defaults/build flags separately and demonstrate diagnostic coverage of selected native code. Keep Rust off critical path: compare C++, hybrid and wider migration with QNX compile/QEMU execution, FFI/unsafe and supply-chain scope, conformance parity, size/startup/performance and an evidence-based decision. |

## Local verification

Linux 6.8.0-1060-aws, GCC 11.4.0, CMake 4.5.1, source at `cd204b95bdd7`.
Both runs included Python guest interop and the existing release-gate test.
No CMake sanitizer presets were checked in; the sanitizer configuration uses
the flags from the existing ASan/UBSan CI job.

```sh
cmake -S . -B build && cmake --build build -j8 && ctest --test-dir build
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -Wpedantic -Werror"
cmake --build build-asan -j6
UBSAN_OPTIONS=halt_on_error=1 ctest --test-dir build-asan --output-on-failure
```

| Run | CTest output | Daemon SHA-256 |
| --- | --- | --- |
| Blueprint portable build | `100% tests passed out of 31` (13.48 s) | `0044dd3fcb7313a9ae12621d6ba08401928fb83a3b0a72361b77f002656702c5` |
| AddressSanitizer + UndefinedBehaviorSanitizer | `100% tests passed out of 31` (13.12 s) | `c1bfc7f9947df9eb68e83f4809eda4d45e9d6b697012c82a9d64d50d410d04b6` |

`readelf -hW/-lW/-dW/-Ws` on the portable daemon reported PIE, a non-executable
stack, `GNU_RELRO` with `BIND_NOW`, and `__stack_chk_fail`; no libc fortify
`__*_chk` references were observed in that default build. This neither
disproves the rebaseline's optimized-build result nor extends it to QNX.
The logs said `Qt6 not found: skipping AGL Qt guest client`. AAOS was source
review only; Qt interop, TSan, native QNX and native AAOS were not run. No
native permissions, timing, entropy or overload claims are verified here.

`gh pr list --repo <repo> --base hardening --json number,title,headRefOid`
returned `[]` for both repositories during this review. No open hardening PR
diff was available to review or test.
