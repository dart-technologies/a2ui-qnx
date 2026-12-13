// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "endpoint.h"

#include <functional>
#include <map>
#include <string_view>

#include <chrono>

#include "bounded_json.h"
#include "handoff.h"
#include "message.h"
#include "message_processor.h"
#include "protocol_exception.h"
#include "pruner.h"
#include "restriction_policy.h"
#include "value_limits.h"

namespace a2ui {
namespace {

std::string categoryName(ProtocolCategory category) {
    switch (category) {
        case ProtocolCategory::Integrity:
            return "integrity";
        case ProtocolCategory::Catalog:
            return "catalog";
        case ProtocolCategory::Malformed:
            return "malformed";
    }
    return "malformed";
}

std::string decisionName(Decision decision) {
    switch (decision) {
        case Decision::Allow:
            return "ALLOW";
        case Decision::Confirm:
            return "CONFIRM";
        case Decision::Refuse:
            return "REFUSE";
    }
    return "REFUSE";
}

std::string className(ActionClass actionClass) {
    switch (actionClass) {
        case ActionClass::Safe:
            return "SAFE";
        case ActionClass::Navigation:
            return "NAVIGATION";
        case ActionClass::TextEntry:
            return "TEXT_ENTRY";
        case ActionClass::Consequential:
            return "CONSEQUENTIAL";
        case ActionClass::Destructive:
            return "DESTRUCTIVE";
    }
    return "CONSEQUENTIAL";
}

Json componentToJson(const Component& component) {
    // Bind each optional once: the accessors return by value, so checking
    // one temporary and dereferencing another only happens to be safe.
    Json out = Json::object();
    if (auto id = component.id(); id.has_value()) {
        out["id"] = *id;
    }
    out["type"] = std::string(catalogName(component.type()));
    if (auto title = component.title(); title.has_value()) {
        out["title"] = *title;
    }
    if (auto subtitle = component.subtitle(); subtitle.has_value()) {
        out["subtitle"] = *subtitle;
    }
    if (auto action = component.action(); action.has_value()) {
        out["action"] = *action;
    }
    // Already clamped by the pruner against ValueLimits; emit, don't recompute.
    if (auto voice = component.voicePhrase(); voice.has_value()) {
        out["voicePhrase"] = *voice;
    }
    if (auto cls = component.actionClass(); cls.has_value()) {
        out["actionClass"] = className(*cls);
    }
    Json children = Json::array();
    for (const Component& child : component.children()) {
        children.push_back(componentToJson(child));
    }
    out["children"] = std::move(children);
    return out;
}

void collectIds(const Component& node, std::map<std::string, std::string>& out) {
    if (auto id = node.id(); id.has_value()) {
        out[*id] = std::string(catalogName(node.type()));
    }
    for (const Component& child : node.children()) {
        collectIds(child, out);
    }
}

int optionalInt(const Json& object, const char* key) {
    auto it = object.find(key);
    if (it == object.end() || it->is_null()) {
        return 0;
    }
    if (!it->is_number_integer()) {
        throw ProtocolException(ProtocolCategory::Malformed,
                                std::string("snapshot.") + key + " must be an integer");
    }
    // int64 first: get<int>() silently truncates out-of-range values.
    // Only the unrepresentable rejects here; negatives still flow to the
    // documented downstream sanitize (conservative fallback).
    int64_t wide = it->get<int64_t>();
    if (wide < -2147483648LL || wide > 2147483647LL) {
        throw ProtocolException(ProtocolCategory::Malformed,
                                std::string("snapshot.") + key + " out of range");
    }
    return static_cast<int>(wide);
}

// Strict u64 decimal (token ids/tags ride as strings: the bounded parser
// caps wire integers at int32 range, and JSON numbers lose u64 precision
// in several renderer languages). No sign, no whitespace, no empties.
uint64_t tokenU64(const Json& object, const char* key) {
    auto it = object.find(key);
    if (it == object.end() || !it->is_string()) {
        throw ProtocolException(ProtocolCategory::Malformed,
                                std::string("token.") + key + " must be a decimal string");
    }
    const std::string& text = it->get<std::string>();
    if (text.empty()) {
        throw ProtocolException(ProtocolCategory::Malformed,
                                std::string("token.") + key + " must be a decimal string");
    }
    for (char c : text) {
        if (c < '0' || c > '9') {
            throw ProtocolException(ProtocolCategory::Malformed,
                                    std::string("token.") + key + " must be a decimal string");
        }
    }
    try {
        size_t used = 0;
        uint64_t value = std::stoull(text, &used);
        if (used != text.size()) {
            throw ProtocolException(ProtocolCategory::Malformed,
                                    std::string("token.") + key + " must be a decimal string");
        }
        return value;
    } catch (const ProtocolException&) {
        throw;
    } catch (const std::exception&) {
        throw ProtocolException(ProtocolCategory::Malformed,
                                std::string("token.") + key + " out of range");
    }
}

bool effectiveBindAdmit(const EndpointContext& ctx) {
#ifdef A2UI_HARDENED_PROFILE
    (void)ctx;
    return true;
#else
    return ctx.enforceAdmitBinding;
#endif
}

uint32_t parseTokenVersion(const Json& object, const char* label) {
    auto it = object.find("v");
    if (it == object.end() || !it->is_number_integer()) {
        throw ProtocolException(ProtocolCategory::Malformed,
                                std::string(label) + ".v must be integer 2 (v1 tokens rejected)");
    }
    int64_t v = it->get<int64_t>();
    if (v != static_cast<int64_t>(kTokenVersion)) {
        throw ProtocolException(ProtocolCategory::Malformed,
                                std::string(label) + ".v unsupported version (v2 required)");
    }
    return kTokenVersion;
}

AdmissionTag parseTokenTag(const Json& object, const char* label) {
    auto it = object.find("tag");
    if (it == object.end() || !it->is_string()) {
        throw ProtocolException(ProtocolCategory::Malformed,
                                std::string(label) + ".tag must be a 64-char lowercase hex string");
    }
    AdmissionTag tag{};
    if (!parseTagHex(it->get<std::string>(), tag)) {
        throw ProtocolException(ProtocolCategory::Malformed,
                                std::string(label) + ".tag must be a 64-char lowercase hex string");
    }
    return tag;
}

ActionNonce parseTokenNonce(const Json& object, const char* label) {
    auto it = object.find("nonce");
    if (it == object.end() || !it->is_string()) {
        throw ProtocolException(
            ProtocolCategory::Malformed,
            std::string(label) + ".nonce must be a 32-char lowercase hex string");
    }
    ActionNonce nonce{};
    if (!parseNonceHex(it->get<std::string>(), nonce)) {
        throw ProtocolException(
            ProtocolCategory::Malformed,
            std::string(label) + ".nonce must be a 32-char lowercase hex string");
    }
    return nonce;
}

ProjectionToken parseProjectionTokenV2(const Json& tokenObj) {
    for (auto it = tokenObj.begin(); it != tokenObj.end(); ++it) {
        const std::string& key = it.key();
        if (key != "v" && key != "id" && key != "tag") {
            throw ProtocolException(ProtocolCategory::Malformed,
                                    "unknown token field: " + key);
        }
    }
    ProjectionToken token;
    token.version = parseTokenVersion(tokenObj, "token");
    token.id = tokenU64(tokenObj, "id");
    token.tag = parseTokenTag(tokenObj, "token");
    return token;
}

ActionToken parseActionTokenV2(const Json& tokenObj) {
    for (auto it = tokenObj.begin(); it != tokenObj.end(); ++it) {
        const std::string& key = it.key();
        if (key != "v" && key != "id" && key != "nonce" && key != "tag") {
            throw ProtocolException(ProtocolCategory::Malformed,
                                    "unknown actionToken field: " + key);
        }
    }
    ActionToken token;
    token.version = parseTokenVersion(tokenObj, "actionToken");
    token.id = tokenU64(tokenObj, "id");
    token.nonce = parseTokenNonce(tokenObj, "actionToken");
    token.tag = parseTokenTag(tokenObj, "actionToken");
    return token;
}

DriveRequest parseAdmitRequest(const Json& wire, DriveRequest request) {
    // Admit carries op + token + projection (+ optional display): any other
    // field is a confused client or smuggling.
    for (auto it = wire.begin(); it != wire.end(); ++it) {
        const std::string& key = it.key();
        if (key != "op" && key != "token" && key != "projection" && key != "display") {
            throw ProtocolException(ProtocolCategory::Malformed,
                                    "admit carries only token, projection and optional display, found: " + key);
        }
    }
    auto tokenIt = wire.find("token");
    if (tokenIt == wire.end() || !tokenIt->is_object()) {
        throw ProtocolException(ProtocolCategory::Malformed, "admit needs a token object");
    }
    request.token = parseProjectionTokenV2(*tokenIt);
    auto bytesIt = wire.find("projection");
    if (bytesIt == wire.end() || !bytesIt->is_string()) {
        throw ProtocolException(ProtocolCategory::Malformed,
                                "admit needs the verbatim projection string");
    }
    request.projectionBytes = bytesIt->get<std::string>();
    auto displayIt = wire.find("display");
    if (displayIt != wire.end()) {
        if (!displayIt->is_string()) {
            throw ProtocolException(ProtocolCategory::Malformed, "display must be a string");
        }
        request.admitDisplay = displayIt->get<std::string>();
    }
    return request;
}

void parseExecuteRequest(const Json& wire, DriveRequest& request) {
    for (auto it = wire.begin(); it != wire.end(); ++it) {
        const std::string& key = it.key();
        if (key != "op" && key != "display" && key != "action" && key != "actionToken") {
            throw ProtocolException(ProtocolCategory::Malformed,
                                    "execute carries only display, action and actionToken, found: " + key);
        }
    }
    auto displayIt = wire.find("display");
    if (displayIt != wire.end()) {
        if (!displayIt->is_string()) {
            throw ProtocolException(ProtocolCategory::Malformed, "display must be a string");
        }
        request.snapshot.display = displayIt->get<std::string>();
    }
    auto actionIt = wire.find("action");
    if (actionIt == wire.end() || !actionIt->is_string()) {
        throw ProtocolException(ProtocolCategory::Malformed, "execute needs an action string");
    }
    request.invokeAction = actionIt->get<std::string>();
    auto tokenIt = wire.find("actionToken");
    if (tokenIt == wire.end() || !tokenIt->is_object()) {
        throw ProtocolException(ProtocolCategory::Malformed,
                                "execute needs an actionToken object");
    }
    request.actionToken = parseActionTokenV2(*tokenIt);
}

// Renders a reply; the fallback is a static ASCII literal (never dumped),
// so no hostile string smuggled into a message can throw from the renderer
// and kill the daemon. This is what makes driveTransaction never throw.
std::string renderJson(const Json& value) {
    try {
        return value.dump() + "\n";
    } catch (const std::exception&) {
        return "{\"error\":{\"category\":\"internal\",\"message\":\"unrenderable\"}}\n";
    }
}

int64_t steadyNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

ProjectionRegistry::Admit boundAdmit(const EndpointContext& ctx, const ProjectionToken& token,
                                     std::string_view projectionBytes,
                                     std::optional<std::string_view> expectedDisplay) {
    std::optional<std::string> display = ctx.registry->displayFor(token);
    if (!display.has_value()) {
        return ProjectionRegistry::Admit::Unsigned;
    }
    int64_t nowNs = steadyNs();
    ResolvedSignals current = ctx.signals == nullptr
                                  ? ResolvedSignals::neverDelivered()
                                  : ctx.signals->resolve(*display, nowNs, ctx.allowDemoSignals);
    return ctx.registry->admitBound(token, projectionBytes, {current.revision, nowNs},
                                    expectedDisplay);
}

ActionClass classifyWithOverlay(const EndpointContext& ctx,
                               const std::optional<std::string>& action,
                               std::optional<ActionClass> declared) {
    if (ctx.actionOverlay == nullptr) {
        return classifyAction(action, declared);
    }
    return ctx.actionOverlay->resolve(action.value_or(""), declared);
}

bool touchRestricted(const DriveSnapshot& snapshot) {
    return !snapshot.trustworthy || snapshot.mask != kBaseline;
}

bool isTouchTarget(const Component& node) {
    // DICE next detail is identified by its catalog ID, not by its text.
    if (node.isInteractive() || (node.id() && *node.id() == "route-next")) {
        return true;
    }
    switch (node.type()) {
        case ComponentType::Button:
        case ComponentType::TextField:
        case ComponentType::CheckBox:
        case ComponentType::ChoicePicker:
        case ComponentType::Slider:
        case ComponentType::DateTimeInput:
        case ComponentType::Tabs:
            return true;
        default:
            return false;
    }
}

Json processInvokeRequest(const DriveRequest& request, const EndpointContext& ctx,
                          bool trustedVoice = false) {
    ActionClass cls = classifyWithOverlay(ctx, request.invokeAction, std::nullopt);
    Decision decision = request.snapshot.trustworthy &&
                                (trustedVoice || !touchRestricted(request.snapshot))
                            ? decideAction(cls, request.snapshot.mask, true)
                            : Decision::Refuse;
    std::string clsStr = className(cls);
    std::string decStr = decisionName(decision);
    Json response = Json::object();
    response["display"] = request.snapshot.display;
    response["mask"] = request.snapshot.mask;
    response["trustworthy"] = request.snapshot.trustworthy;
    response["source"] = sourceName(request.snapshot.source);
    response["action"] = request.invokeAction;
    response["class"] = clsStr;
    response["decision"] = decStr;
    if (ctx.registry != nullptr && decision != Decision::Refuse) {
        std::optional<ProjectionRegistry::Binding> binding;
        if (request.stateRevision) {
            binding = ProjectionRegistry::Binding{*request.stateRevision, steadyNs()};
        }
        const auto executor = trustedVoice ? ProjectionRegistry::ActionExecutor::TrustedVoice
                                           : ProjectionRegistry::ActionExecutor::Guest;
        ActionToken tok = ctx.registry->issueAction(request.snapshot.display, request.invokeAction,
                                                    clsStr, decStr, binding, executor);
        if (tok.id == 0) {
            throw ProtocolException(ProtocolCategory::Integrity, "could not issue action token");
        }
        response["actionToken"] = Json::object({{"v", kTokenVersion},
                                                {"id", std::to_string(tok.id)},
                                                {"nonce", nonceToHex(tok.nonce)},
                                                {"tag", tagToHex(tok.tag)}});
    }
    return response;
}

Json processExecuteRequest(const DriveRequest& request, const EndpointContext& ctx,
                           ProjectionRegistry::ActionExecutor executor) {
    ProjectionRegistry::ActionAuth auth = ProjectionRegistry::ActionAuth::Unsigned;
    if (ctx.registry != nullptr) {
        int64_t nowNs = steadyNs();
        ResolvedSignals current =
            ctx.signals == nullptr
                ? ResolvedSignals::neverDelivered()
                : ctx.signals->resolve(request.snapshot.display, nowNs, ctx.allowDemoSignals);
        auth = ctx.registry->consumeAction(request.actionToken, request.snapshot.display,
                                           request.invokeAction,
                                           ProjectionRegistry::Binding{current.revision, nowNs},
                                           /*confirmed=*/false, executor);
    }
    Json response = Json::object();
    response["execute"] = ProjectionRegistry::actionReason(auth);
    return response;
}

}  // namespace

DriveRequest driveRequestFromJson(const Json& wire, const EndpointContext& ctx) {
    if (!wire.is_object()) {
        throw ProtocolException(ProtocolCategory::Malformed, "request must be an object");
    }
    // Closed wire shape (additionalProperties: false): unknown top-level keys
    // reject rather than slide past into a newer/older peer's semantics.
    for (auto it = wire.begin(); it != wire.end(); ++it) {
        const std::string& key = it.key();
        if (key != "surfaceId" && key != "version" && key != "catalogId" &&
            key != "components" && key != "dataModel" && key != "root" &&
            key != "snapshot" && key != "display" && key != "op" && key != "action" &&
            key != "token" && key != "projection" && key != "actionToken") {
            throw ProtocolException(ProtocolCategory::Malformed,
                                    "unknown request field: " + key);
        }
    }
    DriveRequest request;
    if (wire.contains("op")) {
        if (!wire["op"].is_string()) {
            throw ProtocolException(ProtocolCategory::Malformed, "op must be a string");
        }
        request.op = wire["op"].get<std::string>();
        if (request.op != "drive" && request.op != "invoke" && request.op != "admit" &&
            request.op != "execute") {
            throw ProtocolException(ProtocolCategory::Malformed,
                                    "unknown op: " + request.op);
        }
    }
    if (request.op == "admit") {
        return parseAdmitRequest(wire, request);
    }
    if (request.op == "execute") {
        parseExecuteRequest(wire, request);
        return request;
    }
    if (wire.contains("token") || wire.contains("projection")) {
        throw ProtocolException(ProtocolCategory::Malformed,
                                "admit fields on a non-admit op");
    }
    if (wire.contains("actionToken")) {
        throw ProtocolException(ProtocolCategory::Malformed,
                                "actionToken field on a non-execute op");
    }
    if (wire.contains("display")) {
        if (!wire["display"].is_string()) {
            throw ProtocolException(ProtocolCategory::Malformed, "display must be a string");
        }
        request.snapshot.display = wire["display"].get<std::string>();
    }
    if (wire.contains("surfaceId")) {
        if (!wire["surfaceId"].is_string()) {
            throw ProtocolException(ProtocolCategory::Malformed, "surfaceId must be a string");
        }
        request.surfaceId = wire["surfaceId"].get<std::string>();
    }
    if (wire.contains("version")) {
        if (!wire["version"].is_string()) {
            throw ProtocolException(ProtocolCategory::Malformed, "version must be a string");
        }
        request.version = wire["version"].get<std::string>();
    }
    if (wire.contains("catalogId")) {
        // v1.0 declares catalogId optional (catalogId?); explicit null means
        // "no catalog", exactly as upstream. v0.9 requires it. Only
        // non-string non-null rejects.
        if (wire["catalogId"].is_null()) {
            if (request.version == "v0.9") {
                throw ProtocolException(ProtocolCategory::Malformed,
                                        "catalogId is required on v0.9");
            }
            request.catalogId = std::nullopt;
        } else {
            if (!wire["catalogId"].is_string()) {
                throw ProtocolException(ProtocolCategory::Malformed,
                                        "catalogId must be a string");
            }
            request.catalogId = wire["catalogId"].get<std::string>();
        }
    }
    if (request.op == "invoke") {
        auto actionIt = wire.find("action");
        if (actionIt == wire.end() || !actionIt->is_string()) {
            throw ProtocolException(ProtocolCategory::Malformed,
                                    "invoke needs an action string");
        }
        request.invokeAction = actionIt->get<std::string>();
    } else {
        auto componentsIt = wire.find("components");
        if (componentsIt == wire.end() || !componentsIt->is_array()) {
            throw ProtocolException(ProtocolCategory::Malformed, "components must be an array");
        }
        for (const Json& entry : *componentsIt) {
            if (!entry.is_object()) {
                throw ProtocolException(ProtocolCategory::Malformed,
                                        "component must be an object");
            }
            request.components.push_back(entry);
        }
        if (wire.contains("dataModel")) {
            if (!wire["dataModel"].is_object()) {
                throw ProtocolException(ProtocolCategory::Malformed,
                                        "dataModel must be an object");
            }
            request.dataModel = wire["dataModel"];
        }
        auto rootIt = wire.find("root");
        if (rootIt == wire.end() || !rootIt->is_string()) {
            throw ProtocolException(ProtocolCategory::Malformed, "root must be a string");
        }
        request.root = rootIt->get<std::string>();
    }
    auto snapshotIt = wire.find("snapshot");
    if (snapshotIt != wire.end()) {
        if (request.op == "invoke") {
            throw ProtocolException(ProtocolCategory::Malformed, "invoke needs trusted vehicle state");
        }
        // Guest-supplied vehicle state: demo loopback only. Production guests
        // send surfaces; the snapshot always resolves from the registry.
        if (!ctx.allowClientSnapshot) {
            throw ProtocolException(ProtocolCategory::Malformed,
                                    "client snapshots disabled (demo loopback only)");
        }
        if (!snapshotIt->is_object()) {
            throw ProtocolException(ProtocolCategory::Malformed, "snapshot must be an object");
        }
        const Json& snapshot = *snapshotIt;
        if (snapshot.contains("display")) {
            if (!snapshot["display"].is_string()) {
                throw ProtocolException(ProtocolCategory::Malformed, "display must be a string");
            }
            request.snapshot.display = snapshot["display"].get<std::string>();
        }
        auto maskIt = snapshot.find("mask");
        auto trustIt = snapshot.find("trustworthy");
        if (maskIt == snapshot.end() || !maskIt->is_number_integer()) {
            throw ProtocolException(ProtocolCategory::Malformed,
                                    "snapshot.mask must be an integer");
        }
        if (trustIt == snapshot.end() || !trustIt->is_boolean()) {
            throw ProtocolException(ProtocolCategory::Malformed,
                                    "snapshot.trustworthy must be a bool");
        }
        // Negative masks happen to fail closed via two's-complement bit tests;
        // reject explicitly so the guarantee never depends on that accident.
        // int64 first: get<int>() silently truncates out-of-range values, so
        // a hostile 2^32+511 would forge mask 511.
        int64_t wideMask = maskIt->get<int64_t>();
        if (wideMask < 0 || wideMask > 2147483647LL) {
            throw ProtocolException(ProtocolCategory::Malformed, "snapshot.mask out of range");
        }
        request.snapshot.mask = static_cast<int>(wideMask);
        request.snapshot.trustworthy = trustIt->get<bool>();
        request.snapshot.maxString = optionalInt(snapshot, "maxString");
        request.snapshot.maxItems = optionalInt(snapshot, "maxItems");
        request.snapshot.maxDepth = optionalInt(snapshot, "maxDepth");
        request.snapshot.source = RestrictionsSource::Demo;
        if (effectiveBindAdmit(ctx) && ctx.signals != nullptr) {
            auto live = ctx.signals->resolve(request.snapshot.display, steadyNs(),
                                             ctx.allowDemoSignals);
            const auto& demo = request.snapshot;
            if (live.sameEffectiveState(
                    {demo.mask, demo.trustworthy, demo.maxString, demo.maxItems, demo.maxDepth})) {
                request.stateRevision = live.revision;
            }
        }
        return request;
    }
    // Production path: resolve from trusted signals (fail-closed default when
    // no registry is wired, so a bare driveTransaction can never self-certify).
    ResolvedSignals resolved = ctx.signals == nullptr
                                   ? ResolvedSignals::neverDelivered()
                                   : ctx.signals->resolve(request.snapshot.display, steadyNs(),
                                                          ctx.allowDemoSignals);
    request.snapshot.mask = resolved.mask;
    request.snapshot.trustworthy = resolved.trustworthy;
    request.snapshot.maxString = resolved.maxString;
    request.snapshot.maxItems = resolved.maxItems;
    request.snapshot.maxDepth = resolved.maxDepth;
    request.snapshot.source = resolved.source;
    request.stateRevision = resolved.revision;
    return request;
}

Json processDriveRequest(const DriveRequest& request, const EndpointContext& ctx) {
    if (request.op == "invoke") {
        return processInvokeRequest(request, ctx);
    }
    if (request.op == "execute") {
        return processExecuteRequest(request, ctx, ProjectionRegistry::ActionExecutor::Guest);
    }
    if (request.op == "admit") {
        // No registry (bare transaction) admits nothing: fail-closed.
        std::optional<std::string_view> expectedDisplay;
        if (request.admitDisplay.has_value()) {
            expectedDisplay = *request.admitDisplay;
        }
        ProjectionRegistry::Admit admit = ProjectionRegistry::Admit::Unsigned;
        if (ctx.registry != nullptr && effectiveBindAdmit(ctx)) {
            admit = boundAdmit(ctx, request.token, request.projectionBytes, expectedDisplay);
        } else if (ctx.registry != nullptr) {
            admit = ctx.registry->admit(request.token, request.projectionBytes, expectedDisplay);
        }
        Json response = Json::object();
        response["admit"] = ProjectionRegistry::reason(admit);
        return response;
    }
    const bool protectedDisplay = ctx.protectedDisplay &&
                                  request.snapshot.display == *ctx.protectedDisplay;
    if (protectedDisplay && !ctx.canIssueProtectedDisplay) {
        throw ProtocolException(ProtocolCategory::Integrity, "display reserved for renderer");
    }
    MessageProcessor processor("automotive", {"v0.9", "1.0"});
    // The stateful path classifies through the same overlay (the resolver
    // interface exists for exactly this): one table for both paths.
    if (ctx.actionOverlay != nullptr) {
        processor.setActionClassResolver(ctx.actionOverlay);
    }
    // Honor the negotiated version: v0.9 surfaces carry no extended payload,
    // so their one-shot ingests components through the versioned update path
    // (dataModel stays empty, exactly as a v0.9 client would send). Anything
    // outside the negotiated set fails closed before surface creation
    // (previously every version silently executed as v1.0).
    if (request.version == "v0.9") {
        processor.process(Message::createSurface(request.version, request.surfaceId,
                                                 request.catalogId.value_or("automotive")));
        processor.process(Message::updateComponents(request.version, request.surfaceId,
                                                   request.components));
    } else if (request.version == "1.0") {
        processor.process(Message::createSurfaceV1(request.surfaceId, request.catalogId,
                                                   request.components, request.dataModel,
                                                   Json::object(), false));
    } else {
        throw ProtocolException(ProtocolCategory::Malformed,
                                "unsupported version: " + request.version);
    }
    const Surface* surface = processor.surface(request.surfaceId);
    Component projected = surface->project(request.root);

    ComponentSet allowed;
    ValueLimits limits = ValueLimits::unrestricted();
    if (request.snapshot.trustworthy) {
        allowed = allowedComponents(request.snapshot.mask);
        limits = ValueLimits::from(request.snapshot.mask, request.snapshot.maxString,
                                   request.snapshot.maxItems, request.snapshot.maxDepth);
    } else {
        allowed = failClosedComponents();
        limits = ValueLimits::failClosed();
    }
    std::optional<Component> pruned = touchRestricted(request.snapshot)
        ? pruneTree(projected, allowed, isTouchTarget)
        : pruneTree(projected, allowed);
    std::optional<Component> finalTree;
    if (pruned.has_value()) {
        finalTree = applyLimits(*pruned, limits);
    }

    Json decisions = Json::object();
    Json classes = Json::object();
    if (finalTree.has_value()) {
        std::function<void(const Component&)> walk = [&](const Component& node) {
            if (node.isInteractive() && node.id().has_value()) {
                ActionClass cls =
                    classifyWithOverlay(ctx, node.action(), node.actionClass());
                decisions[*node.id()] = decisionName(
                    decideAction(cls, request.snapshot.mask, request.snapshot.trustworthy));
                classes[*node.id()] = className(cls);
            }
            for (const Component& child : node.children()) {
                walk(child);
            }
        };
        walk(*finalTree);
    }

    // Ids the policy removed between projection and the final tree.
    std::map<std::string, std::string> beforeIds;
    collectIds(projected, beforeIds);
    std::map<std::string, std::string> afterIds;
    if (finalTree.has_value()) {
        collectIds(*finalTree, afterIds);
    }
    Json removed = Json::array();
    for (const auto& [id, type] : beforeIds) {
        if (afterIds.find(id) == afterIds.end()) {
            removed.push_back({{"id", id}, {"type", type}});
        }
    }

    Json response = Json::object();
    response["display"] = request.snapshot.display;
    response["mask"] = request.snapshot.mask;
    response["trustworthy"] = request.snapshot.trustworthy;
    response["source"] = sourceName(request.snapshot.source);
    response["projection"] = finalTree.has_value() ? componentToJson(*finalTree) : Json(nullptr);
    response["decisions"] = std::move(decisions);
    response["classes"] = std::move(classes);
    response["removed"] = std::move(removed);
    if (ctx.registry != nullptr) {
        // Issue over the serialized projection bytes the renderer echoes back
        // verbatim; v2 tokens carry integer version 2, decimal u64 id, and
        // 64-char lowercase hex keyed BLAKE2b-256 MAC.
        // Filed under the resolved display + state for bound admission.
        std::string bytes = response["projection"].dump();
        std::optional<ProjectionRegistry::Binding> binding;
        if (effectiveBindAdmit(ctx) && request.stateRevision) {
            binding = ProjectionRegistry::Binding{*request.stateRevision, steadyNs()};
        }
        const bool trustedDisplay = request.snapshot.trustworthy &&
                                    request.snapshot.source == RestrictionsSource::Delivered;
        ProjectionToken token = ctx.registry->issue(request.snapshot.display, bytes, binding,
                                                    trustedDisplay, protectedDisplay);
        if (token.id == 0) {
            throw ProtocolException(ProtocolCategory::Integrity, "could not issue projection token");
        }
        response["token"] = Json::object({{"v", kTokenVersion},
                                          {"id", std::to_string(token.id)},
                                          {"tag", tagToHex(token.tag)}});
    }
    return response;
}

std::string driveTransaction(const std::string& requestText) {
    return driveTransaction(requestText, EndpointContext());
}

namespace {

template <typename Process>
std::string transactionReply(Process&& process) {
    try {
        return renderJson(process());
    } catch (const ProtocolException& e) {
        Json error = Json::object();
        error["error"] = {{"category", categoryName(e.category())}, {"message", e.what()}};
        return renderJson(error);
    } catch (const Json::parse_error& e) {
        Json error = Json::object();
        error["error"] = {{"category", "malformed"},
                          {"message", std::string("request is not JSON: ") + e.what()}};
        return renderJson(error);
    } catch (const std::exception& e) {
        Json error = Json::object();
        error["error"] = {{"category", "integrity"},
                          {"message", std::string("internal error: ") + e.what()}};
        return renderJson(error);
    }
}

}  // namespace

std::string driveTransaction(const std::string& requestText, const EndpointContext& ctx) {
    return transactionReply([&] {
        Json wire = BoundedJsonParser::parse(requestText);
        return processDriveRequest(driveRequestFromJson(wire, ctx), ctx);
    });
}

bool isTrustedVoiceSignal(const Json& signal) {
    if (!signal.is_object() || !signal.contains("op")) {
        return false;
    }
    return signal["op"] == "voice-invoke" || signal["op"] == "voice-execute";
}

std::string trustedVoiceTransaction(const Json& signal, const EndpointContext& ctx) {
    return transactionReply([&] {
        if (signal.is_object() && signal.contains("op") && signal["op"] == "voice-execute") {
            DriveRequest request;
            parseExecuteRequest(signal, request);
            return processExecuteRequest(request, ctx,
                                         ProjectionRegistry::ActionExecutor::TrustedVoice);
        }
        if (!signal.is_object() || signal.size() != 3 || !signal.contains("op") ||
            signal["op"] != "voice-invoke" ||
            !signal.contains("display") || !signal["display"].is_string() ||
            !signal.contains("action") || !signal["action"].is_string()) {
            throw ProtocolException(ProtocolCategory::Malformed,
                                    "voice-invoke requires op, display and action only");
        }
        Json wire = signal;
        wire["op"] = "invoke";
        return processInvokeRequest(driveRequestFromJson(wire, ctx), ctx, true);
    });
}

}  // namespace a2ui
