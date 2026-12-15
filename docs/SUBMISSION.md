# Submission package (Devpost, due Dec 15 2026 2pm EST)

## Category

Automotive & Mobility (decided 2026-11-25 per `docs/CATEGORY-STRATEGY.md`:
the video lands as a product story — one Queens Center trip, parked →
driving — and the why-QNX sentence is the jitter probe, not hand-waving).

## Title

Dart Automotive A2UI Policy Runtime

## Tagline

AI proposes. The vehicle decides.

## Description (paste-ready draft)

### Inspiration

As automakers transition from software-defined vehicles (SDVs) to AI-defined
vehicles (AIDVs), generative interfaces can replace rigid, predefined screens
with experiences composed around driver intent. But probabilistic AI should
not determine its own operating boundaries.

### What it does

Dart Automotive A2UI Policy Runtime separates AI-generated interfaces from
deterministic policy enforcement on QNX 8.0.

AI proposes. The vehicle decides.

Our generative concierge demonstrates a journey from Hudson Yards to Queens
Center. While parked, the driver can explore destinations, entertainment and
ordering. While driving, restricted components disappear and prohibited
actions are refused. Missing or untrusted vehicle-state readings trigger
restrictive defaults.

### How we built it

We ported Dart's Android Automotive A2UI policy engine to portable C++17 and
implemented a native QNX service with synchronous message passing and a
resource-manager interface. Both interfaces execute the same policy engine.

### Accomplishments

- 255 registered C++ test cases passing across 29 host CTest suites.
- Native QNX execution and equivalent policy verdicts across both IPC interfaces.
- A 100 Hz watchdog recorded zero missed 5 ms deadlines while the policy
  engine processed 19,032 transactions in a QEMU stress test.
- An Apache-2.0 reference implementation and reproducible codelab.

### What's next

Extend this reusable policy infrastructure across automotive platforms,
integrate trusted vehicle signals, and continuously evaluate AI models
against consistent automotive requirements.

Our goal is to help OEMs reduce duplicated engineering and validation effort
while retaining control over increasingly intelligent cockpit experiences.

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
- [ ] Upload the final sizzle cut (`demo/a2ui-qnx-sizzle-v11.mp4`, ~86 s,
  one continuous voice, captions in `demo/captions.srt`) to YouTube as
  public; paste the link (video must stay up through judging, end of Jan
  2027). The v11 renderer and its lineage live on the sprint/oem-showcase
  branch; v4 (163.4 s) remains the in-repo fallback (`render-sizzle-v4.py`).
- [ ] Submit the Devpost form with the text above + category + links.
- [ ] Keep the repo + video available, free of charge, until judging ends.
