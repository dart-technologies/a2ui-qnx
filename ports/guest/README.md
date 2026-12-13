# Bound guest interop

The Python and Qt transport clients forward token objects without rewriting or
retrying them. The shared `bound-interop.json` fixture tests projection
admission over the daemon's Unix socket. With a v2 daemon, it also tests future,
explicit v1, missing-version and legacy tokens, all refused without admission.

Before [W1 (#37)](https://github.com/dart-technologies/a2ui-qnx/pull/37)
lands, build that revision separately with `-DA2UI_HARDENED=ON` and run:

```sh
A2UI_V2_DAEMON=/absolute/path/to/w1-build/ports/a2uid-linux \
  ctest --test-dir build -R 'guest_(python|qt)_interop' --output-on-failure
```

The override applies only to the shared bound fixture and requires v2 issuance.
Without it, CTest uses its own daemon build, and the new rejection cases run
when that daemon issues v2. This test selection does not negotiate a version
or provide a legacy fallback in either client.
