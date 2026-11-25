# Submission package (Devpost, due Dec 15 2026 2pm EST)

## Category

Open-Source Contribution & Ports (default per `docs/CATEGORY-STRATEGY.md`;
revisit on submission day against the decision rule there).

## Title

a2ui-qnx: a QNX-native A2UI policy service

## Tagline

Fail-closed AI interface policy for the software-defined vehicle, ported from
Android to QNX 8.0 with reusable versioned tests.

## Description (paste-ready draft)

An agent proposes an interface. The car reports its state. a2ui-qnx returns
only what the state allows — over native QNX IPC.

This is a port of Dart's working AAOS A2UI policy layer (restriction
bitmasks, action verdicts, surface pruning) to portable C++17 with zero QNX
headers in `core/`, fronted by two thin QNX-native seams: a channel server
(`name_attach` + `MsgReceive`/`MsgReply`) and a resource-manager frontend
(`/dev/a2ui`). The same 107 tests replay the same vendored vectors on the
Linux host and on QEMU. The demo drives a real cross-borough concierge trip
(Hudson Yards to the Queens Center Samsung store — every venue verified):
parked, the surface projects whole; driving, it degrades to glances and
consequential actions refuse without a dialog; an untrusted reading fails
closed.

Upstream: `github.com/dart-technologies/aaos-car-libs` (referenced by URL and
commit pin in UPSTREAM.md; this repo was created in-period and is not a fork).

## Build & run instructions (paste-ready)

- QNX version: SDP 8.0 (`com.qnx.qnx800` 8.0.0.00141). Target: QEMU x86_64
  (TCG is fine; no KVM needed). Toolchain: `qcc` 12.2.0 (`-Vgcc_ntox86_64`).
- Host build: `cmake -S . -B build && cmake --build build && ctest
  --test-dir build` (GCC/Clang, Python 3 + PyYAML for the vector export).
- Target build: `source ~/qnx800/qnxsdp-env.sh && make -f qnx/Makefile.qnx`
  (also `make -f Makefile.qnx tests` for the cross-compiled suites).
- Image: `mkifs images/x86_64-qemu.bld images/x86_64-qemu.ifs`; boot:
  `qemu-system-x86_64 -cpu max -smp 1 -m 2048 -display none -kernel
  images/x86_64-qemu.ifs -serial file:boot.log`. The four-beat demo runs at
  boot; the transcript is `demo/transcript.txt` verbatim.

## Evidence map (QNX use)

| Claim | Evidence |
|---|---|
| Builds for QNX 8.0 | `qnx/Makefile.qnx` (`qcc`), `images/x86_64-qemu.bld`, this section |
| Runs on QNX (QEMU x86_64) | Video 0:30–2:20; `demo/transcript.txt`; `images/boot-transcript.txt` |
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
- [ ] Upload `demo/a2ui-qnx-demo.mp4` (99 s) to YouTube as public; paste the
  link (video must stay up through judging, end of Jan 2027).
- [ ] Submit the Devpost form with the text above + category + links.
- [ ] Keep the repo + video available, free of charge, until judging ends.
