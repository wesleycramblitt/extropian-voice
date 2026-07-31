// AudioCapture — microphone input stream (platform-agnostic interface)
#pragma once

#include <exd/voice/types.hpp>
#include <memory>
#include <optional>

namespace exd::voice {

class AudioCapture {
public:
    struct Config {
        AudioFormat format        = kVoiceFormat;
        uint32_t    buffer_ms     = 20;
        const char* device_name   = nullptr;
        Config() = default;
    };

    explicit AudioCapture(const Config& cfg);
    ~AudioCapture();

    // Non-copyable (owns platform device)
    AudioCapture(const AudioCapture&)            = delete;
    AudioCapture& operator=(const AudioCapture&) = delete;
    AudioCapture(AudioCapture&&)                 = delete;
    AudioCapture& operator=(AudioCapture&&)      = delete;

    // ── Lifecycle ──

    /// Start capturing. Returns VoiceError::None on success.
    VoiceError start();

    /// Stop capturing. Safe to call if already stopped.
    void stop();

    [[nodiscard]] bool is_capturing() const noexcept;

    // ── Data ──

    /// Poll for the latest audio frame. Returns nullopt if no new data.
    [[nodiscard]] std::optional<AudioFrame> poll_frame();

    /// Get the number of frames captured since last start.
    [[nodiscard]] uint64_t total_frames() const noexcept;

    /// Get the actual format obtained from the device (may differ from requested).
    [[nodiscard]] AudioFormat actual_format() const noexcept;

    // ── Signals ──

    Signal<const AudioFrame&> on_frame;    // emitted each polling interval
    Signal<VoiceError>        on_error;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace exd::voice
