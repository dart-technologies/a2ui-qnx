# Submission package (Devpost, due Dec 15 2026 2pm EST)

## Category

Automotive & Mobility (decided 2026-11-25 per `docs/CATEGORY-STRATEGY.md`:
the video lands as a product story — one Queens Center trip, parked →
driving — and the why-QNX sentence is the jitter probe, not hand-waving).

## Title

a2ui-qnx: the AI concierge your safety OS approves

## Tagline

An in-vehicle AI concierge for the Queens Center run — every surface and
action decided by a fail-closed policy service on QNX 8.0.

## Description (paste-ready draft)

An agent proposes an interface. The car reports its state. a2ui-qnx returns
only what the state allows — over native QNX IPC, enforced below the
hypervisor trust boundary where a compromised Android guest cannot bypass it.

The product is a complete concierge trip: parked at Hudson Yards, the driver
searches Queens Center, previews the pickup route, and confirms an
order-ahead; rolling, discovery and purchase refuse without a dialog while
the route stays glanceable; an untrusted vehicle reading fails closed to the
same restricted projection. Every place on screen is real (Queens Center and
Queens Place, Elmhurst — no merchant brands); the route and order stay marked
DEMO.

Under the hood is a port of Dart's working AAOS A2UI policy layer to
portable C++17 with zero QNX headers in `core/`, fronted by two thin
QNX-native seams: a channel server (`name_attach` + `MsgReceive`/`MsgReply`)
and a resource-manager frontend (`/dev/a2ui`). The submission baseline has
254 tests, including vendored vector replay on Linux; QEMU runs a selected
subset of suites.[^test-count] A boot-time jitter
probe floods the engine with ~19k mixed transactions while a SCHED_FIFO
watchdog holds 100Hz with 0 missed 5ms deadlines on QEMU TCG.

[^test-count]: The 254 baseline cases are `TEST()` registrations across C++ CTest binaries at `786f886`, including the vector-runner tests (12 conformance and 18 corpus fixtures). On `botopia`, 258 cases are registered across 27 C++ binaries; host CTest reports 30 entries. On QEMU, `scripts/qnx-itest.py --endpoint` runs 13 selected suites plus `test_endpoint`, not all binaries.

Upstream: `github.com/dart-technologies/aaos-car-libs` (referenced by URL and
commit pin in UPSTREAM.md; this repo was created in-period and is not a fork).

## Build & run instructions (paste-ready)

- QNX version: SDP 8.0 (`com.qnx.qnx800` 8.0.0.00141). Target: QEMU x86_64
  (TCG is fine; no KVM needed). Toolchain: `qcc` 12.2.0 (`-Vgcc_ntox86_64`).
- Host build: `cmake -S . -B build && cmake --build build && ctest
  --test-dir build` (GCC/Clang, Python 3 + PyYAML for the vector export).
- Target build: `source ~/qnx800/qnxsdp-env.sh && cd qnx && make -f
  Makefile.qnx tests` (the Makefile assumes `qnx/` as cwd; `tests` is
  required, not optional — `mkifs` fails when the 25 suite binaries are
  absent, e.g. right after `make clean`).
- Image: `make -f qnx/Makefile.qnx image` (renders `images/x86_64-qemu.bld`
  from the template with a fresh demo salt, then `mkifs`); boot:
  `qemu-system-x86_64 -cpu max -smp 1 -m 2048 -display none -kernel
  images/x86_64-qemu.ifs -serial file:boot.log`. The four-beat demo plus the
  jitter probe run at boot; the transcript is `demo/transcript.txt` verbatim
  (video rails play the four beats; the probe chunk is cited on the
  evidence card).
- No keys needed: the build, boot, demo, and probe run fully offline. The
  only paid service in the repo is ElevenLabs narration for the sizzle
  video (dev-only; cached MP3s are gitignored build artifacts).

## Evidence map (QNX use)

| Claim | Evidence |
|---|---|
| Builds for QNX 8.0 | `qnx/Makefile.qnx` (`qcc`), `images/x86_64-qemu.bld`, this section |
| Runs on QNX (QEMU x86_64) | Video splits + grid + resmgr; `demo/transcript.txt`; `images/boot-transcript.txt` |
| RT isolation under AI load | `qnx/jitter_probe.cc`: FIFO watchdog vs flood; 0 missed, on the evidence card |
| Split trust boundary | `core/signal_registry.*`: guest sends surfaces only; state resolves from `/dev/a2ui_signals`; client snapshots reject by default |
| Audit trail + policy queries | `ports/verdict_log.*` (JSONL, fsync/line, dumped on tape); `invoke` verb answers decisions without a surface |
| Native message passing | `qnx/channel_server.cc`: `name_attach`, `MsgReceive`, `MsgReply` |
| Resource manager | `qnx/resmgr_frontend.cc`: `resmgr_attach` as `/dev/a2ui` |
| Portable policy | `core/`: restriction bitmask, GLANCEABLE set, ALLOW/CONFIRM/REFUSE |
| Tests replay upstream vectors | `tests/`: conformance YAML (12 cases) + corpus (18 cases), host and QEMU |
| Upstream reference | UPSTREAM.md pin + URL (never a fork) |

## Bonus entries

- Best Codelab/Tutorial: `codelab/README.md` (this repo's URL + path).
- Best Use of QNX-specific Technologies: automatic with the submission (both
  seams are the entry's core; say so in the description).

## Human checklist (only the owner can do these)

- [ ] Flip this repo to public (Settings → Change visibility) and confirm the
  Apache-2.0 license shows in About.
- [ ] Upload `demo/a2ui-qnx-sizzle-v4.mp4` (163.4 s) to YouTube as public;
  paste the link (video must stay up through judging, end of Jan 2027).
- [ ] Submit the Devpost form with the text above + category + links.
- [ ] Keep the repo + video available, free of charge, until judging ends.
