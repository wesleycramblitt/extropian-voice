// Internal platform abstraction — not part of the public API.
// Enables per-platform capture/playback implementations behind
// a common pimpl interface.
#pragma once

#include <exd/voice/types.hpp>
#include <memory>
#include <optional>
#include <span>

namespace exd::voice {

// ── Capture impl interface ──

class IAudioCaptureImpl {
public:
    virtual ~IAudioCaptureImpl() = default;

    virtual VoiceError start() = 0;
    virtual void       stop()  = 0;
    [[nodiscard]] virtual bool is_capturing() const noexcept = 0;
    [[nodiscard]] virtual std::optional<AudioFrame> poll_frame() = 0;
    [[nodiscard]] virtual uint64_t total_frames() const noexcept = 0;
    [[nodiscard]] virtual AudioFormat actual_format() const noexcept = 0;

    Signal<const AudioFrame&> on_frame;
    Signal<VoiceError>        on_error;
};

// ── Playback impl interface ──

class IAudioPlaybackImpl {
public:
    virtual ~IAudioPlaybackImpl() = default;

    virtual VoiceError start() = 0;
    virtual void       stop()  = 0;
    [[nodiscard]] virtual bool is_playing() const noexcept = 0;

    virtual void   enqueue(std::span<const int16_t> samples) = 0;
    virtual void   enqueue_bytes(std::span<const uint8_t> data) = 0;
    virtual void   flush() = 0;
    [[nodiscard]] virtual size_t queued_samples() const noexcept = 0;

    Signal<>         on_queue_empty;
    Signal<VoiceError> on_error;
};

// ── Platform factory functions (implemented in platform/*/) ──

struct CaptureConfig {
    AudioFormat format      = kVoiceFormat;
    uint32_t    buffer_ms   = 20;
    const char* device_name = nullptr;
};

struct PlaybackConfig {
    AudioFormat format      = kVoiceFormat;
    uint32_t    buffer_ms   = 20;
    const char* device_name = nullptr;
};

std::unique_ptr<IAudioCaptureImpl>  create_platform_capture(const CaptureConfig& cfg);
std::unique_ptr<IAudioPlaybackImpl> create_platform_playback(const PlaybackConfig& cfg);

} // namespace exd::voice
