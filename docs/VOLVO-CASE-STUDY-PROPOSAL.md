# Pilot proposal: governed AI surfaces for Volvo Cars

| | |
|---|---|
| To | Volvo Cars — Digital cockpit / Driver experience |
| From | Dart Technologies (Michael Chow) |
| Date | 2026-11-25 |
| Status | Draft for B2B discovery — testing demand, not a commitment |
| Contact | m@dart.art |

## 1. The problem (and why it is urgent now)

Two curves crossed this year. AI assistants are entering the cockpit faster
than any OEM's safety review can follow them: every demo shows what the agent
*proposes*, none governs what the car *allows*. Meanwhile, since July 7 2026,
every new EU registration must carry an Advanced Driver Distraction Warning
(ADDW) gaze-tracking camera — roughly 15 million vehicles a year, processed
locally by law. The industry bought the sensor; nobody has productized what
the car *does* with distraction once it sees it.

Volvo owns safety perception. The OEM that ships AI surfaces that provably
degrade with driver state — and can show the receipts — turns a compliance
cost into the category's sharpest software story.

## 2. The solution: a2ui-qnx

A QNX-native policy service that sits between any AI agent and every vehicle
display. The agent proposes a surface; the car reports its state; the service
returns only what the state allows — plus a verdict per action
(ALLOW / CONFIRM / REFUSE). On the EX90's architecture (Snapdragon 8155
cockpit running AAOS with Google built-in, NVIDIA DRIVE Orin core compute)
it deploys exactly where BlackBerry, Google, and Qualcomm's reference design
says safety software goes: QNX-side, next to the AAOS guest. The agent runs
untrusted in Android; enforcement runs in the safety OS — an Android
compromise cannot bypass the driving UI.

Design properties that matter to a safety case:

- **Fail-closed everywhere.** No trustworthy reading, no dialog at speed, no
  unknown component, no invented action name — every one resolves to the
  safe side, each pinned by a named test.
- **Deterministic and auditable.** Same surface + same snapshot = same
  verdicts, replayable from versioned vectors. The verdict log is
  type-approval evidence, not a black box.
- **Per-display.** Driver, passenger, and rear each get their own policy from
  one engine; handoff re-projects and re-decides instead of forwarding.

## 3. What is proven (not slides)

- Policy + protocol + model ported to portable C++17; **254 tests green on
  Linux and on QEMU** (QNX 8.0, TCG), including replay of 12 upstream
  conformance cases and 18 use-case corpus cases.
- Two QNX-native seams — channel IPC and `/dev/a2ui` resmgr — verified
  **byte-identical** on the same four beats (parked / driving / untrusted /
  resmgr) in QEMU.
- 99-second demo video with TTS narration, built from a real boot transcript
  (available on request; public YouTube link at submission).
- Apache-2.0, documented codelab, versioned test vectors an assessor can rerun.

Honest limits: proven on QEMU, not yet on target silicon; no ASIL assessment
started; vehicle snapshot currently synthesized (vSOMEIP feed designed, not
built). The pilot below exists to close exactly these gaps.

## 4. Pilot proposal (4–6 weeks)

| Phase | Content | Exit |
|---|---|---|
| 1. Bench bring-up (wk 1–2) | `a2uid` on the OEM's QNX target or HIL; AAOS guest client over virtio-serial; wire the ADDW/distraction signal to restriction bits | Same four beats on target hardware |
| 2. Vehicle integration (wk 3–4) | Real snapshot feed (vSOMEIP/CAN vehicle state); per-display mapping incl. cluster strategy | Full trip demo on the bench with live signals |
| 3. Evidence pack (wk 5–6) | Verdict-log format freeze; soak + fault-injection report; ASIL decomposition options memo | Go/no-go pack for a production program |

Success criteria (all must hold): verdict parity across seams on target;
zero fail-open findings in fault injection; end-to-end drive demo on live
signals; evidence pack accepted by the OEM's safety contact as a starting
point (not a certificate).

## 5. What we need from Volvo

- A technical counterpart (cockpit software + a safety-contact intro).
- Bench or HIL access with the Snapdragon/QNX stack, or a target-availability
  timeline we can plan against.
- The distraction-signal interface (ADDW output format) and display
  inventory for one vehicle program.

## 6. Commercial shape (to be discussed, not quoted)

Paid pilot on a fixed fee for phases 1–3, success-gated: a go decision opens
a production-program discussion (license + integration support); a no-go
still leaves Volvo the evidence pack, the vectors, and the Apache-2.0 code.
No per-vehicle figures until the target scope is known.

## Appendix

- Code: `github.com/dart-technologies/a2ui-qnx` (public at submission)
- Upstream: `github.com/dart-technologies/aaos-car-libs`
- Demo video, codelab, architecture, and QNX evidence map: see repo
  (`demo/`, `codelab/`, `docs/SUBMISSION.md`)
