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
    SOURCES core/test_object_id.cpp core/test_spsc_queue.cpp core/test_mpmc_queue.cpp core/test_triple_buffer.cpp
    LIBS vjjjj::core)

vjjjj_test(vjjjj_doc_tests
    SOURCES doc/test_document.cpp doc/test_collect.cpp
    LIBS vjjjj::doc)

vjjjj_test(vjjjj_graph_tests
    SOURCES graph/test_graph.cpp
    LIBS vjjjj::graph)

# Modules not ported to macOS yet (MAC_PORT.md) are Windows-only for now.
if(VJJJJ_PLATFORM_WINDOWS)
    vjjjj_test(vjjjj_rhi_tests
        SOURCES rhi/test_offscreen_clear.cpp
        LIBS vjjjj::rhi)

    vjjjj_test(vjjjj_control_tests
        SOURCES control/test_control.cpp control/test_timeline.cpp control/test_cues.cpp control/test_sequencer.cpp control/test_keys.cpp
        LIBS vjjjj::control)

    vjjjj_test(vjjjj_engine_tests
        SOURCES engine/test_engine.cpp engine/test_shader_cross.cpp
        LIBS vjjjj::engine vjjjj::media vjjjj::control)
    target_include_directories(vjjjj_engine_tests PRIVATE ${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include/directx-dxc)
    vjjjj_copy_dxc(vjjjj_engine_tests)

    vjjjj_test(vjjjj_app_tests
        SOURCES app/test_session.cpp app/test_media_collector.cpp app/test_session_store.cpp
        LIBS vjjjj::app)

    vjjjj_test(vjjjj_shell_tests
        SOURCES shell/test_theme.cpp shell/test_barrage.cpp shell/test_maze.cpp shell/test_i18n.cpp
        LIBS vjjjj::theme vjjjj::game vjjjj::i18n)

    vjjjj_test(vjjjj_media_tests
        SOURCES media/test_text.cpp media/test_music.cpp
        LIBS vjjjj::media windowscodecs ole32)
endif()
