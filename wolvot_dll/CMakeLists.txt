# ============================================================
# CMakeLists.txt — Wolvot v4 injectable DLL
#
# Build (from "x64 Native Tools Command Prompt for VS" or via build.bat):
#   cmake .. -G "Visual Studio 17 2022" -A x64
#   cmake --build . --config Release
#
# Output: build/bin/Release/wolvot.dll
# Drop wolvot_weights.bin next to the DLL before injecting.
# ============================================================
cmake_minimum_required(VERSION 3.16)

project(wolvot LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "Wolvot DLL targets Windows (x64) only. Build with the MSVC toolchain.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Link the C/C++ runtime dynamically (/MD, /MDd) so the injected DLL
# does not need a statically linked CRT in RocketLeague.exe's process.
if(POLICY CMP0091)
    cmake_policy(SET CMP0091 NEW)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
endif()

set(WOLVOT_SOURCES
    src/dllmain.cpp
    src/logger.cpp
    src/console.cpp
    src/diagnostics.cpp
    src/reflection.cpp
    src/pattern_scanner.cpp
    src/game_reader.cpp
    src/input_writer.cpp
    src/neural_net.cpp
    src/obs_builder.cpp
    src/action_table.cpp
)

add_library(wolvot SHARED ${WOLVOT_SOURCES})

target_include_directories(wolvot PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

# NOMINMAX keeps std::min/std::max usable; lean Windows.h speeds builds.
target_compile_definitions(wolvot PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    _CRT_SECURE_NO_WARNINGS
)

if(MSVC)
    target_compile_options(wolvot PRIVATE /W3 /permissive-)
endif()

set_target_properties(wolvot PROPERTIES
    OUTPUT_NAME "wolvot"
    PREFIX ""
)

# Land the DLL in build/bin/<Config>/wolvot.dll, matching the path
# build.bat looks for. Multi-config generators (Visual Studio) append
# the per-config subdir (e.g. Release/) to RUNTIME_OUTPUT_DIRECTORY
# automatically, so build/bin/Release/wolvot.dll is the result.
set_target_properties(wolvot PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)
