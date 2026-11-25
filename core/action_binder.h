// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Port of art.dart.a2ui.policy.A2uiActionBinder: how a renderer asks whether a
// component may be offered, and reports that it was invoked.

#include <optional>
#include <string>
#include <string_view>

#include "action_policy.h"
#include "component.h"
#include "text_util.h"

namespace a2ui {

// The line a host appends to a control that is present but not offerable, so
// a refused control does not read as broken and invite another press.
constexpr std::string_view kRefusedNote = "Unavailable while driving";

// The line a host shows when the prune left nothing to draw; a blank screen
// looks like a crash.
constexpr std::string_view kEmptyWhileDrivingNote = "Nothing may be shown while driving";

// Renders the spoken form of a control, e.g. `say "play"`, beside the
// tappable control. Never shown on a refused control: voice is refused too.
// Curly quotes: this is display text.
inline std::string voiceHint(std::string_view phrase) {
    return std::string("say \xE2\x80\x9C") + lowerAscii(trimAscii(phrase)) + "\xE2\x80\x9D";
}

class ActionBinder {
 public:
    virtual ~ActionBinder() = default;

    // The decision for this component's action, or nullopt if it carries no
    // action.
    virtual std::optional<Decision> decisionFor(const Component& component) = 0;

    // Called when the driver invokes a control whose decision permits it being
    // offered.
    virtual void onInvoke(const Component& component) = 0;
};

}  // namespace a2ui
