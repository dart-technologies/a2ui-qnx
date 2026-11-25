// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Port of art.dart.a2ui.protocol.A2uiMessageProcessor: applies A2UI lifecycle
// messages in order and holds the resulting surfaces. Out-of-order updates,
// foreign catalogs and unknown component types are refused, never skipped.

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "action_policy.h"
#include "component.h"
#include "json.h"
#include "message.h"
#include "surface.h"

namespace a2ui {

class MessageProcessor {
 public:
    // Called when a rendered surface reports user intent back toward the agent.
    struct ActionSink {
        virtual ~ActionSink() = default;
        virtual void onAction(const std::string& surfaceId, const std::string& componentId,
                              const std::string& action, const Json& payload) = 0;
    };

    // Host-owned classifier for live-agent actions.
    struct ActionClassResolver {
        virtual ~ActionClassResolver() = default;
        virtual ActionClass resolve(const std::string& action,
                                    std::optional<ActionClass> agentDeclared) = 0;
    };

    // The vehicle state an action is decided against. Platform-free.
    struct RestrictionReader {
        virtual ~RestrictionReader() = default;
        virtual int activeRestrictions() = 0;
        virtual bool isTrustworthy() = 0;
    };

    struct RestrictionReading {
        int activeRestrictions = 0;
        bool trustworthy = false;
    };

    // What a spoken utterance did. Every value except the first two ran nothing.
    enum class VoiceOutcome {
        // Matched one control, and policy allowed it. The sink was reached.
        Dispatched,
        // Matched one control, and policy wants the driver asked first.
        ConfirmationRequired,
        // Matched one control, and policy refused it.
        RefusedByPolicy,
        // Nothing on the surface answers to that phrase.
        NoMatch,
        // More than one control answers to it. Deliberately not a guess.
        Ambiguous,
    };

    struct VoiceDispatchResult {
        VoiceOutcome outcome = VoiceOutcome::NoMatch;
        // Set for every outcome except NoMatch/Ambiguous (matched by pointer
        // into the rendered tree the caller passed).
        const Component* matchedComponent = nullptr;
    };

    MessageProcessor(std::string acceptedCatalogId, std::set<std::string> acceptedVersions);

    void setActionSink(std::shared_ptr<ActionSink> sink) { actionSink_ = std::move(sink); }
    // Null preserves the recorded-demo compatibility table. A live transport
    // must install a resolver.
    void setActionClassResolver(std::shared_ptr<ActionClassResolver> resolver) {
        actionClassResolver_ = std::move(resolver);
    }
    // Null restores the fail-closed reader (fully restricted, untrustworthy).
    void setRestrictionReader(std::shared_ptr<RestrictionReader> reader);

    const std::map<std::string, Surface>& surfaces() const { return surfaces_; }
    const Surface* surface(const std::string& surfaceId) const;

    // Clears all protocol state at an authenticated session or provider boundary.
    void reset();

    // Applies one message, or throws ProtocolException.
    void process(const Message& message);

    // Applies a trace atomically; the first refusal restores the complete
    // pre-batch state.
    void processAll(const std::vector<Message>& messages);

    // Routes user intent back toward the agent, if policy permits it. The sink
    // is reached only on ALLOW; on CONFIRM the caller asks the driver, then
    // calls confirmAction.
    Decision dispatchAction(const std::string& surfaceId, const std::string& componentId,
                            const std::string& action, const Json& payload,
                            std::optional<ActionClass> declaredClass);
    // Convenience for an action the agent did not classify.
    Decision dispatchAction(const std::string& surfaceId, const std::string& componentId,
                            const std::string& action, const Json& payload);
    Decision dispatchAction(const std::string& surfaceId, const std::string& componentId,
                            const std::string& action, const Json& payload,
                            std::optional<ActionClass> declaredClass, RestrictionReader& reader);

    // Invokes a control by voice through exactly the same policy as a touch,
    // searching only renderedRoot (what the host actually rendered).
    VoiceOutcome dispatchByVoice(const std::string& surfaceId, const std::optional<std::string>& spoken,
                                const Component* renderedRoot);
    VoiceDispatchResult dispatchByVoiceForResult(const std::string& surfaceId,
                                                const std::optional<std::string>& spoken,
                                                const Component* renderedRoot,
                                                RestrictionReader& reader);

    // Runs an action the driver has just confirmed, deciding again against the
    // current state. The sink is reached unless the new decision is REFUSE.
    Decision confirmAction(const std::string& surfaceId, const std::string& componentId,
                           const std::string& action, const Json& payload,
                           std::optional<ActionClass> declaredClass);
    Decision confirmAction(const std::string& surfaceId, const std::string& componentId,
                           const std::string& action, const Json& payload);
    Decision confirmAction(const std::string& surfaceId, const std::string& componentId,
                           const std::string& action, const Json& payload,
                           std::optional<ActionClass> declaredClass, RestrictionReader& reader);

 private:
    ActionClass classifyAgainstSurface(const std::string& surfaceId, const std::string& componentId,
                                       const std::string& action,
                                       std::optional<ActionClass> callerDeclared);
    void createSurface(const Message& message);
    void updateComponents(const Message& message);
    void checkComponent(const Json& props, const Surface& surface);
    static void checkNoDoubledMixin(const Json& props, const std::string& atKey,
                                    const std::string& bareKey);
    static void requireSurfaceVersion(const Surface& surface, const Message& message);
    Surface& requireSurface(const std::string& surfaceId);
    const Surface& requireSurfaceConst(const std::string& surfaceId) const;

    std::string acceptedCatalogId_;
    std::set<std::string> acceptedVersions_;
    std::map<std::string, Surface> surfaces_;
    std::shared_ptr<ActionSink> actionSink_;
    std::shared_ptr<ActionClassResolver> actionClassResolver_;
    std::shared_ptr<RestrictionReader> restrictionReader_;
};

}  // namespace a2ui
