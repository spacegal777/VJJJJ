find_package(FFMPEG REQUIRED)

add_library(vjjjj_media STATIC
    src/video_decoder.cpp
    src/video_encoder.cpp
    src/text_rasterizer.cpp
    src/thumbnails.cpp
    src/audio_file.cpp
    src/music_player.cpp
)
add_library(vjjjj::media ALIAS vjjjj_media)
target_include_directories(vjjjj_media PUBLIC include PRIVATE ${FFMPEG_INCLUDE_DIRS})
target_link_directories(vjjjj_media PUBLIC ${FFMPEG_LIBRARY_DIRS})
target_link_libraries(vjjjj_media PUBLIC vjjjj::core PRIVATE ${FFMPEG_LIBRARIES} d2d1 dwrite windowscodecs ole32)
vjjjj_configure_target(vjjjj_media)
# FFmpeg headers trigger level-4 warnings we do not control.
target_compile_options(vjjjj_media PRIVATE /wd4244)
