// VoiceActivityDetector — energy-based speech detection
#pragma once

#include <exd/voice/types.hpp>

namespace exd::voice {

class VoiceActivityDetector {
public:
    struct Config {
        float    speech_start_threshold   = 0.02f;
        float    speech_end_threshold     = 0.01f;
        uint32_t silence_timeout_ms       = 600;
        uint32_t min_speech_duration_ms   = 100;
        Config() = default;
    };

    explicit VoiceActivityDetector(const Config& cfg);

    // ── Processing ──

    /// Feed an audio frame. Returns the current voice state after processing.
    /// Call this once per audio frame (~every 20ms).
    VoiceState process_frame(const AudioFrame& frame);

    /// Current speaking energy (normalized RMS, 0.0 to ~2.0).
    [[nodiscard]] EnergyLevel speaking_energy() const noexcept { return energy_; }

    /// Current state.
    [[nodiscard]] VoiceState state() const noexcept { return state_; }

    /// Reset to idle (e.g., after interruption).
    void reset();

    // ── Signals ──

    Signal<>          on_speech_started;
    Signal<>          on_speech_ended;
    Signal<EnergyLevel> on_energy;  // fired every frame with current energy

private:
    Config     config_;
    VoiceState state_       = VoiceState::Idle;
    EnergyLevel energy_     = 0.0f;
    uint32_t   silence_ms_  = 0;       // accumulated silence duration
    uint32_t   speech_ms_   = 0;       // accumulated speech duration
    bool       speech_active_ = false; // currently in a speech burst

    float compute_rms_energy(std::span<const int16_t> samples) const noexcept;
};

} // namespace exd::voice
