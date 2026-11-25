// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Port of art.dart.a2ui.policy.A2uiVisibleTree: what a host has actually drawn,
// as a tree — the reachable set for voice.

#include <optional>
#include <vector>

#include "component.h"
#include "component_type.h"

namespace a2ui {

// The smallest content limit that can draw anything. Below this the host is
// not saying "show fewer rows", it is saying nothing usable.
constexpr int kMinUsableContentLimit = 1;

// Exactly what the driver can see: the rows renderableRows would draw, as a
// tree. Descendants of a row are dropped, since the host draws one line per
// row. Nullopt below kMinUsableContentLimit (fail closed); a container root
// with children loses its action, voice phrase and action class, because no
// row is drawn for it.
std::optional<Component> visibleRoot(const Component* root, int contentLimit);

// The components that become rows: a container's children, or the root itself
// if it is not a container. Pointers into `root`; the caller keeps it alive.
std::vector<const Component*> renderableRows(const Component* root);

// Whether this type draws a container rather than a row of its own.
bool isContainer(ComponentType type);

}  // namespace a2ui
