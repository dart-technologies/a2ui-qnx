// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// JSON value model for the whole port: insertion-ordered, like Java's
// LinkedHashMap (updateComponents order is the render order). Include path is
// third-party/ (see core/CMakeLists.txt); vendored nlohmann/json, MIT.
#include <nlohmann/json.hpp>

#include <string>

namespace a2ui {

using Json = nlohmann::ordered_json;

// Java String.valueOf(Object) for a JSON value: strings pass through, every
// other scalar renders as JSON (42 -> "42", true -> "true"). DIVERGENCE: a
// Java Map renders "{k=v}" while this renders "{\"k\":...}"; no upstream test
// pins the map shape (only string/number bindings are asserted).
inline std::string jsonToString(const Json& value) {
    if (value.is_string()) {
        return value.get<std::string>();
    }
    return value.dump();
}

}  // namespace a2ui
