cmake_minimum_required(VERSION 3.21)
project(jack-core VERSION 3.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Find packages
find_package(portaudio CONFIG REQUIRED)
find_package(msgpack-cxx CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(Catch2 3 CONFIG REQUIRED)

# Core library sources
set(CORE_SOURCES
    src/protocol/codec.cpp
    src/ipc/server.cpp
    src/ipc/router.cpp
    src/ipc/process.cpp
    src/audio/capture.cpp
    src/audio/player.cpp
    src/audio/vad.cpp
    src/speech/tts.cpp
)

# Core library headers
set(CORE_HEADERS
    src/protocol/codec.hpp
    src/ipc/server.hpp
    src/ipc/router.hpp
    src/ipc/process.hpp
    src/audio/capture.hpp
    src/audio/player.hpp
    src/audio/vad.hpp
    src/speech/tts.hpp
)

# Core library
add_library(jack-core-lib STATIC ${CORE_SOURCES} ${CORE_HEADERS})

target_include_directories(jack-core-lib PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(jack-core-lib PUBLIC
    portaudio_static
    msgpack-cxx
    spdlog::spdlog
)

# Main executable
add_executable(jack-core src/main.cpp)
target_link_libraries(jack-core PRIVATE jack-core-lib)

# TTS Demo executable
add_executable(tts-demo src/tts_demo.cpp)
target_link_libraries(tts-demo PRIVATE jack-core-lib)

# Audio to Parakeet integration test
add_executable(test-audio-to-parakeet src/test_audio_to_parakeet.cpp)
target_link_libraries(test-audio-to-parakeet PRIVATE jack-core-lib)

# Enable testing
enable_testing()
add_subdirectory(tests)
