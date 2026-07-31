cmake_minimum_required(VERSION 3.21)

# Use Catch2 for testing
find_package(Catch2 CONFIG QUIET)
if(NOT Catch2_FOUND)
    include(FetchContent)
    FetchContent_Declare(Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG        v3.9.1
    )
    FetchContent_MakeAvailable(Catch2)
    list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
endif()

add_executable(voice_tests
    test_main.cpp
    test_vad.cpp
    test_capture.cpp
    test_voice_service.cpp
)

target_link_libraries(voice_tests PRIVATE
    exd-voice
    Catch2::Catch2WithMain
)

target_compile_features(voice_tests PRIVATE cxx_std_23)

include(Catch)
catch_discover_tests(voice_tests)
