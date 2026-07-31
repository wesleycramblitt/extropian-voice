// conversation_types.hpp — conversation session, messages, agents, events
#pragma once

#include <chrono>
#include <string>
#include <vector>
#include <cstdint>

namespace exd::voice {

// ── Conversation state machine ──

enum class ConversationState : uint8_t {
    Idle,           // no session active
    Listening,      // mic open, waiting for speech
    UserSpeaking,   // VAD detected user speech
    Processing,     // transcribing user speech
    Thinking,       // waiting for AI response
    Speaking,       // TTS playing agent response
    Interrupted,    // user barged in during agent speech (transient)
};

inline const char* to_string(ConversationState s) {
    switch (s) {
        case ConversationState::Idle:         return "Idle";
        case ConversationState::Listening:    return "Listening";
        case ConversationState::UserSpeaking: return "UserSpeaking";
        case ConversationState::Processing:   return "Processing";
        case ConversationState::Thinking:     return "Thinking";
        case ConversationState::Speaking:     return "Speaking";
        case ConversationState::Interrupted:  return "Interrupted";
    }
    return "Unknown";
}

// ── Message ──

enum class MessageRole : uint8_t {
    System,   // system prompt / instructions
    User,     // user transcript
    Agent,    // AI response
};

struct Message {
    MessageRole role;
    std::string text;
    std::chrono::system_clock::time_point timestamp;

    Message(MessageRole r, std::string t)
        : role(r), text(std::move(t)), timestamp(std::chrono::system_clock::now()) {}
};

// ── AgentConfig ──

/// Configuration for a conversation agent.
/// The system_prompt is injected at the start of every conversation and
/// persists for the session lifetime.
struct AgentConfig {
    std::string name;           // display name (e.g. "Helper", "Coder")
    std::string system_prompt;  // injected as first message (role: System)
    std::string voice_id;       // TTS voice to use (provider-specific)
};

// ── ConversationSession ──

/// Represents one conversation with a single agent.
/// History is cleared when a new session starts.
struct ConversationSession {
    std::string      id;
    AgentConfig      agent;
    std::vector<Message> messages;
    std::chrono::system_clock::time_point created_at;
    std::chrono::system_clock::time_point last_activity;

    ConversationSession(std::string session_id, AgentConfig agent_cfg)
        : id(std::move(session_id))
        , agent(std::move(agent_cfg))
        , created_at(std::chrono::system_clock::now())
        , last_activity(created_at)
    {}

    /// Add a message and bump activity timestamp.
    void add_message(Message msg) {
        last_activity = msg.timestamp;
        messages.push_back(std::move(msg));
    }

    /// Total message count (including system prompt if present).
    [[nodiscard]] size_t size() const noexcept { return messages.size(); }

    /// Clear all messages (leaves agent config intact).
    void clear() { messages.clear(); }
};

// ── ConversationEvent (for downstream hooking) ──

/// Tagged union of conversation events emitted by the engine.
/// Consumers can switch on the type and extract relevant data.
struct ConversationEvent {
    enum class Type : uint8_t {
        StateChanged,
        UserSpeechStarted,
        UserSpeechEnded,
        UserTranscript,       // final transcript received
        AgentTextChunk,       // streaming text fragment
        AgentResponse,        // complete agent response
        AgentAudioChunk,      // streaming audio PCM
        MessageAdded,         // any message added to history
        SessionStarted,
        SessionEnded,
        Interrupted,
        Error,
    };

    Type type;
    ConversationState old_state = ConversationState::Idle;
    ConversationState new_state = ConversationState::Idle;
    Message         message;
    std::string     text;       // generic text payload
    std::string     error_msg;
};

} // namespace exd::voice
