find_package(FFMPEG REQUIRED)

# Portable: FFmpeg decode/encode, thumbnails, audio files, and the thread protocols of the text
# rasterizer and the music player. Platform parts: text drawing, cover-art decoding, audio output.
add_library(vjjjj_media STATIC
    src/video_decoder.cpp
    src/video_encoder.cpp
    src/text_rasterizer.cpp
    src/thumbnails.cpp
    src/audio_file.cpp
    src/music_player.cpp
)
add_library(vjjjj::media ALIAS vjjjj_media)
target_include_directories(vjjjj_media PUBLIC include)
target_include_directories(vjjjj_media SYSTEM PRIVATE ${FFMPEG_INCLUDE_DIRS})
target_link_directories(vjjjj_media PUBLIC ${FFMPEG_LIBRARY_DIRS})
target_link_libraries(vjjjj_media PUBLIC vjjjj::core PRIVATE ${FFMPEG_LIBRARIES})
if(VJJJJ_PLATFORM_WINDOWS)
    target_sources(vjjjj_media PRIVATE
        src/text_draw_win.cpp
        src/image_decode_win.cpp
        src/music_player_win.cpp)
    target_link_libraries(vjjjj_media PRIVATE d2d1 dwrite windowscodecs ole32)
else()
    target_sources(vjjjj_media PRIVATE
        src/text_draw_mac.cpp
        src/image_decode_mac.cpp
        src/music_player_mac.cpp)
    target_link_libraries(vjjjj_media PRIVATE
        "-framework CoreText" "-framework CoreGraphics" "-framework ImageIO" "-framework AudioToolbox" "-framework CoreFoundation")
endif()
vjjjj_configure_target(vjjjj_media)
if(MSVC)
    # FFmpeg headers trigger level-4 warnings we do not control.
    target_compile_options(vjjjj_media PRIVATE /wd4244)
endif()
