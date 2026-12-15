# Bench bring-up runbook (QNX target without the program hardware yet)

Brings the daemon + full test suite up on a QNX 8.0 target. Written against
QEMU x86_64 (the proven path); the BOARD PORT block in
`images/x86_64-qemu.bld` names the four per-board deltas. No dev board is
needed until step 5 — steps 1–4 run on any Linux host with SDP 8.0.

## 1. Toolchain

SDP 8.0 installed, license activated, environment sourced:

```sh
source ~/qnx800/qnxsdp-env.sh && which qcc mkifs  # both must resolve
```

## 2. Cross build + tests

```sh
cd qnx && make -f Makefile.qnx && make -f Makefile.qnx tests
ls test_* | wc -l   # must equal ls ../tests/test_*.cc | wc -l (27)
```

Zero warnings (`-Werror`). Failures here are build drift between CMake and
the Makefile — fix the Makefile, never the code, unless qcc rejects
something real.

## 3. Assemble the image

```sh
cd qnx && make -f Makefile.qnx image
```

Renders `images/x86_64-qemu.bld` from the `.bld.in` template with a fresh
demo salt (host entropy, per assembly — never commit the rendered file),
exports the conformance fixture, and runs mkifs. Paths are repo-relative.

## 4. Boot + verify (QEMU reference)

```sh
cd images
timeout 240 qemu-system-x86_64 -cpu max -smp 1 -display none \
    -kernel x86_64-qemu.ifs -serial file:boot.log   # exit 124 = soaked
grep -c "fault: ok" boot.log        # expect 14 (12 + 2 admit refusals)
grep -c tMonoNs boot.log            # expect 17 (15 + 2 admit verdicts; the
                                    # resmgr-oversize write audits nothing:
                                    # a poisoned transaction never executes,
                                    # not even to a malformed verdict)
```

Then diff the verdict lines against `demo/transcript.txt` ignoring
`tMonoNs`: identical means the image changed nothing behavioral. (Jitter
flood counts and latencies vary per boot; verdicts must not.)

## 5. Interactive test run (proves the ports tests ON QNX)

`scripts/qnx-itest.py` boots with a socket serial, syncs with the shell,
and runs every staged suite (tag-bracketed regions: the serial echo would
trip naive markers):

```sh
python3 scripts/qnx-itest.py [path/to/x86_64-qemu.ifs]   # QNX-ITEST PASS
```

Covers all 25 staged suites — the 13 seams/adapters
(`test_signal_parse`, `test_framing`, `test_can_map`, `test_someip_map`,
`test_projection_registry`, `test_random_salt`, `test_verdict_log`,
`test_signal_registry`, `test_surface`, `test_bounded_json`,
`test_serve_guards`, `test_action_overlay`, `test_rule_examples`) plus
the 12 policy-port suites (`test_action_class`, `test_action_policy`,
`test_component_type`, `test_endpoint`, `test_handoff`,
`test_message_processor`, `test_pruner`, `test_restriction_policy`,
`test_value_limits`, `test_visible_tree`, `test_conformance_vectors`,
`test_corpus_vectors`; the vector suites take their staged JSON paths
as argv). Only `test_uds_drive` and `test_signal_intake` stay off-image:
AF_UNIX needs io-sock + npm modules the minimal image omits
(`socket()` fails EAFNOSUPPORT without them). They cross-compile for API
proof and run on Linux/macOS hosts; on QNX the channel/resmgr fault
probes (14/14 in every boot, incl. 2 admit refusals) cover the same seams.

## 6. New board (needs program hardware)

Apply the four BOARD PORT deltas, swap `qemu -kernel` for the BSP's
IPL/disk recipe, and rerun steps 4–5 over the board's UART. First sign of
life is `a2ui-qnx smoke: QNX 8.0 starting` on serial; first failure mode
is always the UART driver name (see BOOT-NOTES.md ELIBACC cheatsheet for
the second).
