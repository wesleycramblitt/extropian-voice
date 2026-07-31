// extropian-voice — shared types: audio format, voice state, signals
#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace exd::voice {

// ── AudioFormat ──

struct AudioFormat {
    uint32_t sample_rate     = 16000;  // Hz
    uint8_t  channels        = 1;      // 1 = mono
    uint8_t  bits_per_sample = 16;     // 16-bit PCM

    [[nodiscard]] constexpr uint32_t bytes_per_sample()  const noexcept { return bits_per_sample / 8; }
    [[nodiscard]] constexpr uint32_t bytes_per_frame()   const noexcept { return channels * bytes_per_sample(); }
    [[nodiscard]] constexpr uint32_t frames_to_ms(uint32_t frames)   const noexcept { return frames * 1000 / sample_rate; }
    [[nodiscard]] constexpr uint32_t ms_to_frames(uint32_t ms)       const noexcept { return ms * sample_rate / 1000; }
};

constexpr AudioFormat kVoiceFormat{16000, 1, 16};

// ── Audio frame (mono PCM) ──

struct AudioFrame {
    std::vector<int16_t> samples;  // interleaved if multi-channel
    AudioFormat          format;
};

// ── VoiceState ──

enum class VoiceState : uint8_t {
    Idle,            // Not capturing, not playing
    Listening,       // Mic active, waiting for speech
    UserSpeaking,    // VAD detected speech energy
    Processing,      // Transcribing after speech ended
    Speaking,        // TTS output in progress
    Interrupted      // Speech was cancelled
};

// ── EnergyLevel ──

using EnergyLevel = float;  // 0.0 = silence, >=1.0 = loud (can exceed 1.0)

// ── Signal (lightweight callback container) ──

template<typename... Args>
class Signal {
public:
    using Slot = std::function<void(Args...)>;

    template<typename F>
    void connect(F&& slot) { slots_.emplace_back(std::forward<F>(slot)); }

    void emit(Args... args) const {
        for (auto& s : slots_) s(args...);
    }

    void disconnect_all() { slots_.clear(); }

    [[nodiscard]] size_t slot_count() const noexcept { return slots_.size(); }

private:
    std::vector<Slot> slots_;
};

// ── VoiceError ──

enum class VoiceError : uint8_t {
    None = 0,
    DeviceNotFound,
    DeviceOpenFailed,
    DeviceReadError,
    DeviceWriteError,
    InvalidFormat,
    ProviderUnavailable,
    ProviderError,
    NotInitialized,
    AlreadyRunning,
    Timeout,
};

inline const char* to_string(VoiceError e) {
    switch (e) {
        case VoiceError::None:              return "no error";
        case VoiceError::DeviceNotFound:     return "audio device not found";
        case VoiceError::DeviceOpenFailed:   return "failed to open audio device";
        case VoiceError::DeviceReadError:    return "audio device read error";
        case VoiceError::DeviceWriteError:   return "audio device write error";
        case VoiceError::InvalidFormat:      return "invalid audio format";
        case VoiceError::ProviderUnavailable: return "provider unavailable";
        case VoiceError::ProviderError:      return "provider error";
        case VoiceError::NotInitialized:     return "not initialized";
        case VoiceError::AlreadyRunning:     return "already running";
        case VoiceError::Timeout:            return "timeout";
    }
    return "unknown error";
}

} // namespace exd::voice
