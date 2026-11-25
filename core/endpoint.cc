// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "endpoint.h"

#include <functional>
#include <map>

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
    Json out = Json::object();
    if (component.id().has_value()) {
        out["id"] = *component.id();
    }
    out["type"] = std::string(catalogName(component.type()));
    if (component.title().has_value()) {
        out["title"] = *component.title();
    }
    if (component.subtitle().has_value()) {
        out["subtitle"] = *component.subtitle();
    }
    if (component.action().has_value()) {
        out["action"] = *component.action();
    }
    Json children = Json::array();
    for (const Component& child : component.children()) {
        children.push_back(componentToJson(child));
    }
    out["children"] = std::move(children);
    return out;
}

void collectIds(const Component& node, std::map<std::string, std::string>& out) {
    if (node.id().has_value()) {
        out[*node.id()] = std::string(catalogName(node.type()));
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
    return it->get<int>();
}

}  // namespace

DriveRequest driveRequestFromJson(const Json& wire) {
    if (!wire.is_object()) {
        throw ProtocolException(ProtocolCategory::Malformed, "request must be an object");
    }
    DriveRequest request;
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
        if (!wire["catalogId"].is_string()) {
            throw ProtocolException(ProtocolCategory::Malformed, "catalogId must be a string");
        }
        request.catalogId = wire["catalogId"].get<std::string>();
    }
    auto componentsIt = wire.find("components");
    if (componentsIt == wire.end() || !componentsIt->is_array()) {
        throw ProtocolException(ProtocolCategory::Malformed, "components must be an array");
    }
    for (const Json& entry : *componentsIt) {
        if (!entry.is_object()) {
            throw ProtocolException(ProtocolCategory::Malformed, "component must be an object");
        }
        request.components.push_back(entry);
    }
    if (wire.contains("dataModel")) {
        if (!wire["dataModel"].is_object()) {
            throw ProtocolException(ProtocolCategory::Malformed, "dataModel must be an object");
        }
        request.dataModel = wire["dataModel"];
    }
    auto rootIt = wire.find("root");
    if (rootIt == wire.end() || !rootIt->is_string()) {
        throw ProtocolException(ProtocolCategory::Malformed, "root must be a string");
    }
    request.root = rootIt->get<std::string>();
    auto snapshotIt = wire.find("snapshot");
    if (snapshotIt == wire.end() || !snapshotIt->is_object()) {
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
        throw ProtocolException(ProtocolCategory::Malformed, "snapshot.mask must be an integer");
    }
    if (trustIt == snapshot.end() || !trustIt->is_boolean()) {
        throw ProtocolException(ProtocolCategory::Malformed, "snapshot.trustworthy must be a bool");
    }
    request.snapshot.mask = maskIt->get<int>();
    request.snapshot.trustworthy = trustIt->get<bool>();
    request.snapshot.maxString = optionalInt(snapshot, "maxString");
    request.snapshot.maxItems = optionalInt(snapshot, "maxItems");
    request.snapshot.maxDepth = optionalInt(snapshot, "maxDepth");
    return request;
}

Json processDriveRequest(const DriveRequest& request) {
    MessageProcessor processor("automotive", {"v0.9", "1.0"});
    processor.process(Message::createSurfaceV1(request.surfaceId, request.catalogId,
                                               request.components, request.dataModel,
                                               Json::object(), false));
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
    std::optional<Component> pruned = pruneTree(projected, allowed);
    std::optional<Component> finalTree;
    if (pruned.has_value()) {
        finalTree = applyLimits(*pruned, limits);
    }

    Json decisions = Json::object();
    Json classes = Json::object();
    if (finalTree.has_value()) {
        std::function<void(const Component&)> walk = [&](const Component& node) {
            if (node.isInteractive() && node.id().has_value()) {
                ActionClass cls = classifyAction(node.action(), node.actionClass());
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
    response["projection"] = finalTree.has_value() ? componentToJson(*finalTree) : Json(nullptr);
    response["decisions"] = std::move(decisions);
    response["classes"] = std::move(classes);
    response["removed"] = std::move(removed);
    return response;
}

std::string driveTransaction(const std::string& requestText) {
    try {
        Json wire = Json::parse(requestText);
        return processDriveRequest(driveRequestFromJson(wire)).dump() + "\n";
    } catch (const ProtocolException& e) {
        Json error = Json::object();
        error["error"] = {{"category", categoryName(e.category())}, {"message", e.what()}};
        return error.dump() + "\n";
    } catch (const Json::parse_error& e) {
        Json error = Json::object();
        error["error"] = {{"category", "malformed"},
                          {"message", std::string("request is not JSON: ") + e.what()}};
        return error.dump() + "\n";
    } catch (const std::exception& e) {
        Json error = Json::object();
        error["error"] = {{"category", "integrity"},
                          {"message", std::string("internal error: ") + e.what()}};
        return error.dump() + "\n";
    }
}

}  // namespace a2ui
