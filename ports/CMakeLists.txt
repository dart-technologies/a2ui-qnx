# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
# a2ui_ports: portable daemon seams shared by every backend. Links a2ui_core;
# the Linux UDS drive server + signal intake build here (POSIX sockets, so
# macOS hosts run the same backend the Linux target ships).
add_library(a2ui_ports STATIC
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
)

target_link_libraries(a2ui_ports PUBLIC a2ui_core)
target_include_directories(a2ui_ports PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/linux
)

# a2uid-linux: the Linux/AGL policy daemon. Needs verdict_log.h from qnx/
# (POSIX-only, no QNX headers); see the TODO in a2uid_linux.cc.
add_executable(a2uid-linux linux/a2uid_linux.cc)
target_link_libraries(a2uid-linux PRIVATE a2ui_ports a2ui_core)
target_include_directories(a2uid-linux PRIVATE ${CMAKE_SOURCE_DIR}/qnx)
target_sources(a2uid-linux PRIVATE ${CMAKE_SOURCE_DIR}/qnx/verdict_log.cc)
