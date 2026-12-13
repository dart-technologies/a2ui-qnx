# Cryptographic Projection Admission & Action Authorization (W1)

Status: implemented on `hardening` (`core/projection_registry.{h,cc}`, `core/endpoint.{h,cc}`, `third-party/monocypher/`).
Addresses residual risks **R-01** (FNV-1a checksum replaced), **R-02** (daemon-side mandatory bound admission in hardened profile), and **R-03** (separate single-use action authorization with daemon-side duplicate rejection).

## 1. Primitive Evaluation

| Candidate | Key / Tag | Dependencies | QNX SDP 8.0 / Embedded Fit | Constant-time & Wipe | Decision |
| --- | --- | --- | --- | --- | --- |
| **Keyed BLAKE2b-256 (Monocypher 4.0.2)** | 256-bit / 256-bit | Vendored C99 pair (`monocypher.c/.h`), zero runtime libs | Native compile on Linux, macOS, QNX `qcc` with no external shared libraries | `crypto_verify32`, `crypto_verify16`, `crypto_wipe` built in | **Selected default** |
| HMAC-SHA256 (OpenSSL / mbedTLS) | 256-bit / 256-bit | External TLS library / FIPS module | Requires target-specific OpenSSL/mbedTLS packaging in minimal QNX IFS | Library-provided (`CRYPTO_memcmp`, `OPENSSL_cleanse`) | **OEM swap option** (FIPS 140-3 environments) |
| OEM HSM / PKCS#11 / QNX Crypto | 256-bit / ≥128-bit | Board-specific HSM / BSP | Platform-specific IPC latency on hot path | HSM-backed | **OEM swap option** |

**Why Monocypher 4.0.2 keyed BLAKE2b-256:**
- Reviewed, audited C99 implementation (RFC 7693 keyed BLAKE2b) with dual CC0-1.0 / 2-clause BSD license and pinned SHA-256 hashes in `THIRD-PARTY.md`.
- Zero dynamic library dependencies: preserves the minimal QNX IFS footprint and identical C++ core across Linux, QNX, and host builds.
- Single swap boundary: OEMs requiring FIPS 140-3 HMAC-SHA256 only need to replace `ProjectionRegistry::computeProjectionTag` and `computeActionTag` behind the same `AdmissionKey` / `AdmissionTag` / v2 wire format.

## 2. Cryptographic Parameters & Key Handling

- **Secret key:** 256-bit (`kAdmissionKeyBytes = 32`, `AdmissionKey = std::array<uint8_t, 32>`).
- **Authentication tag:** 256-bit (`kAdmissionTagBytes = 32`, `AdmissionTag = std::array<uint8_t, 32>`, exceeding the ≥128-bit floor).
- **Action nonce:** 128-bit (`kActionNonceBytes = 16`, `ActionNonce = std::array<uint8_t, 16>`), derived per issued action via keyed BLAKE2b-128 (`a2ui.nonce.v2`).
- **Constant-time verification:** All tag and nonce comparisons use Monocypher's `crypto_verify32` and `crypto_verify16`; branchless bitwise accumulation combines version, display, action, nonce, and MAC checks before returning `Tampered`.
- **Key wiping:** `~ProjectionRegistry()` wipes `key_` with `crypto_wipe`; `computeProjectionTag`, `computeActionTag`, and `deriveActionNonce` wipe their `crypto_blake2b_ctx` state before returning; daemons wipe stack key copies via `wipeKey()` immediately after registry construction.
- **Key lifecycle (W1/W2 boundary):** Daemons generate a fresh 256-bit per-boot key via `a2ui::ports::bootKey` (fail-closed if unavailable). In hardened builds (`-DA2UI_HARDENED=ON` / `A2UI_HARDENED_PROFILE=1`), `--key` CLI input is compiled out. W2 will replace the `/dev/urandom` backend in `ports/random_salt.cc` with `getrandom`/`getentropy` and the QNX SDP 8.0 native random service.

## 3. Canonical Domain-Separated Encoding

All integers are little-endian (`u8`, `u32le`, `u64le`, `i64le`). Every variable-length string or byte slice `s` is encoded as `lp(s) = u32le(len(s)) || bytes(s)` (UTF-8 / raw bytes, no NUL terminator).

### 3.1 Projection Admission MAC (`a2ui.admit.v2`)
```
BLAKE2b-256(key = AdmissionKey, msg =
    lp("a2ui.admit.v2")
 || u32le(version)              // 2
 || u64le(token.id)
 || lp(display)
 || binding_encoding            // 0x00 if unbound; 0x01 || u64le(revision) || i64le(timeNs) if bound
 || lp(projection_bytes)
)
```

### 3.2 Action Authorization MAC (`a2ui.action.v2`)
```
BLAKE2b-256(key = AdmissionKey, msg =
    lp("a2ui.action.v2")
 || u32le(version)              // 2
 || u64le(actionToken.id)
 || actionToken.nonce           // 16 raw bytes
 || lp(display)
 || lp(action)
 || lp(actionClass)
 || lp(decision)
 || binding_encoding            // 0x00 if unbound; 0x01 || u64le(revision) || i64le(timeNs) if bound
)
```

### 3.3 Action Nonce Derivation (`a2ui.nonce.v2`)
```
BLAKE2b-128(key = AdmissionKey, msg =
    lp("a2ui.nonce.v2")
 || u64le(actionId)
 || lp(display)
 || lp(action)
)
```

## 4. Protocol Versioning & No-Downgrade Rule

- Wire tokens carry explicit integer `"v": 2`, decimal string `"id"` (`u64`), lowercase 64-char hex `"tag"`, and (for `actionToken`) lowercase 32-char hex `"nonce"`.
- Legacy v1 tokens (missing `"v"`, `"v" != 2`, decimal tags, uppercase hex, `0x` prefixes, wrong lengths, or extra fields) are rejected unconditionally as `{"error": {"category": "malformed", ...}}`. There is no silent downgrade path to FNV-1a checksums.

## 5. Hardened Deployment Profile

- Enabled via `-DA2UI_HARDENED=ON` (CMake), `A2UI_HARDENED=1` (`qnx/Makefile.qnx`), or the combined QNX `a2uid-hardened` target (`-DA2UI_SECPOL -DA2UI_HARDENED_PROFILE=1`).
- Under `A2UI_HARDENED_PROFILE`:
  - `EndpointContext::enforceAdmitBinding` defaults to `true`, and `effectiveBindAdmit()` unconditionally returns `true` (cannot be disabled at runtime).
  - Hardened daemons obtain their 256-bit key exclusively via `RuntimeKey::generate()` (`ports/trusted_random.cc`: Linux `getrandom`, macOS `getentropy`, QNX `/dev/random`), with no CLI key override. Both QNX hardened builds refuse `--salt` during argument parsing and exclude legacy demo salt derivation.
- Optional `"display"` field on `admit` lets a renderer assert the target display; cross-display substitution fails as `projection-tampered`.

## 6. Expiry, Restart, Eviction & Replay Semantics

| Event | Projection Admission (`admit`) | Consequential Action Execution (`execute`) |
| --- | --- | --- |
| **Repeated call (same valid state)** | **Allowed (idempotent)** within 2 s lifetime and unchanged state revision so renderers can repaint/re-layout without re-driving. | **ALLOW:** consumes once (`allow`), then **rejected (`duplicate-action`)**. **CONFIRM:** **rejected (`confirmation-required`)** on the untrusted guest seam; requires a trusted confirmer/executor and operation-level deduplication before side effects. |
| **State revision change** (mask, trust, effective limits, disconnect, signal expiry) | **Rejected (`superseded-state`)**; returning to an earlier state never revives an older token. | **Rejected (`superseded-state`)** under bound mode before consumption. |
| **Lifetime expiry** (`>= 2 s` monotonic or clock skew `< issueTime`) | **Rejected (`superseded-state`)**. | **Rejected (`superseded-state`)**. |
| **Newer projection issued for same display** | Older token **rejected (`superseded-state`)**; other displays unaffected. | Independent per-action token lifecycle. |
| **Daemon restart** | All pre-restart tokens fail closed (`unsigned-projection` or `projection-tampered` under fresh 256-bit `RuntimeKey`). | All pre-restart action tokens fail closed (`unsigned-action` or `action-tampered`); cross-restart operation deduplication belongs in the trusted executor. |
| **Ring eviction** | Per-display FIFO cap (default 64); evicted token fails closed (`unsigned-projection`). | **Global O(1)-indexed FIFO cap** across all displays (default 64); distinct guest display names cannot grow action state unboundedly; evicted token fails closed (`unsigned-action`). |
| **Tampered bytes / tag / nonce / display / action / version** | **Rejected (`projection-tampered`)**. | **Rejected (`action-tampered`)** without consuming the token. |

Renderers whose repaint is delayed can hit `superseded-state` at the 2 s
bound-token deadline (`kBoundTokenLifetimeNs`). Request a fresh `drive`
projection and token, then admit that pair before rendering; retrying the stale
token cannot renew it.

## 7. Cross-Platform & Interface Compatibility

| Interface | Status | Verification |
| --- | --- | --- |
| **Core C++ (`core/`)** | Updated to v2 BLAKE2b-256 MAC + `execute` (with `RuntimeKey`, `confirmation-required`, global O(1) action bound) | `test_projection_registry`, `test_endpoint`, `test_runtime_key`, KATs, ASan/UBSan, 36-mutation gate |
| **Linux daemon (`a2uid-linux`)** | Updated (256-bit `RuntimeKey::generate()`, no CLI key/salt input) | `test_uds_drive`, `test_verdict_log`, `test_daemon_entropy`, `guest_python_interop` (default + hardened) |
| **Python guest SDK (`ports/guest/python/`)** | Updated (`admit(..., display=...)`, `execute(...)`, v2 tokens) | `guest_python_interop` + Python `hashlib.blake2b` KAT verification against `docs/hardening/vectors/admission-mac-v2.json` |
| **Qt / AGL guest SDK (`ports/guest/qt/`)** | Updated (`QA2uiClient::admit` with optional display, `execute`, trusted UDS signals in `test_qt_interop.cpp`) | Verified in CI `qt-client` job (default + hardened) |
| **QNX daemon & probes (`qnx/`)** | Updated (`qnx/a2uid.cc`, `qnx/Makefile.qnx`, `qnx/fault_probe.cc`); frozen `images/*.bld.in` and `image`/`image-botopia` targets untouched | Combined `a2uid-hardened` (`RuntimeKey` + `secpol` + v2 keyed MAC + mandatory bound admission); verify on native QNX SDP 8.0 host |
| **AAOS (`aaos-car-libs`)** | Inspected (`origin/botopia` is frozen; no `hardening` branch yet) | Existing v1 `PolicyServiceClient.java` enforces decimal `[0-9]{1,20}` on `token.tag` and fails closed on v2 hex tags (no silent downgrade). Upgrading `PolicyServiceClient.java` and `AdmitGate.java` to v2 is tracked in **W5** (R-12). |

## 8. Known-Answer Vectors

Cross-language reference vectors live in `docs/hardening/vectors/admission-mac-v2.json` and are verified independently by:
1. C++ Monocypher 4.0.2 (`tests/test_projection_registry.cc::katVectorsMatchIndependentBlake2b`)
2. Python stdlib `hashlib.blake2b` (`ports/guest/python/test_interop.py::check_kat_vectors`)
