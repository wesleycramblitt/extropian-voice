// VoiceActivityDetector — energy-based speech detection
#include <exd/voice/vad.hpp>
#include <cmath>
#include <algorithm>
#include <limits>

namespace exd::voice {

VoiceActivityDetector::VoiceActivityDetector(const Config& cfg)
    : config_(cfg)
{}

float VoiceActivityDetector::compute_rms_energy(std::span<const int16_t> samples) const noexcept {
    if (samples.empty()) return 0.0f;

    double sum_sq = 0.0;
    for (auto s : samples) {
        double v = static_cast<double>(s) / 32768.0; // normalize to [-1,1]
        sum_sq += v * v;
    }
    float rms = static_cast<float>(std::sqrt(sum_sq / static_cast<double>(samples.size())));

    // Scale up so typical speech lands around 0.02–0.2, silence < 0.005
    return rms * 10.0f;
}

VoiceState VoiceActivityDetector::process_frame(const AudioFrame& frame) {
    energy_ = compute_rms_energy(frame.samples);

    // Emit energy every frame for visual feedback
    on_energy.emit(energy_);

    bool above_start  = energy_ >= config_.speech_start_threshold;
    bool below_end    = energy_ <  config_.speech_end_threshold;

    uint32_t frame_duration_ms = frame.format.frames_to_ms(
        static_cast<uint32_t>(frame.samples.size() / frame.format.channels));

    if (above_start) {
        speech_ms_ += frame_duration_ms;
        silence_ms_ = 0;

        if (!speech_active_ && speech_ms_ >= config_.min_speech_duration_ms) {
            speech_active_ = true;
            state_ = VoiceState::UserSpeaking;
            on_speech_started.emit();
        }
    } else if (speech_active_) {
        silence_ms_ += frame_duration_ms;

        if (silence_ms_ >= config_.silence_timeout_ms) {
            // Speech ended
            speech_active_ = false;
            speech_ms_ = 0;
            silence_ms_ = 0;
            state_ = VoiceState::Processing;
            on_speech_ended.emit();
        }
    } else {
        // Not speaking and not in a speech burst
        silence_ms_ += frame_duration_ms;
        // Keep accumulated speech_ms_ for potential short bursts, but cap it
        if (silence_ms_ > config_.silence_timeout_ms) {
            speech_ms_ = 0;
        }
    }

    if (!speech_active_) {
        state_ = VoiceState::Listening;
    }

    return state_;
}

void VoiceActivityDetector::reset() {
    state_          = VoiceState::Idle;
    energy_         = 0.0f;
    silence_ms_     = 0;
    speech_ms_      = 0;
    speech_active_  = false;
}

} // namespace exd::voice
