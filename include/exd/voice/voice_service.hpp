// VoiceService — convenience class wiring capture → VAD → transcription
#pragma once

#include <exd/voice/types.hpp>
#include <exd/voice/capture.hpp>
#include <exd/voice/vad.hpp>
#include <exd/voice/transcription.hpp>
#include <exd/voice/synthesis.hpp>
#include <exd/voice/playback.hpp>
#include <memory>

namespace exd::voice {

class VoiceService {
public:
    struct Config {
        AudioCapture::Config            capture_cfg;
        AudioPlayback::Config           playback_cfg;
        VoiceActivityDetector::Config   vad_cfg;
        std::shared_ptr<ITranscriptProvider>  transcriber;
        std::shared_ptr<ISynthesisProvider>   synthesizer;
        bool auto_transcribe = true;
        Config() = default;
    };

    explicit VoiceService(const Config& cfg);

    // ── Providers ──

    void set_transcriber(std::shared_ptr<ITranscriptProvider> p);
    void set_synthesizer(std::shared_ptr<ISynthesisProvider> p);
    [[nodiscard]] ITranscriptProvider* transcriber() noexcept;
    [[nodiscard]] ISynthesisProvider*  synthesizer() noexcept;

    // ── Listening ──

    VoiceError start_listening();
    void       stop_listening();
    [[nodiscard]] bool is_listening() const noexcept { return listening_; }

    // ── Speaking ──

    VoiceError speak(const std::string& text);
    void       interrupt_speech();
    [[nodiscard]] bool is_speaking() const noexcept { return speaking_; }

    // ── State ──

    [[nodiscard]] VoiceState  state()           const noexcept;
    [[nodiscard]] EnergyLevel speaking_energy() const noexcept;
    [[nodiscard]] bool        user_speaking()   const noexcept;
    [[nodiscard]] bool        assistant_speaking() const noexcept;

    // ── Update (call each frame from main loop) ──

    /// Poll audio, run VAD, feed transcriber, pump playback.
    /// Must be called regularly (every ~20ms) while listening or speaking.
    void update();

    // ── Signals ──

    Signal<VoiceState>               on_state_changed;
    Signal<EnergyLevel>              on_speaking_energy;   // per-frame for visual feedback
    Signal<const TranscriptResult&>  on_transcript;
    Signal<>                         on_speech_complete;   // TTS playback finished

private:
    Config config_;

    AudioCapture              capture_;
    AudioPlayback             playback_;
    VoiceActivityDetector     vad_;
    std::shared_ptr<ITranscriptProvider> transcriber_;
    std::shared_ptr<ISynthesisProvider>  synthesizer_;

    bool listening_ = false;
    bool speaking_  = false;
    bool vad_was_speaking_ = false;

    VoiceState current_state_ = VoiceState::Idle;

    void set_state(VoiceState s);
    void on_vad_speech_started();
    void on_vad_speech_ended();
    void on_transcript_result(const TranscriptResult& r);
    void on_synthesis_chunk(const SynthesisChunk& chunk);
    void on_synthesis_complete();
};

} // namespace exd::voice
