find_package(imgui CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

# Theme packs (pure CPU, unit-tested in tests/shell).
add_library(vjjjj_theme STATIC theme_pack.cpp)
add_library(vjjjj::theme ALIAS vjjjj_theme)
target_include_directories(vjjjj_theme PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(vjjjj_theme PUBLIC imgui::imgui nlohmann_json::nlohmann_json)
vjjjj_configure_target(vjjjj_theme)
# GUI language table (pure CPU apart from ImHashStr; unit-tested in tests/shell).
add_library(vjjjj_i18n STATIC i18n.cpp i18n_ja.cpp)
add_library(vjjjj::i18n ALIAS vjjjj_i18n)
target_include_directories(vjjjj_i18n PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(vjjjj_i18n PUBLIC imgui::imgui)
vjjjj_configure_target(vjjjj_i18n)
# Beat Barrage mini game logic (pure CPU, unit-tested in tests/shell).
add_library(vjjjj_game STATIC game/barrage.cpp game/maze.cpp)
add_library(vjjjj::game ALIAS vjjjj_game)
target_include_directories(vjjjj_game PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
vjjjj_configure_target(vjjjj_game)
# The dev shell executable is Windows-only until MAC_PORT.md step 5.
if(VJJJJ_PLATFORM_WINDOWS)
    # imgui-node-editor ships no CMake config in vcpkg: pick the debug or release library per configuration.
    set(_vcpkg_root ${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET})
    find_library(IMGUI_NODE_EDITOR_LIB_RELEASE NAMES imgui-node-editor PATHS ${_vcpkg_root}/lib NO_DEFAULT_PATH REQUIRED)
    find_library(IMGUI_NODE_EDITOR_LIB_DEBUG NAMES imgui-node-editor PATHS ${_vcpkg_root}/debug/lib NO_DEFAULT_PATH REQUIRED)
    find_path(IMGUI_NODE_EDITOR_INCLUDE NAMES imgui_node_editor.h PATH_SUFFIXES imgui-node-editor REQUIRED)

    # Windows (GUI) subsystem: no console window when started from Explorer. When started from a
    # terminal, main.cpp attaches to that console so logs and the stats report still appear.
    add_executable(vjjjj_dev WIN32
        main.cpp
        gui.cpp
        theme.cpp
        workspace.cpp
        panels/graph.cpp
        panels/inspector.cpp
        panels/output.cpp
        panels/timeline_cues.cpp
        panels/clips.cpp
        panels/fx.cpp
        panels/sequencer.cpp
        panels/theme.cpp
        panels/splash.cpp
        panels/collect.cpp
        panels/game.cpp
        panels/music.cpp
        panels/keyboard.cpp
        panels/pointer.cpp
        panels/maze.cpp
        shell_services.cpp
        vjjjj.rc
    )
    target_link_options(vjjjj_dev PRIVATE /ENTRY:wmainCRTStartup)
    target_include_directories(vjjjj_dev PRIVATE ${IMGUI_NODE_EDITOR_INCLUDE})
    target_link_libraries(vjjjj_dev PRIVATE vjjjj::app vjjjj::theme vjjjj::game vjjjj::i18n imgui::imgui $<IF:$<CONFIG:Debug>,${IMGUI_NODE_EDITOR_LIB_DEBUG},${IMGUI_NODE_EDITOR_LIB_RELEASE}> ole32 shell32 imm32 windowscodecs)
    target_compile_definitions(vjjjj_dev PRIVATE VJJJJ_VERSION="${PROJECT_VERSION}")
    # The resource script embeds logo.png and vjjjj.ico: rebuild it when they change.
    set_property(SOURCE vjjjj.rc APPEND PROPERTY OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/logo.png ${CMAKE_CURRENT_SOURCE_DIR}/boss.png ${CMAKE_CURRENT_SOURCE_DIR}/vjjjj.ico)
    target_compile_definitions(vjjjj_dev PRIVATE VJJJJ_SOURCE_SHADER_DIR="${CMAKE_SOURCE_DIR}/shaders")
    vjjjj_configure_target(vjjjj_dev)
    vjjjj_copy_dxc(vjjjj_dev)
    # Ship the shaders next to the executable as well (used when the source tree is not present).
    add_custom_command(TARGET vjjjj_dev POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/shaders $<TARGET_FILE_DIR:vjjjj_dev>/shaders)
endif()
