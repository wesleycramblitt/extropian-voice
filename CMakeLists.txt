cmake_minimum_required(VERSION 3.21)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

project(extropian-voice VERSION 0.1.0 LANGUAGES CXX
    DESCRIPTION "Extropian Voice: audio capture, VAD, speech-to-text, text-to-speech"
)

# ── Options (provider backends) ──
option(EXD_VOICE_WHISPER      "Build Whisper STT provider (whisper.cpp)"     OFF)
option(EXD_VOICE_PIPER        "Build Piper TTS provider (piper)"            OFF)
option(EXD_VOICE_DEEPGRAM     "Build Deepgram cloud STT provider"           OFF)
option(EXD_VOICE_ELEVENLABS   "Build ElevenLabs cloud TTS provider"         OFF)
option(EXD_VOICE_BUILD_TESTS  "Build voice tests"                           ON)

# ── Library target ──
add_library(exd-voice STATIC)
add_library(exd::voice ALIAS exd-voice)

target_sources(exd-voice PRIVATE
    # Core (platform dispatch + shared logic)
    src/capture.cpp
    src/playback.cpp
    src/vad.cpp
    src/voice_service.cpp
    src/conversation_engine.cpp
    # Providers (always built)
    src/providers/null_provider.cpp
    src/providers/echo_ai_provider.cpp
)

target_include_directories(exd-voice
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# ── Platform backends ──
# Desktop: SDL3 capture + playback
# Web:     Web Audio API capture + playback
if(EMSCRIPTEN)
    target_sources(exd-voice PRIVATE
        src/platform/web/capture_web.cpp
        src/platform/web/playback_web.cpp
    )
    # Web Audio API is available at runtime — no link-time dependency
    message(STATUS "Platform backend: Web Audio API (WASM)")
else()
    target_sources(exd-voice PRIVATE
        src/platform/sdl3/capture_sdl3.cpp
        src/platform/sdl3/playback_sdl3.cpp
    )
    find_package(SDL3 CONFIG REQUIRED)
    target_link_libraries(exd-voice PUBLIC SDL3::SDL3)
    message(STATUS "Platform backend: SDL3 (native)")
endif()

# ── Optional: Whisper STT (desktop only — whisper.cpp requires native build) ──
if(EXD_VOICE_WHISPER)
    if(EMSCRIPTEN)
        message(WARNING "Whisper STT is not supported on WASM. Disable EXD_VOICE_WHISPER for web builds.")
    else()
        find_package(whisper CONFIG QUIET)
        if(NOT whisper_FOUND)
            include(FetchContent)
            FetchContent_Declare(whisper.cpp
                GIT_REPOSITORY https://github.com/ggerganov/whisper.cpp.git
                GIT_TAG        master
            )
            set(WHISPER_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
            set(WHISPER_BUILD_TESTS    OFF CACHE BOOL "" FORCE)
            FetchContent_MakeAvailable(whisper.cpp)
        endif()
        target_sources(exd-voice PRIVATE src/providers/whisper_provider.cpp)
        target_link_libraries(exd-voice PUBLIC whisper)
        target_compile_definitions(exd-voice PUBLIC EXD_VOICE_HAS_WHISPER=1)
        message(STATUS "Whisper STT provider: ENABLED")
    endif()
endif()

# ── Optional: Piper TTS (desktop only — piper + ONNX Runtime require native build) ──
if(EXD_VOICE_PIPER)
    if(EMSCRIPTEN)
        message(WARNING "Piper TTS is not supported on WASM. Disable EXD_VOICE_PIPER for web builds.")
    else()
    # Paths to locally built piper dependencies
    set(PIPER_DEPS_DIR   "${CMAKE_CURRENT_SOURCE_DIR}/deps")
    set(PIPER_BUILD_DIR  "${PIPER_DEPS_DIR}/piper/build")
    set(PIPER_SRC_DIR    "${PIPER_DEPS_DIR}/piper/src/cpp")
    set(ESPEAK_PREFIX    "${PIPER_DEPS_DIR}/prefix")

    # ── onnxruntime (system) ──
    find_library(ONNXRUNTIME_LIB onnxruntime REQUIRED)
    find_path(ONNXRUNTIME_INC onnxruntime_cxx_api.h
        PATHS /usr/include/onnxruntime
        REQUIRED)

    # ── espeak-ng (from piper build, shared) ──
    set(ESPEAK_LIB "${PIPER_BUILD_DIR}/pi/lib/libespeak-ng.so")
    set(ESPEAK_INC "${ESPEAK_PREFIX}/include")

    # ── piper_phonemize (from piper build) ──
    set(PHONEMIZE_LIB "${PIPER_BUILD_DIR}/pi/lib/libpiper_phonemize.so")
    set(PHONEMIZE_INC "${PIPER_BUILD_DIR}/pi/include")

    # ── spdlog (from piper build) ──
    set(SPDLOG_LIB "${PIPER_BUILD_DIR}/si/lib/libspdlog.a")
    set(SPDLOG_INC "${PIPER_BUILD_DIR}/si/include")

    # ── fmt (from piper build) ──
    set(FMT_LIB "${PIPER_BUILD_DIR}/fi/lib/libfmt.a")
    set(FMT_INC "${PIPER_BUILD_DIR}/fi/include")

    # ── Compile piper.cpp into our library ──
    target_sources(exd-voice PRIVATE
        src/providers/piper_provider.cpp
        "${PIPER_SRC_DIR}/piper.cpp"
    )

    target_include_directories(exd-voice PRIVATE
        ${PIPER_SRC_DIR}          # piper.hpp, json.hpp, utf8.h, wavfile.hpp
        ${ESPEAK_INC}             # espeak-ng/speak_lib.h
        ${ONNXRUNTIME_INC}        # onnxruntime_cxx_api.h
        ${PHONEMIZE_INC}          # piper-phonemize/*.hpp
        ${SPDLOG_INC}             # spdlog/*.h
        ${FMT_INC}                # fmt/*.h
    )

    target_link_libraries(exd-voice PUBLIC
        ${ESPEAK_LIB}
        ${ONNXRUNTIME_LIB}
        ${PHONEMIZE_LIB}
        ${SPDLOG_LIB}
        ${FMT_LIB}
        pthread
    )

    target_compile_definitions(exd-voice PUBLIC EXD_VOICE_HAS_PIPER=1)
    target_compile_definitions(exd-voice PRIVATE _PIPER_VERSION=1)

    message(STATUS "Piper TTS provider: ENABLED (piper.cpp compiled from ${PIPER_SRC_DIR})")
    endif()
endif()

# ── Optional: Cloud providers (need curl on desktop; fetch API on WASM) ──
if(EXD_VOICE_DEEPGRAM OR EXD_VOICE_ELEVENLABS)
    if(EMSCRIPTEN)
        message(WARNING "Deepgram/ElevenLabs cloud providers require fetch-based transport on WASM (not yet implemented).")
    else()
        find_package(CURL CONFIG REQUIRED)
        target_link_libraries(exd-voice PUBLIC CURL::libcurl)
    endif()
endif()

if(EXD_VOICE_DEEPGRAM)
    target_sources(exd-voice PRIVATE src/providers/deepgram_provider.cpp)
    target_compile_definitions(exd-voice PUBLIC EXD_VOICE_HAS_DEEPGRAM=1)
    message(STATUS "Deepgram STT provider: ENABLED")
endif()

if(EXD_VOICE_ELEVENLABS)
    target_sources(exd-voice PRIVATE src/providers/elevenlabs_provider.cpp)
    target_compile_definitions(exd-voice PUBLIC EXD_VOICE_HAS_ELEVENLABS=1)
    message(STATUS "ElevenLabs TTS provider: ENABLED")
endif()

# ── Demo app (desktop only — uses terminal I/O, not WASM-compatible) ──
option(EXD_VOICE_BUILD_DEMO "Build interactive conversation demo" ON)
if(EXD_VOICE_BUILD_DEMO AND NOT EMSCRIPTEN)
    add_subdirectory(demo)
elseif(EXD_VOICE_BUILD_DEMO AND EMSCRIPTEN)
    message(STATUS "Demo app: SKIPPED (not WASM-compatible)")
endif()

# ── Tests (native builds only — require SDL3 platform backend) ──
if(EXD_VOICE_BUILD_TESTS AND NOT EMSCRIPTEN)
    enable_testing()
    add_subdirectory(tests)
elseif(EXD_VOICE_BUILD_TESTS AND EMSCRIPTEN)
    message(STATUS "Tests: SKIPPED (WASM tests not yet configured)")
endif()
