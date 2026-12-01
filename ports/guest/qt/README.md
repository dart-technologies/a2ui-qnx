# AGL/Qt guest client (`qa2uiclient`)

Thin Qt6 client for the drive seam: framing codec plus drive/invoke/admit
verbs over `QLocalSocket` (UDS) or `QTcpSocket` (demo seam). Blocking API,
mirroring the [Python](../python/README.md) and Java (`a2ui-guest-client`
in `aaos-car-libs`) clients — no policy logic, no QNX headers.

```cpp
bool ok = false;
std::unique_ptr<QA2uiClient> client(
    QA2uiClient::connectUnix("/tmp/a2ui.sock", 5000, &ok));
QJsonObject reply = client->drive(request);           // parsed reply
QByteArray raw = client->transactRaw(request);        // raw reply bytes
QByteArray verbatim = QA2uiClient::extractProjection(raw);
QJsonObject verdict =
    client->admit(reply["token"].toObject(), verbatim);  // {"admit": ...}
```

Render only `admit == "allow"` projections; forward the projection
substring verbatim (never re-encoded). A renderer that cannot reach the
daemon renders nothing new (fail closed).

Build: part of the normal CMake build when Qt6 is installed (skipped
otherwise); `test_qt_interop` (QtTest, `guest_qt_interop` in ctest) drives
a live `a2uid-linux` through parked/driving/admit. No Kotlin client ships
here: the Java `a2ui-guest-client` already covers AAOS/JVM hosts, and a
second JVM client would duplicate coverage without adding capability.
