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

# libFuzzer harnesses for the untrusted-input parsers (Clang only, off by
# default). Coverage flags must cover the LIBS too, or the harnesses run
# blind (no feedback); plain -fsanitize=fuzzer would break CMake's compiler
# check, so libs get fuzzer-no-link and only the harness links get the full
# runtime (see fuzz/CMakeLists.txt):
#   CC=clang CXX=clang++ cmake -S . -B build-fuzz -DA2UI_FUZZ=ON \
#     -DCMAKE_CXX_FLAGS="-fsanitize=fuzzer-no-link,address -fno-omit-frame-pointer"
#   cmake --build build-fuzz --target fuzz_drive [...]
# Run each binary against a SCRATCH copy of its seeds/ dir (libFuzzer writes
# new corpus files next to the seeds): e.g. ./fuzz_drive /tmp/corpus/drive
# -max_total_time=60. Never run against fuzz/seeds/ in-tree.
option(A2UI_FUZZ "Build libFuzzer parser harnesses (requires Clang)" OFF)
if(A2UI_FUZZ)
  add_subdirectory(fuzz)
endif()
