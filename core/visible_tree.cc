// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "visible_tree.h"

#include <algorithm>

namespace a2ui {

std::optional<Component> visibleRoot(const Component* root, int contentLimit) {
    if (root == nullptr) {
        return std::nullopt;
    }
    if (contentLimit < kMinUsableContentLimit) {
        // Fail closed.
        return std::nullopt;
    }
    std::vector<const Component*> rows = renderableRows(root);
    if (rows.size() == 1 && rows[0] == root) {
        // The root is the drawn row here, so it keeps everything.
        Component::Builder builder(root->type());
        builder.copyPropertiesFrom(*root);
        return builder.build();
    }
    Component::Builder visible(root->type());
    visible.copyPropertiesFrom(*root)
        // No row is drawn for a container root, so all three invoking fields
        // are cleared after the copy, not only the action.
        .setAction(std::nullopt)
        .setVoicePhrase(std::nullopt)
        .setActionClass(std::nullopt);
    size_t shown = std::min(rows.size(), static_cast<size_t>(contentLimit));
    for (size_t i = 0; i < shown; ++i) {
        Component::Builder row(rows[i]->type());
        row.copyPropertiesFrom(*rows[i]);
        visible.addChild(row.build());
    }
    return visible.build();
}

std::vector<const Component*> renderableRows(const Component* root) {
    std::vector<const Component*> rows;
    if (root == nullptr) {
        return rows;
    }
    if (isContainer(root->type()) && root->hasChildren()) {
        for (const Component& child : root->children()) {
            rows.push_back(&child);
        }
    } else {
        rows.push_back(root);
    }
    return rows;
}

bool isContainer(ComponentType type) {
    return type == ComponentType::List || type == ComponentType::Column ||
           type == ComponentType::Card;
}

}  // namespace a2ui
