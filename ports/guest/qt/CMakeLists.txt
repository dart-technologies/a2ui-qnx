# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
# AGL/Qt guest client. Qt6 only; skipped (with a message, like the vsomeip
# bridge) when not installed.
set(CMAKE_AUTOMOC ON)

find_package(Qt6 QUIET COMPONENTS Core Network Test)
if(NOT Qt6_FOUND)
    message(STATUS "Qt6 not found: skipping AGL Qt guest client")
    return()
endif()

add_library(qa2uiclient STATIC qa2uiclient.cpp qa2uiclient.h)
target_link_libraries(qa2uiclient PUBLIC Qt6::Core Qt6::Network)

add_executable(test_qt_interop test_qt_interop.cpp)
target_link_libraries(test_qt_interop PRIVATE qa2uiclient Qt6::Test Qt6::Core)

# Live-daemon interop, mirroring guest_python_interop: the daemon binary
# built by this tree serves a parked/driving/admit arc over loopback.
# Off under TSan (A2UI_QT_INTEROP=OFF): TSan's fork interceptor aborts on
# QProcess::start inside Qt (runtime limitation, not a data race). The
# test still runs on every non-TSan config with Qt6 (host, ASan, Qt job).
option(A2UI_QT_INTEROP "Register the Qt live-daemon interop test" ON)
if(A2UI_QT_INTEROP)
  add_test(NAME guest_qt_interop
           COMMAND ${CMAKE_COMMAND} -E env A2UI_DAEMON=$<TARGET_FILE:a2uid-linux>
                   A2UI_BOUND_FIXTURE=${CMAKE_CURRENT_SOURCE_DIR}/../bound-interop.json
                   $<TARGET_FILE:test_qt_interop>)
endif()
