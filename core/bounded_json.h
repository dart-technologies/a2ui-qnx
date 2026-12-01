// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Bounded JSON parsing for untrusted wire input. nlohmann's DOM parser is
// recursive (deep nesting overflows small stacks, e.g. resmgr dispatch
// threads) and silently overwrites duplicate object keys. This SAX handler
// enforces byte, depth, node, string, and key-count budgets plus duplicate
// rejection before any DOM exists, mirroring upstream BoundedA2uiJsonDecoder.
#include <cstddef>
#include <string>

#include "json.h"

namespace a2ui {

struct JsonLimits {
    std::size_t maxBytes = std::size_t{64} * 1024;  // matches channel/resmgr request caps
    std::size_t maxDepth = 32;
    std::size_t maxNodes = 4096;
    std::size_t maxStringBytes = 4096;
    std::size_t maxKeysPerObject = 256;
};

class BoundedJsonParser {
  public:
    // Parses input within limits. Throws ProtocolException(Malformed) on any
    // violation; JSON syntax errors carry the nlohmann diagnostic (position
    // and offending token) in the message.
    static Json parse(const std::string& input, const JsonLimits& limits = JsonLimits());
};

}  // namespace a2ui
