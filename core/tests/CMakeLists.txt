cmake_minimum_required(VERSION 3.21)

# Test sources
set(TEST_SOURCES
    test_capture.cpp
    test_codec.cpp
    test_player.cpp
    test_router.cpp
    test_server.cpp
    test_tts.cpp
    test_vad.cpp
)

# Test executable
add_executable(jack-tests ${TEST_SOURCES})

target_link_libraries(jack-tests PRIVATE
    jack-core-lib
    Catch2::Catch2WithMain
)
