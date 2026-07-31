// ElevenLabsProvider — cloud TTS via HTTP streaming
//
// ElevenLabs API: https://elevenlabs.io/docs/api-reference/text-to-speech
// Requires an API key and libcurl.
// Enable with -DEXD_VOICE_ELEVENLABS=ON

#include <exd/voice/synthesis.hpp>
#include <string>
#include <vector>

#ifdef EXD_VOICE_HAS_ELEVENLABS
#include <curl/curl.h>
#endif

namespace exd::voice {
namespace {

class ElevenLabsProvider final : public ISynthesisProvider {
public:
    struct Config {
        std::string api_key;
        std::string voice_id = "21m00Tcm4TlvDq8ikWAM"; // default: "Rachel"
        std::string model    = "eleven_multilingual_v2";
        float       stability     = 0.5f;
        float       similarity_boost = 0.75f;
    };

    explicit ElevenLabsProvider(const Config& cfg) : cfg_(cfg) {}

    std::string name()    const override { return "ElevenLabs"; }
    std::string version() const override { return "1.0"; }
    bool        is_local() const override { return false; }

    std::vector<VoiceDescriptor> list_voices() const override {
#ifdef EXD_VOICE_HAS_ELEVENLABS
        // TODO: GET https://api.elevenlabs.io/v1/voices
        // xi-api-key: <api_key>
        // Parse JSON response
#endif
        return {{cfg_.voice_id, "Default Voice", "en-US", false}};
    }

    VoiceError set_voice(const std::string& voice_id) override {
        cfg_.voice_id = voice_id;
        return VoiceError::None;
    }

    VoiceError synthesize(const std::string& text) override {
#ifdef EXD_VOICE_HAS_ELEVENLABS
        if (cancelled_) return VoiceError::None;

        speaking_ = true;

        // TODO:
        // POST https://api.elevenlabs.io/v1/text-to-speech/{voice_id}/stream
        // xi-api-key: <api_key>
        // Content-Type: application/json
        // Body: {"text": "...", "model_id": "...", "voice_settings": {...}}
        //
        // Response is streaming MP3 audio. We'd need to decode MP3 → PCM.
        // For now, emit a stub.

        SynthesisChunk chunk;
        chunk.samples.resize(160, 0);
        chunk.format = kVoiceFormat;
        chunk.is_final = true;
        chunk.sequence = seq_++;
        on_chunk.emit(chunk);
        on_complete.emit();
        speaking_ = false;
        return VoiceError::None;
#else
        (void)text;
        return VoiceError::ProviderUnavailable;
#endif
    }

    void cancel() override { cancelled_ = true; speaking_ = false; }

    bool is_speaking() const override { return speaking_; }

private:
    Config cfg_;
    bool     cancelled_ = false;
    bool     speaking_  = false;
    uint32_t seq_       = 0;
};

} // anonymous namespace

std::unique_ptr<ISynthesisProvider> create_elevenlabs_synthesizer(
    const std::string& api_key, const std::string& voice_id)
{
    ElevenLabsProvider::Config cfg{api_key, voice_id};
    return std::make_unique<ElevenLabsProvider>(cfg);
}

} // namespace exd::voice
