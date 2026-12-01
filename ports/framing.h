// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Length-prefix framing shared by every stream transport (Linux UDS,
// virtio-serial per VIRTIO-DESIGN, future vsock): u32 big-endian length +
// raw bytes. Pure codec, no sockets: both ends read exactly 4 bytes, check
// the length against the cap BEFORE allocating, then read exactly that many
// bytes. Oversize lengths fail closed without allocation, so a hostile
// 0xFFFFFFFF prefix costs 4 bytes of reads, not 4 GiB of RAM.
#include <cstddef>
#include <cstdint>
#include <string>

namespace a2ui {
namespace ports {

// Request cap: one frame carries one drive request. Locked equal to
// a2ui::kMaxRequestBytes (see serve_transaction.cc static_assert).
inline constexpr std::size_t kFrameCapBytes = std::size_t{64} * 1024;

// Encodes payload as one frame, refusing past maxBytes (out untouched).
// Requests use the default 64 KiB cap; replies pass kMaxReplyBytes, since
// valid replies run to 256 KiB and must never die in the encoder after the
// daemon audited them as sent.
bool encodeFrame(const std::string& payload, std::string& out,
                 std::size_t maxBytes = kFrameCapBytes);

// Decodes a 4-byte big-endian length prefix.
uint32_t decodeLength(const char prefix[4]);

}  // namespace ports
}  // namespace a2ui
