// Synthesis — text-to-speech provider interface
#pragma once

#include <exd/voice/types.hpp>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace exd::voice {

// ── VoiceDescriptor ──

struct VoiceDescriptor {
    std::string id;
    std::string name;
    std::string language;  // e.g. "en-US"
    bool        is_local = false;
};

// ── SynthesisChunk ──

struct SynthesisChunk {
    std::vector<int16_t> samples;
    AudioFormat           format = kVoiceFormat;
    bool                  is_final = false;
    uint32_t              sequence = 0;
};

// ── ISynthesisProvider ──

class ISynthesisProvider {
public:
    virtual ~ISynthesisProvider() = default;

    // ── Metadata ──

    [[nodiscard]] virtual std::string name()    const = 0;
    [[nodiscard]] virtual std::string version() const = 0;
    [[nodiscard]] virtual bool        is_local() const { return false; }

    // ── Voices ──

    /// List available voices.
    [[nodiscard]] virtual std::vector<VoiceDescriptor> list_voices() const = 0;

    /// Select a voice for subsequent synthesis calls.
    virtual VoiceError set_voice(const std::string& voice_id) = 0;

    // ── Synthesis ──

    /// Begin synthesizing text. Produces audio chunks via on_chunk signal.
    /// Streaming: chunks arrive as they're generated, not all at once.
    virtual VoiceError synthesize(const std::string& text) = 0;

    /// Check if synthesis is in progress.
    [[nodiscard]] virtual bool is_speaking() const = 0;

    /// Cancel current synthesis.
    virtual void cancel() = 0;

    // ── Signals ──

    Signal<const SynthesisChunk&> on_chunk;    // audio data
    Signal<>                      on_complete; // synthesis finished
    Signal<VoiceError>            on_error;
};

// ── Provider factory ──

/// Create the null provider (for testing — silence output).
std::unique_ptr<ISynthesisProvider> create_null_synthesizer();

/// Create a Piper TTS provider (requires piper + espeak-ng + ONNX Runtime).
/// @param model_path         Path to .onnx voice model file.
/// @param model_config_path  Path to .onnx.json voice config file.
/// @param espeak_data_path   Path to espeak-ng-data directory.
std::unique_ptr<ISynthesisProvider> create_piper_synthesizer(
    const std::string& model_path,
    const std::string& model_config_path,
    const std::string& espeak_data_path);

/// Create an ElevenLabs cloud TTS provider.
/// @param api_key   ElevenLabs API key.
/// @param voice_id  Voice ID (default: "21m00Tcm4TlvDq8ikWAM" = Rachel).
std::unique_ptr<ISynthesisProvider> create_elevenlabs_synthesizer(
    const std::string& api_key,
    const std::string& voice_id = "21m00Tcm4TlvDq8ikWAM");

} // namespace exd::voice
