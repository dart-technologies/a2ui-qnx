# Explicit assumptions

Every hardened claim is conditional on these. An OEM integration that cannot
meet one must treat the dependent risks in [RISK-REGISTER.md](RISK-REGISTER.md)
as open.

| ID | Area | Assumption | Consequence if false | Related risks |
| --- | --- | --- | --- | --- |
| A-1 | Guest | The guest (agent runtime, AAOS app, Python/Qt client) is untrusted and may be malicious. It sees its own drive replies and tokens, chooses display strings and request contents, and can open as many connections as the OS allows. | — (this is the threat model, not a hope) | R-01, R-06, R-08 |
| A-2 | Guest | The guest never supplies vehicle safety state on the normal path; client snapshots are demo-only. | Policy decisions follow guest-claimed state | R-17 |
| A-3 | Transport | Linux: the drive seam is a UDS whose access is limited by filesystem permissions; TCP is loopback demo only. QNX: requests arrive by kernel message passing through `/dev/a2ui` or the native channel, and the kernel-reported client credentials are genuine. Transport gives isolation, not authentication of message content. | Unauthorised local processes can drive or post signals | R-10, R-17 |
| A-4 | Daemon | The daemon, its configuration (action table) and its in-memory state are trusted and not readable by the guest. All state, including the admission key, is lost on restart; a restart invalidates every outstanding token. | Key disclosure breaks R-01 remediation; restart semantics differ | R-04, R-05 |
| A-5 | Trusted signal producers | Vehicle-signal producers are trusted, correct, and the only writers to the signal intake. The daemon enforces freshness (30 s default staleness) and a global cap of 64 signal displays but not producer correctness. Expired, unavailable or evicted signals resolve untrusted with mask `0x1ff`. Producer authentication relies on OS permissions. | Wrong or replayed state drives policy | R-06, R-10, R-11 |
| A-6 | Operating system | The OS separates processes (QNX microkernel; Linux process isolation, optionally a hypervisor), provides monotonic time, and provides a trustworthy entropy source after boot. On QNX the hardened profile additionally assumes a reviewed `secpol` policy. | Isolation, lifetime checks or keys fail | R-04, R-09 |
| A-7 | Vehicle integration | The runtime gates what an HMI renders and which declared action classes are authorised. It does not drive actuators; consequential actions are executed by an OEM component that performs its own authorisation and duplicate-execution checks. | Admission would be mistaken for actuation authority | R-03 |
| A-8 | Evidence | Linux host, QEMU and emulator results are simulation/emulation evidence. They are not real-vehicle testing, certification or ASIL evidence. | Misrepresentation to evaluators | — |
| A-9 | Supply chain | The build host, QNX SDP 8.0 toolchain and pinned dependencies are as recorded and not tampered with. | Binary does not match reviewed source | R-13, R-16 |
| A-10 | Resource isolation | Linux UDS per-PID accounting is an OS-provided scheduling hint, not a client identity or ACL. Application caps cover retained data and live work, not kernel queues, all allocator overhead, or the CPU share of a multi-process guest. The operator controls log storage and fault policy; redacted verdict summaries are asynchronous and may be dropped. | Same-display churn, process churn, exhausted kernel queues and storage outages can limit service or audit completeness without authorizing unsafe output. See [W4 evidence](AVAILABILITY.md). | R-06, R-07, R-08, R-14 |
