# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "A2UI_FUZZ needs Clang (libFuzzer); got ${CMAKE_CXX_COMPILER_ID}")
endif()

foreach(name IN ITEMS bounded_json can_rules someip_rules signal_update drive)
    add_executable(fuzz_${name} fuzz_${name}.cc)
    target_compile_options(fuzz_${name} PRIVATE -fsanitize=fuzzer,address -fno-omit-frame-pointer)
    target_link_options(fuzz_${name} PRIVATE -fsanitize=fuzzer,address)
    target_link_libraries(fuzz_${name} PRIVATE a2ui_core a2ui_ports)
endforeach()
