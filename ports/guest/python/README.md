# Python guest SDK (reference)

`a2ui_client.py` is the second-language implementation of
`docs/WIRE-SCHEMA.md` v1.0: framed drive client + signal poster over UDS,
pure stdlib. AAOS (Kotlin) and AGL (Qt/C++) SDKs mirror this shape;
`test_interop.py` proves the contract from another language against a live
`a2uid-linux` (runs under ctest as `guest_python_interop`).

For a bound-mode integration run, start the daemon with the existing
loopback listener and state-bound admission enabled:

```sh
./build/ports/a2uid-linux --demo-tcp 8788 --admit-bind-state \
  --signal-dev /tmp/a2ui_signals.sock --verdict-log /tmp/a2ui-verdicts.jsonl
```

Keep guest-supplied snapshots disabled; post state through the trusted
signal socket and submit a new `drive` before admitting on repark.

```python
from a2ui_client import DriveClient, post_signal
post_signal("/tmp/a2ui_signals.sock",
            {"display": "driver", "mask": 0, "source": "delivered"})
with DriveClient.unix("/tmp/a2ui.sock") as client:  # or .tcp("127.0.0.1", port)
    raw = client.transact_raw({"surfaceId": "s", "version": "1.0", ...})
```
