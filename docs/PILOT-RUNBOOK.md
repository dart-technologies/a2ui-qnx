# OEM pilot runbook: adopting a2ui-qnx

Companion to the pilot proposal. Covers bench bring-up through the go/no-go
pack: prerequisites, integration steps, acceptance tests, and support.

## 1. Prerequisites

| Item | Minimum | Notes |
|---|---|---|
| QNX SDP | 8.0 (`com.qnx.qnx800`), `qcc` 12.2 | Verified config; see `scripts/provision-qnx-host.sh` + `images/BOOT-NOTES.md` |
| Target | QNX 8.0 on x86_64 QEMU (TCG OK), or OEM bench/HIL | No KVM required anywhere in the flow |
| Host toolchain | GCC 13+ or Clang, CMake 3.28+, Python 3 + PyYAML | For `core/` + `tests/` builds |
| AAOS guest (phase 1+) | AAOS with a virtio-serial port to the host | See `docs/VIRTIO-DESIGN.md` |
| Distraction signal (phase 2) | ADDW/DMS gaze output, any framing | Adapter maps it to restriction bits (phase-2 work) |

## 2. Integration steps

1. **Build host + target.** `cmake -S . -B build && ctest --test-dir build`
   (expect 29/29 incl. the vector suites), then `make -f qnx/Makefile.qnx`
   under the SDP environment for `a2uid`, `a2ui-drive`, and the 27
   cross-compiled test binaries.
2. **Boot the reference image.** `make -f qnx/Makefile.qnx image` (renders
   `images/x86_64-qemu.bld` from the template, then `mkifs`) + the QEMU
   invocation in `docs/SUBMISSION.md`. The four-beat demo runs at boot;
   compare the serial log against `demo/transcript.txt` ignoring `tMonoNs`.
3. **Run the suites on target.** 25 test binaries + both vector JSON files
   ship in the image under `/proc/boot` (the UDS loopback suites need
   io-sock, absent from the minimal image); `scripts/qnx-itest.py` runs 13
   suites over the serial shell — expect 13/13 PASS, the same verdicts as
   the host. Any divergence is a P0 portability bug — report it, do not
   wave it through.
4. **Wire the guest (phase 1).** Use a shipped thin client — the Java
   `a2ui-guest-client` in aaos-car-libs (AAOS), `ports/guest/python`, or
   `ports/guest/qt` (AGL) — over UDS or the loopback TCP seam, and replay
   the four beats from the guest. Framing + timeouts only, no policy;
   byte-identity with the channel/resmgr verdicts is the acceptance gate.
   The `a2ui` virtio-serial port per `docs/VIRTIO-DESIGN.md` stays future
   work (no guest driver in SDP 8.0 on this host).
5. **Wire the vehicle (phase 2).** Replace the synthesized snapshot with the
   live feed (restriction mask + trust bit per display at minimum; string /
   item / depth budgets when available). Absent budgets behave as 0, which
   sanitises to the conservative fallback — never to unlimited.
6. **Map the displays.** One client instance per display, each with its own
   restriction reader; verify the handoff property (re-project + re-decide,
   never forward) on a driver/passenger pair.

### Operator profiles (flags only — no code default changes)

- **Demo tape.** Image line stays
  `a2uid --verdict-log /tmp/a2ui-verdicts.jsonl --salt @DEMO_SALT@`.
  Binding off. Transcript byte-identical to `demo/transcript.txt`
  (ignoring `tMonoNs`).
- **Pilot.** `--admit-bind-state` on, verdict log at the default
  8 MiB × 3, `--actions` only when the file passes
  `schemas/action-classes-v1.json`.

## 3. Acceptance tests (all must pass for go)

- [ ] 255 TEST() green on host (29 ctest suites, 30 with Qt) AND 25/25
  itest on target, same sources — plus 31/31 on the mutation gate.
- [ ] Byte-identical verdicts across channel, resmgr, and virtio seams on
  the four demo beats.
- [ ] Fault injection: malformed frames, oversize messages, unknown
  components, invented action names, untrusted readings — every one fails
  closed with the service surviving (no crash, no hang, next request served).
- [ ] 24 h soak on target with verdict logging enabled; zero unexplained
  verdict changes for identical inputs.
- [ ] Log stays within `--verdict-log-max-mb` × `--verdict-log-keep`
  (rotation shifts, oldest falls off, no line dropped).
- [ ] A bad `--actions` file exits non-zero before serving anything.
- [ ] With `--admit-bind-state`: a newer issue and an uncovered state
  each admit `superseded-state`; the same state still admits `allow`.
- [ ] End-to-end drive on live signals (phase 2), recorded.

## 4. Verdict log (evidence format)

Each decision appends one JSON line (transport-provided sink in production;
the demo prints to serial):

```json
{"tMonoNs": 305345111, "op": "drive", "surface": "s", "display": "driver",
 "mask": 0, "source": "delivered",
 "decisions": {"route": "ALLOW", "store": "CONFIRM", "search": "ALLOW"}}
```

`invoke` lines carry `action` + `decision` instead of `decisions`; `admit`
lines carry `admit` (`allow` | `unsigned-projection` |
`projection-tampered`); failures carry `error` (the category). A request
that never parses degrades the known fields to `?`/`-1` rather than
dropping the line (see `ports/verdict_log.cc`).

Rotation: past `--verdict-log-max-mb` (default 8) the backups shift by
copy (`PATH.1` newest, `PATH.(keep-1)` falls off; `--verdict-log-keep`,
default 3 files total) and the live file truncates in place, so its
inode is stable across rotations. Rotation never drops the line being
written; only an unwritable disk does.

Keep logs for the soak; they are the replay input for any disputed verdict.

## 5. Security & compliance notes

- All policy input is untrusted by design (agent surfaces, guest frames);
  validation is total: every refusal path is a named test.
- No PII in the verdict log (component ids and action names only); no data
  leaves the vehicle in the reference flow.
- License: Apache-2.0 (`LICENSE`); third-party inventory in `THIRD-PARTY.md`.
- No ASIL claim is made by this package; the ASIL decomposition memo is a
  phase-3 deliverable, not a certificate.

## 6. Known gaps (not pilot-ready until closed)

- Target silicon: proven on QEMU x86_64 (TCG) only; first bench bring-up is
  pilot phase 1, not a prerequisite.
- Hypervisor transport: virtio-serial is designed (`docs/VIRTIO-DESIGN.md`)
  and unbuilt; channel + resmgr are proven, virtio is not.
- Vehicle feed: SocketCAN + SOME/IP bring-up scaffolds shipped
  (`ports/adapters/`, rule tables + `can_bridge` + `someip_bridge`/stub;
  both verified end-to-end on Linux: bus events flip drive verdicts).
  Programs replace the rule tables with their DBC / service-catalog
  mapping; ADDW adapters remain per-program phase-2 work.
- ASIL: no assessment started; the decomposition memo is a phase-3
  deliverable, and nothing here claims a safety level.
- Scale validation: the single-display soak is in the acceptance list; multi-week
  fleet soak and OTA policy update are post-pilot roadmap, not pilot scope.
- Headunit admission: `ProjectionRegistry` (core, unit-tested) proves forged
  bytes admit as `unsigned-projection`, and the `admit` verb is specified
  (docs/WIRE-SCHEMA.md), but the AAOS renderer does not enforce admission
  yet — the renderer check is phase-2 work. Until then, forgery refusal is
  daemon-side only.

## 7. Support during the pilot

- Engineering channel: shared chat with Dart (Michael Chow) + the OEM
  counterpart; target first response one business day for blocks, three for
  questions. Response-time proposal only — confirm in the pilot SOW.
- Bugs against the verdict contract (wrong decision for a logged input) are
  P0 with a same-week fix target; the vectors make every one reproducible.
- Escalation: weekly 30-minute review through go/no-go; the evidence pack is
  the standing agenda.
