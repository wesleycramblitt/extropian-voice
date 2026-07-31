// SDL3 speaker playback — platform backend.
#include "platform/i_audio_platform.hpp"
#include <SDL3/SDL.h>
#include <SDL3/SDL_audio.h>
#include <cstring>

namespace exd::voice {
namespace {

class Sdl3AudioPlayback final : public IAudioPlaybackImpl {
public:
    explicit Sdl3AudioPlayback(const PlaybackConfig& cfg)
        : config_(cfg)
    {}

    ~Sdl3AudioPlayback() override { stop(); }

    VoiceError start() override {
        if (playing_) return VoiceError::AlreadyRunning;
        if (auto err = open_device(); err != VoiceError::None) return err;
        playing_ = true;
        return VoiceError::None;
    }

    void stop() override {
        if (!playing_) return;
        close_device();
        playing_ = false;
    }

    bool is_playing() const noexcept override { return playing_; }

    void enqueue(std::span<const int16_t> samples) override {
        if (!playing_ || !stream_) return;
        if (samples.empty()) return;

        SDL_PutAudioStreamData(stream_,
            samples.data(),
            static_cast<int>(samples.size() * sizeof(int16_t)));

        SDL_ResumeAudioDevice(device_id_);
    }

    void enqueue_bytes(std::span<const uint8_t> data) override {
        if (!playing_ || !stream_) return;
        if (data.empty()) return;

        SDL_PutAudioStreamData(stream_, data.data(), static_cast<int>(data.size()));
        SDL_ResumeAudioDevice(device_id_);
    }

    void flush() override {
        if (stream_) SDL_ClearAudioStream(stream_);
    }

    size_t queued_samples() const noexcept override {
        if (!stream_) return 0;
        int bytes = SDL_GetAudioStreamQueued(stream_);
        if (bytes <= 0) {
            on_queue_empty.emit();
            return 0;
        }
        return static_cast<size_t>(bytes) / sizeof(int16_t);
    }

private:
    PlaybackConfig   config_;
    SDL_AudioStream* stream_    = nullptr;
    uint32_t         device_id_ = 0;
    bool             playing_   = false;

    VoiceError open_device() {
        SDL_AudioSpec spec{};
        spec.format   = SDL_AUDIO_S16;
        spec.channels = config_.format.channels;
        spec.freq     = static_cast<int>(config_.format.sample_rate);

        SDL_AudioDeviceID dev_id = SDL_OpenAudioDevice(
            SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec);

        if (dev_id == 0) {
            on_error.emit(VoiceError::DeviceOpenFailed);
            return VoiceError::DeviceOpenFailed;
        }
        device_id_ = dev_id;

        SDL_AudioSpec obtained;
        SDL_GetAudioDeviceFormat(dev_id, &obtained, nullptr);

        stream_ = SDL_CreateAudioStream(&spec, &obtained);
        if (!stream_) {
            SDL_CloseAudioDevice(dev_id);
            device_id_ = 0;
            return VoiceError::DeviceOpenFailed;
        }

        SDL_BindAudioStream(dev_id, stream_);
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

std::unique_ptr<IAudioPlaybackImpl> create_platform_playback(const PlaybackConfig& cfg) {
    return std::make_unique<Sdl3AudioPlayback>(cfg);
}

} // namespace exd::voice
