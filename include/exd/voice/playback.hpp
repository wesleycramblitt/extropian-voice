// AudioPlayback — speaker output (platform-agnostic interface)
#pragma once

#include <exd/voice/types.hpp>
#include <memory>
#include <span>

namespace exd::voice {

class AudioPlayback {
public:
    struct Config {
        AudioFormat format        = kVoiceFormat;
        uint32_t    buffer_ms     = 20;
        const char* device_name   = nullptr;
        Config() = default;
    };

    explicit AudioPlayback(const Config& cfg);
    ~AudioPlayback();

    AudioPlayback(const AudioPlayback&)            = delete;
    AudioPlayback& operator=(const AudioPlayback&) = delete;
    AudioPlayback(AudioPlayback&&)                 = delete;
    AudioPlayback& operator=(AudioPlayback&&)      = delete;

    // ── Lifecycle ──

    VoiceError start();
    void       stop();
    [[nodiscard]] bool is_playing() const noexcept;

    // ── Queue audio (non-blocking) ──

    /// Enqueue PCM samples for playback. Takes ownership of the data.
    void enqueue(std::span<const int16_t> samples);

    /// Enqueue raw bytes (use when format match is guaranteed).
    void enqueue_bytes(std::span<const uint8_t> data);

    /// Clear the playback queue immediately.
    void flush();

    /// Number of queued samples waiting to play.
    [[nodiscard]] size_t queued_samples() const noexcept;

    // ── Signals ──

    Signal<>           on_queue_empty;   // fired when queue drains
    Signal<VoiceError> on_error;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace exd::voice
