// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Port of art.dart.a2ui.protocol.A2uiDisplayBinder: an ActionBinder bound to
// one display's vehicle state. decisionFor decides what to draw; onInvoke and
// confirm re-read the reader at touch time, because a draw-time or
// transfer-time snapshot is not authorization.

#include <memory>
#include <optional>
#include <string>

#include "action_binder.h"
#include "component.h"
#include "message_processor.h"

namespace a2ui {

class DisplayBinder : public ActionBinder {
 public:
    // What the host does once the policy has answered, kept out of the binder
    // so the deciding half is testable without a host.
    struct Outcome {
        virtual ~Outcome() = default;
        virtual void onDecided(const Component& component, Decision decision) = 0;
    };

    DisplayBinder(MessageProcessor& processor, std::string surfaceId,
                  std::shared_ptr<MessageProcessor::RestrictionReader> reader,
                  std::shared_ptr<Outcome> outcome);

    std::shared_ptr<MessageProcessor::RestrictionReader> reader() const { return reader_; }

    std::optional<Decision> decisionFor(const Component& component) override;
    void onInvoke(const Component& component) override;

    // Answers a confirmation against this display, re-read now.
    Decision confirm(const Component& component);

 private:
    MessageProcessor& processor_;
    std::string surfaceId_;
    std::shared_ptr<MessageProcessor::RestrictionReader> reader_;
    std::shared_ptr<Outcome> outcome_;
};

}  // namespace a2ui
