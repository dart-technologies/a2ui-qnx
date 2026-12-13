# Bound guest interop

The Python and Qt transport clients forward token objects without rewriting or
retrying them. The shared `bound-interop.json` fixture tests projection
admission over the daemon's Unix socket. It requires v2 issuance and tests future,
explicit v1, missing-version and legacy tokens, all refused without admission.

Build this tree and run:

```sh
ctest --test-dir build -R 'guest_(python|qt)_interop' --output-on-failure
```

CTest uses this tree's daemon. Neither client negotiates a version or falls
back to legacy tokens.

## Restricted actions and trusted voice

A nonzero vehicle mask or an untrusted reading disables touch targets in
daemon projections and refuses guest `invoke`. A safety-domain host that
has established voice origin sends
`{"op":"voice-invoke","display":"driver","action":"open"}` over the owner-only
Linux signal datagram socket, or writes it and reads its reply on the same
open `/dev/a2ui_signals` descriptor on QNX. Do not expose that socket or
descriptor to guests. The reply is the normal invoke verdict and, on
`ALLOW`, a single-use action token bound to the current vehicle state and
to the trusted voice path. To consume it, send
`{"op":"voice-execute","display":"driver","action":"open","actionToken":{...}}`
over that same trusted signal interface. A guest `execute` cannot consume a
voice token, even if the guest obtains it. A state change, including a
return to park, invalidates outstanding tokens. The trusted voice path
does not override action class restrictions, supply confirmation, or permit
microphone transcription.

`scripts/botopia-qnx-equiv.py --fixture touch-voice` exercises the Linux
and QNX wire paths. Its default `--policy-profile hardening` uses separate
hardening expectations for the Winter Commute and DICE Arrival replays.
Use `--policy-profile botopia` only with daemons from the frozen BOTOPIA
release.
