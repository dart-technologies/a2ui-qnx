# Python guest SDK (reference)

`a2ui_client.py` is the second-language implementation of
`docs/WIRE-SCHEMA.md` v1.0: framed drive client + signal poster over UDS,
pure stdlib. AAOS (Kotlin) and AGL (Qt/C++) SDKs mirror this shape;
`test_interop.py` proves the contract from another language against a live
`a2uid-linux` (runs under ctest as `guest_python_interop`).

```python
from a2ui_client import DriveClient, post_signal
post_signal("/tmp/a2ui_signals.sock",
            {"display": "driver", "mask": 0, "source": "delivered"})
with DriveClient.unix("/tmp/a2ui.sock") as client:  # or .tcp("127.0.0.1", port)
    raw = client.transact_raw({"surfaceId": "s", "version": "1.0", ...})
```
