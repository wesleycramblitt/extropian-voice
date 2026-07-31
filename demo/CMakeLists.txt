cmake_minimum_required(VERSION 3.21)

add_executable(voice_demo
    demo_app.cpp
)

target_link_libraries(voice_demo PRIVATE exd-voice)

target_compile_features(voice_demo PRIVATE cxx_std_23)

# Install to build directory
set_target_properties(voice_demo PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/demo
)
