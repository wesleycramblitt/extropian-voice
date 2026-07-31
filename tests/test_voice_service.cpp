// VoiceService integration tests (with null providers)
#include <exd/voice/voice_service.hpp>
#include <exd/voice/transcription.hpp>
#include <exd/voice/synthesis.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace exd::voice;

TEST_CASE("VoiceService configures with null providers", "[voice_service]") {
    VoiceService::Config cfg;
    cfg.transcriber = create_null_transcriber();
    cfg.synthesizer = create_null_synthesizer();

    VoiceService service(cfg);

    REQUIRE(service.transcriber() != nullptr);
    REQUIRE(service.synthesizer() != nullptr);
    REQUIRE_FALSE(service.is_listening());
    REQUIRE_FALSE(service.is_speaking());
}

TEST_CASE("VoiceService state starts idle", "[voice_service]") {
    VoiceService::Config cfg;
    VoiceService service(cfg);
    REQUIRE(service.state() == VoiceState::Idle);
}

TEST_CASE("VoiceService speak with null synthesizer", "[voice_service]") {
    VoiceService::Config cfg;
    cfg.synthesizer = create_null_synthesizer();
    VoiceService service(cfg);

    auto err = service.speak("hello world");
    REQUIRE(err == VoiceError::None);
}

TEST_CASE("VoiceService speaking_energy starts at zero", "[voice_service]") {
    VoiceService::Config cfg;
    VoiceService service(cfg);

    REQUIRE(service.speaking_energy() < 0.001f);
    REQUIRE_FALSE(service.user_speaking());
    REQUIRE_FALSE(service.assistant_speaking());
}

TEST_CASE("VoiceService interrupt is safe when idle", "[voice_service]") {
    VoiceService::Config cfg;
    cfg.synthesizer = create_null_synthesizer();
    VoiceService service(cfg);

    REQUIRE_NOTHROW(service.interrupt_speech());
    REQUIRE_FALSE(service.is_speaking());
}

TEST_CASE("VoiceService state changed signal fires", "[voice_service]") {
    VoiceService::Config cfg;
    VoiceService service(cfg);

    int call_count = 0;
    service.on_state_changed.connect([&](VoiceState) { call_count++; });

    service.interrupt_speech();
    // Interrupt should produce at least one state change
    REQUIRE(call_count >= 1);
}
