# Runtime entropy and key lifecycle

## Reproducible baseline

At hardening base `cd204b9`, Linux/macOS accepted `--salt HEX16` (including a
known, fixed value) or read eight bytes from `/dev/urandom`:
`ports/linux/a2uid_linux.cc:131,162–174`, `ports/random_salt.cc:12–36`. QNX
required the flag (`qnx/a2uid.cc:132,163–171`). `qnx/Makefile.qnx:113–123`
injected host-generated salts into both QEMU buildfiles; the launch commands in
`images/x86_64-qemu.bld.in:31` and `images/x86_64-qemu-botopia.bld.in:11` exposed
them in the image and argv, with identical key material on every boot of an
image. For instance, inspect the rendered buildfile or run the original host
daemon with `--salt 00000000000001a5`.

`core/projection_registry.cc:6–18` accepted the salt from its caller; the demo
fixture `421` was in `core/projection_registry.h:37`. No environment variable,
compile-time key define, `rand()`, or time seed fed the baseline registry.
No aaos-car-libs caller supplying key material was found in its A2UI modules,
tools, scripts or workflows. Its BOTOPIA launcher
(`scripts/botopia-integrated-transaction.py:129–148` on `origin/botopia`)
starts the daemon with socket, log, TCP and binding flags only.

## Hardened path and acceptance

`a2uid-linux` (including macOS POSIX port) and QNX `a2uid-hardened` obtain a
256-bit `RuntimeKey` before opening logs or listeners. The key is generated
directly into a single noncopyable owner, erased on normal destruction and
on failed or partial initialization by volatile byte stores. There is no
argument, environment, file-based override, or deterministic-key constructor.
The reusable key seam is `RuntimeKey::generate()` and its read-only byte view.
The Linux fault-injection executable links a test-only RNG stub; it is not a
deployment artifact. The known-salt registry fixture lives in its test source.

The registry consumes the runtime key without changing the v1 token
encoding. A restart empties the registry and changes its tags even when the
same ID and projection are issued again (subject to v1 tag collisions).
**This is not a MAC or a cryptographic replay guarantee.** V1 still uses
64-bit FNV and does not protect against recovery of its intermediate state;
wire v2 and MAC selection belong to W1 (R-01). The key is not serialized or
logged. This does not protect against privileged process memory reads,
core dumps, swap or whole-VM snapshots. After an uncatchable signal or
crash there is no application-level teardown; deployment must handle dump
and memory policy separately.

| Target | Entropy and failure handling | Verification |
| --- | --- | --- |
| Linux/AGL | Blocking `getrandom(..., 0)` waits for kernel RNG initialization; retries interrupts and completes partial reads; no fallback | CTest: two keys differ, prior token rejected before and after ID reuse, volatile wipe, fault after a partial fill, no key in argv or logs, production artifact lacks test marker and salt input |
| macOS | `getentropy` (macOS 10.12+); retry interrupted calls, refuse startup on error | API checked against Apple headers; native build and CTest pending |
| QNX SDP 8.0 | Read exactly 32 bytes from native `random` service at `/dev/random`; refuse on absent/unopenable service, non-character device, short read followed by EOF, or I/O error | API selection based on vendor docs, not a local SDK; native build and target verification pending |

## QNX deployment gate

Build with `make -C qnx -f Makefile.qnx a2uid-hardened`. Stage only that binary
in the OEM image (without a key argument). The existing demo image targets
still use the separate legacy `a2uid` target and retain their original salt
templates; they are not hardened deployments.

QNX documents the [random service](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.utilities/topic/r/random.html)
as using configured qcrypto and entropy sources. Its two device paths are
equivalent; using `/dev/random` does not itself verify seeding quality or
authenticate a resource manager. The BSP must restrict ownership of that path,
configure and start the service with a reviewed hardware RNG or trusted
hypervisor-provided [Virtio RNG](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.utilities/topic/d/devr-virtio.so.html),
and gate daemon launch on successful, adequately seeded initialization.
The mere presence of the node is not proof: the documented source callback
can report zero bytes when entropy is unavailable. Do not provision an
image-wide seed or allow that case to count as ready. This BSP/hypervisor
configuration is not provided by this change.

On dart-qnx-linode, verify SDK headers and native build, validate the selected
qcrypto plugin/entropy driver and service readiness at early boot, then
test missing/withheld entropy, device access under secpol, and two boots
of one image plus daemon restarts. Use token behavior and a native
`test_runtime_key` run rather than logging key bytes. Inspect boot argv,
image contents and logs, and have an independent reviewer sign off before
claiming closure of R-04.
