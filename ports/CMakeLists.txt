# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
# a2ui_ports: portable daemon seams shared by every backend. Links a2ui_core;
# the Linux UDS drive server + signal intake build here (POSIX sockets, so
# macOS hosts run the same backend the Linux target ships).
add_library(a2ui_ports STATIC
    adapters/can_map.cc
    adapters/can_map.h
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

# a2uid-linux: the Linux/AGL policy daemon.
add_executable(a2uid-linux linux/a2uid_linux.cc)
target_link_libraries(a2uid-linux PRIVATE a2ui_ports a2ui_core)
