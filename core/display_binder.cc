// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "display_binder.h"

#include "protocol_exception.h"

namespace a2ui {

DisplayBinder::DisplayBinder(MessageProcessor& processor, std::string surfaceId,
                             std::shared_ptr<MessageProcessor::RestrictionReader> reader,
                             std::shared_ptr<Outcome> outcome)
    : processor_(processor),
      surfaceId_(std::move(surfaceId)),
      reader_(std::move(reader)),
      outcome_(std::move(outcome)) {
    // Fail fast at the boundary: every method below dereferences both, so an
    // empty pointer here would be a segfault at decision time instead.
    if (!reader_ || !outcome_) {
        throw ProtocolException(ProtocolCategory::Integrity, "binder needs a reader and outcome");
    }
}

std::optional<Decision> DisplayBinder::decisionFor(const Component& component) {
    if (!component.isInteractive()) {
        return std::nullopt;
    }
    int mask = reader_->activeRestrictions();
    bool trustworthy = reader_->isTrustworthy();
    return decideAction(classifyAction(component.action(), component.actionClass()), mask,
                        trustworthy);
}

void DisplayBinder::onInvoke(const Component& component) {
    // Through the processor, which alone checks that the component owns the
    // action. The "null" fallbacks mirror Java's String.valueOf exactly.
    outcome_->onDecided(component,
                        processor_.dispatchAction(surfaceId_, component.id().value_or("null"),
                                                  component.action().value_or("null"), Json(nullptr),
                                                  component.actionClass(), *reader_));
}

Decision DisplayBinder::confirm(const Component& component) {
    return processor_.confirmAction(surfaceId_, component.id().value_or("null"),
                                    component.action().value_or("null"), Json(nullptr),
                                    component.actionClass(), *reader_);
}

}  // namespace a2ui
