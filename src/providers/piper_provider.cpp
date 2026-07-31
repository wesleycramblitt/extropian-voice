// PiperProvider — local TTS via piper
//
// piper C++ API:
//   #include <piper.hpp>
//   piper::PiperConfig config;
//   piper::Voice voice;
//   piper::initialize(config);
//   piper::loadVoice(config, modelPath, modelConfigPath, voice, speakerId);
//   piper::textToAudio(config, voice, text, audioBuffer, result, callback);
//   piper::terminate(config);
//
// Enable with -DEXD_VOICE_PIPER=ON

#include <exd/voice/synthesis.hpp>
#include <optional>
#include <vector>
#include <string>

#ifdef EXD_VOICE_HAS_PIPER
#include <piper.hpp>
#endif

namespace exd::voice {
namespace {

class PiperProvider final : public ISynthesisProvider {
public:
    struct Config {
        std::string model_path;          // .onnx model file
        std::string model_config_path;   // .json config file
        std::string espeak_data_path;    // espeak-ng-data directory
    };

    explicit PiperProvider(const Config& cfg) : cfg_(cfg) {}

    ~PiperProvider() override {
#ifdef EXD_VOICE_HAS_PIPER
        if (initialized_) {
            piper::terminate(pconfig_);
        }
#endif
    }

    std::string name()    const override { return "Piper"; }
    std::string version() const override { return "1.0"; }
    bool        is_local() const override { return true; }

    std::vector<VoiceDescriptor> list_voices() const override {
        // Piper uses model files, not a voice registry.
        return {{"piper_default", "Piper Voice", "en-US", true}};
    }

    VoiceError set_voice(const std::string&) override {
        return VoiceError::None;
    }

    VoiceError synthesize(const std::string& text) override {
        if (cancelled_) return VoiceError::None;

#ifdef EXD_VOICE_HAS_PIPER
        speaking_ = true;

        // Initialize on first use
        if (!initialized_) {
            pconfig_.eSpeakDataPath = cfg_.espeak_data_path;
            pconfig_.useESpeak = true;

            piper::initialize(pconfig_);

            std::optional<piper::SpeakerId> speaker_id;
            piper::loadVoice(pconfig_, cfg_.model_path,
                             cfg_.model_config_path, voice_, speaker_id);
            initialized_ = true;
        }

        std::vector<int16_t> audio;
        piper::SynthesisResult result;

        piper::textToAudio(pconfig_, voice_, text, audio, result, nullptr);

        // Piper always returns void; check audio buffer instead
        if (!audio.empty()) {
            SynthesisChunk chunk;
            chunk.samples = std::move(audio);
            chunk.format  = kVoiceFormat;
            chunk.is_final = true;
            chunk.sequence = seq_++;
            on_chunk.emit(chunk);
            on_complete.emit();
        } else {
            speaking_ = false;
            on_error.emit(VoiceError::ProviderError);
            return VoiceError::ProviderError;
        }
#else
        (void)text;
        speaking_ = true;
        // Stub: emit silence
        SynthesisChunk chunk;
        chunk.samples.resize(160, 0);
        chunk.format  = kVoiceFormat;
        chunk.is_final = true;
        chunk.sequence = seq_++;
        on_chunk.emit(chunk);
        on_complete.emit();
#endif
        speaking_ = false;
        return VoiceError::None;
    }

    void cancel() override { cancelled_ = true; speaking_ = false; }

    bool is_speaking() const override { return speaking_; }

private:
    Config cfg_;
#ifdef EXD_VOICE_HAS_PIPER
    piper::PiperConfig pconfig_{};
    piper::Voice       voice_{};
    bool initialized_ = false;
#endif
    bool     cancelled_ = false;
    bool     speaking_  = false;
    uint32_t seq_       = 0;
};

} // anonymous namespace

std::unique_ptr<ISynthesisProvider> create_piper_synthesizer(
    const std::string& model_path,
    const std::string& model_config_path,
    const std::string& espeak_data_path)
{
    PiperProvider::Config cfg{model_path, model_config_path, espeak_data_path};
    return std::make_unique<PiperProvider>(cfg);
}

} // namespace exd::voice
