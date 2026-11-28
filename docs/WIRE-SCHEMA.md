# Wire schema v1.0 (guest SDK + adapter contract)

Versioned contract for everyone who talks to the daemon: guest client SDKs
(AAOS Kotlin, AGL Qt/C++) and vehicle-signal adapters (SOME-IP, CAN, ADDW).
Backends MUST NOT extend this without a schema bump.

## Drive transaction (untrusted guest -> daemon)

Framing per transport; payload is always one JSON object, no `snapshot` key
(its presence rejects as malformed outside demo loopback):

    {"surfaceId": "s", "version": "1.0", "catalogId": "automotive",
     "components": [{"id": "...", "component": "Text", ...}],
     "dataModel": {...}, "root": "rootId", "display": "driver"}

Reply (or `{"error": {"category", "message"}}`):

    {"display": ..., "mask": ..., "trustworthy": ..., "source": ...,
     "projection": {...}, "decisions": {id: "ALLOW"|"CONFIRM"|"REFUSE"},
     "classes": {...}, "removed": [...]}

Limits: request 64 KiB, reply 256 KiB, identical error shapes on every
backend (see ports/transaction_server.h). Stream transports frame with u32
big-endian length + bytes (ports/framing.h); check the length against the
cap BEFORE allocating. Client timeout: 250 ms per request (VIRTIO-DESIGN);
on timeout the renderer treats the surface as refused.

## Signal update (safety domain -> daemon)

One JSON object per message (resmgr write, UDS datagram):

    {"display": "driver", "mask": 511, "source": "delivered",
     "maxString": 0, "maxItems": 0, "maxDepth": 0, "maxStalenessMs": 0}

display/mask/source required; source in delivered|disconnected|demo.
Negative masks reject. Cap: 4 KiB each side. UDS senders get "ok\n" or
"error: <reason>\n". Guests never hold this path.

## Projection admission (v1.1 planned; v1.0 has no tokens on the wire)

The display path admits only projections the daemon computed. Planned shape:

- Issue: every `drive` reply carries `"token": {"id": N, "tag": H}` (tag =
  FNV-1a over salt || id || projection bytes; see
  `core/projection_registry.h`). The daemon holds the per-boot salt; guests
  never see it.
- Admit check: the renderer sends `{"op": "admit", "token": {...},
  "projection": {...}}` and gets `{"admit": "allow"}` or `{"admit":
  "unsigned-projection" | "projection-tampered", "reason": ...}`.
- Renderer rule: render only `allow` projections. A renderer that cannot
  reach the daemon fails closed (renders nothing new).

Status: registry + token math shipped and unit-tested; the daemon-side
`admit` verb and the AAOS renderer check are phase-2 work. Until they land,
forgery refusal is daemon-side only (see PILOT-RUNBOOK §6).

## Backend parity rule

Same request + same registry state = byte-identical reply on every
backend. Enforced by tests/test_uds_drive.cc (socket-vs-direct parity on
Linux) and the taped QNX transcript (demo/transcript.txt); new backends
add a parity test before they ship.
