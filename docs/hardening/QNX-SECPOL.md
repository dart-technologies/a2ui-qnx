# QNX secpol privilege separation (W3 / R-09)

**Status:** The [native QNX SDP 8.0 run at `db1368a`](https://github.com/dart-technologies/a2ui-qnx/pull/32#issuecomment-7665269606)
passed the requested checks on x86-64 QEMU, not on an OEM bench.
FD/coid handoff, OEM supervisor behavior, boot trust, persistent audit,
and W2 entropy readiness remain unverified. Portable tests do not
exercise this profile.

At `3df9a95`, [compiled policy inspection][inspect] showed
`PUBLIC_CHANNEL allow root non-root no-inherit` (unlocked) for
`a2ui_init_t`, but `PUBLIC_CHANNEL allow root non-root inherit lock`
for `a2ui_run_t` and unrelated types, even with the PR fragment alone.
The direct run-type probe succeeded at `ChannelCreate(0)` before
trying to regain the ability; neither that process nor the contents of
the compiled policy depend on the daemon's init-to-run transition.
The daemon and the transition probe failed closed because the locked
grant could not be removed. This rerun did not verify serving traffic.

QNX's [description of ability exclusions][exclusion] says that a
leading minus sign only affects its own rule; the SDP 8.0 reference shows
a stock policy example with a locked public-channel grant and documents
`default_priv` with an exclusion, but `default_priv` would also admit
unrelated defaults. Instead, the fragment uses the documented
[positive ability rule with `unlock` and `noinherit`][language] for
both daemon types, matching the init rule verified at `3df9a95`. This
is a per-type override, not a global default change. The run type alone
is not a sandbox for arbitrary executables: launch only the hardened
service as `a2ui_init_t` and let it transition internally and deny and
lock the ability before either dispatch loop. Do not assign
`a2ui_run_t` to other production processes.

## Subjects and endpoints

| Subject | Example UID:GID | Access |
| --- | --- | --- |
| `a2ui_init_t` → `a2ui_run_t` | 4710:4710, non-root from exec | Bootstraps precisely three paths; runtime serves existing channels and writes the private verdict log. No UID/GID change or reverse type transition. |
| `a2ui_guest_t` | 4711:4711 | Native `name_open("a2ui")` + JSON messages, or read/write `/dev/a2ui`; no signal access. |
| `a2ui_signal_t` | 4712:4712 | Read/write `/dev/a2ui_signals` only; no proposal channel or operation. Deploy the signal adapter in this identity, not the guest or daemon identity. |
| Other subjects | OEM managed | No access to these endpoints except explicitly reviewed OS infrastructure. |

Numbers are examples, not reserved QNX IDs. Provision separate real,
effective and saved IDs and disjoint supplementary groups in the trusted
launcher; do not expose that launcher or a set-ID helper to either client.
Verify the exact launch credentials on target. A client that can impersonate
the trusted producer, or the OEM administrator, is outside this boundary.

The device handlers share **one** dispatch channel
([attachment and dispatch](../../qnx/resmgr_frontend.cc#L250-L323)).
Label both device attachments with the *same* channel type, distinct from the
native guest channel. Different types on two paths of the same channel would
not make two kernel isolation domains. `secpol_resmgr_attach` (libsecpol)
applies the policy's `mount_point` ownership/mode; use root ownership so the
writer groups are not also device owners. In addition to channel admission
and the default resource-manager open checks, gate message handling with
strict custom permissions (`propose` vs. `signal`) against the kernel-supplied
sender info before parsing, changing state, or logging. This is a per-message
check, not a trust decision cached when an FD was opened. Neither a path
check nor a policy type limits who can ask the daemon to access arbitrary
files; do not add request-supplied filesystem paths. The daemon itself still
holds both responsibilities; this is not process-level separation of the
parsers or a defense against arbitrary daemon code execution changing signal
state in memory.

## Initialization and steady state

| Phase | Required operations and proposed authority |
| --- | --- |
| Launch and preflight | OEM pushes the enforcing policy **before** launching the hardened binary under the service UID/GID and `a2ui_init_t`. The single hardened binary rejects key/salt arguments and generates its [runtime key](RUNTIME-ENTROPY.md#qnx-deployment-gate) from the BSP's trusted, seeded `/dev/random` service before opening the audit file or attaching endpoints ([daemon preflight](../../qnx/a2uid.cc#L163-L222)). Grant the init type only the needed connection to the OEM random service; no random-service access is needed after transition. Load the optional OEM action table read-only and close it before dispatch. Preserve only expected inherited FDs and trusted stdio. |
| Publish without dispatch | `name_attach` registers `/dev/name/local/a2ui` and `dispatch_create` creates a public resource-manager channel. Grant `public_channel` at init and authorize **exact** paths via `allow_attach` (not broad `pathspace`). `secpol_resmgr_attach` does ordinary attach if policy is unavailable; the hardened build requires policy-applied permission changes with closed initial modes. Allocate dispatch context before transition. A visible name/open attempt is not readiness: requests may queue, but neither receive/dispatch loop runs until the drop. |
| One-way drop | [`secpol_transition_type` to `a2ui_run_t`](../../qnx/a2uid.cc#L248-L271), restricted by the init type's `settypeid` range. This is a required transition, not a best-effort fallback. As a narrow exception to the general recommendation to let policy manage abilities after transition, the hardened binary then [denies and locks `public_channel` in both UID domains](../../qnx/public_channel.h). It also verifies `ChannelCreate(0)` fails with `EPERM`: with the default [`procnto -bl` behavior][procnto], a locked-ability change can otherwise silently do nothing. Any attach, permission setup, transition, lockdown, or worker-start error exits before dispatch. The supervisor waits for `a2uid: hardened dispatch ready`, not just pathname visibility. |
| Serve | Receive/reply on preexisting channels (`qnx/channel_server.cc`, `qnx/resmgr_frontend.cc`). The daemon must already have denied and locked `public_channel`. The policy's `noinherit` modifier applies to spawn/exec, not the in-process lockdown. Do not grant steady-state path registration, type or UID/GID changes, ability escalation, privileged scheduling, interrupts, physical memory, I/O privileges or cross-process debug. Verify the merged policy's effective abilities including compiler defaults and global `default_rules`. |
| Audit storage | Append and `fsync` on the inherited audit FD (`ports/verdict_log.cc:131–158`). Default rotation also opens backup paths and truncates the live FD (`ports/verdict_log.cc:38–48,115–129`): if enabled, grant ordinary DAC to that one private directory and its files; no additional procmgr abilities should be needed. Use a trusted, private service-owned directory (0700), private files (0600), and a fixed trusted absolute log path. No shared `/tmp` or client-writable ancestors. To avoid steady-state backup opens use `--verdict-log-max-mb 0` with external retention on a separate bounded volume. The existing logger does not fail the transaction on append errors; inspect the audit records themselves. |

[Draft secpol fragment](a2uid.secpol) is **not** a bootable system policy.
Merge it with the OEM policy, review default grants and trusted launcher
rules, and add narrowly scoped bootstrap/steady connections to the actual
typed filesystem/console/OS services only where native traces justify
them. Test that the kernel retains the endpoint labels on the already
attached channels across the process type change. QNX secpol channel rules
are not a per-file MAC for arbitrary files served by a shared filesystem:
use filesystem DAC, private owned directories and the BSP's mount/isolation
controls. Where world-readable data must be inaccessible, explicitly
isolate that data; never infer an all-files prohibition from secpol.

## OEM validation and release gate

1. On an isolated lab image, use licensed SDP 8.0 and matching kernel/BSP.
   Build with `make -C qnx -f Makefile.qnx a2uid-hardened secpol_probe`
   after sourcing the SDP environment. Compile the merged rules with
   `secpolcompile -o secpol.bin <merged-policy>`, include the policy at
   `/proc/boot/secpol.bin`, run `secpolpush` before launch, and use the OEM
   supervisor with the equivalent of `on -u 4710:4710 -T a2ui_init_t`.
   Start the trusted random service and verify BSP entropy readiness before
   launch; invoke `a2uid-hardened` with an absolute private `--verdict-log`
   path and no key arguments. Stage real filesystem and log fixtures. Confirm actual numeric IDs,
   channel policy, mounts, device owners/modes, and active process type
   (e.g. `pidin -f a_n`). No policy generator, permissive policy, or
   privileged interactive shell as the subject of a denial test.
2. Run rows under the exact type *and* Unix identity named. Capture
   command/status, errno, policy-monitor evidence, and expected before/after
   state. For the companion probe, launch a sacrificial process with the
   daemon's steady identity, not as the guest or root: invoke
   `secpol_probe /path/to/existing-foreign-fixture`. Compare to the real
   daemon's post-transition type and effective abilities. Separately verify
   the running daemon did not retain bootstrap resources or abilities. With
   the standalone fragment and again with the merged policy, run
   [`secpol -f ability -a public_channel -t a2ui_run_t`][inspect] and repeat
   for `a2ui_init_t`. Expect `PUBLIC_CHANNEL allow root non-root no-inherit`
   with no `lock` in either type. The direct run-type probe is a baseline
   diagnostic: public creation is expected to succeed without the startup
   lockdown. Then launch `secpol_probe --from-init /path/to/existing-foreign-fixture`
   as `a2ui_init_t` and require denial both before and after its attempt to
   regain the ability. Finally require readiness and run the functional
   controls against the real daemon. Do not expose an in-daemon
   debug/negative-test interface.
3. Retain build ID and policy digest, target/OS builds, type/ability and
   permission snapshots, test transcripts, and sanitized verdict records.
   Have an independent reviewer rerun on the OEM bench. Any unexplained
   allow, runtime grant needed outside the approved scope, missed drop,
   or missing positive control blocks the privilege-separation claim.

| Case | Subject and expected evidence |
| --- | --- |
| Unauthorized file access | `a2ui_run_t` as 4710:4710: attempts both read-open and write-open of an existing private foreign fixture; both fail with permission denied. Fixture owner verifies it exists, is usable, and is unchanged. Guest and producer cannot read/modify the real verdict log or its directory; the daemon can append there. |
| Privilege reacquisition | `--from-init` probe after lockdown: `setuid(0)`, transition back to `a2ui_init_t`, and re-enable `public_channel` using `procmgr_ability`; each must be ineffective. Verify the actual operation again, since a locked-ability change can be ignored by some kernels rather than return an error. |
| Restricted operations | `--from-init` probe: public `ChannelCreate(0)` fails before and after the change attempt. Bench also checks an attach attempt at a harmless reserved path (without creating another public channel) and an above-unprivileged-priority request; policy denies both. Do not try real hardware writes or production service calls. |
| Endpoint isolation | Guest cannot open/write the signal device or post signals via either proposal transport; producer cannot use native proposals or read/write a guest transaction. Try normal file open and direct channel connection where applicable. An unrelated type with otherwise matching DAC is denied at the channel boundary. Probe default resmgr operations (including metadata changes) as both groups. |
| FD/coid handoff (unverified) | Where the BSP supports handoff, pass a valid signal FD/coid from producer to guest and a valid proposal FD/coid from guest to producer. Use each from the receiving identity; forbidden operations must fail without changing signal/transaction state. Record which handoff mechanisms the BSP supports. |
| Startup fail-closed | Without policy, without required mount/permission rules, with root launcher, or with the transition denied, startup fails. In an isolated negative fixture, force a locked public-channel grant and verify that failure to establish denial prevents readiness and dispatch. A missing or unreadable random service must stop startup before endpoint or audit-file creation; when entropy readiness is withheld the OEM supervisor must not launch. Verify `--salt` and `--key` with dummy values are rejected before any of those side effects. Race requests against bootstrap and deliberately delay/fail the transition on a test build: no handled requests, audit entries or signal updates before the drop. Check that exited processes leave no stale endpoint. |
| OEM supervisor (unverified) | On the OEM image, verify the supervisor applies the init type and non-root credentials, holds launch until policy and entropy are ready, and does not advertise readiness on pathname visibility or failed lockdown. On a successful launch it advertises readiness only after the daemon's ready signal. |
| Functional controls | Run `a2ui-drive --signal --display driver --mask 0 --source delivered` (then mask `1ff`) as the signal producer. As a guest, run `a2ui-drive --scenario nyc_qnx_concierge` via native channel and with `--via /dev/a2ui`. For admission, use a guest bench client to send a drive followed by `{"op":"admit","token":<reply token>,"projection":<verbatim serialized projection string>}` over each transport, before another drive or signal change. Assert successful render and admission on each, the parked/driving difference, and fail-closed output after disconnected/stale signals. Check one verdict JSONL record for each actual guest transaction on both transports; exercise rotation if enabled. Verify a failed signal attempt does not supersede the last legitimate update. |

The current minimal images are **not** policy fixtures.
[Reference QEMU](../../images/x86_64-qemu.bld.in#L24-L63) launches the root
demo, uses `/tmp → /dev/shmem` for its log, and has no persistent disk.
[BOTOPIA equivalence](../../images/x86_64-qemu-botopia.bld.in#L8-L27)
launches without a log and carries `libsecpol.so.1`, not a pushed policy
or isolated subjects. They can exercise parser/IPC behavior only. A
separate policy-enabled, non-frozen QEMU image could exercise enforcement,
transition ordering and the test identities, but cannot establish the
deployment's boot trust, vehicle signal provenance, OEM storage policy or
persistent audit behavior. Those require the OEM image and bench.

## QNX SDP 8.0 references

- [Security policy language: types, abilities, channel/attach and mount rules][language]; [using security policies][using].
- [`secpol_transition_type`][transition]; [`secpol_resmgr_attach`][attach]; [strict permission lookup][lookup] and [sender permission check][check].
- [`name_attach`][name], [`dispatch_create`][dispatch], [abilities reference][abilities], [`procmgr_ability`][procmgr], and [`ChannelCreate`][create].

[language]: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.security.system/topic/manual/secpol_language.html
[exclusion]: https://www.qnx.com/developers/docs/7.0.0/com.qnx.doc.security.dev_guide/topic/manual/mac.html
[using]: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.security.system/topic/manual/using_security_policies.html
[transition]: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.security.system/topic/secpol_transition_type.html
[attach]: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.security.system/topic/secpol_resmgr_attach.html
[lookup]: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.security.system/topic/secpol_get_permission_flags_e.html
[check]: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.security.system/topic/secpol_check_permission.html
[name]: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/n/name_attach.html
[dispatch]: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/d/dispatch_create.html
[abilities]: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.security.system/topic/manual/abilities_reference.html
[procmgr]: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/p/procmgr_ability.html
[inspect]: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.utilities/topic/s/secpol.html
[create]: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/c/channelcreate.html
[procnto]: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.utilities/topic/p/procnto.html
