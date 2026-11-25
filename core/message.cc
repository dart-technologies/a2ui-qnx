// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "message.h"

#include <sstream>

namespace a2ui {

Message Message::createSurface(std::string version, std::string surfaceId, std::string catalogId) {
    Message message;
    message.kind = MessageKind::CreateSurface;
    message.version = std::move(version);
    message.surfaceId = std::move(surfaceId);
    message.catalogId = std::move(catalogId);
    return message;
}

Message Message::createSurfaceV1(std::string surfaceId, std::optional<std::string> catalogId,
                                 std::vector<Json> initialComponents, Json initialDataModel,
                                 Json metadata, bool sendDataModel) {
    Message message;
    message.kind = MessageKind::CreateSurface;
    message.version = std::string(kProtocolV1);
    message.surfaceId = std::move(surfaceId);
    message.catalogId = std::move(catalogId);
    message.components = std::move(initialComponents);
    message.initialDataModel = std::move(initialDataModel);
    message.metadata = std::move(metadata);
    message.sendDataModel = sendDataModel;
    return message;
}

Message Message::updateComponents(std::string version, std::string surfaceId,
                                  std::vector<Json> components) {
    Message message;
    message.kind = MessageKind::UpdateComponents;
    message.version = std::move(version);
    message.surfaceId = std::move(surfaceId);
    message.components = std::move(components);
    return message;
}

Message Message::updateDataModel(std::string version, std::string surfaceId, std::string path,
                                 Json value) {
    Message message;
    message.kind = MessageKind::UpdateDataModel;
    message.version = std::move(version);
    message.surfaceId = std::move(surfaceId);
    message.path = std::move(path);
    message.value = std::move(value);
    return message;
}

Message Message::deleteSurface(std::string version, std::string surfaceId) {
    Message message;
    message.kind = MessageKind::DeleteSurface;
    message.version = std::move(version);
    message.surfaceId = std::move(surfaceId);
    return message;
}

Json Message::componentEntry(const std::string& id, const std::string& component) {
    Json entry = Json::object();
    entry["id"] = id;
    entry["component"] = component;
    return entry;
}

std::string Message::toString() const {
    std::ostringstream out;
    switch (kind) {
        case MessageKind::CreateSurface:
            out << "CREATE_SURFACE";
            break;
        case MessageKind::UpdateComponents:
            out << "UPDATE_COMPONENTS";
            break;
        case MessageKind::UpdateDataModel:
            out << "UPDATE_DATA_MODEL";
            break;
        case MessageKind::DeleteSurface:
            out << "DELETE_SURFACE";
            break;
    }
    out << "(" << surfaceId;
    if (path.has_value()) {
        out << " " << *path;
    }
    out << ")";
    return out.str();
}

}  // namespace a2ui
