// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "surface.h"

#include "protocol_exception.h"
#include "protocol_versions.h"
#include "text_util.h"

namespace a2ui {
namespace {

// Parses an RFC 6901 JSON pointer. URI-fragment pointers are intentionally
// unsupported.
std::vector<std::string> parsePointer(const std::string& pointer) {
    if (pointer.empty()) {
        return {};
    }
    if (pointer[0] != '/') {
        throw ProtocolException(ProtocolCategory::Malformed,
                                "data model path must be an RFC 6901 JSON pointer: " + pointer);
    }
    std::vector<std::string> decoded;
    size_t start = 1;
    while (true) {
        size_t slash = pointer.find('/', start);
        std::string token = pointer.substr(start, slash == std::string::npos
                                                      ? std::string::npos
                                                      : slash - start);
        std::string out;
        out.reserve(token.size());
        for (size_t i = 0; i < token.size(); ++i) {
            char c = token[i];
            if (c != '~') {
                out.push_back(c);
                continue;
            }
            if (++i >= token.size()) {
                throw ProtocolException(
                    ProtocolCategory::Malformed,
                    "data model path has an invalid JSON pointer escape: " + pointer);
            }
            char escape = token[i];
            if (escape == '0') {
                out.push_back('~');
            } else if (escape == '1') {
                out.push_back('/');
            } else {
                throw ProtocolException(
                    ProtocolCategory::Malformed,
                    "data model path has an invalid JSON pointer escape: " + pointer);
            }
        }
        decoded.push_back(std::move(out));
        if (slash == std::string::npos) {
            break;
        }
        start = slash + 1;
    }
    return decoded;
}

}  // namespace

Surface::Surface(std::string surfaceId, std::string catalogId)
    : Surface(std::move(surfaceId), std::string(kProtocolV09), std::move(catalogId), Json::object(),
              false) {}

Surface::Surface(std::string surfaceId, std::string version, std::optional<std::string> catalogId,
                 Json metadata, bool sendDataModel)
    : surfaceId_(std::move(surfaceId)),
      version_(std::move(version)),
      catalogId_(std::move(catalogId)),
      metadata_(std::move(metadata)),
      sendDataModel_(sendDataModel) {}

const Json* Surface::findComponent(const std::string& id) const {
    auto it = index_.find(id);
    if (it == index_.end()) {
        return nullptr;
    }
    return &components_[it->second].second;
}

void Surface::putComponent(const std::string& id, const Json& props) {
    auto it = index_.find(id);
    if (it != index_.end()) {
        Json& existing = components_[it->second].second;
        for (auto prop = props.begin(); prop != props.end(); ++prop) {
            existing[prop.key()] = prop.value();
        }
        return;
    }
    index_[id] = components_.size();
    components_.emplace_back(id, props);
}

void Surface::writeDataModel(const std::string& pointer, const Json& value) {
    std::vector<std::string> parts = parsePointer(pointer);
    if (parts.empty()) {
        if (!value.is_object()) {
            throw ProtocolException(ProtocolCategory::Malformed,
                                    "the data model root must remain an object");
        }
        dataModel_ = value;
        return;
    }
    Json* node = &dataModel_;
    for (size_t i = 0; i + 1 < parts.size(); ++i) {
        auto it = node->find(parts[i]);
        if (it == node->end() || it->is_null()) {
            (*node)[parts[i]] = Json::object();
            node = &(*node)[parts[i]];
        } else if (it->is_object()) {
            node = &(*it);
        } else {
            throw ProtocolException(ProtocolCategory::Malformed,
                                    "data model path " + pointer +
                                        " traverses a non-object at '" + parts[i] + "'");
        }
    }
    const std::string& leaf = parts.back();
    if (value.is_null() && isProtocolV1(version_)) {
        node->erase(leaf);
        return;
    }
    (*node)[leaf] = value;
}

Json Surface::readDataModel(const std::string& pointer) const {
    std::vector<std::string> parts = parsePointer(pointer);
    const Json* node = &dataModel_;
    for (const std::string& part : parts) {
        // A null intermediate holds no values below it: same answer as a
        // missing key (writeDataModel replaces nulls with objects, so read
        // must not throw where write proceeds).
        if (node->is_null()) {
            return Json(nullptr);
        }
        if (!node->is_object()) {
            throw ProtocolException(ProtocolCategory::Malformed,
                                    "data model path " + pointer + " traverses a non-object at '" +
                                        part + "'");
        }
        auto it = node->find(part);
        if (it == node->end()) {
            return Json(nullptr);
        }
        node = &(*it);
    }
    return *node;
}

Component Surface::project(const std::string& rootId) const {
    const Json* root = findComponent(rootId);
    if (root == nullptr) {
        throw ProtocolException(ProtocolCategory::Integrity,
                                "surface " + surfaceId_ + " has no component with id " + rootId);
    }
    std::unordered_set<std::string> seen;
    int expanded = 0;
    return projectOne(rootId, *root, seen, 1, expanded);
}

Component Surface::projectOne(const std::string& id, const Json& props,
                              std::unordered_set<std::string>& seen, int depth,
                              int& expanded) const {
    if (depth > kMaxProjectionDepth) {
        throw ProtocolException(ProtocolCategory::Integrity,
                                "component graph exceeds maximum depth " +
                                    std::to_string(kMaxProjectionDepth));
    }
    if (expanded >= kMaxProjectedComponents) {
        throw ProtocolException(ProtocolCategory::Integrity,
                                "component graph exceeds maximum size " +
                                    std::to_string(kMaxProjectedComponents));
    }
    // Repeat-or-cycle rejection, unchanged in meaning: projection is a
    // strict tree, so any id seen twice anywhere in this projection rejects.
    // (A set merely finds the repeat in O(1) instead of O(N).)
    if (!seen.insert(id).second) {
        throw ProtocolException(ProtocolCategory::Integrity,
                                "component graph repeats or cycles through " + id);
    }
    ++expanded;

    // Explicit shape check (parity with MessageProcessor::checkComponent):
    // props.value("component", "") would throw a bare nlohmann type_error
    // on non-string values, miscategorized downstream as integrity.
    auto typeIt = props.find("component");
    if (typeIt != props.end() && !typeIt->is_string()) {
        throw ProtocolException(ProtocolCategory::Malformed,
                                "component " + id + " has non-string type " +
                                    typeIt->dump());
    }
    std::string typeName = typeIt != props.end() ? typeIt->get<std::string>() : "";
    std::optional<ComponentType> type = fromCatalogName(typeName);
    if (!type.has_value()) {
        throw ProtocolException(ProtocolCategory::Catalog,
                                "component " + id + " has type " +
                                    props.value("component", Json(nullptr)).dump() +
                                    ", which the negotiated catalog does not define");
    }
    Component::Builder builder(*type);
    builder.setId(id)
        .setTitle(resolve(props.value("title", Json(nullptr))))
        .setSubtitle(resolve(props.value("subtitle", Json(nullptr))))
        .setAction(resolve(props.value("action", Json(nullptr))))
        .setVoicePhrase(resolve(props.value("voicePhrase", Json(nullptr))))
        .setActionClass(declaredClass(id, props.value("actionClass", Json(nullptr))));

    auto childrenIt = props.find("children");
    if (childrenIt == props.end()) {
        return std::move(builder).build();  // leaf: no children key
    }
    // Present-but-misshapen children reject (Malformed: a wire-shape fault,
    // not a graph fault): silently dropping a non-array would render a
    // subtree the agent believes exists.
    if (!childrenIt->is_array()) {
        throw ProtocolException(ProtocolCategory::Malformed,
                                "component " + id + " has non-array children");
    }
    for (const Json& childId : *childrenIt) {
        if (!childId.is_string()) {
            throw ProtocolException(ProtocolCategory::Malformed,
                                    "component " + id + " has non-string child " +
                                        childId.dump());
        }
        std::string childName = childId.get<std::string>();
        const Json* child = findComponent(childName);
        if (child == nullptr) {
            throw ProtocolException(ProtocolCategory::Integrity,
                                    "component " + id + " references unknown child " +
                                        childId.dump());
        }
        builder.addChild(projectOne(childName, *child, seen, depth + 1, expanded));
    }
    return std::move(builder).build();
}

std::string Surface::requireDeclaredAction(const std::string& componentId) const {
    const Json* props = findComponent(componentId);
    if (props == nullptr) {
        throw ProtocolException(ProtocolCategory::Integrity,
                                "surface " + surfaceId_ + " has no component with id " +
                                    componentId);
    }
    std::optional<std::string> action = resolve(props->value("action", Json(nullptr)));
    if (!action.has_value()) {
        throw ProtocolException(ProtocolCategory::Integrity,
                                "component " + componentId + " carries no action");
    }
    return *action;
}

std::optional<ActionClass> Surface::declaredActionClass(const std::string& componentId) const {
    const Json* props = findComponent(componentId);
    if (props == nullptr) {
        return std::nullopt;
    }
    return declaredClass(componentId, props->value("actionClass", Json(nullptr)));
}

std::optional<ActionClass> Surface::declaredClass(const std::string& id, const Json& value) {
    if (value.is_null()) {
        return std::nullopt;
    }
    // Java valueOf(String.valueOf(value).trim()): non-strings stringify first.
    std::string name = value.is_string() ? value.get<std::string>() : value.dump();
    std::optional<ActionClass> parsed = actionClassFromString(trimAscii(name));
    if (!parsed.has_value()) {
        throw ProtocolException(ProtocolCategory::Malformed,
                                "component " + id + " declares actionClass " + value.dump() +
                                    ", which is not an action class");
    }
    return parsed;
}

std::optional<std::string> Surface::resolve(const Json& value) const {
    if (value.is_null()) {
        return std::nullopt;
    }
    if (value.is_object()) {
        auto pathIt = value.find("path");
        if (pathIt != value.end() && pathIt->is_string()) {
            Json resolved = readDataModel(pathIt->get<std::string>());
            if (resolved.is_null()) {
                return std::nullopt;
            }
            return jsonToString(resolved);
        }
    }
    return jsonToString(value);
}

}  // namespace a2ui
