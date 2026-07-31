// SDL3 microphone capture — platform backend.
#include "platform/i_audio_platform.hpp"
#include <SDL3/SDL.h>
#include <SDL3/SDL_audio.h>
#include <cstring>
#include <algorithm>

namespace exd::voice {
namespace {

class Sdl3AudioCapture final : public IAudioCaptureImpl {
public:
    explicit Sdl3AudioCapture(const CaptureConfig& cfg)
        : config_(cfg)
        , actual_format_(cfg.format)
    {}

    ~Sdl3AudioCapture() override { stop(); }

    VoiceError start() override {
        if (capturing_) return VoiceError::AlreadyRunning;
        if (auto err = open_device(); err != VoiceError::None) return err;
        capturing_ = true;
        total_frames_ = 0;
        return VoiceError::None;
    }

    void stop() override {
        if (!capturing_) return;
        close_device();
        capturing_ = false;
    }

    bool is_capturing() const noexcept override { return capturing_; }

    std::optional<AudioFrame> poll_frame() override {
        if (!capturing_ || !stream_) return std::nullopt;

        uint32_t frame_bytes = config_.format.ms_to_frames(config_.buffer_ms)
                             * config_.format.bytes_per_frame();

        int available = SDL_GetAudioStreamAvailable(stream_);
        if (available < static_cast<int>(frame_bytes)) return std::nullopt;

        AudioFrame frame;
        frame.format = actual_format_;
        frame.samples.resize(frame_bytes / sizeof(int16_t));

        int read = SDL_GetAudioStreamData(stream_,
            frame.samples.data(),
            static_cast<int>(frame.samples.size() * sizeof(int16_t)));

        if (read <= 0) return std::nullopt;

        total_frames_ += static_cast<uint64_t>(read / actual_format_.bytes_per_frame());
        on_frame.emit(frame);
        return frame;
    }

    uint64_t total_frames() const noexcept override { return total_frames_; }
    AudioFormat actual_format() const noexcept override { return actual_format_; }

private:
    CaptureConfig    config_;
    AudioFormat      actual_format_{};
    SDL_AudioStream* stream_       = nullptr;
    uint32_t         device_id_    = 0;
    bool             capturing_    = false;
    uint64_t         total_frames_ = 0;

    VoiceError open_device() {
        SDL_AudioSpec spec{};
        spec.format   = SDL_AUDIO_S16;
        spec.channels = config_.format.channels;
        spec.freq     = static_cast<int>(config_.format.sample_rate);

        SDL_AudioDeviceID dev_id = SDL_OpenAudioDevice(
            SDL_AUDIO_DEVICE_DEFAULT_RECORDING, &spec);

        if (dev_id == 0) {
            on_error.emit(VoiceError::DeviceOpenFailed);
            return VoiceError::DeviceOpenFailed;
        }

        device_id_ = dev_id;

        SDL_AudioSpec obtained;
        SDL_GetAudioDeviceFormat(dev_id, &obtained, nullptr);

        actual_format_.sample_rate     = static_cast<uint32_t>(obtained.freq);
        actual_format_.channels        = static_cast<uint8_t>(obtained.channels);
        actual_format_.bits_per_sample = 16;

        stream_ = SDL_CreateAudioStream(&obtained, &spec);
        if (!stream_) {
            SDL_CloseAudioDevice(dev_id);
            device_id_ = 0;
            on_error.emit(VoiceError::DeviceOpenFailed);
            return VoiceError::DeviceOpenFailed;
        }

        SDL_BindAudioStream(dev_id, stream_);
        SDL_ResumeAudioDevice(dev_id);
        return VoiceError::None;
    }

    void close_device() {
        if (stream_) {
            SDL_UnbindAudioStream(stream_);
            SDL_DestroyAudioStream(stream_);
            stream_ = nullptr;
        }
        if (device_id_ != 0) {
            SDL_CloseAudioDevice(device_id_);
            device_id_ = 0;
        }
    }
};

} // anonymous namespace

std::unique_ptr<IAudioCaptureImpl> create_platform_capture(const CaptureConfig& cfg) {
    return std::make_unique<Sdl3AudioCapture>(cfg);
}

} // namespace exd::voice
