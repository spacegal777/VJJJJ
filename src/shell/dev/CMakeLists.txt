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
# imgui-node-editor ships no CMake config in vcpkg: pick the debug or release library per configuration.
set(_vcpkg_root ${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET})
find_library(IMGUI_NODE_EDITOR_LIB_RELEASE NAMES imgui-node-editor PATHS ${_vcpkg_root}/lib NO_DEFAULT_PATH REQUIRED)
find_library(IMGUI_NODE_EDITOR_LIB_DEBUG NAMES imgui-node-editor PATHS ${_vcpkg_root}/debug/lib NO_DEFAULT_PATH REQUIRED)
find_path(IMGUI_NODE_EDITOR_INCLUDE NAMES imgui_node_editor.h PATH_SUFFIXES imgui-node-editor REQUIRED)

# The dev shell: shared GUI sources plus one entry point, services and graphics backend per platform.
set(VJJJJ_SHELL_SOURCES
    main_common.cpp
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
)
if(VJJJJ_PLATFORM_WINDOWS)
    # Windows (GUI) subsystem: no console window when started from Explorer. When started from a
    # terminal, main_win.cpp attaches to that console so logs and the stats report still appear.
    add_executable(vjjjj_dev WIN32
        ${VJJJJ_SHELL_SOURCES}
        main_win.cpp
        gui_gfx_d3d12.cpp
        shell_services_win.cpp
        shell_platform_win.cpp
        vjjjj.rc
    )
    target_link_options(vjjjj_dev PRIVATE /ENTRY:wmainCRTStartup)
    target_link_libraries(vjjjj_dev PRIVATE ole32 shell32 imm32 windowscodecs)
    # The resource script embeds logo.png and vjjjj.ico: rebuild it when they change.
    set_property(SOURCE vjjjj.rc APPEND PROPERTY OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/logo.png ${CMAKE_CURRENT_SOURCE_DIR}/boss.png ${CMAKE_CURRENT_SOURCE_DIR}/vjjjj.ico)
else()
    # logo.png / boss.png as byte arrays (Windows embeds them through vjjjj.rc).
    set(_embedded ${CMAKE_CURRENT_BINARY_DIR}/embedded_png.cpp)
    add_custom_command(OUTPUT ${_embedded}
        COMMAND ${CMAKE_COMMAND} -DOUT=${_embedded} -DLOGO=${CMAKE_CURRENT_SOURCE_DIR}/logo.png -DBOSS=${CMAKE_CURRENT_SOURCE_DIR}/boss.png
                -P ${CMAKE_CURRENT_SOURCE_DIR}/embed_png.cmake
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/logo.png ${CMAKE_CURRENT_SOURCE_DIR}/boss.png ${CMAKE_CURRENT_SOURCE_DIR}/embed_png.cmake
        COMMENT "Embedding logo.png and boss.png")
    add_executable(vjjjj_dev
        ${VJJJJ_SHELL_SOURCES}
        main_mac.mm
        gui_gfx_metal.mm
        shell_services_mac.mm
        shell_platform_mac.mm
        ${_embedded}
    )
    set_source_files_properties(main_mac.mm gui_gfx_metal.mm shell_services_mac.mm shell_platform_mac.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
    target_link_libraries(vjjjj_dev PRIVATE
        "-framework AppKit" "-framework Metal" "-framework QuartzCore" "-framework ImageIO" "-framework CoreGraphics"
        "-framework UniformTypeIdentifiers" "-framework Foundation")
    # The executable finds libdxcompiler.dylib next to itself (or in ../Frameworks inside VJJJJ.app).
endif()
target_include_directories(vjjjj_dev PRIVATE ${IMGUI_NODE_EDITOR_INCLUDE})
target_link_libraries(vjjjj_dev PRIVATE vjjjj::app vjjjj::theme vjjjj::game vjjjj::i18n imgui::imgui $<IF:$<CONFIG:Debug>,${IMGUI_NODE_EDITOR_LIB_DEBUG},${IMGUI_NODE_EDITOR_LIB_RELEASE}>)
target_compile_definitions(vjjjj_dev PRIVATE VJJJJ_VERSION="${PROJECT_VERSION}")
target_compile_definitions(vjjjj_dev PRIVATE VJJJJ_SOURCE_SHADER_DIR="${CMAKE_SOURCE_DIR}/shaders")
vjjjj_configure_target(vjjjj_dev)
vjjjj_copy_dxc(vjjjj_dev)
# Ship the shaders next to the executable as well (used when the source tree is not present).
add_custom_command(TARGET vjjjj_dev POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/shaders $<TARGET_FILE_DIR:vjjjj_dev>/shaders)
