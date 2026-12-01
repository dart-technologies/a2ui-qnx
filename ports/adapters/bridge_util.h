// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Shared adapter posting: builds intake JSON programmatically (no fixed
// snprintf buffers to truncate long display names) and posts it.
#include <string>

namespace a2ui {
namespace ports {

// Posts one reading; returns the raw intake ack ("ok\n", "error: ...", or
// "" on transport failure). Source is "delivered" or "disconnected".
std::string postReading(const std::string& socketPath, const std::string& display, int mask,
                        const std::string& source);

}  // namespace ports
}  // namespace a2ui
