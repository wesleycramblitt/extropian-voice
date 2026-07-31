// Transcription — speech-to-text provider interface
#pragma once

#include <exd/voice/types.hpp>
#include <memory>
#include <span>
#include <string>

namespace exd::voice {

// ── TranscriptResult ──

struct TranscriptResult {
    std::string text;
    bool        is_final   = false;   // true = final, false = partial (streaming)
    float       confidence = 0.0f;    // 0.0 – 1.0
    uint64_t    audio_frame_offset = 0; // frame offset in the audio stream
};

// ── ITranscriptProvider ──

class ITranscriptProvider {
public:
    virtual ~ITranscriptProvider() = default;

    // ── Metadata ──

    /// Human-readable provider name (e.g. "Whisper", "Deepgram").
    [[nodiscard]] virtual std::string name()    const = 0;

    /// Provider version string.
    [[nodiscard]] virtual std::string version() const = 0;

    /// Whether this provider works offline (no network required).
    [[nodiscard]] virtual bool is_local() const { return false; }

    // ── Session ──

    /// Begin a transcription session with the given audio format.
    /// Resets any accumulated audio state.
    virtual VoiceError begin_session(const AudioFormat& format) = 0;

    /// Feed raw 16-bit PCM audio samples.
    /// May produce partial transcripts via on_transcript signal.
    virtual void feed_audio(std::span<const int16_t> pcm_samples) = 0;

    /// Signal end of audio input. Forces final transcript delivery.
    virtual void end_audio() = 0;

    /// Cancel current session (no further transcripts).
    virtual void cancel() = 0;

    // ── Signals ──

    Signal<const TranscriptResult&> on_transcript;  // partial or final
    Signal<VoiceError>              on_error;
};

// ── Provider factory ──

/// Create the null provider (for testing — echoes back a fixed message).
std::unique_ptr<ITranscriptProvider> create_null_transcriber();

/// Create a Whisper STT provider (requires whisper.cpp and a ggml model).
/// @param model_path  Path to ggml model file (e.g. ggml-tiny.en.bin).
/// @param n_threads   CPU threads for inference (default: 2).
/// @param translate   If true, translate non-English speech to English.
std::unique_ptr<ITranscriptProvider> create_whisper_transcriber(
    const std::string& model_path,
    int n_threads = 2,
    bool translate = false);

/// Create a Deepgram cloud STT provider.
/// @param api_key  Deepgram API key.
/// @param model    Model name (e.g. "nova-2", "whisper").
std::unique_ptr<ITranscriptProvider> create_deepgram_transcriber(
    const std::string& api_key,
    const std::string& model = "nova-2");

} // namespace exd::voice
