# Platform abstraction: one policy module, every cockpit OS

Investigation: what binds a2ui-qnx to QNX+AAOS today, and what it costs to
make the safety policy module swappable across safety OSes (QNX, Linux/AGL,
VxWorks) and guests (AAOS, AGL) — the portability story behind the "frontier
option vs Google built-in" pitch.

## Finding: the engine is already portable; the seams are not

Coupling map (measured 2026-12-09, `wc -l`):

| Component | Lines | OS needs | Portable? |
|---|---|---|---|
| core/ (engine) | ~4000 | C++17 STL, mutex, steady_clock | yes, as-is |
| ports/verdict_log | 273 | POSIX file append | yes (Linux/RTOS) |
| qnx/channel_server | 92 | MsgReceive/MsgReply | no (QNX-only) |
| qnx/resmgr_frontend | 293 | resmgr API | no (QNX-only) |
| qnx/drive, probes | 773 | name_open, priorities, ClockCycles | no (tooling) |
| guest client SDKs | ~650 | sockets, JSON | yes (Python + Qt here; Java in aaos-car-libs) |
| signal producers | ~1200 | SocketCAN / vsomeip3 | Linux scaffolds (rule tables + bridges) |

`driveTransaction(requestText, ctx)` (core/endpoint.h) is string-in /
string-out: every seam is already thin framing around it. Third-party is one
MIT file (nlohmann/json, 932K). No exceptions-vs-RTTI audit done yet — flag
for AUTOSAR-style targets, out of scope here.

## The four seams to formalize

- S1 engine embedding (HAVE): core/ + verdict_log + ProjectionRegistry ship
  as `liba2ui_policy` (static lib or source drop). Runs on QNX, Linux/AGL,
  VxWorks RTP, AUTOSAR Adaptive with no code change.
- S2 daemon IPC (QNX-CONCRETE): abstract `runChannelServer` /
  `runResmgrFrontend` behind a "transaction server" interface (one request
  in, one reply out, shaped errors). Backends: QNX (have), Linux
  (Unix-domain socket or vsock), VxWorks (message queues). Byte-identical
  verdicts enforced by the existing corpus/conformance vectors.
- S3 signal intake (GREENFIELD producers): SignalRegistry is the intake;
  producers don't exist. Adapters post from the safety domain only:
  SOME-IP/vSOMEIP, CAN (SocketCAN vs io-can), ADDW. Never from the guest —
  on every platform the vehicle feed must terminate in the safety domain,
  or the trust story collapses.
- S4 guest transport + client SDK (SHIPPED, minus virtio): thin
  framing+timeout clients exist per guest (Java `a2ui-guest-client` for
  AAOS, C++/Qt `ports/guest/qt` for AGL, Python reference); policy never
  lives in the client. virtio-serial per VIRTIO-DESIGN stays future (no
  guest driver in SDP 8.0 on this host).

Probes port too: fault_probe's hammering is transport-agnostic given a
transaction function; jitter_probe needs per-OS clock/priority APIs.

## Assurance tiers (the honest caveat)

Portable code does NOT mean a portable assurance claim. Tier the story:

- T1 separation kernel / hypervisor + safety OS (QNX, VxWorks/Helix-class):
  full "guest compromise cannot bypass" claim.
- T2 hypervisor + Linux safety VM: same architecture, weaker kernel TCB.
- T3 single-OS process isolation (+SELinux/SMACK): policy-out-of-process,
  no bypass-proof claim. Still beats in-process guards, told honestly.

## Distribution options (kept open)

Source drop (today), static lib per target, SDK bundle (engine + guest
client + vectors + conformance runner), OCI image for Linux safety domains.
License posture is clean (Apache-2.0 + MIT JSON).

## Competitive frame

Google built-in is AAOS-only with Google-controlled cards. The portable
guard inverts both: the OEM owns the catalog AND the policy module runs in
the OEM's safety domain on the OEM's OS choice. Portability is the wedge —
one module, every deployment, enforced below whatever the guest is.

## Status (2026-12-09): S1–S4 + S3b shipped, QNX re-verified on Linode

- S1: `a2ui_ports` lib + this doc + docs/WIRE-SCHEMA.md (v1.0 contract).
- S2: Linux UDS drive server + signal intake + `a2uid-linux` daemon; QNX
  channel/resmgr refactored onto the shared limits, error shapes, and
  signal parser. Linode SDP 8.0: daemons + 27/27 cross tests build clean
  (-Werror); QEMU boot verdicts byte-identical to the taped transcript.
  29/29 ctest green on host and Linux (30 with Qt6), incl. ASan+UBSan+TSan.
- S3: intake protocol + `postSignalUpdate` helper + SocketCAN bring-up
  scaffold (`ports/adapters/`, rule table + `can_bridge`, vcan-verified:
  CAN bit flips drive verdicts). DBC mapping + vSOMEIP/ADDW per program.
- S4: portable framing + fd-stream core shipped and tested, plus two
  proven guest SDKs: Python (`ports/guest/python/`, `guest_python_interop`)
  and Qt6 (`ports/guest/qt/`, `guest_qt_interop` + own CI job), each
  driving a live daemon through parked/driving/admit. No Kotlin client
  ships here: the Java `a2ui-guest-client` already covers AAOS/JVM hosts.
- S3b: SOME/IP rule table + `someip_bridge`/`someip_stub` (vsomeip3),
  host-tested mapping, Linode loop e2e PASS (stub events flip drive
  verdicts REFUSE/CONFIRM). vsomeip traps documented in adapters/README.
- Not started: VxWorks shim (needs toolchain), per-OS probe ports.

## Phased plan (remaining)

1. Program signal work: DBC-derived CAN tables and service-catalog SOME/IP
   tables per OEM program (the scaffolds + rule loaders ship; the data is
   per-vehicle). ADDW adapter if a program needs it.
2. VxWorks shim when toolchain access exists; probes ported per OS.
3. Stateful confirm sessions, ASIL scoping memo, AAOS renderer enforcement
   (admit check in the display path).

## Open questions

- Which safety OS + hypervisor do target OEM programs actually run?
- VxWorks toolchain access for the port?
- Who signs/distributes the policy module — Dart SDK or OEM source drop?
- ASIL scope per target (SeoC decomposition per OS, not one certificate)?
