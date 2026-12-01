# VIRTIO transport spike: AAOS guest to a2uid

Status: design spike (no code yet). Recon 2026-11-28: SDP 8.0 ships no
virtio-serial guest driver (only devr-virtio.so, block-oriented) and no
hypervisor SDK on the build host, so neither end is implementable or
testable here. Unblocks on a QNX Hypervisor bench (production direction)
or a guest-driver project. Meanwhile the TCP demo seam + UDS carry the
same framed contract for harnesses. Goal: carry the drive contract between an
AAOS guest VM and the QNX host on a hypervisor cockpit (e.g. Snapdragon,
per the BlackBerry/Google/Qualcomm QNX Hypervisor + VIRTIO reference design
for virtualizing AAOS), with byte-identical verdicts to the channel and
resmgr seams.

## Decision

**virtio-serial**, one control port (`a2ui`), length-prefixed JSON frames
(u32 big-endian length + UTF-8 JSON bytes, 64 KiB cap — the same limits as
the channel seam). Rationale:

- virtio-serial is the reference design's control-plane idiom and exists on
  every QNX Hypervisor + Android guest bringup; no new virtio device work.
- Length prefixing (not NUL termination) survives binary-safe transports and
  matches how the guest client will frame anyway.
- The wire JSON is byte-for-byte the endpoint contract (`core/endpoint.h`):
  no translation layer, so the parity test below is exact.

Rejected: vsock (nicer sockets, but needs CID allocation + guest/host vsock
drivers the reference design does not guarantee); shared-memory ring (fastest,
but overkill for kilobyte-scale verdict traffic and the hardest to validate).

## Architecture

```
AAOS guest (untrusted)                QNX host (trusted)
─────────────────────                 ──────────────────
A2UI agent surface ─── a2ui-virtio client (new, thin) ── virtio-serial ──┐
                         framing + timeouts only, no policy              │
                                                                         ▼
                                                             a2uid virtio
                                                             backend thread
                                                             → driveTransaction()
                                                                  │
                                             verdicts ──────────────┘

Vehicle state NEVER crosses this port: restriction readings arrive over the
trusted signal plane (`/dev/a2ui_signals`, same SignalRegistry the other
seams resolve). A guest frame carrying `snapshot` is rejected as malformed.
```

The backend thread joins the same process as the channel and resmgr seams;
all three call `driveTransaction()` and share its validation. The guest is
untrusted input: malformed frames fail closed exactly like malformed channel
messages.

## Interface contract

- Port name: `a2ui`. One outstanding request per open (same transaction
  semantics as `/dev/a2ui`); concurrent displays use separate opens.
- Request: u32be length + request JSON (`surfaceId`, `version`, `catalogId`,
  `components`, `dataModel`, `root`, `display`). No `snapshot` key: its
  presence rejects (demo loopback is a daemon flag, never a guest right).
- Reply: u32be length + response JSON (`display`, `mask`, `trustworthy`,
  `source`, `projection`, `decisions`, `classes`, `removed`, optional
  `token` when the daemon holds a projection registry) or
  `{"error": {"category", "message"}}`.
- Timeouts (client-side): 250 ms per request; on timeout the renderer treats
  the surface as untrusted (fail closed) and retries on the next signal.

## AAOS guest client (new, small)

A thin Kotlin/Java module against the repo's `a2ui-model` types: builds the
surface-only request for its display, frames it, and parses the reply. No
policy code and no state reporting (policy and state stay QNX-side — that
is the point). Integration notes for the OEM:

- Needs an SELinux rule for the virtio-serial port node (standard
  `allow appdomain` addition; file it with the BSP).
- Display routing rides the top-level `display` field; one client instance
  per display.

## Validation plan

1. Loopback parity on Linux: virtio-serial emulation is unavailable, so the
   first harness runs the *framing* over a pipe pair and asserts request/response
   bytes equal the channel seam's for the recorded demo trace.
2. Byte-identical verdict parity: one new test replays the four demo beats
   through all three seams and diffs the verdict maps (extends the resmgr
   byte-identity check already proven in QEMU).
3. Hypervisor staging (needs OEM bench): guest client against host `a2uid`
   over real virtio-serial; soak 24 h with verdict logging; inject malformed
   frames and confirm fail-closed + service survival.

## Open questions (for the pilot, not the spike)

- Port numbering/naming conventions on the OEM's hypervisor config.
- Whether verdict latency needs a percentile SLO (expected: sub-millisecond
  host-side; measure, don't assume).
- ASIL decomposition: which side of the hypervisor boundary the policy
  engine is assessed in (requirements work, not code).
