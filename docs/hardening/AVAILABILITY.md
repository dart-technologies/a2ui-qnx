# W4: Availability and resource isolation

Scope: R-06, R-07, R-08 and R-14. Wire v1, token format, signal policy and
the guest SDKs are unchanged. The measurements below are **Linux host
observations, not QNX, QEMU or physical-target latency, and not real-time
guarantees**. Run the fixtures only against the daemons they start in a local
test environment you control.

## Audit and acceptance criteria

| Area / boundary | Baseline finding | Control and acceptance criterion |
| --- | --- | --- |
| Drive parser, identifiers and surface (B1) | A frame length controls a request allocation. Guest surface/component/display identifiers, data and paths have no independent identity trust. The parser already bounded input to 64 KiB, depth 32, 4,096 nodes, 4,096 bytes per string/key and 256 keys per object; surface projection rejects repeated/cyclic nodes and limits depth to 64 and expanded nodes to 1,000. Action-overlay files are operator-controlled and capped at 1 MiB before use. | Preserve framing and parser limits, verify before allocating a length-sized request, and check the 256 KiB reply cap before encoding or retaining it. A reply cap is not a bound on all transient projection/JSON allocations; simultaneous evaluations are separately bounded. No new guest-supplied client IDs or persistent per-client state. |
| Projection registry (R-06, B1/B4) | Guest display names selected an unlimited number of partitions; admit and display lookups scanned them under one mutex. The existing registry probe exercises the production endpoint with 30,000 distinct names of ~2 KiB. | At most 128 partitions, 64 entries each by default (8,192 global maximum), and 512 KiB of retained display-name payload before allocator overhead. Index IDs by a balanced tree rather than scanning partitions. New names evict the least recently issued untrusted partition first; only a display with a fresh delivered signal can evict a protected partition. A rejected or evicted token must not admit, and different untrusted names must not displace a protected display. The same 30,000-drive probe should retain < 16 MiB RSS on this host. |
| Signal registry and intake (B2) | The registry already capped displays at 64, evicts the least recently updated and fails closed on expiry/disconnect. Posts have a 4 KiB limit, including on QNX. Linux had one receiver and a blocking datagram acknowledgment: a local producer that did not read replies could block processing of other producers' signals. | Keep the cap and freshness rules; a full acknowledgment queue must not block Linux intake. Require never-delivered, stale, disconnected, and post-restart signals to be untrusted with mask `0x1ff`. |
| Linux streams (R-08, B1) | 32 active connections were already bounded. One local process could hold all 32 with partial input, and every partial I/O operation started a new 10 s poll. Kernel listen backlog was 16 per listener. | At most 32 serving connections total; default four per Linux UDS peer PID and one-quarter of total slots shared by loopback demo TCP. Keep a 10 s idle wait before the first header byte; require each remaining header, body and reply write to finish within its own configurable absolute deadline (default 2 s). In the private-socket benchmark a distinct foreground process should succeed on ≥ 95% of attempts during either load phase and recover within 500 ms of load stop on this host. |
| QNX drive/channel (R-07, B1/B4) | Each resmgr read/write lazily inserted an OCB transaction into an unbounded table; close erased it but there was no application ceiling on active OCBs. Native message passing serves one drive at a time; resmgr independently dispatches its drive and signal devices on one loop. | At most 32 retained resmgr transactions (10 MiB request/reply payload budget, plus allocation overhead); first use above the cap returns `EAGAIN`, existing transactions keep their slots and close releases them. Short writes must poison rather than execute partial data. Native channel and resmgr still handle one call each at a time. Host mutation tests cover the portable admission table; verify kernel queueing, memory, and progress on QNX before claiming R-07 closure. |
| Audit (R-14, B1/B4) | The daemon did not log entire raw frames, but persisted guest-chosen surface, action, display, and decision-map keys; append performed synchronous write/fsync. A backup copy failure allowed the live log to exceed its configured rotation cap. | If enabled, one writer queues at most 64 summaries by default (configurable to 256), with at most 512 bytes per queued line plus one in flight. Persist policy outcomes and aggregate decision counts, not guest identifiers. Disk failure or a full queue drops records, counts drops and does not block drive workers on disk. Rotation failures must not drive the live file past its configured cap. |

### Trade-offs and remaining limits

- The configured transport has no userspace request waiting queue: admitted
  connections execute sequentially, a full gate refuses newly accepted
  sockets, and the OS owns the listen queues. A fixed worker pool with a
  FIFO would add a second queue and let idle peers occupy workers unless
  framing moved to a readiness loop. The bounded connection model was
  retained for this change; a pool/reactor should be reconsidered if churn
  or larger deploy-time concurrency limits become requirements.
- PID quotas separate different local Linux processes, not security
  principals: a guest with enough processes or inherited sockets can still
  fill the global gate. Non-Linux UDS hosts use only the global gate; TCP
  lacks peer credentials. A rate limiter would need a reliable per-principal
  identity and a deployment-defined capacity/latency target, neither of
  which follows from guest display names or demo TCP addresses. This change
  does not guarantee CPU fairness across processes or a minimum admission
  rate under arbitrary load. Detached workers are not gracefully drained.
- Registry priority is based on signal provenance, not caller credentials:
  a guest that targets the same exact trusted display still competes within
  its 64-entry partition. Priority reflects the last issuance for that name;
  new trusted displays can always reclaim slots. With a deliberately small
  configured cap, all partitions may be protected and new untrusted drives
  then get the reserved unsigned token. A protected partition does not
  make stale signals trusted, nor does it change optional bound-admission
  policy. Reset clears all partitions and previous tokens.
- QNX resmgr retains its dispatch architecture; a client can fill the OCB
  application cap up to OS limits. This does not cover kernel OCBs, kernel
  message queues, per-peer enforcement or signal scheduling under saturation.
  For the Outpost follow-up, on an isolated test image start with the default
  cap, open 33 independent `/dev/a2ui` file descriptions and write a
  small valid drive to each without closing the first 32. Before the cap,
  writes can all succeed; with it, the 33rd must fail with `EAGAIN` while a
  read on an existing slot succeeds. Close one and retry the rejected FD.
  Repeat with maximum-sized valid requests/replies and concurrent signal
  posts, measuring peak memory, kernel queues, latency and timeout recovery.
  This native experiment was not run here.
- Audit is asynchronous and best-effort. A stopped process can lose queued
  records or an in-flight write; use an external writer if shutdown durability
  is mandatory. Existing oversized files from older builds are not silently
  truncated as a migration step: start with clean or size-checked paths.
  Keep audit paths/operator-selected disk limits on suitable storage.

## Reproducing Linux evidence

Reference baseline: `cd204b9` (merged PR #29), CMake default host build.
Run from the hardened source directory; `BASE` points at a separately
built checkout of that revision and `FIXED` at the hardened build directory.

```sh
A2UI_DAEMON="$BASE/ports/a2uid-linux" python3 docs/hardening/evidence/registry_growth_probe.py 30000
A2UI_DAEMON="$FIXED/ports/a2uid-linux" python3 docs/hardening/evidence/registry_growth_probe.py 30000
python3 docs/hardening/evidence/local_availability.py "$BASE/ports/a2uid-linux"
python3 docs/hardening/evidence/local_availability.py "$FIXED/ports/a2uid-linux"
```

The benchmark uses a mode-0700 socket directory; no internet listener.
Each three-second phase uses a separate load process (32 partial frames
with trickled body bytes, or four active clients making valid drives).
The foreground opens one connection per request and reports nearest-rank
percentiles for successful connect-to-reply only. Refusals and timeouts
are counted separately. Samples use `/proc` RSS, threads and CPU ticks and
`ss -xlnH` listener Recv-Q; samples at ~100 ms can miss short peaks. CPU is
relative to one core. Load-stop recovery includes the local client's
teardown time; restart timing includes launch, an old-token refusal and
the first valid drive.

### Observations

Ubuntu 22.04.5, Linux 6.8.0-1060-aws, four visible logical CPUs, GCC
11.4.0, CMake 4.5.1, Python 3.12.16, and iproute2 5.15.0. Single
observations on a shared development host, not a controlled CPU-capacity
comparison or production latency budget.

| 30,000 distinct displays | Issued | Initial RSS (KiB) | Final RSS (KiB) | Seconds |
| --- | ---: | ---: | ---: | ---: |
| Baseline | 30,000 | 3,192 | 85,012 | 8.10 |
| Fixed | 30,000 | 3,288 | 4,252 | 9.49 |

| Build / phase | Success / refused or timed out | p50 / p95 / p99 (ms) | Peak RSS (KiB) | Peak threads | CPU (% of one core) | Peak listen Recv-Q | Load-stop recovery (ms) |
| --- | ---: | --- | ---: | ---: | ---: | ---: | ---: |
| Baseline / slow | 0 / 283 | — | 4,516 | 34 | 0.0 | 0 | 13.999 |
| Fixed / slow | 233 / 0 | 1.933 / 5.229 / 6.424 | 4,328 | 8 | 3.0 | 0 | 33.621 |
| Baseline / active | 195 / 0 | 3.877 / 11.774 / 25.010 | 5,088 | 7 | 39.0 | 0 | 29.859 |
| Fixed / active | 240 / 0 | 0.952 / 4.599 / 8.778 | 4,588 | 8 | 112.0 | 0 | 8.613 |

Both builds report `trustworthy=true, mask=0` with a fresh delivered
sample and `trustworthy=false, mask=511` before delivery, after the
configured 150 ms freshness window, after disconnect and on restart.
Both refuse a pre-restart token as `unsigned-projection`. Restart took
15.083 ms on baseline and 13.017 ms on fixed (host acceptance: < 500 ms).
In the full-ACK-queue setup from
`fullAckQueueDoesNotBlockOtherSignalProducers`, the receiver held 513 unread
datagrams on this host; the second producer timed out at 500 ms on baseline
and received `ok` on fixed. The baseline audit contained
the benchmark guest identifier; the fixed audit did not. The fixed
writer reported at least 5,569 dropped records in this active-load run
(last periodic report, not a final count). Audit durability is not
inferred from the foreground latency measurement.

## Regression and mutation checks

The existing CTest suites cover projection lookup/eviction (including
concurrent issue/admit), limit/recycle, partial reads, same-PID/TCP quotas,
resmgr table saturation, full signal ACK queue, audit rotation/redaction,
and production socket interop. The existing mutation gate exercises the
corresponding negative variants; the signal ACK and failed-rotation
mutants restore the baseline blocking/unbounded behavior. Run:

```sh
cmake -S . -B build && cmake --build build -j8 && ctest --test-dir build --output-on-failure
CMAKE_BUILD_PARALLEL_LEVEL=4 python3 scripts/check-gate-sensitivity.py
```

The sanitizer configurations are the ASan/UBSan and TSan jobs in
`.github/workflows/ci.yml` (TSan runs under `setarch $(uname -m) -R`).
All 31 CTests passed in each of the default, ASan/UBSan and TSan builds.
The gate detected all 39 mutations, including the eight W4 additions.
