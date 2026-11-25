// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Port of art.dart.a2ui.protocol.A2uiMessage: one A2UI lifecycle message.
//
//   { version: "v0.9", createSurface:    { surfaceId, catalogId } }
//   { version: "1.0",  createSurface:    { surfaceId, catalogId?, components?,
//                                          dataModel?, metadata?, sendDataModel? } }
//   { version,         updateComponents: { surfaceId, components: [...] } }
//   { version,         updateDataModel:  { surfaceId, path, value } }
//   { version,         deleteSurface:    { surfaceId } }
//
// v1.0 component entries may carry the envelope mixins @catalogId,
// @accessibility, @metadata and @checks; pre-1.0 entries reject @-prefixed
// keys.

#include <optional>
#include <string>
#include <vector>

#include "json.h"
#include "protocol_versions.h"

namespace a2ui {

enum class MessageKind {
    CreateSurface,
    UpdateComponents,
    UpdateDataModel,
    DeleteSurface,
};

struct Message {
    MessageKind kind;
    std::string version;
    std::string surfaceId;
    std::optional<std::string> catalogId;
    std::vector<Json> components;
    std::optional<std::string> path;
    // A JSON null deletes on v1.0 surfaces and stores a null pre-1.0, exactly
    // as in Java (no separate absent state).
    Json value = Json(nullptr);
    Json initialDataModel = Json::object();
    Json metadata = Json::object();
    bool sendDataModel = false;

    static Message createSurface(std::string version, std::string surfaceId,
                                 std::string catalogId);
    // A v1.0 createSurface with the extended payload.
    static Message createSurfaceV1(std::string surfaceId, std::optional<std::string> catalogId,
                                   std::vector<Json> initialComponents, Json initialDataModel,
                                   Json metadata, bool sendDataModel);
    static Message updateComponents(std::string version, std::string surfaceId,
                                    std::vector<Json> components);
    static Message updateDataModel(std::string version, std::string surfaceId, std::string path,
                                   Json value);
    static Message deleteSurface(std::string version, std::string surfaceId);

    // A component entry for building traces in tests and fixtures.
    static Json componentEntry(const std::string& id, const std::string& component);

    std::string toString() const;
};

}  // namespace a2ui
