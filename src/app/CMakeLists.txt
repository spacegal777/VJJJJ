add_library(vjjjj_app STATIC
    src/session.cpp
    src/app.cpp
    src/media_collector.cpp
    src/session_store.cpp
)
add_library(vjjjj::app ALIAS vjjjj_app)
target_include_directories(vjjjj_app PUBLIC include)
target_link_libraries(vjjjj_app PUBLIC vjjjj::engine vjjjj::control vjjjj::realtime vjjjj::media)
vjjjj_configure_target(vjjjj_app)
