add_library(vjjjj_control STATIC
    src/midi.cpp
    src/osc.cpp
    src/audio.cpp
    src/modulation.cpp
    src/timeline.cpp
    src/cues.cpp
    src/sequencer.cpp
    src/keys.cpp
    src/sections.cpp
)
add_library(vjjjj::control ALIAS vjjjj_control)
target_include_directories(vjjjj_control PUBLIC include)
target_link_libraries(vjjjj_control PUBLIC vjjjj::doc)
vjjjj_configure_target(vjjjj_control)

# Device backends: one file per platform (MAC_PORT.md).
if(VJJJJ_PLATFORM_WINDOWS)
    target_sources(vjjjj_control PRIVATE src/midi_win.cpp src/osc_win.cpp src/audio_win.cpp)
    target_link_libraries(vjjjj_control PRIVATE winmm ws2_32 ole32)
else()
    target_sources(vjjjj_control PRIVATE src/midi_mac.cpp src/osc_mac.cpp src/audio_mac.cpp)
    target_link_libraries(vjjjj_control PRIVATE "-framework CoreMIDI" "-framework AudioToolbox" "-framework CoreFoundation")
endif()
