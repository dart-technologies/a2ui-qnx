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
| Linux streams (R-08, B1) | 32 active connections were already bounded. One local process could hold all 32 with partial input, and every partial I/O operation started a new 10 s poll. Kernel listen backlog was 16 per listener. | At most 32 serving connections total; default four per guest Linux peer UID, with a quarter of capacity and a separate listen queue reserved for the private renderer in split mode. Keep a 10 s idle wait before the first header byte and a configurable absolute deadline (default 2 s) per remaining header, body and reply write. Require ≥ 95% successful foreground drive, admit and signal ACK attempts with guest overload and recovery within 500 ms on this host. |
| QNX drive/channel (R-07, B1/B4) | Each resmgr read/write lazily inserted an OCB transaction into an unbounded table; close erased it but there was no application ceiling on active OCBs. Drive and signal devices share one resmgr loop; named-channel traffic uses another. | At most 32 retained resmgr transactions (10 MiB request/reply payload budget, plus allocation overhead) and four per effective UID on the hardened target. First use above either cap returns `EAGAIN`, existing transactions keep their slots and close releases them. Signal posts do not use drive transaction slots. Verify native credential enforcement, kernel queueing, memory and progress before closing R-07. |
| Audit (R-14, B1/B4) | The daemon did not log entire raw frames, but persisted guest-chosen surface, action, display, and decision-map keys; append performed synchronous write/fsync. A backup copy failure allowed the live log to exceed its configured rotation cap. | If enabled, one writer queues at most 64 summaries by default (configurable to 256), with at most 512 bytes per queued line plus one in flight. Persist policy outcomes and aggregate decision counts, not guest identifiers. Disk failure or a full queue drops records, counts drops and does not block drive workers on disk. Rotation failures must not drive the live file past its configured cap. |

### Trade-offs and remaining limits

- The configured transport has no userspace request waiting queue: admitted
  connections execute sequentially, a full gate refuses newly accepted
  sockets, and the OS owns the listen queues. A fixed worker pool with a
  FIFO would add a second queue and let idle peers occupy workers unless
  framing moved to a readiness loop. The bounded connection model was
  retained for this change; a pool/reactor should be reconsidered if churn
  or larger deploy-time concurrency limits become requirements.
- **Linux deployment:** Give each guest principal a distinct, non-privileged
  UID and access to a dedicated group. Run the daemon and private renderer
  under the same service UID, never a guest UID. Use daemon-controlled
  directory entries with no guest-writable ancestors; only the guest group
  needs traversal to the guest socket. Configure `--guest-socket` and
  `--guest-gid` together. The guest socket is 0660; the renderer and signal
  sockets stay 0600. Do not share connected FDs across principals. Linux
  counts guest connections by `SO_PEERCRED` UID (including all forks); the
  renderer has a separate listener and at least a quarter of the global
  slots unavailable to guests. The datagram signal listener has its own
  accept-free intake thread and no dependency on drive admission slots.
  Single-socket use does not provide the split-listener reserve. Non-Linux
  UDS uses a global cap; the demo TCP quota is separate and cannot be
  enabled with split listeners. These are live-work budgets, not rate,
  scheduler/CPU, kernel memory, or shutdown-drain guarantees.
- **Display leases:** Callers permitted to issue on the same display still
  compete within that display’s partition. In Linux split mode
  `--protected-display` (default `driver`) rejects guest issuance for that
  name; its partition cannot be evicted by other displays even during signal
  expiry. The reserve does not authenticate signals or tokens differently.
  Other displays use signal-provenance eviction preference. On other
  transports, deployment must keep renderer leases behind a trusted issuer
  or broker that prevents untrusted proposals from naming protected
  displays. QNX `propose` permission alone does not enforce display ownership.
- **QNX deployment:** Secpol controls access; effective UID from
  `ConnectClientInfo` is only a quota key. Use a stable distinct effective UID
  for each principal; threads/forks and multiple opens share the UID’s four
  transaction slots. A transferred OCB cannot be used under a different UID
  once a transaction is allocated. Deploy a bounded set of authorized guest
  UIDs if the legitimate resmgr UID must always have room: with 32 slots,
  seven guests capped at four each leave at least four. This is not an
  in-daemon reserve against an arbitrary number of UIDs. The cap is for
  lazily allocated userspace transaction state, not kernel opens, queued
  messages or service-thread scheduling. The resmgr signal handler still
  shares the drive dispatch loop. Do not infer signal or named-channel
  latency from the userspace cap.
- Audit is asynchronous and best-effort. A stopped process can lose queued
  records or an in-flight write; use an external writer if shutdown durability
  is mandatory. Existing oversized files from older builds are not silently
  truncated as a migration step: start with clean or size-checked paths.
  Keep audit paths/operator-selected disk limits on suitable storage.

### Native QNX evidence still required

The [partial pre-integration run](https://github.com/dart-technologies/a2ui-qnx/pull/35#issuecomment-7664754093)
at `fcabf0e` observed refusal/recycle at 32 slots, 126/126 accepted signal
writes and one 14 MiB daemon data sample. That is not evidence for the
integrated `a2uid-hardened` artifact. Its stopped-daemon timeout test had no
result (QEMU watchdog exit 124).

The [subsequent lab run at `0ef2907`](https://github.com/dart-technologies/a2ui-qnx/pull/35#issuecomment-7665025483)
passed per-UID and global saturation/refusal/recycle, near-limit
requests/replies, concurrent resmgr/channel/signal progress, stale and
restart checks. It was not an OEM deployment or a kernel resource ceiling
measurement; it predates the public-channel lockdown. The timeout probe
remained flaky: it reported exit 0 instead of `ETIMEDOUT`, while a separate
observation put the client in REPLY on the stopped daemon and another run
did return `ETIMEDOUT`.

The REPLY stall follows from the QNX IPC contract. The daemon calls
`name_attach(nullptr, ...)` in [`attachChannel`](../../qnx/channel_server.cc);
[QNX enables `_NTO_CHF_UNBLOCK`](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/n/name_attach.html)
for that channel. [A waiting receiver can move the sender directly to REPLY](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/m/msgsend.html),
and [`TimerTimeout`](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/t/timertimeout.html)
then asks the server to unblock the client rather than forcing `ETIMEDOUT`.
A stopped server cannot act on the pulse; if it later resumes it may send
a normal reply. The exact order of stop, receipt, and reply in the exit-0
run was not recorded. [The client](../../qnx/drive.cc) already arms both
SEND and REPLY immediately before its single `MsgSend`; rearming does not
change the channel's unblock semantics.

The [enforced-policy rerun at `44497470`](https://github.com/dart-technologies/a2ui-qnx/pull/35#issuecomment-7665408289)
reached hardened dispatch and passed the resource, concurrent progress,
signal and restart matrix. The original probe stalled on the named channel
(outer watchdog exit 124). In diagnostics, both routes stayed in REPLY
past 200 ms, and even a client `SIGKILL` was deferred: each client exited
137 only after the daemon resumed. Both first fresh requests succeeded.
[QNX documents this signal deferral](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/c/channelcreate.html):
with `_NTO_CHF_UNBLOCK`, signals stay pending on the client until it is
released from REPLY. Terminating the blocked client is not the recovery mechanism.

**Acceptance is supervisor recovery, not an end-to-end IPC deadline.**
Keep the current channel semantics: changing the named channel flags would
not fix the resmgr route and would allow a client to leave REPLY while its
already-delivered request may still complete. Both proposal paths currently
compute and reply synchronously; neither has a deferred proposal reply
table. The named receive loop cannot service an unblock pulse while it is
computing, and the resmgr uses the default
[`iofunc_unblock_default`](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/r/resmgr_io_funcs_t.html)
with no deferred proposal handler. Adding a pulse handler by itself would
not make synchronous or suspended work preemptible. If a deployment needs a
live-server REPLY deadline, qualify it separately using a bench fixture
that holds one accepted request per route while continuing to dispatch,
honors the kernel unblock request (e.g. [`MsgError(rcvid, -1)`](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/m/msgerror.html)
on the pending receive ID), and measures the returned `ETIMEDOUT` and
elapsed time before a fresh request. No such deadline is established by
this probe.

On the exact integrated build under the deployed secpol policy: use one UID
with five OCBs to check per-UID refusal/recycle, then use distinct authorized
UIDs to occupy 32 slots and verify the 33rd refuses, an existing slot is
readable, and a close lets the rejected OCB retry. Repeat with 64 KiB valid
requests and serialized projections near but no larger than the 4,096-byte
issuance cap. Measure the compact serialized `projection` separately from
the whole reply (which also contains the token and envelope). With a fresh
parked signal, use a Column of five Text children bound to the same
655-byte ASCII string in the data model, then pad the request with JSON
whitespace. Require a projection and token on the retained replies and the
retried write. Run concurrent legitimate drive/admit on both resmgr and
named channel, and legitimate signal posts; verify stale/disconnected and
restart behavior.

Separately, use the same request shape with 350 Text children to exceed the
projection issuance cap while still fitting the request limit. With the
fresh parked signal on both proposal paths, require an `integrity` error
(`could not issue projection token`) and no token. This refusal is not a
successful large-reply stress result. The 256 KiB transport reply cap is
unchanged and is not the target size for a valid issued projection.

Record UID/type layout, native toolchain, binary digest,
configured and measured OS OCB/queue bounds, memory/CPU high-water samples,
latency distributions, refusal and recovery on each path. The production
supervisor (e.g. HAM) must independently detect lost liveness, terminate
and restart the daemon if it cannot resume, and qualify that recovery
budget on the target. From a guest supervisor allowed to inspect, stop,
resume and terminate a **disposable** daemon, run:

```sh
sh docs/hardening/evidence/qnx_timeout_recovery.sh "$DAEMON_PID" /path/to/a2ui-drive
```

If the supervisor is not authorized to propose, insert the image’s
authorized guest launcher and its options before the `a2ui-drive` path.
The launcher must exec the client so the supervisor can terminate its actual
PID. For each route the probe verifies the daemon stopped, uses a 200 ms
kernel deadline, and checks the client after at most one second of wall
polling. It accepts a genuine `ETIMEDOUT` while stopped, or a client
observed in REPLY on that daemon that releases within the two-second resume
window. A reply before resume, a hang after resume, or any other outcome
fails. The first fresh request after resume must also succeed. Cleanup
resumes before waiting for a killed client, and can terminate the disposable
daemon if that does not release the IPC. The guest script has bounded polling;
keep the independent outer watchdog for guest/kernel failure. Record both
route outcomes and the overall exit status; neither a resumed client nor a
watchdog exit demonstrates an IPC deadline. The revised probe still needs a
native rerun.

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

### Historical observations (before the principal-isolation rework)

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

### Integrated Linux principal-isolation run

```sh
sudo -n "$(pyenv which python3)" docs/hardening/evidence/local_availability.py \
  build/ports/a2uid-linux --seconds 5 --guest-uids 1 2 5 65534 --guest-gid 65534
```

On the same host/toolchain, 16 guest processes (four per real Linux UID)
ran active and partial-frame workloads through a dedicated socket. The
fixture drops child credentials with setgid/setuid (no account changes);
the harness, daemon, renderer and signal client use UID 0 **only for the
test**. The fixture verified guest UIDs could not connect to private or
signal sockets and a guest request could not issue for the driver display.
The global ceiling was eight connections, six guest maximum and two
reserved, with a two-connection per-UID quota and 150 ms frame deadline.

| Guest UID | Valid replies | Refusals / timeouts / partial-frame closes |
| ---: | ---: | ---: |
| 1 | 544 | 2,018 |
| 2 | 1,752 | 2,541 |
| 5 | 1,808 | 2,677 |
| 65534 | 296 | 1,986 |

| Legitimate operation | Success / refused or timed out | p50 / p95 / p99 (ms) |
| --- | ---: | --- |
| Drive | 333 / 0 | 1.399 / 4.986 / 6.395 |
| Admit | 333 / 0 | 0.660 / 4.720 / 6.333 |
| Trusted signal ACK | 42 / 0 | 0.239 / 2.844 / 3.902 |

Under load, the renderer observed 108 fresh samples, 88 fail-closed stale
samples (`trustworthy=false, mask=511`) when publishing paused, and 137
fresh samples after publishing resumed. Sampled peaks were 5,264 KiB RSS,
11 daemon threads and guest listen Recv-Q 6; CPU was 19.0% of one core.
First admit after stopping guest load took 15.721 ms. Restart through old
token refusal, fail-closed state and fresh signal recovery took 27.756 ms.

## Regression and mutation checks

The existing CTest suites cover projection lookup/eviction (including
concurrent issue/admit), limit/recycle, partial reads, per-UID/TCP quotas,
renderer reserve, resmgr per-principal/global table saturation, full signal
ACK queue, audit rotation/redaction/queue saturation/write/fsync faults,
and production socket interop. The existing mutation gate exercises the
corresponding negative variants; the signal ACK and failed-rotation
mutants restore the baseline blocking/unbounded behavior. Run:

```sh
cmake -S . -B build && cmake --build build -j8 && ctest --test-dir build --output-on-failure
CMAKE_BUILD_PARALLEL_LEVEL=4 python3 scripts/check-gate-sensitivity.py
```

The sanitizer configurations are the ASan/UBSan and TSan jobs in
`.github/workflows/ci.yml` (TSan runs under `setarch $(uname -m) -R`).
