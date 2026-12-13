// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// The portable drive endpoint: surface + vehicle snapshot in, projection +
// verdicts out. Pure core (no QNX headers): the channel server, the resmgr
// frontend, and the host-side tests all call processDriveRequest.
//
// Wire request (JSON):
//   {"surfaceId": "s", "version": "1.0", "catalogId": "automotive",
//    "components": [{"id": "...", "component": "Text", ...}],
//    "dataModel": {...}, "root": "rootId", "display": "driver"}
// Vehicle state is NEVER guest-supplied in production: it resolves from the
// trusted SignalRegistry (fail-closed default when no reading exists). A
// "snapshot" object is accepted only behind allowClientSnapshot (demo
// loopback), with the legacy shape {"display", "mask", "trustworthy",
// "maxString", "maxItems", "maxDepth"}; absent vehicle numbers behave as 0,
// which sanitises to the conservative fallback.
// version: "v0.9" (legacy surface via the versioned update path, catalogId
// required) or "1.0" (extended payload, catalogId optional incl. explicit
// null); anything else rejects.
// Unknown top-level keys reject (closed wire shape). Negative masks reject;
// non-positive vehicle budgets sanitise to the conservative fallback.
//
// Wire response: {"display", "mask", "trustworthy", "source", "projection":
// {...nested tree...}, "decisions": {componentId: "ALLOW"|"CONFIRM"|"REFUSE"},
// "classes": {componentId: "SAFE"|...}, "removed": [{"id","type"}...],
// "token": {"v": 2, "id", "tag"}} (token only when the daemon holds a registry).
// Admit request: {"op": "admit", "token": {"v": 2, "id": "<u64>", "tag": "<64-hex>"},
// "projection": "<verbatim bytes>", "display": "<optional>"}
// Admit response:
// {"admit": "allow"|"unsigned-projection"|"projection-tampered"|"superseded-state"}.
// Execute request (single-use action authorization):
// {"op": "execute", "display": "...", "action": "...",
//  "actionToken": {"v": 2, "id": "<u64>", "nonce": "<32-hex>", "tag": "<64-hex>"}}
// Execute response:
// {"execute": "allow"|"unsigned-action"|"action-tampered"|"duplicate-action"|"superseded-state"
//             |"confirmation-required"|"wrong-executor"}.
// Ids ride as decimal strings (bounded parser caps wire ints at int32);
// tags and nonces ride as lowercase hex strings.
// Failures throw ProtocolException; seams render them as
// {"error": {"category", "message"}}.

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "json.h"
#include "overlay_action_classes.h"
#include "projection_registry.h"
#include "signal_registry.h"

namespace a2ui {

struct DriveSnapshot {
    std::string display = "driver";
    int mask = 0x1ff;
    bool trustworthy = false;
    int maxString = 0;
    int maxItems = 0;
    int maxDepth = 0;
    // Provenance of the resolved reading (never guest-asserted except demo).
    RestrictionsSource source = RestrictionsSource::NeverDelivered;
};

// How a transaction resolves vehicle state. Production: guest payloads carry
// no snapshot; readings come from the trusted registry. Demo loopback keeps
// the legacy guest-supplied snapshot behind an explicit flag. The registry
// pointer is mutable because the signal seam writes through the same context
// the drive path reads through (SignalRegistry is internally locked).
struct EndpointContext {
    bool allowClientSnapshot = false;
    bool allowDemoSignals = false;
    SignalRegistry* signals = nullptr;
    // Projection registry for token issuance + admission. Null (tests,
    // bare transactions) means drive replies carry no token and every
    // admit refuses as unsigned-projection: fail-closed, never open.
    ProjectionRegistry* registry = nullptr;
    // Bound admission: also refuse expired or superseded tokens
    // (see ProjectionRegistry::admitBound).
    // Mandatory and non-disableable under A2UI_HARDENED_PROFILE;
    // opt-in (--admit-bind-state) in non-hardened builds.
#ifdef A2UI_HARDENED_PROFILE
    bool enforceAdmitBinding = true;
#else
    bool enforceAdmitBinding = false;
#endif
    // OEM action-class overlay (--actions PATH). Null means the built-in
    // table; set means overlay entries override per name (unknown names
    // still classify Destructive through the built-in fallback).
    std::shared_ptr<OverlayActionClasses> actionOverlay;
    // A configured display may issue only on the authorized renderer transport.
    std::optional<std::string> protectedDisplay;
    bool canIssueProtectedDisplay = false;
};

struct DriveRequest {
    std::string surfaceId = "s";
    std::string version = "1.0";
    std::optional<std::string> catalogId = std::string("automotive");
    std::vector<Json> components;
    Json dataModel = Json::object();
    std::string root;
    DriveSnapshot snapshot;
    std::optional<uint64_t> stateRevision;
    // Operation: "drive" (full projection, default), "invoke" (stateless
    // policy question: what would this action decide?), or "admit" (display
    // path: is this (token, projection) pair daemon-issued and unmodified?).
    // Stateful confirm sessions are a documented follow-up, not speculative
    // code: no client consumes them yet, so no session state machine ships.
    std::string op = "drive";
    std::string invokeAction;
    // Admit-only fields. projectionBytes must be the VERBATIM bytes the
    // daemon serialized (renderers forward the substring, never re-encode:
    // any re-serialization changes bytes and fails as tampered).
    ProjectionToken token;
    std::string projectionBytes;
    std::optional<std::string> admitDisplay;
    // Execute-only field: single-use action authorization token issued by invoke.
    ActionToken actionToken;
};

// Parses and validates a wire request. Throws MALFORMED on any shape error.
// A guest-supplied snapshot parses only when ctx allows client snapshots;
// otherwise the snapshot resolves from ctx.signals (or fail-closed default).
DriveRequest driveRequestFromJson(const Json& wire, const EndpointContext& ctx = EndpointContext());

// Runs the full path: ingest -> project -> prune -> limit -> decide.
// Drive replies carry a {"token": {"id", "tag"}} issuance when ctx has a
// registry (tag over the serialized projection); admit ops verify against
// it. Default ctx keeps existing callers compiling (no tokens, no admittance).
Json processDriveRequest(const DriveRequest& request, const EndpointContext& ctx = EndpointContext());

// Parses text, processes, and renders either the response or the error shape.
// Never throws.
std::string driveTransaction(const std::string& requestText);
std::string driveTransaction(const std::string& requestText, const EndpointContext& ctx);

// Privileged signal intake only. Never dispatch these ops on a guest transport.
bool isTrustedVoiceSignal(const Json& signal);
std::string trustedVoiceTransaction(const Json& signal, const EndpointContext& ctx);

}  // namespace a2ui
