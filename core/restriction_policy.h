// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Port of art.dart.a2ui.policy.A2uiRestrictionPolicy: turns a CarUxRestrictions
// bitmask into the set of catalog components a surface may show. The executable
// half of the conformance YAML; the vector test asserts the two agree.

#include "component_type.h"

namespace a2ui {

// Values read from android.car.jar with `javap -constants`. Copied, never
// invented. FULLY_RESTRICTED is a composite of the nine bits, not a flag.
constexpr int kBaseline = 0x0;
constexpr int kNoDialpad = 0x1;
constexpr int kNoFiltering = 0x2;
constexpr int kLimitStringLength = 0x4;
constexpr int kNoKeyboard = 0x8;
constexpr int kNoVideo = 0x10;
constexpr int kLimitContent = 0x20;
constexpr int kNoSetup = 0x40;
constexpr int kNoTextMessage = 0x80;
constexpr int kNoVoiceTranscription = 0x100;
constexpr int kFullyRestricted = 0x1ff;

// The components permitted under the given active restrictions. Bits compose
// by intersection, so no 512-entry table is needed.
ComponentSet allowedComponents(int activeRestrictions);

// The fail-closed answer, for use when there is no trustworthy reading. Not
// derived from allowedComponents(FULLY_RESTRICTED), so the two decisions can
// move independently.
ComponentSet failClosedComponents();

// Whether speech may be transcribed under the given active restrictions.
// Prefer allowsListening: this reads the bit only.
bool allowsVoiceTranscription(int activeRestrictions);

// Whether a host may open a microphone: the vehicle must allow transcription
// and the reading must be trustworthy, since a never-delivered reading is
// byte-identical to BASELINE.
bool allowsListening(int activeRestrictions, bool trustworthy);

}  // namespace a2ui
