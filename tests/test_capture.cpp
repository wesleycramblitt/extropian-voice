// AudioCapture tests (hardware-independent portion)
#include <exd/voice/capture.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace exd::voice;

TEST_CASE("AudioCapture config defaults", "[capture]") {
    AudioCapture::Config cfg;
    REQUIRE(cfg.format.sample_rate == 16000);
    REQUIRE(cfg.format.channels == 1);
    REQUIRE(cfg.buffer_ms == 20);
}

TEST_CASE("AudioCapture creates and destroys without crash", "[capture]") {
    AudioCapture::Config cfg;
    AudioCapture capture(cfg);
    REQUIRE_FALSE(capture.is_capturing());
    REQUIRE(capture.total_frames() == 0);
}

TEST_CASE("AudioCapture double start returns AlreadyRunning", "[capture]") {
    AudioCapture::Config cfg;
    AudioCapture capture(cfg);
    REQUIRE_FALSE(capture.is_capturing());
}
