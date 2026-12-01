// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Per-boot projection-registry salt: 8 bytes from /dev/urandom (present on
// QNX, Linux, and macOS hosts — one path, no ifdefs). urandom strength is
// appropriate: the salt only has to be unguessable by the guest, and it
// never leaves daemon memory.
#include <cstdint>

namespace a2ui {
namespace ports {

// Fills out, true on success. False means no entropy source: the daemon
// must refuse to start (fail-closed) rather than run unsalted.
bool bootSalt(uint64_t& out);

// Strict 16-hex-char salt (--salt flag): operator-fed entropy for targets
// without a CSPRNG (QNX minimal images have no /dev/urandom). False on any
// shape error (length, charset); leading zeros fine, 0x prefix rejected.
bool parseSaltHex(const char* text, uint64_t& out);

}  // namespace ports
}  // namespace a2ui
