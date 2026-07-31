// DeepgramProvider — cloud STT via HTTP (WebSocket streaming)
//
// Deepgram API: https://developers.deepgram.com/reference/streaming
// Requires an API key and libcurl for HTTP.
// Enable with -DEXD_VOICE_DEEPGRAM=ON

#include <exd/voice/transcription.hpp>
#include <string>
#include <vector>
#include <cstdio>

#ifdef EXD_VOICE_HAS_DEEPGRAM
#include <curl/curl.h>
#endif

namespace exd::voice {
namespace {

class DeepgramProvider final : public ITranscriptProvider {
public:
    struct Config {
        std::string api_key;
        std::string model = "nova-2";   // or "whisper", "base", "enhanced"
        std::string language = "en";    // BCP-47 language code
        bool        punctuate = true;
        bool        interim_results = true;  // streaming partials
    };

    explicit DeepgramProvider(const Config& cfg) : cfg_(cfg) {}

    std::string name()    const override { return "Deepgram"; }
    std::string version() const override { return "1.0"; }
    bool        is_local() const override { return false; }

    VoiceError begin_session(const AudioFormat& fmt) override {
#ifdef EXD_VOICE_HAS_DEEPGRAM
        (void)fmt;
        // Deepgram uses WebSocket for streaming. A full implementation would:
        // 1. Open WebSocket to wss://api.deepgram.com/v1/listen
        // 2. Send auth header with API key
        // 3. Stream audio chunks as binary messages
        // 4. Receive JSON transcript responses
        //
        // For now, this is a stub. The HTTP REST endpoint can be used for
        // simpler non-streaming transcription.
        buffer_.clear();
        cancelled_ = false;
        return VoiceError::None;
#else
        (void)fmt;
        return VoiceError::ProviderUnavailable;
#endif
    }

    void feed_audio(std::span<const int16_t> samples) override {
#ifdef EXD_VOICE_HAS_DEEPGRAM
        if (cancelled_) return;
        buffer_.insert(buffer_.end(), samples.begin(), samples.end());
#else
        (void)samples;
#endif
    }

    void end_audio() override {
#ifdef EXD_VOICE_HAS_DEEPGRAM
        if (cancelled_ || buffer_.empty()) return;

        // TODO: POST audio to Deepgram REST endpoint
        // https://api.deepgram.com/v1/listen?model=nova-2
        // Authorization: Token <api_key>
        // Content-Type: audio/wav (or raw 16-bit PCM)

        TranscriptResult r;
        r.text = "[Deepgram: full HTTP streaming not yet implemented]";
        r.is_final = true;
        r.confidence = 0.0f;
        on_transcript.emit(r);
#endif
    }

    void cancel() override { cancelled_ = true; }

private:
    Config cfg_;
    std::vector<int16_t> buffer_;
    bool cancelled_ = false;
};

} // anonymous namespace

std::unique_ptr<ITranscriptProvider> create_deepgram_transcriber(
    const std::string& api_key, const std::string& model)
{
    DeepgramProvider::Config cfg{api_key, model};
    return std::make_unique<DeepgramProvider>(cfg);
}

} // namespace exd::voice
