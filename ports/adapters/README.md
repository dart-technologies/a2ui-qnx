# Vehicle-signal adapters (bring-up scaffolds)

Both adapters translate one vehicle-bus idiom into signal-intake posts.
Rule tables are program data (replace with DBC / service-catalog mapping);
the socket loops and change suppression stay.

## CAN (`can_map` + `can_bridge`, Linux + SocketCAN)

```sh
modprobe vcan && ip link add dev vcan0 type vcan && ip link set vcan0 up
can_bridge --can vcan0 --rules rules.json --signal-dev /tmp/sig.sock
```

`rules.json`: `{"rules": [{"display": "driver", "id": 416, "byte": 1,
"bits": 4, "set": 511, "clear": 0}]}` — bit set → mask 511, else 0, posted
on change only, plus a `--refresh-ms` re-post (default 5 s) so a daemon
restart recovers without waiting for the next bus change. A kernel
`CAN_RAW_FILTER` from the rule ids keeps unrelated bus traffic from
waking the loop. Verified on Linux with vcan (frame bit flips drive
verdicts); rule table unit-tested on all hosts (`test_can_map`).

Rule power (both adapters): every rule matching one frame/event ORs its
output into the first matching display's mask (bit decomposition across
bytes); bytes address 0..63 (CAN-FD enabled; classic 16-byte and FD
72-byte reads told apart by size); a rule may carry
`{"threshold": {"offset", "width" 1|2, "ge"}}` instead of (or ANDed with)
a bit test — big-endian u8/u16 compared `>= ge`.

## SOME/IP (`someip_map` + `someip_bridge`, Linux + vsomeip3)

```sh
VSOMEIP_CONFIGURATION=bridge-vsomeip.json someip_bridge \
    --rules someip-rules.json --signal-dev /tmp/sig.sock
VSOMEIP_CONFIGURATION=stub-vsomeip.json someip_stub \
    --service 0x1234 --instance 0x5678 --eventgroup 1 --event 0x8001
```

Rules add `service`/`instance`/`eventgroup`/`event` (0–65535) to the same
byte/bits/set/clear shape. Needs libvsomeip3 (pkg-config `vsomeip3`;
`/usr/local/lib/pkgconfig` may need `PKG_CONFIG_PATH`); without it the
binaries skip but `test_someip_map` still runs. The stub alternates the
motion bit every 2 s for loop verification. Like the CAN bridge, posts
go out on change plus a `--refresh-ms` re-post, and a service going
unavailable posts `disconnected` (fail-closed) instead of leaving a
stale delivered reading behind.

Three vsomeip traps, learned the hard way (2026-11-28):

- Offer events before their service (`offer_event` then `offer_service`);
  the reverse logs `register_event ... after its service` and notifies die.
- `subscribe(svc, inst, eg, major, event)` — the 4th arg is the major
  version (`ANY_MAJOR`), not the event; passing the event id there silently
  subscribes to a nonexistent version.
- A subscribe issued before the offer is lost: subscribe from the
  availability callback (registered before `start()`), deduped across
  flaps. Stale routing managers squat the bus — `pkill -x` strays between
  runs (never `pkill -f` over ssh: it matches its own command line).
