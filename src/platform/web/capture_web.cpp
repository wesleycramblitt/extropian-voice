// Web Audio API microphone capture — platform backend (Emscripten/WASM).
//
// Plan spec (docs/plan.md §3):
//   Uses Web Audio API via Emscripten's EM_JS:
//   - navigator.mediaDevices.getUserMedia({ audio: true })
//   - AudioContext.createScriptProcessor(1024, 1, 1)
//   - onaudioprocess → copies PCM to WASM heap → calls on_audio_frame
//
// TODO: Replace this stub with a real Web Audio API implementation.
//       See src/platform/sdl3/capture_sdl3.cpp for the reference implementation pattern.

#include "platform/i_audio_platform.hpp"

namespace exd::voice {
namespace {

class WebAudioCaptureStub final : public IAudioCaptureImpl {
public:
    explicit WebAudioCaptureStub(const CaptureConfig& cfg)
        : config_(cfg)
        , actual_format_(cfg.format)
    {}

    VoiceError start() override {
        if (capturing_) return VoiceError::AlreadyRunning;
        // TODO: navigator.mediaDevices.getUserMedia({ audio: true })
        capturing_ = true;
        total_frames_ = 0;
        return VoiceError::None;
    }

    void stop() override {
        capturing_ = false;
    }

    bool is_capturing() const noexcept override { return capturing_; }

    std::optional<AudioFrame> poll_frame() override {
        // TODO: Dequeue from the onaudioprocess ring buffer
        return std::nullopt;
    }

    uint64_t total_frames() const noexcept override { return total_frames_; }
    AudioFormat actual_format() const noexcept override { return actual_format_; }

private:
    CaptureConfig config_;
    AudioFormat   actual_format_{};
    bool          capturing_    = false;
    uint64_t      total_frames_ = 0;
};

} // anonymous namespace

std::unique_ptr<IAudioCaptureImpl> create_platform_capture(const CaptureConfig& cfg) {
    return std::make_unique<WebAudioCaptureStub>(cfg);
}

} // namespace exd::voice
