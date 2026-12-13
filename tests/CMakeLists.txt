# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
# The conformance export needs PyYAML at build time. Fail fast with a hint
# instead of a mid-build ModuleNotFoundError (a venv python usually has it).
execute_process(
    COMMAND ${Python3_EXECUTABLE} -c "import yaml"
    RESULT_VARIABLE _yaml_missing
    OUTPUT_QUIET ERROR_QUIET)
if(_yaml_missing)
    message(FATAL_ERROR
        "Python3 (${Python3_EXECUTABLE}) has no PyYAML, needed to export "
        "conformance vectors. Reconfigure with -DPython3_EXECUTABLE=<venv python> "
        "or pip install pyyaml for that interpreter.")
endif()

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
    test_action_overlay
    test_action_policy
    test_bounded_json
    test_can_map
    test_component_type
    test_conformance_vectors
    test_corpus_vectors
    test_endpoint
    test_framing
    test_handoff
    test_message_processor
    test_projection_registry
    test_pruner
    test_random_salt
    test_restriction_policy
    test_signal_intake
    test_rule_examples
    test_runtime_key
    test_serve_guards
    test_signal_parse
    test_signal_registry
    test_someip_map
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
foreach(name IN ITEMS test_signal_parse test_framing test_uds_drive test_signal_intake
                       test_can_map test_someip_map test_random_salt test_serve_guards
                       test_rule_examples test_runtime_key)
    target_link_libraries(${name} PRIVATE a2ui_ports)
endforeach()
# The verdict log lives in ports/ (POSIX-only, no QNX headers) so the same
# implementation the daemon runs is what the host test exercises.
target_link_libraries(test_verdict_log PRIVATE a2ui_ports)

# Corpus vectors live in the vendored tree (re-vendored with every pin move).
add_dependencies(test_conformance_vectors conformance_json)
add_test(NAME conformance_vectors
         COMMAND test_conformance_vectors ${CONFORMANCE_JSON})
add_test(NAME corpus_vectors
         COMMAND test_corpus_vectors
                 ${CMAKE_SOURCE_DIR}/vectors/a2ui-automotive/demo/use-case-corpus.json)

foreach(name IN LISTS A2UI_TESTS)
    if(name STREQUAL "test_conformance_vectors" OR name STREQUAL "test_corpus_vectors" OR
       name STREQUAL "test_rule_examples")
        continue()
    endif()
    add_test(NAME ${name} COMMAND ${name})
endforeach()
add_test(NAME rule_examples
         COMMAND test_rule_examples
                 ${CMAKE_SOURCE_DIR}/ports/adapters/examples/can-example.json
                 ${CMAKE_SOURCE_DIR}/ports/adapters/examples/someip-example.json)

# Second-language interop: the Python guest SDK drives a live a2uid-linux
# over loopback sockets (framing codec + parked/driving arc + audit lines).
add_test(NAME guest_python_interop
         COMMAND ${CMAKE_COMMAND} -E env A2UI_DAEMON=$<TARGET_FILE:a2uid-linux>
                 A2UI_DEMO_TCP=$<NOT:$<BOOL:${A2UI_HARDENED}>>
                 ${Python3_EXECUTABLE}
                 ${CMAKE_SOURCE_DIR}/ports/guest/python/test_interop.py)

if(A2UI_HARDENED)
    add_test(NAME daemon_hardened_flags
             COMMAND ${Python3_EXECUTABLE}
                     ${CMAKE_CURRENT_SOURCE_DIR}/test_daemon_hardened_flags.py
                     $<TARGET_FILE:a2uid-linux>)
endif()

if(BUILD_TESTING AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(a2uid-entropy-test ../ports/linux/a2uid_linux.cc runtime_entropy_stub.cc)
    target_link_libraries(a2uid-entropy-test PRIVATE a2ui_ports)
    target_link_options(a2uid-entropy-test PRIVATE -Wl,--wrap=getrandom)
    add_test(NAME daemon_entropy
             COMMAND ${CMAKE_COMMAND} -E env
                     PYTHONPATH=${CMAKE_SOURCE_DIR}/ports/guest/python
                     ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_daemon_entropy.py
                     $<TARGET_FILE:a2uid-linux> $<TARGET_FILE:a2uid-entropy-test>)
endif()

# BOTOPIA demo timeline: the operator-side signal simulator owns the trusted
# signal socket while the guest drives the same proposal over framed TCP with
# bound admission (0 -> 511 -> 0, heartbeat loss, guest-channel refusals).
add_test(NAME safety_signal_sim_timeline
         COMMAND ${CMAKE_COMMAND} -E env A2UI_DAEMON=$<TARGET_FILE:a2uid-linux>
                 A2UI_DEMO_TCP=$<NOT:$<BOOL:${A2UI_HARDENED}>>
                 ${Python3_EXECUTABLE}
                 ${CMAKE_SOURCE_DIR}/scripts/test_safety_signal_sim.py)

add_test(NAME botopia_release_gate
         COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/assurance/test_release_gate.py)

# Codelab step 4 as a test: zero QNX headers in core/, tests/, ports/, and
# fuzz/, so the same files build on the Linux host, on QEMU, and on Linux
# targets. NB: --exclude keeps this very check (which names the headers in
# tests/CMakeLists.txt) from matching itself.
add_test(NAME no_qnx_headers
         COMMAND sh -c "! grep -rn --exclude=CMakeLists.txt 'sys/neutrino.h\\|sys/iofunc.h\\|sys/dispatch.h\\|sys/resmgr.h' core/ tests/ ports/ fuzz/"
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
