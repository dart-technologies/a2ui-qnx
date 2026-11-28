# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
find_package(Python3 REQUIRED COMPONENTS Interpreter)

# Conformance YAML -> JSON at build time (core/ stays JSON-only so the QNX
# target needs no YAML parser). Reruns whenever the vectors change.
set(CONFORMANCE_JSON ${CMAKE_CURRENT_BINARY_DIR}/conformance.json)
add_custom_command(
    OUTPUT ${CONFORMANCE_JSON}
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/export_conformance.py
            ${CMAKE_SOURCE_DIR}/vectors/a2ui-automotive/conformance/automotive.yaml
            ${CONFORMANCE_JSON}
    DEPENDS ${CMAKE_SOURCE_DIR}/vectors/a2ui-automotive/conformance/automotive.yaml
            ${CMAKE_CURRENT_SOURCE_DIR}/export_conformance.py
    COMMENT "Exporting conformance vectors to JSON"
)
add_custom_target(conformance_json ALL DEPENDS ${CONFORMANCE_JSON})

set(A2UI_TESTS
    test_action_class
    test_action_policy
    test_bounded_json
    test_component_type
    test_conformance_vectors
    test_corpus_vectors
    test_endpoint
    test_framing
    test_handoff
    test_message_processor
    test_projection_registry
    test_pruner
    test_restriction_policy
    test_signal_intake
    test_signal_parse
    test_signal_registry
    test_surface
    test_uds_drive
    test_value_limits
    test_verdict_log
    test_visible_tree
)

foreach(name IN LISTS A2UI_TESTS)
    add_executable(${name} ${name}.cc)
    target_link_libraries(${name} PRIVATE a2ui_core)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
endforeach()
# Ports tests link the seam library (PUBLIC includes propagate ports/ + linux/).
foreach(name IN ITEMS test_signal_parse test_framing test_uds_drive test_signal_intake)
    target_link_libraries(${name} PRIVATE a2ui_ports)
endforeach()
# The verdict log lives in qnx/ (POSIX-only, no QNX headers) so the same
# implementation the daemon runs is what the host test exercises.
target_sources(test_verdict_log PRIVATE ../qnx/verdict_log.cc)
target_include_directories(test_verdict_log PRIVATE ../qnx)

# Corpus vectors live in the vendored tree (re-vendored with every pin move).
add_dependencies(test_conformance_vectors conformance_json)
add_test(NAME conformance_vectors
         COMMAND test_conformance_vectors ${CONFORMANCE_JSON})
add_test(NAME corpus_vectors
         COMMAND test_corpus_vectors
                 ${CMAKE_SOURCE_DIR}/vectors/a2ui-automotive/demo/use-case-corpus.json)

foreach(name IN LISTS A2UI_TESTS)
    if(name STREQUAL "test_conformance_vectors" OR name STREQUAL "test_corpus_vectors")
        continue()
    endif()
    add_test(NAME ${name} COMMAND ${name})
endforeach()

# Codelab step 4 as a test: zero QNX headers in core/, tests/, and ports/, so
# the same files build on the Linux host, on QEMU, and on Linux targets.
# NB: --exclude keeps this very check (which names the headers in
# tests/CMakeLists.txt) from matching itself.
add_test(NAME no_qnx_headers
         COMMAND sh -c "! grep -rn --exclude=CMakeLists.txt 'sys/neutrino.h\\|sys/iofunc.h\\|sys/dispatch.h\\|sys/resmgr.h' core/ tests/ ports/"
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
