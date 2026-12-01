// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "framing.h"

namespace a2ui {
namespace ports {

bool encodeFrame(const std::string& payload, std::string& out, std::size_t maxBytes) {
    if (payload.size() > maxBytes) {
        return false;
    }
    uint32_t len = static_cast<uint32_t>(payload.size());
    out.resize(4 + payload.size());
    out[0] = static_cast<char>((len >> 24) & 0xff);
    out[1] = static_cast<char>((len >> 16) & 0xff);
    out[2] = static_cast<char>((len >> 8) & 0xff);
    out[3] = static_cast<char>(len & 0xff);
    out.replace(4, payload.size(), payload);
    return true;
}

uint32_t decodeLength(const char prefix[4]) {
    return (static_cast<uint32_t>(static_cast<unsigned char>(prefix[0])) << 24) |
           (static_cast<uint32_t>(static_cast<unsigned char>(prefix[1])) << 16) |
           (static_cast<uint32_t>(static_cast<unsigned char>(prefix[2])) << 8) |
           static_cast<uint32_t>(static_cast<unsigned char>(prefix[3]));
}

}  // namespace ports
}  // namespace a2ui
