// ConversationEngine implementation
#include <exd/voice/conversation_engine.hpp>
#include <chrono>
#include <sstream>
#include <stdexcept>

namespace exd::voice {

// ── Utility: generate a simple session ID ──

static std::string make_session_id() {
    static uint64_t counter = 0;
    auto now = std::chrono::system_clock::now();
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        now.time_since_epoch()).count();
    std::ostringstream oss;
    oss << "sess_" << ms << "_" << (++counter);
    return oss.str();
}

// ── Construction ──

ConversationEngine::ConversationEngine(const Config& cfg)
    : config_(cfg)
    , ai_provider_(cfg.ai_provider)
    , voice_service_(cfg.voice_config)
{
    if (!ai_provider_) {
        throw std::invalid_argument("ConversationEngine: ai_provider is required");
    }

    // Wire VoiceService signals → engine handlers
    voice_service_.on_state_changed.connect(
        [this](VoiceState vs) { on_voice_state_changed(vs); });

    voice_service_.on_transcript.connect(
        [this](const TranscriptResult& r) { on_voice_transcript(r); });

    voice_service_.on_speech_complete.connect(
        [this]() { on_voice_tts_complete(); });

    voice_service_.on_speaking_energy.connect(
        [this](EnergyLevel e) { on_user_energy.emit(e); });

    // Wire AI provider signals → engine handlers
    ai_provider_->on_text_chunk.connect(
        [this](const std::string& chunk) { on_ai_text_chunk(chunk); });

    ai_provider_->on_response_complete.connect(
        [this](const std::string& full) { on_ai_response_complete(full); });

    ai_provider_->on_error.connect(
        [this](const std::string& err) { on_ai_error(err); });
}

ConversationEngine::ConversationEngine(std::shared_ptr<IAIProvider> ai)
    : ConversationEngine([&]() {
          Config cfg;
          cfg.ai_provider = std::move(ai);
          return cfg;
      }())
{}

ConversationEngine::~ConversationEngine() {
    end_session();
    if (ai_provider_) {
        ai_provider_->shutdown();
    }
}

// ── Session ──

void ConversationEngine::start_session(const AgentConfig& agent) {
    // End any existing session
    end_session();

    session_ = std::make_unique<ConversationSession>(make_session_id(), agent);

    // Inject system prompt as the first message
    if (!agent.system_prompt.empty()) {
        add_message(Message(MessageRole::System, agent.system_prompt));
    }

    start_listening();
}

void ConversationEngine::end_session() {
    // Cancel anything in flight
    if (ai_provider_) ai_provider_->cancel();
    voice_service_.stop_listening();
    voice_service_.interrupt_speech();

    session_.reset();
    pending_response_.clear();
    barge_in_energy_ms_ = 0;
    in_cooldown_ = false;

    set_state(ConversationState::Idle);
}

// ── Modes ──

void ConversationEngine::start_listening() {
    if (!session_) return;

    auto err = voice_service_.start_listening();
    if (err != VoiceError::None) {
        std::ostringstream oss;
        oss << "Failed to start listening: " << to_string(err);
        on_error.emit(oss.str());
        return;
    }

    set_state(ConversationState::Listening);
}

void ConversationEngine::stop_listening() {
    voice_service_.stop_listening();
    if (state_ == ConversationState::Listening ||
        state_ == ConversationState::UserSpeaking) {
        set_state(ConversationState::Idle);
    }
}

void ConversationEngine::interrupt() {
    // Cancel AI
    if (ai_provider_ && ai_provider_->is_busy()) {
        ai_provider_->cancel();
    }

    // Flush TTS
    voice_service_.interrupt_speech();

    pending_response_.clear();
    start_cooldown();

    set_state(ConversationState::Interrupted);
    on_interrupted.emit();

    // Resume listening after cooldown
    start_listening();
}

void ConversationEngine::inject_user_text(const std::string& text) {
    if (!session_) return;
    if (text.empty()) return;

    // Simulate a user transcript
    Message msg(MessageRole::User, text);
    add_message(msg);
    on_user_transcript.emit(text);

    // Trigger AI response
    send_to_ai();
}

// ── State ──

EnergyLevel ConversationEngine::user_energy() const noexcept {
    return voice_service_.speaking_energy();
}

bool ConversationEngine::user_speaking() const noexcept {
    return state_ == ConversationState::UserSpeaking;
}

bool ConversationEngine::agent_speaking() const noexcept {
    return state_ == ConversationState::Speaking;
}

// ── Providers ──

void ConversationEngine::set_ai_provider(std::shared_ptr<IAIProvider> ai) {
    if (ai_provider_ && ai_provider_->is_busy()) {
        ai_provider_->cancel();
    }
    ai_provider_->on_text_chunk.disconnect_all();
    ai_provider_->on_response_complete.disconnect_all();
    ai_provider_->on_error.disconnect_all();

    ai_provider_ = std::move(ai);

    if (ai_provider_) {
        ai_provider_->on_text_chunk.connect(
            [this](const std::string& chunk) { on_ai_text_chunk(chunk); });
        ai_provider_->on_response_complete.connect(
            [this](const std::string& full) { on_ai_response_complete(full); });
        ai_provider_->on_error.connect(
            [this](const std::string& err) { on_ai_error(err); });
    }
}

void ConversationEngine::set_transcriber(std::shared_ptr<ITranscriptProvider> t) {
    voice_service_.set_transcriber(std::move(t));
}

void ConversationEngine::set_synthesizer(std::shared_ptr<ISynthesisProvider> s) {
    voice_service_.set_synthesizer(std::move(s));
}

// ── Update (per-frame) ──

void ConversationEngine::update() {
    // Pump voice service (capture, VAD, transcription, playback)
    voice_service_.update();

    // Check cooldown expiry
    if (in_cooldown_ && !is_in_cooldown()) {
        in_cooldown_ = false;
    }

    // Barge-in detection during agent speech
    if (state_ == ConversationState::Speaking && !in_cooldown_) {
        check_barge_in();
    }
}

// ── Internal: state management ──

void ConversationEngine::set_state(ConversationState new_state) {
    if (state_ != new_state) {
        auto old = state_;
        state_ = new_state;
        on_state_changed.emit(old, new_state);
    }
}

void ConversationEngine::add_message(Message msg) {
    if (!session_) return;
    session_->add_message(msg);
    on_message_added.emit(session_->messages.back());
}

// ── Internal: send to AI ──

void ConversationEngine::send_to_ai() {
    if (!session_ || session_->messages.empty()) return;
    if (!ai_provider_) return;

    pending_response_.clear();
    set_state(ConversationState::Thinking);

    // Build messages span from session history.
    // Filter out System messages from the AI call — we send them separately
    // through the system_prompt field (or as the first message, depending on
    // provider convention). For now, we send the full history including System.
    ai_provider_->send_message(session_->messages);
}

// ── Internal: barge-in ──

void ConversationEngine::check_barge_in() {
    float energy = voice_service_.speaking_energy();

    if (energy >= config_.barge_in_energy_threshold) {
        // Estimate frame duration (20ms is the VoiceService default)
        barge_in_energy_ms_ += 20;

        if (barge_in_energy_ms_ >= config_.barge_in_min_duration_ms) {
            interrupt();
        }
    } else {
        // Reset counter on silence
        barge_in_energy_ms_ = std::max(0u, barge_in_energy_ms_) > 0
            ? barge_in_energy_ms_ - 20 : 0;
    }
}

void ConversationEngine::start_cooldown() {
    last_interrupt_time_ = std::chrono::steady_clock::now();
    in_cooldown_ = true;
}

bool ConversationEngine::is_in_cooldown() const {
    if (!in_cooldown_) return false;
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - last_interrupt_time_);
    return elapsed.count() < static_cast<long long>(config_.cooldown_ms);
}

// ── VoiceService signal handlers ──

void ConversationEngine::on_voice_state_changed(VoiceState vs) {
    switch (vs) {
        case VoiceState::UserSpeaking:
            if (state_ == ConversationState::Speaking || state_ == ConversationState::Thinking) {
                // User started talking while agent was speaking → barge-in
                interrupt();
            } else if (state_ == ConversationState::Listening) {
                set_state(ConversationState::UserSpeaking);
                on_user_speech_started.emit();
            }
            break;

        case VoiceState::Processing:
            if (state_ == ConversationState::UserSpeaking) {
                set_state(ConversationState::Processing);
            }
            break;

        case VoiceState::Listening:
            // Only transition to Listening if we're not in a higher-level state
            if (state_ != ConversationState::Thinking &&
                state_ != ConversationState::Speaking &&
                state_ != ConversationState::Processing) {
                set_state(ConversationState::Listening);
            }
            break;

        case VoiceState::Idle:
        case VoiceState::Interrupted:
            // Handled by interrupt() / end_session() explicitly
            break;

        case VoiceState::Speaking:
            // VoiceService is in Speaking mode (TTS active).
            // The engine should already be in Speaking state.
            if (state_ == ConversationState::Thinking) {
                set_state(ConversationState::Speaking);
            }
            break;
    }
}

void ConversationEngine::on_voice_transcript(const TranscriptResult& r) {
    if (!r.is_final) return;  // ignore partials for now
    if (r.text.empty()) return;
    if (!session_) return;

    // Add user message to history
    Message msg(MessageRole::User, r.text);
    add_message(msg);

    on_user_transcript.emit(r.text);

    // Trigger AI response
    send_to_ai();
}

void ConversationEngine::on_voice_tts_complete() {
    if (state_ == ConversationState::Speaking) {
        on_agent_speech_complete.emit();
        set_state(ConversationState::Listening);
    }
}

// ── AI provider signal handlers ──

void ConversationEngine::on_ai_text_chunk(const std::string& chunk) {
    pending_response_ += chunk;
    on_agent_text_chunk.emit(chunk);
}

void ConversationEngine::on_ai_response_complete(const std::string& full) {
    // Use the full response if the provider gave one, otherwise use accumulated
    std::string response = full.empty() ? pending_response_ : full;
    pending_response_ = response;

    if (response.empty()) {
        set_state(ConversationState::Listening);
        return;
    }

    // Add agent message to history
    Message msg(MessageRole::Agent, response);
    add_message(msg);

    on_agent_response.emit(response);

    // Speak the response via TTS
    auto err = voice_service_.speak(response);
    if (err != VoiceError::None) {
        std::ostringstream oss;
        oss << "TTS failed: " << to_string(err);
        on_error.emit(oss.str());
        set_state(ConversationState::Listening);
        return;
    }

    set_state(ConversationState::Speaking);
}

void ConversationEngine::on_ai_error(const std::string& error) {
    on_error.emit("AI error: " + error);
    if (state_ == ConversationState::Thinking) {
        set_state(ConversationState::Listening);
    }
}

} // namespace exd::voice
