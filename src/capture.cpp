// AudioCapture — platform dispatch
#include <exd/voice/capture.hpp>
#include "platform/i_audio_platform.hpp"

namespace exd::voice {

struct AudioCapture::Impl {
    std::unique_ptr<IAudioCaptureImpl> platform;
};

AudioCapture::AudioCapture(const Config& cfg) {
    CaptureConfig pcfg;
    pcfg.format      = cfg.format;
    pcfg.buffer_ms   = cfg.buffer_ms;
    pcfg.device_name = cfg.device_name;

    impl_ = std::make_unique<Impl>();
    impl_->platform = create_platform_capture(pcfg);

    // Forward platform signals to public signals
    impl_->platform->on_frame.connect([this](const AudioFrame& f) { on_frame.emit(f); });
    impl_->platform->on_error.connect([this](VoiceError e)     { on_error.emit(e); });
}

AudioCapture::~AudioCapture() = default;

VoiceError AudioCapture::start() { return impl_->platform->start(); }

void AudioCapture::stop() { impl_->platform->stop(); }

bool AudioCapture::is_capturing() const noexcept { return impl_->platform->is_capturing(); }

std::optional<AudioFrame> AudioCapture::poll_frame() { return impl_->platform->poll_frame(); }

uint64_t AudioCapture::total_frames() const noexcept { return impl_->platform->total_frames(); }

AudioFormat AudioCapture::actual_format() const noexcept { return impl_->platform->actual_format(); }

} // namespace exd::voice
