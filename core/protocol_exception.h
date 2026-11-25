// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Port of art.dart.a2ui.protocol.A2uiProtocolException: a message the
// processor refused. INTEGRITY is upstream's own name; CATALOG is this
// implementation's: a component outside the negotiated catalog is refused,
// never silently dropped.

#include <stdexcept>
#include <string>

namespace a2ui {

enum class ProtocolCategory {
    Integrity,
    Catalog,
    Malformed,
};

class ProtocolException : public std::runtime_error {
 public:
    ProtocolException(ProtocolCategory category, const std::string& message)
        : std::runtime_error(message), category_(category) {}

    ProtocolCategory category() const { return category_; }

 private:
    ProtocolCategory category_;
};

}  // namespace a2ui
