cmake_minimum_required(VERSION 3.28)

project(VJJJJ VERSION 0.1.0 LANGUAGES CXX)
if(APPLE)
    enable_language(OBJCXX) # Metal / AppKit backends (.mm)
endif()

if(WIN32 AND MSVC)
    set(VJJJJ_PLATFORM_WINDOWS ON)
elseif(APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "arm64")
    # macOS port in progress (MAC_PORT.md, ADR-049): only the modules ported so far are built.
    set(VJJJJ_PLATFORM_MACOS ON)
else()
    message(FATAL_ERROR "VJJJJ targets Windows (MSVC) and macOS on Apple Silicon only.")
endif()

option(VJJJJ_BUILD_TESTS "Build VJJJJ tests" ON)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

include(cmake/VjjjjTarget.cmake)

add_subdirectory(src/core)
add_subdirectory(src/doc)
add_subdirectory(src/graph)
add_subdirectory(src/control)
if(VJJJJ_PLATFORM_WINDOWS)
    add_subdirectory(src/rhi)
    add_subdirectory(src/realtime)
    add_subdirectory(src/media)
endif()
add_subdirectory(src/engine) # DXC + shader translation everywhere; the GPU engine on Windows only so far
if(VJJJJ_PLATFORM_WINDOWS)
    add_subdirectory(src/app)
endif()
add_subdirectory(src/shell/dev) # after engine: uses vjjjj_copy_dxc on Windows

if(VJJJJ_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
