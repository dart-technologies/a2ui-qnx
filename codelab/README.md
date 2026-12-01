# Codelab: Port an Android policy engine to QNX 8.0

> Status: FINAL, verified end to end 2026-11-25 for the QNX Global Hackathon
> Best Codelab/Tutorial bonus. Every step below ran for real: host provision,
> SDP install, multiboot QEMU boot, the C++ port (225 tests green on Linux
> and QEMU), both IPC seams, and the demo drive. Submission URL for this
> codelab is this file on GitHub.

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

## 1. Provision the host (verified)

Any x86_64 Ubuntu 24.04 box with 8 GB RAM works; ours is a cloud VM (4 vCPU,
8 GB, no nested virt — QEMU runs TCG, which is fine throughout). Steps 1–3
plus the SDP install are automated by `scripts/provision-qnx-host.sh` (fill
`.env` from `.env.example` first; first green run 2026-11-25); what follows
is what the script does:

```bash
sudo apt-get update && sudo apt-get install -y \
  qemu-system-x86 qemu-utils build-essential cmake ninja-build \
  git curl ca-certificates
nproc && free -g | head -1 && qemu-system-x86_64 --version | head -1
```

Checkpoint: QEMU prints a version; `free` shows ~8 GB.

## 2. Install SDP 8.0 (verified: `com.qnx.qnx800` 8.0.0.00141, `qcc` 12.2.0)

Register at qnx.com (Everywhere edition, free non-commercial), download the
Linux-x86_64 SDP 8.0 installer, and run it per the quickstart. Then:

```bash
source ~/qnx800/qnxsdp-env.sh
qcc --version        # expect the QNX clang/qcc banner, not host gcc
echo $QNX_TARGET     # expect .../qnx800/target/qnx
```

Checkpoint: `qcc` resolves only after sourcing the env script; never put it on
`PATH` permanently — host builds must keep using host gcc.

## 3. Boot QNX in QEMU (verified, ~1 minute under TCG)

Skip the stock-IFS detour: there is no prebuilt BIOS image in base SDP, and
the `mkqnximage` disk hangs its bootloader under TCG (see
`images/BOOT-NOTES.md` for the full attempt log). Instead build the minimal
multiboot image in `images/x86_64-qemu.bld` and boot it directly:

```bash
mkifs images/x86_64-qemu.bld images/x86_64-qemu.ifs
qemu-system-x86_64 -cpu max -smp 1 -m 2048 -display none \
  -kernel images/x86_64-qemu.ifs -serial file:boot.log
# boot.log ends with: serial console up / #  (full tape: images/boot-transcript.txt)
```

The three load-bearing details (each cost us a boot cycle): the buildfile
says `[virtual=x86_64,multiboot]` (a `bios` image hangs at "Booting from
ROM"), `startup-x86 -D 8250` aims the debug channel at COM1, and QEMU gets
`-cpu max`. Checkpoint: a `#` prompt on serial — the "nothing QNX-specific
can start on a Mac" milestone behind you.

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
Ours: 225 cases across 26 binaries, `-Wall -Wextra -Werror`, GCC 13.

## 9. Add the channel server (verified: `qnx/channel_server.cc`)

Thin adapter only: `name_attach("a2ui")`, a `MsgReceive` loop, `MsgReply` with
the projection + verdicts. No policy code here — it calls into `core/`. Two
details that bite: `MsgSend` returns the *status*, not a byte count, so the
server NUL-terminates replies and the client reads to the terminator; and
oversize messages are refused, never truncated (64 KiB cap).

Checkpoint: client sends the parked snapshot, gets the full projection with
CONFIRM/CONFIRM/ALLOW. Ours prints it; see `demo/transcript.txt`.

## 10. Add the `/dev/a2ui` frontend (verified: `qnx/resmgr_frontend.cc`)

`resmgr_attach` presenting the same contract as a device node, so shell
pipelines can drive verdicts. Same `core/` calls as step 9; the video shows
both seams returning identical verdicts for the same input. Three more details
that bite (all observed): the reply *status* carries the byte count for both
`_IO_READ` and `_IO_WRITE` (EOK + data reads back as zero bytes);
`iofunc_*_verify` reports EOK but zeroes `nbytes` on a char device (take the
count from the wire message instead); and a write advances the OCB offset, so
a fresh reply must reset it to zero before the first read.

Checkpoint: `--via /dev/a2ui` output is byte-identical to the channel output.

## 11. Build the image and run the demo (verified)

`images/x86_64-qemu.bld.in` renders the demo image: service, drive client,
jitter probe, 24 test binaries, and the vector JSON, with the four-beat
drive plus the RT isolation probe baked into the startup script. Build
from `qnx/` with plain `make -f Makefile.qnx` (`qcc`, not CMake — full
control over the
cross invocation; the Makefile assumes `qnx/` as cwd), assemble with `mkifs`
from the repo root, boot with the step-3 command. Replay
`demo/VIDEO-SCRIPT.md` over the serial console; ours is `demo/transcript.txt`
verbatim, with the `jitter_probe` chunk after the four beats (100Hz x 1000,
~19k flood transactions, max 0.6ms, 0 missed on TCG). Guest requests carry
no vehicle state: each beat posts its reading to `/dev/a2ui_signals` first
(`core/signal_registry.*`), and client snapshots reject by default.

Checkpoint: the tape matches the script's transcript; total under 3:00. Ours
renders to 163.4 seconds (see `demo/render-sizzle-v4.py`).

## 12. What breaks (field notes, filled during the port)

- Never name a header `strings.h`: with `-Icore` on the path it hijacks
  POSIX `<strings.h>` from inside glibc's `extern "C"` block, silently giving
  your functions C linkage (hours of link errors; ours is `text_util.h` now).
- `qcc` needs `-std=gnu++17`, not strict `-std=c++17`, or POSIX declarations
  (`read`/`write`/etc.) vanish under `-Werror`.
- JSON on target: vendored nlohmann single header (3.12.0, MIT); zero
  porting risk (`a2uid` links at 395 KB total). The conformance YAML converts
  to JSON at build time so the target never parses YAML.
- Base SDP 8.0 ships no `reopen`, `ls`, `uname`, or `tinit` (despite the docs
  using `reopen`); `on -t` replaces `reopen`, `pidin` is the inspector.
- Missing shared libs fail spawns with error 83 (`ELIBACC`); the runtime
  linker must sit at `/usr/lib/ldqnx-64.so.2` in the image. Verify with
  `dumpifs`.
- Serial-console pacing under TCG: boot to shell ~1 minute; each drive beat
  lands in seconds. The 12 itest suites run to completion over the serial
  shell (tag-bracketed regions; see `scripts/qnx-itest.py`).

## Cleanup

No host state beyond the VM (delete it when the sprint ends) and this repo.
The codelab itself is the durable artifact: link it from the Devpost
submission's codelab field.
