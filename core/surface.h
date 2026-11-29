// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Port of art.dart.a2ui.protocol.A2uiSurface: live state for one surface —
// its catalog, its components in insertion order, and its data model.
//
// Mutated only by the message processor, which alone has seen the messages in
// order. Components live in a vector (insertion order, linear lookup:
// surfaces hold tens of entries, and updateComponents order is render order).

#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "action_class.h"
#include "component.h"
#include "json.h"

namespace a2ui {

class Surface {
 public:
    Surface(std::string surfaceId, std::string catalogId);
    Surface(std::string surfaceId, std::string version, std::optional<std::string> catalogId,
            Json metadata, bool sendDataModel);
    // Structural copy (nlohmann values already copy deeply).
    Surface(const Surface&) = default;

    const std::string& surfaceId() const { return surfaceId_; }
    const std::string& version() const { return version_; }
    const std::optional<std::string>& catalogId() const { return catalogId_; }
    const Json& metadata() const { return metadata_; }
    bool sendDataModel() const { return sendDataModel_; }

    // Deep snapshots; copies, so a caller cannot rewrite an action the policy
    // then trusts.
    std::vector<std::pair<std::string, Json>> components() const { return components_; }
    Json dataModel() const { return dataModel_; }

    // Adds or merges a component. Deep-copies, so a sender keeping a reference
    // cannot change the surface later.
    void putComponent(const std::string& id, const Json& props);

    // Writes a JSON-pointer path such as `/user/name`, creating intermediate
    // objects. A pointer through a non-object is MALFORMED, never a silent
    // overwrite. On v1.0 surfaces a null value deletes the key; pre-1.0
    // surfaces keep the historical store-a-null behaviour.
    void writeDataModel(const std::string& pointer, const Json& value);

    // Reads a JSON-pointer path, or null if absent.
    Json readDataModel(const std::string& pointer) const;

    // Projects this surface into the renderer-facing tree, resolving
    // {"path": "/user/name"} bindings against the data model.
    Component project(const std::string& rootId) const;

    // The action this component carries, resolved exactly as the projection
    // does. Throws if the component does not exist or carries no action.
    std::string requireDeclaredAction(const std::string& componentId) const;

    // The action class the surface declares for this component, or nullopt.
    std::optional<ActionClass> declaredActionClass(const std::string& componentId) const;

 private:
    static constexpr int kMaxProjectionDepth = 64;
    static constexpr int kMaxProjectedComponents = 1000;

    const Json* findComponent(const std::string& id) const;
    Component projectOne(const std::string& id, const Json& props,
                         std::unordered_set<std::string>& seen, int depth,
                         int& expanded) const;
    static std::optional<ActionClass> declaredClass(const std::string& id, const Json& value);
    std::optional<std::string> resolve(const Json& value) const;

    std::string surfaceId_;
    std::string version_;
    std::optional<std::string> catalogId_;
    Json metadata_;
    bool sendDataModel_;
    std::vector<std::pair<std::string, Json>> components_;
    // Id -> index into components_. The vector keeps deterministic iteration
    // order; the index keeps lookup O(1). Indices stay valid across vector
    // reallocation (only positions are stored, never pointers).
    std::unordered_map<std::string, size_t> index_;
    Json dataModel_ = Json::object();
};

}  // namespace a2ui
