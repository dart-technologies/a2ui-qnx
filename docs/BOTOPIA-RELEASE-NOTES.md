# BOTOPIA Winter Commute — release candidate 1

**Proposed tag:** `botopia-rc.1` on the `a2ui-qnx` `botopia` branch after the release-candidate docs merge and Mike approves. No tag or release has been created.

| Repository | Product snapshot for this candidate |
| --- | --- |
| `a2ui-qnx` | [`72842bd1d719941cab672686cf114f83bdbde3b7`](https://github.com/dart-technologies/a2ui-qnx/commit/72842bd1d719941cab672686cf114f83bdbde3b7) |
| `aaos-car-libs` | [`6f98d694e13675271bfcde28eb6072df0fb4a3e4`](https://github.com/dart-technologies/aaos-car-libs/commit/6f98d694e13675271bfcde28eb6072df0fb4a3e4) |

## What's new

- **Winter Commute in AAOS Host B.** The native demo keeps the driver's preheat choice across park → drive → repark. While driving, the preheat control is pruned and simulated Apply is refused. Host B renders only the projection admitted by the policy service, does not fall back to a local demo on service loss, and rechecks policy on Apply and Confirm.
- **Hardened opt-in state-bound admission.** The policy daemon verifies the token tag, rejects tokens after an effective restriction change (including a same-mask budget change), and limits bound token lifetime to two seconds. A separate operator simulator supplies test signals; the guest does not set vehicle state. The v1 framing and the original QNX hackathon image remain unchanged.
- **Repeatable verification.** The baseline runners record toolchain and test results. A live emulator run exercised Host B against the portable Linux daemon; a separate QNX QEMU run compared the same Winter Commute fixture and refusal cases across Linux framed TCP, QNX channel IPC, and the QNX resource manager. These are separate tests, not a live AAOS-to-QNX demonstration.

## What's pre-existing Dart work

- The [QNX starting commit `786f8864`](https://github.com/dart-technologies/a2ui-qnx/commit/786f8864d4dba689b181ab84c67b1335fd06c6c0) already had the portable policy and projection engine, framed UDS/TCP `drive` / `admit` / `invoke`, projection tokens and opt-in state binding, separate trusted-signal intake, and QNX-native channel and resource-manager adapters.
- The [AAOS vector pin `8c6b4c2`](https://github.com/dart-technologies/aaos-car-libs/commit/8c6b4c2336d2c7235ecec9d59706f8419c899b6b) in [UPSTREAM.md](../UPSTREAM.md) still anchors the existing vendored vectors. It is not the AAOS branch starting point. By the AAOS BOTOPIA starting commit [`22a13c3e`](https://github.com/dart-technologies/aaos-car-libs/commit/22a13c3e8e7a2b0631485a11776ef19570ceaaef), Dart already had the A2UI model and restriction/action policies, agent client and gateway, Host A and native Host B, per-display UXR handling, and the automotive conformance corpus. BOTOPIA added the winter fixture and its Host B policy-service path, not those foundations.

## Evidence and scope

See the [continuous-assurance evidence index and reproduction commands](BOTOPIA-ASSURANCE-EVIDENCE.md) for the merged PRs, CI logs, and recorded Outpost checks. The vehicle signals and Apply action are simulated; results apply to the listed commits and environments. This candidate makes no ASIL or certification claim.

**Demo recording:** See [external artifacts](BOTOPIA-ASSURANCE-EVIDENCE.md#external-artifacts) for the video and verdict log.
