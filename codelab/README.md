# Codelab: Port an Android policy engine to QNX 8.0

> Status: DRAFT, authored 2026-11-25 for the QNX Global Hackathon Best
> Codelab/Tutorial bonus. Steps tagged [TO-VERIFY] await the first SDP boot on
> our build host; host-side code below is the real upstream logic. Submission
> URL for this codelab is this file on GitHub.

## What you'll build

A QNX process that receives a bounded A2UI surface plus a trusted,
display-specific vehicle snapshot over native synchronous IPC, and returns the
allowed projection with action verdicts. Portable C++17 policy in `core/`;
thin QNX seams (channel server, `/dev/a2ui` resource manager) in `qnx/`.

## What you'll learn

- How to isolate portable logic so the same tests run on Linux and QNX.
- How restriction bitmasks compose (no 512-entry table needed).
- How fail-closed defaults survive untrusted readings.
- Where QNX message passing and resource managers sit in a real service.

## What you need

- x86_64 Linux host (Ubuntu 24.04; 4 vCPU / 8 GB RAM — SDP's stated minimum).
- QNX SDP 8.0 (free non-commercial "Everywhere" edition) + ~10 GB disk.
- CMake 3.28+, `qcc`, QEMU with x86_64 system target, git, curl.
- Time: ~3 hours on a first run, ~1 hour to re-run.

## 1. Provision the host [TO-VERIFY on first boot]

Any x86_64 Ubuntu 24.04 box with 8 GB RAM works; ours is a cloud VM. Steps
1–3 plus the SDP install are automated by `scripts/provision-qnx-host.sh`
(fill `.env` from `.env.example` first); what follows is what the script does:

```bash
sudo apt-get update && sudo apt-get install -y \
  qemu-system-x86 qemu-utils build-essential cmake ninja-build \
  git curl ca-certificates
nproc && free -g | head -1 && qemu-system-x86_64 --version | head -1
```

Checkpoint: QEMU prints a version; `free` shows ~8 GB.

## 2. Install SDP 8.0 [TO-VERIFY]

Register at qnx.com (Everywhere edition, free non-commercial), download the
Linux-x86_64 SDP 8.0 installer, and run it per the quickstart. Then:

```bash
source ~/qnx800/qnxsdp-env.sh
qcc --version        # expect the QNX clang/qcc banner, not host gcc
echo $QNX_TARGET     # expect .../qnx800/target/qnx
```

Checkpoint: `qcc` resolves only after sourcing the env script; never put it on
`PATH` permanently — host builds must keep using host gcc.

## 3. Boot QNX in QEMU [TO-VERIFY]

Build the stock x86_64 QEMU IFS per the SDP quickstart, then:

```bash
qemu-system-x86_64 -m 2048 -nographic \
  -drive file=$QNX_TARGET/x86_64/boot/sys/bios.ifs,format=raw,if=ide
# at the QNX shell: pidin | head; uname -a
```

Checkpoint: a QNX shell prompt. Screenshot it — this is the "nothing
QNX-specific can start on a Mac" milestone behind you.

## 4. Isolate the portable logic (the one rule)

Everything under `core/` compiles with **zero QNX headers**. Enforcement is a
one-liner, run in CI and before every commit:

```bash
! grep -rn "sys/neutrino.h\|sys/iofunc.h\|sys/dispatch.h" core/ tests/
```

Why: the policy is pure functions over (surface, mask, trust). If it needs no
platform type, the same test binary replays the same vectors on the Linux host
and on QEMU, and a QNX failure is always a seam failure, never a logic failure.

## 5. Port the catalog enum (complete)

Upstream (`a2ui-model/.../model/ComponentType.java`) is eighteen names spelled
exactly as the A2UI catalog spells them, with a strict resolver: unknown names
return null, never a lenient fallback. The port keeps that contract:

```cpp
// core/component_type.h
#pragma once
#include <cstddef>
#include <optional>
#include <string_view>

namespace a2ui {

enum class ComponentType {
    Text, Image, Icon, Video, AudioPlayer, Row, Column, List,
    Card, Tabs, Modal, Divider, Button, TextField, CheckBox,
    ChoicePicker, Slider, DateTimeInput
};
constexpr std::size_t kComponentCount = 18;

constexpr std::string_view kCatalogNames[kComponentCount] = {
    "Text", "Image", "Icon", "Video", "AudioPlayer", "Row", "Column",
    "List", "Card", "Tabs", "Modal", "Divider", "Button", "TextField",
    "CheckBox", "ChoicePicker", "Slider", "DateTimeInput" };

constexpr std::string_view catalogName(ComponentType t) {
    return kCatalogNames[static_cast<std::size_t>(t)];
}

// nullopt for anything outside the eighteen. Never a fallback.
std::optional<ComponentType> fromCatalogName(std::string_view name);

}  // namespace a2ui
```

```cpp
// core/component_type.cc
#include "component_type.h"

namespace a2ui {

std::optional<ComponentType> fromCatalogName(std::string_view name) {
    for (std::size_t i = 0; i < kComponentCount; ++i) {
        if (kCatalogNames[i] == name) {
            return static_cast<ComponentType>(i);
        }
    }
    return std::nullopt;
}

}  // namespace a2ui
```

Port notes: Java `EnumSet` becomes `std::bitset<18>` at use sites
(`core/restriction_policy.cc`); the `@NonNull/@Nullable` annotations vanish
(`std::optional` carries the nullability); `catalogName()` stays an instance
function so call sites read identically.

Checkpoint: a host test asserts all eighteen round-trip and `"Video "` (note
the space) resolves to nullopt.

## 6. Port the restriction policy (core excerpt)

Upstream (`policy/A2uiRestrictionPolicy.java`) turns a `CarUxRestrictions`
bitmask into the permitted set. Bits compose by intersection; the composite
`0x1ff` short-circuits to the glanceable set. Constants are plain ints copied
from `javap -constants` — copy them again, never invent:

```cpp
// core/restriction_policy.h
#pragma once
#include <bitset>
#include "component_type.h"

namespace a2ui {

constexpr int kBaseline = 0x0;
constexpr int kNoDialpad = 0x1;
constexpr int kNoFiltering = 0x2;
constexpr int kLimitStringLength = 0x4;
constexpr int kNoKeyboard = 0x8;
constexpr int kNoVideo = 0x10;
constexpr int kLimitContent = 0x20;
constexpr int kNoSetup = 0x40;
constexpr int kNoTextMessage = 0x80;
constexpr int kNoVoiceTranscription = 0x100;
constexpr int kFullyRestricted = 0x1ff;

using ComponentSet = std::bitset<kComponentCount>;

ComponentSet allowedComponents(int active);
ComponentSet failClosedComponents();  // NOT derived from allowedComponents():
                                      // the two decisions move independently.
bool allowsListening(int active, bool trustworthy);

}  // namespace a2ui
```

```cpp
// core/restriction_policy.cc (excerpt)
ComponentSet allowedComponents(int active) {
    if ((active & kFullyRestricted) == kFullyRestricted) {
        return glanceable();
    }
    ComponentSet allowed;
    allowed.set();  // the whole catalog, then subtract
    if (active & kNoVideo) {
        // AudioPlayer deliberately survives: audio is not a visual
        // distraction, and muting it is not what this restriction asks for.
        allowed.reset(asIndex(ComponentType::Video));
    }
    if (active & kNoKeyboard) {
        allowed.reset(asIndex(ComponentType::TextField));
        allowed.reset(asIndex(ComponentType::DateTimeInput));
    }
    if (active & kNoFiltering) {
        allowed.reset(asIndex(ComponentType::TextField));
        allowed.reset(asIndex(ComponentType::ChoicePicker));
    }
    if (active & kNoSetup) {
        allowed.reset(asIndex(ComponentType::TextField));
        allowed.reset(asIndex(ComponentType::CheckBox));
        allowed.reset(asIndex(ComponentType::ChoicePicker));
        allowed.reset(asIndex(ComponentType::Slider));
        allowed.reset(asIndex(ComponentType::DateTimeInput));
    }
    if (active & kLimitContent) {
        // List survives as a container: LIMIT_CONTENT bounds its length,
        // which pruning cannot express.
        allowed.reset(asIndex(ComponentType::Video));
        allowed.reset(asIndex(ComponentType::Tabs));
        allowed.reset(asIndex(ComponentType::Modal));
    }
    return allowed;
}
```

Port notes: `EnumSet.copyOf(FULL_CATALOG)` + `remove` becomes `set()` +
`reset`; `Collections.unmodifiableSet` becomes return-by-value (the caller gets
a copy either way). Keep the comments — they record decisions a re-reader
cannot re-derive.

Checkpoint: replicate `A2uiRestrictionPolicyTest` pin-for-pin, including "a
never-delivered reading is byte-identical to BASELINE", which is why
`allowsListening` takes `trustworthy`.

## 7. Port action decisions (contract)

Upstream (`policy/A2uiActionPolicy.java`) classifies then decides. Keep the
three decisions and the two fail-closed rules: (1) under restriction there is
no confirmation, only refusal — a dialog at speed doubles the glances;
(2) unrecognised action names are consequential, never safe, or any invented
name bypasses the policy; the agent's declared class can only upgrade, never
downgrade.

```cpp
enum class Decision { Allow, Confirm, Refuse };  // Confirm only when unrestricted
enum class ActionClass { Safe, Navigation, TextEntry, Consequential, Destructive };

ActionClass classify(std::string_view name,
                     std::optional<ActionClass> agentDeclared);
Decision decide(ActionClass cls, int active, bool trustworthy);
```

Checkpoint: `decide(Safe, 0x1ff, true) == Allow`;
`decide(Consequential, 0x0, true) == Confirm`;
`decide(Consequential, 0x0, false) == Refuse`.

## 8. Test on the host

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build && ctest --test-dir build --output-on-failure
```

Every test replays a vendored vector (`vectors/`): the conformance YAML's
per-level prune cases, the corpus export, the gateway schema. The same
`ctest` binary is later rebuilt with the QNX toolchain — same vectors, same
assertions, different platform.

Checkpoint: green on Linux with zero QNX headers in `core/` (step 4's grep).

## 9. Add the channel server [TO-VERIFY]

Thin adapter only: `ChannelCreate`, a `MsgReceive` loop, `MsgReply` with the
projection + verdicts. No policy code here — it calls into `core/`. Compile
with the QNX toolchain (`cmake -DCMAKE_TOOLCHAIN_FILE=...` per the SDP docs).

Checkpoint: client sends the parked snapshot, gets 5/5 + CONFIRM/CONFIRM/ALLOW.

## 10. Add the `/dev/a2ui` frontend [TO-VERIFY]

`resmgr_attach` presenting the same contract as a device node, so shell
pipelines can drive verdicts. Same `core/` calls as step 9; the video shows
both seams returning identical verdicts for the same input.

Checkpoint: `--via /dev/a2ui` output is byte-identical to the channel output.

## 11. Build the image and run the demo [TO-VERIFY]

Write the mkifs buildfile (`images/`), build the IFS, boot it in QEMU, and
replay `demo/VIDEO-SCRIPT.md` over the serial console. Record it in one take.

Checkpoint: the tape matches the script's transcript; total under 3:00.

## 12. What breaks (field notes — fill during the port)

- `qcc` strictness vs host gcc: record every new warning-as-error here.
- JSON on target: decide between a vendored single-header parser and the
  SDP-shipped option; record binary-size cost either way.
- Serial-console pacing: note the actual beats-per-minute the console sustains.

## Cleanup

No host state beyond the VM (delete it when the sprint ends) and this repo.
The codelab itself is the durable artifact: link it from the Devpost
submission's codelab field.
