# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
add_library(a2ui_core STATIC
    action_binder.h
    action_class.cc
    action_class.h
    action_policy.cc
    action_policy.h
    action_registry.cc
    action_registry.h
    bounded_json.cc
    bounded_json.h
    component.cc
    component.h
    component_type.cc
    component_type.h
    display_binder.cc
    display_binder.h
    endpoint.cc
    endpoint.h
    handoff.cc
    handoff.h
    json.h
    message.cc
    message.h
    message_processor.cc
    message_processor.h
    overlay_action_classes.cc
    overlay_action_classes.h
    protocol_exception.h
    protocol_versions.h
    pruner.cc
    pruner.h
    projection_registry.cc
    projection_registry.h
    restriction_policy.cc
    restriction_policy.h
    signal_registry.cc
    signal_registry.h
    text_util.cc
    text_util.h
    surface.cc
    surface.h
    value_limits.cc
    value_limits.h
    visible_tree.cc
    visible_tree.h
)

target_link_libraries(a2ui_core PRIVATE monocypher)
target_include_directories(a2ui_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_include_directories(a2ui_core SYSTEM PUBLIC
    ${CMAKE_SOURCE_DIR}/third-party
)
