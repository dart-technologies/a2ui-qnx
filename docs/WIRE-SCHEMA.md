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
     "classes": {...}, "removed": [...], "token": {"v": 2, "id": "<u64>", "tag": "<64-hex>"}}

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

## Projection admission & action authorization (v2 keyed MAC)

The display path admits only projections the daemon computed, using a 256-bit
keyed BLAKE2b-256 MAC (Monocypher 4.0.2; see
`docs/hardening/CRYPTO-ADMISSION-DESIGN.md` and `core/projection_registry.h`):

- Issue: every `drive` reply from a registry-holding daemon carries
  `"token": {"v": 2, "id": "<u64>", "tag": "<64-lowercase-hex>"}`. The MAC
  authenticates the domain (`a2ui.admit.v2`), protocol version (`2`), token
  id, display name, state-binding metadata (when bound), and verbatim
  projection bytes using little-endian integers and `uint32le` length-prefixed
  fields. Ids ride as decimal strings (the bounded parser caps wire integers
  at int32); tags ride as 64-character lowercase hex strings. The daemon holds
  the 256-bit key per boot; guests never see it. Legacy v1 tokens (missing
  `"v"` or `"v" != 2`) are rejected as `malformed` with no downgrade path.
- Admit check: the renderer sends `{"op": "admit", "token": {"v": 2,
  "id": "<u64>", "tag": "<64-hex>"}, "projection": "<verbatim bytes>",
  "display": "<optional>"}` and gets `{"admit": "allow"}` or
  `{"admit": "unsigned-projection" | "projection-tampered" | "superseded-state"}`.
  The bytes must be forwarded verbatim (substring, never re-encoded); any
  re-serialization, tag mismatch, version mismatch, or display mismatch fails
  as `projection-tampered`. Verification uses constant-time comparison.
- Replay binding (`--admit-bind-state`, mandatory and non-disableable in
  hardened builds via `-DA2UI_HARDENED=ON`): tokens file per display.
  Admission also refuses `superseded-state` when a newer token exists for that
  display, its effective state revision has changed, or the token is at least
  two seconds old by the daemon's monotonic clock. The revision tracks mask,
  trust and effective value limits, including state lost to expiry or
  disconnect; an identical fresh heartbeat does not change it. Park → drive →
  park requires a new token even if nothing was issued while driving. Neither
  revision nor issuance time is sent on the wire.
- Consequential action authorization (`invoke` / `execute`): repeated
  projection admission is idempotent within a token's valid state and 2 s
  window so renderers can repaint without re-driving. Consequential action
  authorization is a separate, globally bounded, strictly single-use policy
  capability: `invoke` on an `ALLOW` or `CONFIRM` decision returns
  `"actionToken": {"v": 2, "id": "<u64>", "nonce": "<32-lowercase-hex>",
  "tag": "<64-lowercase-hex>"}` (refused actions receive no token). The
  executor presents it via
  `{"op": "execute", "display": "...", "action": "...", "actionToken": {...}}`
  and receives `{"execute": "allow" | "confirmation-required" |
  "unsigned-action" | "action-tampered" | "duplicate-action" |
  "superseded-state"}`.
- Confirmation vs policy capability: `actionToken` is a single-use policy
  capability, not proof of driver confirmation and not cross-restart operation
  deduplication. `ALLOW` tokens resolve to `execute: "allow"` once and then
  `duplicate-action`. `CONFIRM` tokens NEVER resolve to `execute: "allow"` over
  the untrusted guest drive seam — `execute` returns `"confirmation-required"`,
  requiring a trusted confirmer/executor to obtain verified driver confirmation
  and enforce operation-level idempotency/deduplication before side effects.
- Renderer rule: render only `allow` projections and execute side effects only
  through a trusted executor after `execute: "allow"` (and verified driver
  confirmation for `CONFIRM` actions). A client that cannot reach the daemon
  fails closed.

Status: daemon-side v2 keyed MAC issuance, `admit`, and single-use `execute`
shipped and tested on Linux/Python/Qt clients; AAOS client upgrade to v2 is
tracked under W5 (R-12). The MAC authenticates projections and action
authorizations to the daemon; transport/daemon authentication is a separate
concern.

## Backend parity rule

Same request + same registry state = byte-identical reply on every
backend. Enforced by tests/test_uds_drive.cc (socket-vs-direct parity on
Linux) and the taped QNX transcript (demo/transcript.txt); new backends
add a parity test before they ship.
