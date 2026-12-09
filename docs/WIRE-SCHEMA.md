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
     "classes": {...}, "removed": [...], "token": {"id", "tag"}}

(`token` only when the daemon holds a projection registry; see Projection
admission below.)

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
Negative masks reject. Shape is closed: unknown keys reject (a typo'd
budget must fail loudly, not parse as uncapped). maxStalenessMs 0 takes
the 30 s default expiry — there is no never-expires reading, so a dead
signal source fails closed within seconds. Cap: 4 KiB each side. UDS
senders get "ok\n" or "error: <reason>\n". Guests never hold this path.

## Projection admission (shipped; renderer enforcement is phase-2)

The display path admits only projections the daemon computed:

- Issue: every `drive` reply from a registry-holding daemon carries
  `"token": {"id": "<u64>", "tag": "<u64>"}` (tag = FNV-1a over salt ||
  id || projection bytes; see `core/projection_registry.h`). Ids/tags ride
  as decimal strings: the bounded parser caps wire integers at int32, and
  JSON numbers lose u64 precision in several renderer languages. The daemon
  holds the salt (per-boot urandom, or operator-fed `--salt` where no
  CSPRNG exists); guests never see it.
- Admit check: the renderer sends `{"op": "admit", "token": {...},
  "projection": "<verbatim bytes>"}` and gets `{"admit": "allow"}` or
  `{"admit": "unsigned-projection" | "projection-tampered"}` — plus
  `"superseded-state"`, but only when the daemon runs with
  `--admit-bind-state`. The bytes must be forwarded verbatim (substring,
  never re-encoded); any re-serialization fails as tampered.
- Replay binding (`--admit-bind-state`, off by default): tokens file per
  display (one display's churn cannot evict another's), and admission
  also refuses `superseded-state` when a newer token exists for the
  display or the display's live state is no longer covered by the
  issuance state (current must be a subset-or-equal of issued;
  untrusted counts as fully restricted). A parked dialog replayed at
  speed refuses; a pruned projection shown parked still allows.
- Renderer rule: render only `allow` projections. A renderer that cannot
  reach the daemon fails closed (renders nothing new).

Status: daemon-side issuance + `admit` verb shipped, unit-tested, and
fault-probed on both QNX seams; the AAOS renderer check is phase-2 work.
Until it lands, forgery refusal is daemon-side only (see PILOT-RUNBOOK §6).
Known residual: with the flag off (the default), a token replayed with
its genuine bytes re-shows an old real screen — never a forgery, but
possibly a stale state. `--admit-bind-state` closes the state-replay
half (newer issues and uncovered states refuse as `superseded-state`);
what remains is same-state replay inside the window, for which
sessions/nonces are the future fix. The tag function stays FNV-1a.

## Backend parity rule

Same request + same registry state = byte-identical reply on every
backend. Enforced by tests/test_uds_drive.cc (socket-vs-direct parity on
Linux) and the taped QNX transcript (demo/transcript.txt); new backends
add a parity test before they ship.
