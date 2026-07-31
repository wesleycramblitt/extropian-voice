// VAD unit tests
#include <exd/voice/vad.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <vector>
#include <cmath>

using namespace exd::voice;

namespace {

AudioFrame make_silence_frame(uint32_t sample_count = 320) {
    AudioFrame f;
    f.format = kVoiceFormat;
    f.samples.assign(sample_count, 0);
    return f;
}

AudioFrame make_tone_frame(uint32_t sample_count = 320, float amplitude = 0.5f) {
    AudioFrame f;
    f.format = kVoiceFormat;
    f.samples.resize(sample_count);
    for (uint32_t i = 0; i < sample_count; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(kVoiceFormat.sample_rate);
        f.samples[i] = static_cast<int16_t>(amplitude * 32767.0f * std::sin(2.0f * 3.14159f * 440.0f * t));
    }
    return f;
}

} // anonymous namespace

TEST_CASE("VAD detects silence", "[vad]") {
    VoiceActivityDetector::Config cfg;
    VoiceActivityDetector vad(cfg);
    auto frame = make_silence_frame();

    VoiceState state = vad.process_frame(frame);
    REQUIRE(state == VoiceState::Listening);
    REQUIRE(vad.speaking_energy() < 0.1f);
}

TEST_CASE("VAD energy scales with amplitude", "[vad]") {
    VoiceActivityDetector::Config cfg;
    VoiceActivityDetector vad(cfg);

    auto quiet  = make_tone_frame(320, 0.05f);
    auto medium = make_tone_frame(320, 0.3f);
    auto loud   = make_tone_frame(320, 0.8f);

    vad.process_frame(quiet);
    float e_quiet = vad.speaking_energy();

    vad.process_frame(medium);
    float e_medium = vad.speaking_energy();

    vad.process_frame(loud);
    float e_loud = vad.speaking_energy();

    REQUIRE(e_quiet < e_medium);
    REQUIRE(e_medium < e_loud);
}

TEST_CASE("VAD triggers on sustained speech", "[vad]") {
    VoiceActivityDetector::Config cfg;
    VoiceActivityDetector vad(cfg);

    for (int i = 0; i < 10; ++i) vad.process_frame(make_silence_frame());
    REQUIRE(vad.state() != VoiceState::UserSpeaking);

    bool triggered = false;
    for (int i = 0; i < 50; ++i) {
        VoiceState s = vad.process_frame(make_tone_frame(320, 0.5f));
        if (s == VoiceState::UserSpeaking) { triggered = true; break; }
    }
    REQUIRE(triggered);
}

TEST_CASE("VAD returns to listening after silence", "[vad]") {
    VoiceActivityDetector::Config cfg;
    VoiceActivityDetector vad(cfg);

    for (int i = 0; i < 50; ++i) vad.process_frame(make_tone_frame(320, 0.5f));
    REQUIRE(vad.state() == VoiceState::UserSpeaking);

    bool returned = false;
    for (int i = 0; i < 100; ++i) {
        VoiceState s = vad.process_frame(make_silence_frame());
        if (s != VoiceState::UserSpeaking && s != VoiceState::Processing) {
            returned = true; break;
        }
    }
    REQUIRE(returned);
}

TEST_CASE("VAD emits energy signal", "[vad]") {
    VoiceActivityDetector::Config cfg;
    VoiceActivityDetector vad(cfg);
    int call_count = 0;
    float last_energy = -1.0f;

    vad.on_energy.connect([&](EnergyLevel e) { call_count++; last_energy = e; });
    vad.process_frame(make_tone_frame(320, 0.5f));
    REQUIRE(call_count == 1);
    REQUIRE(last_energy > 0.0f);
}

TEST_CASE("VAD reset clears state", "[vad]") {
    VoiceActivityDetector::Config cfg;
    VoiceActivityDetector vad(cfg);

    vad.process_frame(make_tone_frame(320, 0.5f));
    vad.reset();
    REQUIRE(vad.state() == VoiceState::Idle);
    REQUIRE(vad.speaking_energy() < 0.001f);
}

TEST_CASE("VAD ignores very short bursts", "[vad]") {
    VoiceActivityDetector::Config cfg;
    cfg.min_speech_duration_ms = 200;
    VoiceActivityDetector vad(cfg);

    for (int i = 0; i < 3; ++i) vad.process_frame(make_tone_frame(320, 0.5f));
    REQUIRE(vad.state() != VoiceState::UserSpeaking);
}
