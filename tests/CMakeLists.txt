find_package(Catch2 3 CONFIG REQUIRED)
include(Catch)

function(vjjjj_test name)
    cmake_parse_arguments(T "" "" "SOURCES;LIBS" ${ARGN})
    add_executable(${name} ${T_SOURCES})
    target_link_libraries(${name} PRIVATE ${T_LIBS} Catch2::Catch2WithMain)
    target_compile_definitions(${name} PRIVATE VJJJJ_TEST_SHADER_DIR="${CMAKE_SOURCE_DIR}/shaders")
    vjjjj_configure_target(${name})
    catch_discover_tests(${name} DISCOVERY_MODE PRE_TEST)
endfunction()

vjjjj_test(vjjjj_core_tests
    SOURCES core/test_object_id.cpp core/test_spsc_queue.cpp core/test_mpmc_queue.cpp core/test_triple_buffer.cpp core/test_platform.cpp
    LIBS vjjjj::core)

vjjjj_test(vjjjj_doc_tests
    SOURCES doc/test_document.cpp doc/test_collect.cpp
    LIBS vjjjj::doc)

vjjjj_test(vjjjj_graph_tests
    SOURCES graph/test_graph.cpp
    LIBS vjjjj::graph)

vjjjj_test(vjjjj_control_tests
    SOURCES control/test_control.cpp control/test_timeline.cpp control/test_cues.cpp control/test_sequencer.cpp control/test_keys.cpp
    LIBS vjjjj::control)

vjjjj_test(vjjjj_shell_tests
    SOURCES shell/test_theme.cpp shell/test_barrage.cpp shell/test_maze.cpp shell/test_i18n.cpp
    LIBS vjjjj::theme vjjjj::game vjjjj::i18n)

# HLSL -> SPIR-V -> MSL for every library shader; on macOS the MSL is also compiled by Metal.
set(_shader_test_sources engine/msl_corpus.cpp engine/test_shader_cross.cpp)
if(VJJJJ_PLATFORM_MACOS)
    list(APPEND _shader_test_sources engine/test_msl_metal.mm)
    set_source_files_properties(engine/test_msl_metal.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
endif()
vjjjj_test(vjjjj_shader_tests
    SOURCES ${_shader_test_sources}
    LIBS vjjjj::shader_cross vjjjj::graph)
if(VJJJJ_PLATFORM_MACOS)
    target_link_libraries(vjjjj_shader_tests PRIVATE "-framework Metal" "-framework Foundation")
endif()
vjjjj_copy_dxc(vjjjj_shader_tests)

# GPU device: fence test everywhere, D3D12 offscreen clear on Windows.
if(VJJJJ_PLATFORM_WINDOWS)
    set(_rhi_tests rhi/test_device_fence.cpp rhi/test_offscreen_clear.cpp)
else()
    set(_rhi_tests rhi/test_device_fence.cpp)
endif()
vjjjj_test(vjjjj_rhi_tests
    SOURCES ${_rhi_tests}
    LIBS vjjjj::rhi)

# GPU engine tests: D3D12 (debug layer) on Windows, Metal (MTL_DEBUG_LAYER=1 in CI) on macOS.
if(VJJJJ_PLATFORM_WINDOWS)
    set(_engine_harness engine/gpu_harness_d3d12.cpp)
else()
    set(_engine_harness engine/gpu_harness_metal.mm)
    set_source_files_properties(engine/gpu_harness_metal.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
endif()
vjjjj_test(vjjjj_engine_tests
    SOURCES engine/test_engine.cpp ${_engine_harness}
    LIBS vjjjj::engine vjjjj::media vjjjj::control)
if(VJJJJ_PLATFORM_MACOS)
    target_link_libraries(vjjjj_engine_tests PRIVATE "-framework Metal" "-framework Foundation")
endif()
vjjjj_copy_dxc(vjjjj_engine_tests)

# Modules not ported to macOS yet (MAC_PORT.md) are Windows-only for now.
if(VJJJJ_PLATFORM_WINDOWS)
    vjjjj_test(vjjjj_app_tests
        SOURCES app/test_session.cpp app/test_media_collector.cpp app/test_session_store.cpp
        LIBS vjjjj::app)

    vjjjj_test(vjjjj_media_tests
        SOURCES media/test_text.cpp media/test_thumbnails.cpp media/test_music.cpp
        LIBS vjjjj::media windowscodecs ole32)
endif()
if(VJJJJ_PLATFORM_MACOS)
    # The music player and audio files are MAC_PORT.md step 6.
    vjjjj_test(vjjjj_media_tests
        SOURCES media/test_text.cpp
        LIBS vjjjj::media)
endif()
