// AudioPlayback — platform dispatch
#include <exd/voice/playback.hpp>
#include "platform/i_audio_platform.hpp"

namespace exd::voice {

struct AudioPlayback::Impl {
    std::unique_ptr<IAudioPlaybackImpl> platform;
};

AudioPlayback::AudioPlayback(const Config& cfg) {
    PlaybackConfig pcfg;
    pcfg.format      = cfg.format;
    pcfg.buffer_ms   = cfg.buffer_ms;
    pcfg.device_name = cfg.device_name;

    impl_ = std::make_unique<Impl>();
    impl_->platform = create_platform_playback(pcfg);

    // Forward platform signals to public signals
    impl_->platform->on_queue_empty.connect([this]()          { on_queue_empty.emit(); });
    impl_->platform->on_error.connect([this](VoiceError e)    { on_error.emit(e); });
}

AudioPlayback::~AudioPlayback() = default;

VoiceError AudioPlayback::start() { return impl_->platform->start(); }

void AudioPlayback::stop() { impl_->platform->stop(); }

bool AudioPlayback::is_playing() const noexcept { return impl_->platform->is_playing(); }

void AudioPlayback::enqueue(std::span<const int16_t> samples) { impl_->platform->enqueue(samples); }

void AudioPlayback::enqueue_bytes(std::span<const uint8_t> data) { impl_->platform->enqueue_bytes(data); }

void AudioPlayback::flush() { impl_->platform->flush(); }

size_t AudioPlayback::queued_samples() const noexcept { return impl_->platform->queued_samples(); }

} // namespace exd::voice
