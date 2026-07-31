// conversation_engine.hpp — turn-taking, agent management, event dispatch
#pragma once

#include <exd/voice/conversation_types.hpp>
#include <exd/voice/ai_provider.hpp>
#include <exd/voice/voice_service.hpp>
#include <exd/voice/types.hpp>    // for Signal<T>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace exd::voice {

// ── ConversationEngine ──

/// Orchestrates a two-way voice conversation.
///
/// Wires VoiceService (capture/VAD/STT/TTS) together with an IAIProvider
/// (LLM backend) through a deterministic state machine.
///
/// Responsibilities:
///   - Turn-taking: listen → transcribe → think → speak → listen
///   - Barge-in: interrupt agent speech when user starts talking
///   - History: accumulate messages in a ConversationSession
///   - Streaming: deliver agent text + audio chunks as they arrive
///   - Events: expose every state transition for downstream consumers
///
/// Usage:
///   1. Create with an AI provider + voice config.
///   2. Connect to signals for UI/feedback.
///   3. Call start_session(agent) to begin.
///   4. Call update() regularly (~every 20ms) from your main loop.
///   5. Call end_session() to stop.
class ConversationEngine {
public:
    // ── Configuration ──

    struct Config {
        /// AI backend (required). Use create_echo_ai_provider() for testing.
        std::shared_ptr<IAIProvider> ai_provider;

        /// VoiceService configuration (capture, VAD, transcriber, synthesizer).
        VoiceService::Config voice_config;

        /// Energy level at which user speech interrupts agent playback.
        /// Range: 0.0 (silence) to ~2.0 (loud). Default: 0.3f.
        float barge_in_energy_threshold = 0.3f;

        /// Minimum duration of user speech (ms) to trigger barge-in.
        /// Prevents brief noises from interrupting. Default: 200ms.
        uint32_t barge_in_min_duration_ms = 200;

        /// After interruption, how long to suppress re-triggering (ms).
        uint32_t cooldown_ms = 500;

        Config() = default;
    };

    // ── Construction ──

    /// Construct with configuration. The AI provider must be set.
    explicit ConversationEngine(const Config& cfg);

    /// Construct with AI provider only (voice defaults).
    explicit ConversationEngine(std::shared_ptr<IAIProvider> ai);

    ~ConversationEngine();

    // Non-copyable, non-movable (owns state machine).
    ConversationEngine(const ConversationEngine&) = delete;
    ConversationEngine& operator=(const ConversationEngine&) = delete;
    ConversationEngine(ConversationEngine&&) = delete;
    ConversationEngine& operator=(ConversationEngine&&) = delete;

    // ── Session ──

    /// Start a new conversation session with the given agent config.
    /// Clears any previous history. Enters Listening state.
    /// The agent's system_prompt is injected as the first message.
    void start_session(const AgentConfig& agent);

    /// End the current session. Stops capture, playback, and any in-flight AI request.
    void end_session();

    /// True if a session is currently active.
    [[nodiscard]] bool is_session_active() const noexcept { return session_ != nullptr; }

    /// Get the current session (nullptr if no active session).
    [[nodiscard]] const ConversationSession* current_session() const noexcept { return session_.get(); }

    // ── Modes / Manual Control ──

    /// Transition to Listening mode (mic active, waiting for speech).
    void start_listening();

    /// Stop listening. Mic is released.
    void stop_listening();

    /// Interrupt the current agent speech or AI thinking.
    /// Flushes TTS, cancels AI, enters Listening state after cooldown.
    void interrupt();

    /// Manually send text as if the user spoke it.
    /// Bypasses STT. Adds to history and triggers AI response.
    void inject_user_text(const std::string& text);

    // ── State ──

    [[nodiscard]] ConversationState state() const noexcept { return state_; }
    [[nodiscard]] EnergyLevel       user_energy() const noexcept; // current VAD energy
    [[nodiscard]] bool              user_speaking() const noexcept;
    [[nodiscard]] bool              agent_speaking() const noexcept;

    /// Get the accumulated agent response text (during Thinking/Speaking).
    [[nodiscard]] const std::string& pending_response_text() const noexcept { return pending_response_; }

    // ── Providers ──

    /// Replace the AI provider at runtime.
    void set_ai_provider(std::shared_ptr<IAIProvider> ai);

    /// Replace the STT provider.
    void set_transcriber(std::shared_ptr<ITranscriptProvider> t);

    /// Replace the TTS provider.
    void set_synthesizer(std::shared_ptr<ISynthesisProvider> s);

    // ── Update ──

    /// Must be called regularly (~every 20ms) from the main loop.
    /// Polls audio, runs VAD, feeds transcriber, processes AI responses,
    /// checks for barge-in, and pumps playback.
    void update();

    // ── High-level Signals (for downstream consumers) ──

    /// Fired on every state transition.
    Signal<ConversationState /* old */, ConversationState /* new */> on_state_changed;

    /// Fired when user speech begins (VAD triggered).
    Signal<> on_user_speech_started;

    /// Fired when a final transcript is available.
    Signal<const std::string& /* text */> on_user_transcript;

    /// Fired for each partial text chunk from the AI (streaming).
    Signal<const std::string& /* chunk */> on_agent_text_chunk;

    /// Fired when the complete AI response is ready.
    Signal<const std::string& /* full response */> on_agent_response;

    /// Fired when agent TTS playback completes.
    Signal<> on_agent_speech_complete;

    /// Fired when any message is added to the conversation history.
    Signal<const Message&> on_message_added;

    /// Fired when user barges in on agent speech.
    Signal<> on_interrupted;

    /// Per-frame energy level for visual feedback (VU meter).
    Signal<EnergyLevel> on_user_energy;

    /// Fired on errors (device failures, provider errors, etc.).
    Signal<const std::string&> on_error;

private:
    Config config_;
    std::unique_ptr<ConversationSession> session_;
    std::shared_ptr<IAIProvider>         ai_provider_;
    VoiceService                         voice_service_;

    ConversationState state_ = ConversationState::Idle;
    std::string pending_response_;    // accumulates AI text chunks during Thinking
    uint32_t  barge_in_energy_ms_ = 0;  // accumulated energy-above-threshold duration
    std::chrono::steady_clock::time_point last_interrupt_time_;
    bool in_cooldown_ = false;

    // ── Internal helpers ──

    void set_state(ConversationState new_state);
    void add_message(Message msg);
    void send_to_ai();
    void check_barge_in();
    void start_cooldown();
    bool is_in_cooldown() const;

    // ── VoiceService signal handlers ──

    void on_voice_state_changed(VoiceState vs);
    void on_voice_transcript(const TranscriptResult& r);
    void on_voice_tts_complete();

    // ── AI provider signal handlers ──

    void on_ai_text_chunk(const std::string& chunk);
    void on_ai_response_complete(const std::string& full);
    void on_ai_error(const std::string& error);
};

} // namespace exd::voice
