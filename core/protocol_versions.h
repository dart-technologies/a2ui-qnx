// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Port of art.dart.a2ui.protocol.A2uiProtocolVersions: the wire `version`
// strings this implementation routes, and the v1.0 cutover.

#include <string_view>

namespace a2ui {

// The pre-1.0 wire version: bare envelope keys, stored nulls, mandatory
// surface catalog.
constexpr std::string_view kProtocolV09 = "v0.9";
// The v1.0 wire version: `@` envelope mixins, null-deletes, optional catalog.
constexpr std::string_view kProtocolV1 = "1.0";

// Whether the surface or message follows the v1.0 wire rules.
constexpr bool isProtocolV1(std::string_view version) {
    return version == kProtocolV1;
}

}  // namespace a2ui
