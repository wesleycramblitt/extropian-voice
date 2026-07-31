// NullProvider — for testing without real STT/TTS backends
#include <exd/voice/transcription.hpp>
#include <exd/voice/synthesis.hpp>
#include <string>
#include <vector>

namespace exd::voice {
namespace {

// ── Null Transcriber (echoes "transcript: <frame_count> frames") ──

class NullTranscriptProvider final : public ITranscriptProvider {
public:
    std::string name()    const override { return "NullTranscriber"; }
    std::string version() const override { return "1.0"; }
    bool        is_local() const override { return true; }

    VoiceError begin_session(const AudioFormat&) override {
        frame_count_ = 0;
        cancelled_   = false;
        return VoiceError::None;
    }

    void feed_audio(std::span<const int16_t>) override {
        if (cancelled_) return;
        frame_count_++;
        // Emit partial every ~25 frames (~500ms at 20ms/frame)
        if (frame_count_ % 25 == 0) {
            TranscriptResult r;
            r.text = "transcript partial: " + std::to_string(frame_count_) + " frames";
            r.is_final = false;
            r.confidence = 0.5f;
            r.audio_frame_offset = frame_count_;
            on_transcript.emit(r);
        }
    }

    void end_audio() override {
        if (cancelled_) return;
        TranscriptResult r;
        r.text = "final transcript after " + std::to_string(frame_count_) + " frames";
        r.is_final = true;
        r.confidence = 0.9f;
        r.audio_frame_offset = frame_count_;
        on_transcript.emit(r);
    }

    void cancel() override { cancelled_ = true; }

private:
    uint64_t frame_count_ = 0;
    bool     cancelled_   = false;
};

// ── Null Synthesizer (produces silence) ──

class NullSynthesisProvider final : public ISynthesisProvider {
public:
    std::string name()    const override { return "NullSynthesizer"; }
    std::string version() const override { return "1.0"; }
    bool        is_local() const override { return true; }

    std::vector<VoiceDescriptor> list_voices() const override {
        return {{"null_default", "Null Voice", "en-US", true}};
    }

    VoiceError set_voice(const std::string&) override {
        return VoiceError::None;
    }

    VoiceError synthesize(const std::string&) override {
        cancelled_ = false;
        speaking_  = true;
        seq_ = 0;

        // Produce a short burst of silence (10ms of silence = 160 samples at 16kHz)
        SynthesisChunk chunk;
        chunk.samples.resize(160, 0);  // silence
        chunk.format = kVoiceFormat;
        chunk.is_final = true;
        chunk.sequence = seq_++;
        on_chunk.emit(chunk);
        on_complete.emit();

        speaking_ = false;
        return VoiceError::None;
    }

    bool is_speaking() const override { return speaking_; }

    void cancel() override { cancelled_ = true; }

private:
    bool     cancelled_ = false;
    bool     speaking_  = false;
    uint32_t seq_       = 0;
};

} // anonymous namespace

std::unique_ptr<ITranscriptProvider> create_null_transcriber() {
    return std::make_unique<NullTranscriptProvider>();
}

std::unique_ptr<ISynthesisProvider> create_null_synthesizer() {
    return std::make_unique<NullSynthesisProvider>();
}

} // namespace exd::voice
