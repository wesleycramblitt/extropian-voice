// Web Audio API speaker playback — platform backend (Emscripten/WASM).
//
// Plan spec (docs/plan.md §3):
//   Uses Web Audio API:
//   - AudioContext.createBufferSource()
//   - offlineAudioContext.startRendering() for transcoding
//   - Direct AudioContext.destination output
//
// TODO: Replace this stub with a real Web Audio API implementation.
//       See src/platform/sdl3/playback_sdl3.cpp for the reference implementation pattern.

#include "platform/i_audio_platform.hpp"

namespace exd::voice {
namespace {

class WebAudioPlaybackStub final : public IAudioPlaybackImpl {
public:
    explicit WebAudioPlaybackStub(const PlaybackConfig& cfg)
        : config_(cfg)
    {}

    VoiceError start() override {
        if (playing_) return VoiceError::AlreadyRunning;
        playing_ = true;
        return VoiceError::None;
    }

    void stop() override {
        playing_ = false;
    }

    bool is_playing() const noexcept override { return playing_; }

    void enqueue(std::span<const int16_t> samples) override {
        // TODO: Push samples to an AudioBufferSourceNode queue
        (void)samples;
    }

    void enqueue_bytes(std::span<const uint8_t> data) override {
        // TODO: Push raw bytes to the audio queue
        (void)data;
    }

    void flush() override {
        // TODO: Clear the AudioBufferSourceNode queue
    }

    size_t queued_samples() const noexcept override { return 0; }

private:
    PlaybackConfig config_;
    bool           playing_ = false;
};

} // anonymous namespace

std::unique_ptr<IAudioPlaybackImpl> create_platform_playback(const PlaybackConfig& cfg) {
    return std::make_unique<WebAudioPlaybackStub>(cfg);
}

} // namespace exd::voice
