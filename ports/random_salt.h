// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

#include <cstdint>

namespace a2ui {
namespace ports {

// Strict 16-hex-char salt for the legacy QNX demo.
bool parseSaltHex(const char* text, uint64_t& out);

}  // namespace ports
}  // namespace a2ui
