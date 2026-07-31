// VoiceService — wiring capture → VAD → transcription + TTS → playback
#include <exd/voice/voice_service.hpp>

namespace exd::voice {

VoiceService::VoiceService(const Config& cfg)
    : config_(cfg)
    , capture_(cfg.capture_cfg)
    , playback_(cfg.playback_cfg)
    , vad_(cfg.vad_cfg)
    , transcriber_(cfg.transcriber)
    , synthesizer_(cfg.synthesizer)
{
    // Wire VAD signals
    vad_.on_speech_started.connect([this]() { on_vad_speech_started(); });
    vad_.on_speech_ended.connect([this]()   { on_vad_speech_ended(); });
    vad_.on_energy.connect([this](EnergyLevel e) {
        on_speaking_energy.emit(e);
    });

    // Wire capture errors
    capture_.on_error.connect([this](VoiceError e) {
        // propagate to caller
    });
}

// ── Providers ──

void VoiceService::set_transcriber(std::shared_ptr<ITranscriptProvider> p) {
    transcriber_ = std::move(p);
    if (transcriber_) {
        transcriber_->on_transcript.connect([this](const TranscriptResult& r) {
            on_transcript_result(r);
        });
    }
}

void VoiceService::set_synthesizer(std::shared_ptr<ISynthesisProvider> p) {
    synthesizer_ = std::move(p);
    if (synthesizer_) {
        synthesizer_->on_chunk.connect([this](const SynthesisChunk& c) {
            on_synthesis_chunk(c);
        });
        synthesizer_->on_complete.connect([this]() {
            on_synthesis_complete();
        });
    }
}

ITranscriptProvider* VoiceService::transcriber() noexcept { return transcriber_.get(); }
ISynthesisProvider*  VoiceService::synthesizer() noexcept { return synthesizer_.get(); }

// ── Listening ──

VoiceError VoiceService::start_listening() {
    if (listening_) return VoiceError::AlreadyRunning;

    auto err = capture_.start();
    if (err != VoiceError::None) return err;

    err = playback_.start();
    if (err != VoiceError::None) {
        capture_.stop();
        return err;
    }

    if (transcriber_) {
        err = transcriber_->begin_session(config_.capture_cfg.format);
        if (err != VoiceError::None) {
            capture_.stop();
            playback_.stop();
            return err;
        }
    }

    listening_ = true;
    set_state(VoiceState::Listening);
    return VoiceError::None;
}

void VoiceService::stop_listening() {
    if (!listening_) return;

    if (transcriber_) transcriber_->end_audio();

    capture_.stop();
    playback_.stop();
    vad_.reset();
    listening_ = false;
    set_state(VoiceState::Idle);
}

// ── Speaking ──

VoiceError VoiceService::speak(const std::string& text) {
    if (!synthesizer_) return VoiceError::ProviderUnavailable;
    if (speaking_)      return VoiceError::AlreadyRunning;

    // If user is speaking, interrupt playback (barge-in is handled externally)
    speaking_ = true;
    set_state(VoiceState::Speaking);

    auto err = synthesizer_->synthesize(text);
    if (err != VoiceError::None) {
        speaking_ = false;
        set_state(VoiceState::Idle);
    }
    return err;
}

void VoiceService::interrupt_speech() {
    if (synthesizer_) synthesizer_->cancel();
    playback_.flush();
    speaking_ = false;
    set_state(VoiceState::Interrupted);
}

// ── State ──

VoiceState VoiceService::state() const noexcept { return current_state_; }

EnergyLevel VoiceService::speaking_energy() const noexcept {
    return vad_.speaking_energy();
}

bool VoiceService::user_speaking() const noexcept {
    return current_state_ == VoiceState::UserSpeaking;
}

bool VoiceService::assistant_speaking() const noexcept {
    return current_state_ == VoiceState::Speaking;
}

void VoiceService::set_state(VoiceState s) {
    if (current_state_ != s) {
        current_state_ = s;
        on_state_changed.emit(s);
    }
}

// ── Update (call each frame) ──

void VoiceService::update() {
    if (!listening_) return;

    // Poll audio capture
    auto frame = capture_.poll_frame();
    if (!frame) return;

    // Run VAD
    VoiceState vad_state = vad_.process_frame(*frame);

    // Feed transcriber with raw audio (even during silence, for context)
    if (transcriber_ && config_.auto_transcribe) {
        transcriber_->feed_audio(frame->samples);
    }

    // State transitions based on VAD
    if (vad_state == VoiceState::UserSpeaking && current_state_ != VoiceState::UserSpeaking) {
        set_state(VoiceState::UserSpeaking);
    } else if (vad_state == VoiceState::Processing && current_state_ == VoiceState::UserSpeaking) {
        set_state(VoiceState::Processing);
        if (transcriber_) transcriber_->end_audio();
    } else if (vad_state == VoiceState::Listening && current_state_ != VoiceState::Listening
               && current_state_ != VoiceState::Processing && current_state_ != VoiceState::Speaking) {
        set_state(VoiceState::Listening);
    }
}

// ── Internal signal handlers ──

void VoiceService::on_vad_speech_started() {
    if (transcriber_) transcriber_->begin_session(config_.capture_cfg.format);
}

void VoiceService::on_vad_speech_ended() {
    // Transcriber end_audio is called from update() when state transitions to Processing
}

void VoiceService::on_transcript_result(const TranscriptResult& r) {
    on_transcript.emit(r);
}

void VoiceService::on_synthesis_chunk(const SynthesisChunk& chunk) {
    playback_.enqueue(chunk.samples);
}

void VoiceService::on_synthesis_complete() {
    speaking_ = false;
    on_speech_complete.emit();
    if (listening_) {
        set_state(VoiceState::Listening);
    }
}

} // namespace exd::voice
