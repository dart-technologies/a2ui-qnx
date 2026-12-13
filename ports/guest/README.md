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
