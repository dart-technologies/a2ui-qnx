# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
# a2ui_ports: portable daemon seams shared by every backend. Links a2ui_core;
# the Linux UDS drive server + signal intake build here (POSIX sockets, so
# macOS hosts run the same backend the Linux target ships).
add_library(a2ui_ports STATIC
    adapters/bridge_util.cc
    adapters/bridge_util.h
    adapters/can_map.cc
    adapters/can_map.h
    adapters/someip_map.cc
    adapters/someip_map.h
    signal_parse.cc
    signal_parse.h
    transaction_server.h
    framing.cc
    framing.h
    fd_stream.cc
    fd_stream.h
    linux/uds_server.cc
    linux/uds_server.h
    linux/signal_intake.cc
    linux/signal_intake.h
    linux/signal_post.cc
    linux/signal_post.h
    linux/tcp_server.cc
    linux/tcp_server.h
    random_salt.cc
    random_salt.h
    trusted_random.cc
    serve_transaction.cc
    serve_transaction.h
    verdict_log.cc
    verdict_log.h
)

target_link_libraries(a2ui_ports PUBLIC a2ui_core)
target_include_directories(a2ui_ports PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/linux
    ${CMAKE_CURRENT_SOURCE_DIR}/adapters
)

# can_bridge needs SocketCAN: Linux targets only (macOS hosts run the rule
# tests; the bridge itself is verified on Linux with vcan).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(can_bridge adapters/can_bridge.cc)
    target_link_libraries(can_bridge PRIVATE a2ui_ports a2ui_core)
endif()

# someip_bridge/stub need vsomeip3: Linux targets with the library installed
# (pkg-config; /usr/local/lib/pkgconfig may need PKG_CONFIG_PATH). Absent the
# library the rule tests still run everywhere; the binaries just don't build.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(VSOMEIP QUIET vsomeip3)
    endif()
    if(VSOMEIP_FOUND)
        foreach(target IN ITEMS someip_bridge someip_stub)
            add_executable(${target} adapters/${target}.cc)
            target_link_libraries(${target} PRIVATE a2ui_ports a2ui_core
                                  ${VSOMEIP_LIBRARIES} pthread)
            target_include_directories(${target} PRIVATE ${VSOMEIP_INCLUDE_DIRS})
            target_link_directories(${target} PRIVATE ${VSOMEIP_LIBRARY_DIRS})
        endforeach()
    else()
        message(STATUS "vsomeip3 not found: skipping someip_bridge/someip_stub")
    endif()
endif()

# a2uid-linux: the Linux/AGL policy daemon.
add_executable(a2uid-linux linux/a2uid_linux.cc)
target_link_libraries(a2uid-linux PRIVATE a2ui_ports a2ui_core)

# AGL/Qt guest client + live interop test (skipped without Qt6).
add_subdirectory(guest/qt)
