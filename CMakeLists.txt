# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
cmake_minimum_required(VERSION 3.28)
project(a2ui_qnx CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Same warnings-as-errors on every compiler (GCC, Clang, qcc). Third-party
# headers enter as SYSTEM so their warnings never fail this build.
add_compile_options(-Wall -Wextra -Werror)

include(CTest)

add_subdirectory(core)
add_subdirectory(ports)
add_subdirectory(tests)
