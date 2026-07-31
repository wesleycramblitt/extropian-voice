// WhisperProvider — local STT via whisper.cpp
//
// whisper.cpp C API:
//   #include <whisper.h>
//   struct whisper_context *whisper_init_from_file(const char *path_model);
//   int whisper_full(struct whisper_context*, whisper_full_params, const float*, int);
//   int whisper_full_n_segments(struct whisper_context*);
//   const char *whisper_full_get_segment_text(struct whisper_context*, int);
//   void whisper_free(struct whisper_context*);
//
// Enable with -DEXD_VOICE_WHISPER=ON and ensure whisper.cpp is available.

#include <exd/voice/transcription.hpp>
#include <vector>
#include <cstring>
#include <cstdio>

#ifdef EXD_VOICE_HAS_WHISPER
#include <whisper.h>
#endif

namespace exd::voice {
namespace {

class WhisperProvider final : public ITranscriptProvider {
public:
    struct Config {
        std::string model_path;   // path to ggml model file
        int         n_threads = 2;
        bool        translate = false;  // translate to English if true
    };

    explicit WhisperProvider(const Config& cfg) : cfg_(cfg) {}

    ~WhisperProvider() override {
#ifdef EXD_VOICE_HAS_WHISPER
        if (ctx_) whisper_free(ctx_);
#endif
    }

    std::string name()    const override { return "Whisper"; }
    std::string version() const override { return "1.0"; }
    bool        is_local() const override { return true; }

    VoiceError begin_session(const AudioFormat& fmt) override {
#ifdef EXD_VOICE_HAS_WHISPER
        if (!ctx_) {
            ctx_ = whisper_init_from_file(cfg_.model_path.c_str());
            if (!ctx_) {
                on_error.emit(VoiceError::ProviderError);
                return VoiceError::ProviderError;
            }
        }
#else
        (void)fmt;
#endif
        buffer_.clear();
        cancelled_ = false;
        return VoiceError::None;
    }

    void feed_audio(std::span<const int16_t> samples) override {
        if (cancelled_) return;

#ifdef EXD_VOICE_HAS_WHISPER
        // Convert int16_t to float samples for whisper
        for (auto s : samples) {
            buffer_.push_back(static_cast<float>(s) / 32768.0f);
        }
#else
        (void)samples;
#endif
    }

    void end_audio() override {
        if (cancelled_) return;

#ifdef EXD_VOICE_HAS_WHISPER
        if (!ctx_ || buffer_.empty()) return;

        whisper_full_params params = whisper_full_default_params(
            WHISPER_SAMPLING_GREEDY);
        params.n_threads      = cfg_.n_threads;
        params.translate      = cfg_.translate;
        params.print_progress = false;
        params.print_realtime = false;
        params.print_timestamps = false;
        params.no_timestamps  = true;
        params.single_segment = true;

        if (whisper_full(ctx_, params, buffer_.data(),
                         static_cast<int>(buffer_.size())) == 0) {
            int n = whisper_full_n_segments(ctx_);
            if (n > 0) {
                const char* text = whisper_full_get_segment_text(ctx_, 0);
                TranscriptResult r;
                r.text = text ? text : "";
                r.is_final = true;
                r.confidence = 0.85f;
                on_transcript.emit(r);
            }
        } else {
            on_error.emit(VoiceError::ProviderError);
        }
#else
        // Stub: emit a placeholder message
        TranscriptResult r;
        r.text = "[whisper not compiled — rebuild with -DEXD_VOICE_WHISPER=ON]";
        r.is_final = true;
        r.confidence = 0.0f;
        on_transcript.emit(r);
#endif
    }

    void cancel() override { cancelled_ = true; }

private:
    Config cfg_;
#ifdef EXD_VOICE_HAS_WHISPER
    whisper_context* ctx_ = nullptr;
#endif
    std::vector<float> buffer_;
    bool cancelled_ = false;
};

} // anonymous namespace

std::unique_ptr<ITranscriptProvider> create_whisper_transcriber(
    const std::string& model_path, int n_threads, bool translate)
{
    WhisperProvider::Config cfg{model_path, n_threads, translate};
    return std::make_unique<WhisperProvider>(cfg);
}

} // namespace exd::voice
