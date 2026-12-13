# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
cmake_minimum_required(VERSION 3.28)
project(a2ui_qnx C CXX)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Hardened deployment profile: mandatory state-bound admission (cannot be
# disabled at runtime), no CLI key/salt override.
option(A2UI_HARDENED "Build hardened deployment profile" OFF)
if(A2UI_HARDENED)
  add_compile_definitions(A2UI_HARDENED_PROFILE=1)
endif()

# Same warnings-as-errors on every compiler (GCC, Clang, qcc). Third-party
# headers enter as SYSTEM so their warnings never fail this build.
add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-Wall> $<$<COMPILE_LANGUAGE:CXX>:-Wextra> $<$<COMPILE_LANGUAGE:CXX>:-Werror>)

# libFuzzer harnesses for the untrusted-input parsers (Clang only).
option(A2UI_FUZZ "Build libFuzzer parser harnesses (requires Clang)" OFF)
option(A2UI_HARDENING "Enable Linux ELF binary hardening" ON)
if(A2UI_HARDENING AND CMAKE_SYSTEM_NAME STREQUAL "Linux"
   AND CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
  add_compile_options(-fstack-protector-strong -fPIE -Wformat=2 -Wformat-security)
  add_link_options(-pie -Wl,-z,relro,-z,now -Wl,-z,noexecstack)

  # The last optimization flag wins, including custom -O0 overrides.
  function(a2ui_enable_fortify config)
    string(TOUPPER "${config}" config_upper)
    set(flags "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${config_upper}}")
    separate_arguments(flags NATIVE_COMMAND "${flags}")
    set(optimization "")
    foreach(flag IN LISTS flags)
      if(flag MATCHES "^-O([0-9]+|[sgz]|fast)?$")
        set(optimization "${flag}")
      endif()
    endforeach()
    if(NOT A2UI_FUZZ AND NOT "${flags}" MATCHES "-fsanitize=[^;]*(address|thread|fuzzer)"
       AND optimization AND NOT optimization STREQUAL "-O0")
      add_compile_definitions("$<$<STREQUAL:$<CONFIG>,${config}>:_FORTIFY_SOURCE=2>")
    endif()
  endfunction()

  if(CMAKE_CONFIGURATION_TYPES)
    foreach(config IN LISTS CMAKE_CONFIGURATION_TYPES)
      a2ui_enable_fortify("${config}")
    endforeach()
  else()
    a2ui_enable_fortify("${CMAKE_BUILD_TYPE}")
  endif()
endif()

# Vendored Monocypher 4.0.2 (CC0-1.0 OR BSD-2-Clause, see THIRD-PARTY.md).
# Declared after A2UI_HARDENING so monocypher.o inherits -fPIE and stack protection.
add_library(monocypher STATIC third-party/monocypher/monocypher.c)
target_include_directories(monocypher SYSTEM PUBLIC ${CMAKE_SOURCE_DIR}/third-party/monocypher)
target_compile_options(monocypher PRIVATE -w)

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
if(A2UI_FUZZ)
  add_subdirectory(fuzz)
endif()
