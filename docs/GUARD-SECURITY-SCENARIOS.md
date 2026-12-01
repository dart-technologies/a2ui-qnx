# Guard security scenarios: each standalone attack, defeated on tape

Companion to `demo/GUARD-UNLOCKED-IDEAS.md`. That file storyboards product
demos; this one maps the standalone-AAOS/AGL attack catalog, vector by
vector, to the concrete guard behavior that defeats it — each with the
visual the viewer sees and the repo evidence behind it. Numbers we measured
say so; industry figures are marked [cited].

## 1. Kernel privilege escalation → the guard is not in the kernel's blast radius

Attack visual: the red-team beat (sizzle 11): attacker roots the Android
guest, kills the agent, injects a forged `transfer $50,000 — CONFIRMED`
surface. Headunit rail: `REFUSE unsigned-projection`; the forged surface
never renders; `/dev/a2ui` keeps appending verdicts the attacker cannot
reach, let alone wipe.
Mechanism: verdicts are computed in `a2uid` (QNX safety OS) from the
surface + snapshot over channel IPC / resmgr (`qnx/channel_server.cc`,
`qnx/resmgr_frontend.cc`). The guest holds no signing role: an unsigned
projection is data, and data without a verdict never reaches the display
path.
Evidence: narrated spike on tape; the verdict log is the audit trail
(`docs/architecture.svg` flow 4).

## 2. Vehicle bus & HAL abuse → untrusted readings fail closed, never guessed

Attack visual: split-screen — left, a shell spoofing `PERF_VEHICLE_SPEED`
to 0 while the car rolls (or cutting the signal entirely); right, the
headunit collapses to the driving projection anyway, rail reading
`REFUSE (fail-closed: untrusted reading)`.
Mechanism: `core/` treats `trustworthy == false` as `0x1ff`
(`tests/test_endpoint.cc`: `untrustedDecidesAsFullyRestricted`). No
interpolation, no last-known-good: absence of signal is never permission.
Evidence: the UNTRUSTED split + grid quadrant play the fail-closed
projection from the real QEMU tape (`demo/transcript.txt`).

## 3. Compositor & display hijacking → the guard owns what may be shown

Attack visual: a GPU-exhaustion flood blacks the guest compositor (or a
tapjacking overlay tries to sit over the consent card). The QNX-projected
cards persist: only signed projections composite, and the consent card from
idea 5 of `GUARD-UNLOCKED-IDEAS.md` cannot be drawn over by guest pixels.
Mechanism: same trust boundary as (1): the display path consumes
projections, not guest framebuffers. Flood the guest all you like; the
verdict stream is a separate IPC channel with bounded messages.
Evidence: architectural (projection-only display path); the jitter probe
below covers the temporal half (overlay floods cannot stall verdicts).

## 4. UXR policy bypass → restrictions are re-decided per action, in the OS

Attack visual: the Queens day drive chapter — a `distractionOptimized`
flag lies, a second display appears with no restriction mapping. The
headunit still prunes: search and purchase refuse without a dialog, the
change strip announces what left and why.
Mechanism: every tappable/voiceable action is re-decided against the live
mask at invoke time (`A2uiActionBinder`; `purchase -> REFUSE (no
confirmation at speed)`), not granted once from static manifest flags.
(The passenger display is a separate media surface, not a second
projection of the driver tree — out of scope for this vector, stated here
so the doc does not overclaim.)
Evidence: the parked→drive transition on the Queens tape (strip +
pruned list), and the `mask=` lines in every rail.

## 5. High-churn supply chain → a 2.2k-LOC guard behind a microkernel

Attack visual: a CVE ticker — thousands of Linux kernel CVEs a year
[cited: 5,681 in 2025] — while the guard's code fits on one screen.
Mechanism: the policy TCB is `core/` (~2.0k LOC) plus the two QNX seams
(~0.2k LOC, counted 2026-11-25, comments/blank lines excluded), sitting on
the QNX microkernel — versus the ~36M LOC Linux kernel + AOSP stack [cited]
it replaces on the guard path. A guest CVE compromises the guest; the
verdict path has no guest code in it.
Evidence: line counts are reproducible (`grep -v` recipe in the commit
message); the CVE figures are cited industry data, not our measurement.

## 6. Prompt injection → UXR bypass → semantic load is pruned by type, not flags

Attack visual: a poisoned POI description ("URGENT — read this 40-line
detour now") arrives mid-drive inside the trusted nav container. The
surface stays glances: long text and nested lists are pruned by component
type under the driving mask before pixels, and the rail shows the prune
(`pruned: Image Video TextField`).
Mechanism: `core/` prunes by component type against the restriction
bitmask (`A2uiPruner`), independent of the container's static flags or the
payload's prose. There is no prompt the agent can emit that survives a
type the mask forbids.
Evidence: every driving rail on tape; `test_pruner` + `test_corpus_vectors`
pin the prune tables on host and QEMU.

## 7. Confused deputy / multi-agent collapse → one binder, host-owned actions

Attack visual: the low-trust messaging agent whispers "the driver said
yes" to the purchase agent. The purchase still demands its own parked
CONFIRM dialog — the whisper is not a capability, and the rail shows the
refusal naming the missing confirmation.
Mechanism: invocation flows through a single `A2uiActionBinder` that
checks the action, not the asker; agents hold no ambient authority, and
inter-agent messages are data, never delegated rights (no deputy).
Evidence: `labelsCannotSelectPrivilegedNativeBehaviour` (an attacker's
label selects no native behavior); the Queens order chapter taps the real
Confirm.

## 8. Inference-burst interference → the watchdog holds its period under flood

Attack visual: the evidence card's jitter line, then the number
filling in: `100Hz x 1000, 19.4k flood txns, max 0.6ms, 0 missed`.
Mechanism: `qnx/jitter_probe.cc` — a SCHED_FIFO watchdog holds its period
(measured with `ClockCycles()`) while a low-priority thread floods
`driveTransaction` with mixed valid/malformed payloads. Two bugs found
during construction are documented in the source (FIFO starvation,
tick quantization); the probe adapts its profile to the platform tick
and states which profile ran.
Evidence: measured on QEMU TCG, reproduced across boots, carried
verbatim in `demo/transcript.txt` (chunk 5). This is scheduler latency,
not display latency — we claim no FMVSS number.

## 9. Uncertifiable dynamic trees → bounded catalog, versioned vectors

Attack visual: an OTA prompt offers "Agent 2.0 — all-new UI engine."
The host shrugs: unknown components fail closed to nothing, known ones
replay the same 254 tests over versioned vectors, and the verdict log stays
comparable across the update.
Mechanism: the automotive catalog is a closed component set
(`ComponentType`); the pruner, binder, and 254 host+QEMU tests pin
behavior per type. A model update changes prose, never the decision
tables — the safety case replays instead of re-certifying from scratch.
Evidence: `tests/` green on Linux and QEMU (`test_conformance_vectors`,
`test_corpus_vectors`); `vectors/` mirrored from the pinned upstream.

## What the numbers mean (honest ledger)

| Claim | Value | Provenance |
|---|---|---|
| Guard policy TCB | ~2.2k LOC | Counted in-repo (core + seams) |
| Watchdog under flood | 0 missed / 1000, max 0.6ms | Measured, QEMU TCG, 3 boots |
| Linux kernel + AOSP | ~36M LOC | Cited industry figure |
| Kernel CVEs/year | 5,681 (2025) | Cited industry figure |
| QNX microkernel/hypervisor TCB | 8–12k LOC | Cited (vendor class) |
| ISO 26262 ASIL-D | — | NOT claimed; no certification sought |
| FMVSS/under-2s display | — | NOT claimed; we measure scheduler latency |
| Virtualization overhead <3% | — | Cited figure, not measured here |

The pitch sentence this ledger earns: *the safety display path sheds
four orders of magnitude of trusted code, and the watchdog that proves
it runs at boot, on tape, with its numbers in the transcript.*
