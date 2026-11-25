// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "message_processor.h"

#include "protocol_exception.h"
#include "protocol_versions.h"
#include "restriction_policy.h"
#include "text_util.h"

namespace a2ui {
namespace {

// The default reader: fully restricted and untrustworthy, so an unwired host
// stays gated.
class FailClosedReader : public MessageProcessor::RestrictionReader {
 public:
    int activeRestrictions() override { return kFullyRestricted; }
    bool isTrustworthy() override { return false; }
};

MessageProcessor::RestrictionReading currentReading(MessageProcessor::RestrictionReader& reader) {
    return {reader.activeRestrictions(), reader.isTrustworthy()};
}

void collectSpeakable(const Component& node, const std::string& needle,
                      std::vector<const Component*>& out) {
    std::optional<std::string> phrase = node.voicePhrase();
    if (phrase.has_value() && lowerAscii(trimAscii(*phrase)) == needle &&
        node.id().has_value()) {
        out.push_back(&node);
    }
    for (const Component& child : node.children()) {
        collectSpeakable(child, needle, out);
    }
}

std::string escapePointerSegment(const std::string& segment) {
    std::string out;
    for (char c : segment) {
        if (c == '~') {
            out += "~0";
        } else if (c == '/') {
            out += "~1";
        } else {
            out.push_back(c);
        }
    }
    return out;
}

}  // namespace

MessageProcessor::MessageProcessor(std::string acceptedCatalogId,
                                   std::set<std::string> acceptedVersions)
    : acceptedCatalogId_(std::move(acceptedCatalogId)),
      acceptedVersions_(std::move(acceptedVersions)),
      restrictionReader_(std::make_shared<FailClosedReader>()) {}

void MessageProcessor::setRestrictionReader(std::shared_ptr<RestrictionReader> reader) {
    restrictionReader_ =
        reader ? std::move(reader) : std::shared_ptr<RestrictionReader>(new FailClosedReader());
}

const Surface* MessageProcessor::surface(const std::string& surfaceId) const {
    auto it = surfaces_.find(surfaceId);
    return it == surfaces_.end() ? nullptr : &it->second;
}

void MessageProcessor::reset() {
    surfaces_.clear();
}

void MessageProcessor::process(const Message& message) {
    if (acceptedVersions_.find(message.version) == acceptedVersions_.end()) {
        throw ProtocolException(ProtocolCategory::Catalog,
                                "protocol version " + message.version + " not negotiated");
    }
    switch (message.kind) {
        case MessageKind::CreateSurface:
            createSurface(message);
            return;
        case MessageKind::UpdateComponents:
            updateComponents(message);
            return;
        case MessageKind::UpdateDataModel: {
            Surface& dataSurface = requireSurface(message.surfaceId);
            requireSurfaceVersion(dataSurface, message);
            if (!message.path.has_value()) {
                throw ProtocolException(ProtocolCategory::Malformed,
                                        "updateDataModel needs a path");
            }
            dataSurface.writeDataModel(*message.path, message.value);
            return;
        }
        case MessageKind::DeleteSurface: {
            Surface& deleted = requireSurface(message.surfaceId);
            requireSurfaceVersion(deleted, message);
            surfaces_.erase(message.surfaceId);
            return;
        }
    }
    // Unreachable: a new Kind must fail here, not fall through.
    throw ProtocolException(ProtocolCategory::Malformed, "unhandled message kind");
}

void MessageProcessor::processAll(const std::vector<Message>& messages) {
    std::map<std::string, Surface> before = surfaces_;
    try {
        for (const Message& message : messages) {
            process(message);
        }
    } catch (...) {
        surfaces_ = std::move(before);
        throw;
    }
}

Decision MessageProcessor::dispatchAction(const std::string& surfaceId, const std::string& componentId,
                                          const std::string& action, const Json& payload,
                                          std::optional<ActionClass> declaredClass) {
    return dispatchAction(surfaceId, componentId, action, payload, declaredClass,
                          *restrictionReader_);
}

Decision MessageProcessor::dispatchAction(const std::string& surfaceId, const std::string& componentId,
                                          const std::string& action, const Json& payload) {
    return dispatchAction(surfaceId, componentId, action, payload, std::nullopt);
}

Decision MessageProcessor::dispatchAction(const std::string& surfaceId, const std::string& componentId,
                                          const std::string& action, const Json& payload,
                                          std::optional<ActionClass> declaredClass,
                                          RestrictionReader& reader) {
    ActionClass actionClass = classifyAgainstSurface(surfaceId, componentId, action, declaredClass);
    RestrictionReading reading = currentReading(reader);
    Decision decision =
        decideAction(actionClass, reading.activeRestrictions, reading.trustworthy);
    if (decision == Decision::Allow && actionSink_) {
        actionSink_->onAction(surfaceId, componentId, action, payload);
    }
    return decision;
}

MessageProcessor::VoiceOutcome MessageProcessor::dispatchByVoice(
    const std::string& surfaceId, const std::optional<std::string>& spoken,
    const Component* renderedRoot) {
    return dispatchByVoiceForResult(surfaceId, spoken, renderedRoot, *restrictionReader_).outcome;
}

MessageProcessor::VoiceDispatchResult MessageProcessor::dispatchByVoiceForResult(
    const std::string& surfaceId, const std::optional<std::string>& spoken,
    const Component* renderedRoot, RestrictionReader& reader) {
    requireSurfaceConst(surfaceId);
    if (!spoken.has_value() || trimAscii(*spoken).empty() || renderedRoot == nullptr) {
        return {VoiceOutcome::NoMatch, nullptr};
    }
    std::string needle = lowerAscii(trimAscii(*spoken));
    // The surface is required above but deliberately not searched: visibility
    // comes from the screen, the owned action only from the surface.

    std::vector<const Component*> matches;
    collectSpeakable(*renderedRoot, needle, matches);
    if (matches.empty()) {
        return {VoiceOutcome::NoMatch, nullptr};
    }
    if (matches.size() > 1) {
        return {VoiceOutcome::Ambiguous, nullptr};
    }

    const Component* target = matches[0];
    // target is interactive with an id (collectSpeakable guarantees both), so
    // these unwraps cannot fail; the "null" fallbacks mirror Java's
    // String.valueOf exactly and are unreachable in practice.
    std::string targetId = target->id().value_or("null");
    std::string targetAction = target->action().value_or("null");
    Decision decision = dispatchAction(surfaceId, targetId, targetAction, Json(nullptr),
                                       target->actionClass(), reader);
    switch (decision) {
        case Decision::Allow:
            return {VoiceOutcome::Dispatched, target};
        case Decision::Confirm:
            return {VoiceOutcome::ConfirmationRequired, target};
        case Decision::Refuse:
        default:
            return {VoiceOutcome::RefusedByPolicy, target};
    }
}

Decision MessageProcessor::confirmAction(const std::string& surfaceId, const std::string& componentId,
                                         const std::string& action, const Json& payload,
                                         std::optional<ActionClass> declaredClass) {
    return confirmAction(surfaceId, componentId, action, payload, declaredClass,
                         *restrictionReader_);
}

Decision MessageProcessor::confirmAction(const std::string& surfaceId, const std::string& componentId,
                                         const std::string& action, const Json& payload) {
    return confirmAction(surfaceId, componentId, action, payload, std::nullopt);
}

Decision MessageProcessor::confirmAction(const std::string& surfaceId, const std::string& componentId,
                                         const std::string& action, const Json& payload,
                                         std::optional<ActionClass> declaredClass,
                                         RestrictionReader& reader) {
    ActionClass actionClass = classifyAgainstSurface(surfaceId, componentId, action, declaredClass);
    RestrictionReading reading = currentReading(reader);
    Decision decision =
        decideAction(actionClass, reading.activeRestrictions, reading.trustworthy);
    if (decision != Decision::Refuse && actionSink_) {
        actionSink_->onAction(surfaceId, componentId, action, payload);
    }
    return decision;
}

ActionClass MessageProcessor::classifyAgainstSurface(const std::string& surfaceId,
                                                     const std::string& componentId,
                                                     const std::string& action,
                                                     std::optional<ActionClass> callerDeclared) {
    const Surface& surface = requireSurfaceConst(surfaceId);
    std::string declared = surface.requireDeclaredAction(componentId);
    if (declared != action) {
        throw ProtocolException(ProtocolCategory::Integrity,
                                "component " + componentId + " declares action " + declared +
                                    ", not " + action);
    }
    std::optional<ActionClass> fromSurface = surface.declaredActionClass(componentId);
    std::optional<ActionClass> effective = callerDeclared;
    if (fromSurface.has_value()) {
        effective = !effective.has_value() ? fromSurface
                                           : mostRestrictive(*effective, *fromSurface);
    }
    if (!actionClassResolver_) {
        return classifyAction(action, effective);
    }
    return actionClassResolver_->resolve(action, effective);
}

void MessageProcessor::createSurface(const Message& message) {
    if (surfaces_.find(message.surfaceId) != surfaces_.end()) {
        // Upstream asserts IntegrityError here; same word deliberately.
        throw ProtocolException(ProtocolCategory::Integrity,
                                "surface " + message.surfaceId + " already exists");
    }
    bool v1 = isProtocolV1(message.version);
    if (!message.catalogId.has_value()) {
        if (!v1) {
            throw ProtocolException(ProtocolCategory::Malformed,
                                    "createSurface needs a catalogId before v1.0");
        }
    } else if (*message.catalogId != acceptedCatalogId_) {
        throw ProtocolException(ProtocolCategory::Catalog,
                                "catalog " + *message.catalogId +
                                    " was not negotiated; this host accepts " + acceptedCatalogId_);
    }
    Surface surface(message.surfaceId, message.version, message.catalogId, message.metadata,
                    message.sendDataModel);
    // Validate the inline payload before the surface exists, so a rejection
    // leaves no trace.
    for (const Json& props : message.components) {
        checkComponent(props, surface);
    }
    auto inserted = surfaces_.emplace(message.surfaceId, std::move(surface));
    for (const Json& props : message.components) {
        inserted.first->second.putComponent(props.value("id", ""), props);
    }
    for (auto it = message.initialDataModel.begin(); it != message.initialDataModel.end(); ++it) {
        inserted.first->second.writeDataModel("/" + escapePointerSegment(it.key()), it.value());
    }
}

void MessageProcessor::updateComponents(const Message& message) {
    Surface& surface = requireSurface(message.surfaceId);
    requireSurfaceVersion(surface, message);

    // Pass 1: validate. Nothing has been written yet, so any throw leaves the
    // surface untouched.
    for (const Json& props : message.components) {
        checkComponent(props, surface);
    }

    // Pass 2: commit. Every entry has already been checked, so this loop cannot
    // throw partway.
    for (const Json& props : message.components) {
        surface.putComponent(props.value("id", ""), props);
    }
}

void MessageProcessor::checkComponent(const Json& props, const Surface& surface) {
    auto idIt = props.find("id");
    auto componentIt = props.find("component");
    if (idIt == props.end() || !idIt->is_string() || componentIt == props.end() ||
        !componentIt->is_string()) {
        throw ProtocolException(ProtocolCategory::Malformed,
                                "component entry needs string 'id' and 'component': " +
                                    props.dump());
    }
    if (!fromCatalogName(componentIt->get<std::string>()).has_value()) {
        // Refused at ingest too, so no later policy relaxation can surface it.
        throw ProtocolException(ProtocolCategory::Catalog,
                                "component type " + componentIt->get<std::string>() +
                                    " is not in catalog " + acceptedCatalogId_);
    }
    if (!isProtocolV1(surface.version())) {
        for (auto it = props.begin(); it != props.end(); ++it) {
            if (!it.key().empty() && it.key()[0] == '@') {
                throw ProtocolException(
                    ProtocolCategory::Malformed,
                    "component entry rejects '@'-prefixed key '" + it.key() + "' before v1.0");
            }
        }
        return;
    }
    checkNoDoubledMixin(props, "@catalogId", "catalogId");
    checkNoDoubledMixin(props, "@accessibility", "accessibility");
    checkNoDoubledMixin(props, "@metadata", "metadata");
    checkNoDoubledMixin(props, "@checks", "checks");
    for (auto it = props.begin(); it != props.end(); ++it) {
        const std::string& key = it.key();
        if (!key.empty() && key[0] == '@' && key != "@catalogId" && key != "@accessibility" &&
            key != "@metadata" && key != "@checks") {
            throw ProtocolException(ProtocolCategory::Malformed,
                                    "unknown component envelope key '" + key + "'");
        }
    }
    auto explicitIt = props.find("@catalogId");
    if (explicitIt != props.end() && !explicitIt->is_string()) {
        throw ProtocolException(ProtocolCategory::Malformed, "@catalogId must be a string");
    }
    std::optional<std::string> effective =
        explicitIt != props.end() ? std::optional<std::string>(explicitIt->get<std::string>())
                                  : surface.catalogId();
    if (!effective.has_value()) {
        throw ProtocolException(ProtocolCategory::Catalog,
                                "component " + idIt->get<std::string>() +
                                    " names no catalog and surface " + surface.surfaceId() +
                                    " has no default");
    }
    if (*effective != acceptedCatalogId_) {
        throw ProtocolException(ProtocolCategory::Catalog,
                                "catalog " + *effective + " was not negotiated; this host accepts " +
                                    acceptedCatalogId_);
    }
}

void MessageProcessor::checkNoDoubledMixin(const Json& props, const std::string& atKey,
                                           const std::string& bareKey) {
    if (props.contains(atKey) && props.contains(bareKey)) {
        throw ProtocolException(ProtocolCategory::Malformed,
                                "component entry carries both '" + atKey + "' and '" + bareKey +
                                    "'");
    }
}

void MessageProcessor::requireSurfaceVersion(const Surface& surface, const Message& message) {
    if (surface.version() != message.version) {
        throw ProtocolException(ProtocolCategory::Malformed,
                                "surface " + surface.surfaceId() + " speaks " + surface.version() +
                                    ", not " + message.version);
    }
}

Surface& MessageProcessor::requireSurface(const std::string& surfaceId) {
    auto it = surfaces_.find(surfaceId);
    if (it == surfaces_.end()) {
        throw ProtocolException(ProtocolCategory::Integrity, "no surface with id " + surfaceId);
    }
    return it->second;
}

const Surface& MessageProcessor::requireSurfaceConst(const std::string& surfaceId) const {
    auto it = surfaces_.find(surfaceId);
    if (it == surfaces_.end()) {
        throw ProtocolException(ProtocolCategory::Integrity, "no surface with id " + surfaceId);
    }
    return it->second;
}

}  // namespace a2ui
