// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// The portable drive endpoint: surface + vehicle snapshot in, projection +
// verdicts out. Pure core (no QNX headers): the channel server, the resmgr
// frontend, and the host-side tests all call processDriveRequest.
//
// Wire request (JSON):
//   {"surfaceId": "s", "version": "1.0", "catalogId": "automotive",
//    "components": [{"id": "...", "component": "Text", ...}],
//    "dataModel": {...}, "root": "rootId",
//    "snapshot": {"display": "driver", "mask": 511, "trustworthy": true,
//                 "maxString": 60, "maxItems": 6, "maxDepth": 2}}
// Only components/root/snapshot{mask,trustworthy} are required; absent vehicle
// numbers behave as 0, which sanitises to the conservative fallback.
//
// Wire response: {"display", "mask", "trustworthy", "projection": {...nested
// tree...}, "decisions": {componentId: "ALLOW"|"CONFIRM"|"REFUSE"},
// "classes": {componentId: "SAFE"|...}, "removed": [{"id","type"}...]}.
// Failures throw ProtocolException; seams render them as
// {"error": {"category", "message"}}.

#include <optional>
#include <string>
#include <vector>

#include "json.h"

namespace a2ui {

struct DriveSnapshot {
    std::string display = "driver";
    int mask = 0x1ff;
    bool trustworthy = false;
    int maxString = 0;
    int maxItems = 0;
    int maxDepth = 0;
};

struct DriveRequest {
    std::string surfaceId = "s";
    std::string version = "1.0";
    std::optional<std::string> catalogId = std::string("automotive");
    std::vector<Json> components;
    Json dataModel = Json::object();
    std::string root;
    DriveSnapshot snapshot;
};

// Parses and validates a wire request. Throws MALFORMED on any shape error.
DriveRequest driveRequestFromJson(const Json& wire);

// Runs the full path: ingest -> project -> prune -> limit -> decide.
Json processDriveRequest(const DriveRequest& request);

// Parses text, processes, and renders either the response or the error shape.
// Never throws.
std::string driveTransaction(const std::string& requestText);

}  // namespace a2ui
