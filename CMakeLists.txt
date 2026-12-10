cmake_minimum_required(VERSION 3.28)

project(VJJJJ VERSION 0.1.0 LANGUAGES CXX)

if(NOT WIN32 OR NOT MSVC)
    message(FATAL_ERROR "VJJJJ currently targets Windows with MSVC only.")
endif()

option(VJJJJ_BUILD_TESTS "Build VJJJJ tests" ON)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

include(cmake/VjjjjTarget.cmake)

add_subdirectory(src/core)
add_subdirectory(src/rhi)
add_subdirectory(src/realtime)
add_subdirectory(src/doc)
add_subdirectory(src/graph)
add_subdirectory(src/media)
add_subdirectory(src/control)
add_subdirectory(src/engine)
add_subdirectory(src/app)
add_subdirectory(src/shell/dev)

if(VJJJJ_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
