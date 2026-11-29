// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Adapter-author helper: posts one signal update to a Linux signal intake
// and reads the one-line ack. Vehicle-stack adapters (SOME-IP, CAN, ADDW)
// link this rather than hand-rolling datagram code; tests use it to drive
// the intake over loopback.
#include <string>

namespace a2ui {
namespace ports {

// Sends updateJson as one datagram, waits up to timeoutMs for the ack.
// Returns the ack text ("ok\n" or "error: ...\n"); empty on timeout, error,
// or over-cap payload (check the size first: oversize never hits the wire).
std::string postSignalUpdate(const std::string& socketPath, const std::string& updateJson,
                             int timeoutMs = 1000);

}  // namespace ports
}  // namespace a2ui
