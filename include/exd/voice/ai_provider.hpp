// ai_provider.hpp — pluggable AI backend interface
#pragma once

#include <exd/voice/conversation_types.hpp>
#include <exd/voice/types.hpp>   // for Signal<T>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace exd::voice {

// ── Streaming AI configuration ──

struct AIProviderConfig {
    /// Maximum tokens in the response. 0 = provider default.
    uint32_t max_tokens = 0;

    /// Temperature for generation. -1.0f = provider default.
    float temperature = -1.0f;

    /// Optional model override (e.g. "gpt-4", "llama3"). Empty = provider default.
    std::string model;
};

// ── IAIProvider ──

/// Abstract interface for an AI conversation backend (LLM).
///
/// The provider receives the full conversation history plus a system prompt
/// and produces streaming text responses. Implementations may use local
/// models (Ollama, llama.cpp), cloud APIs (OpenAI, Anthropic), or serve
/// as mocks for testing.
///
/// Thread safety:
///   - send_message() is called on the main/engine thread.
///   - Signals may fire from any thread; the engine buffers them.
///   - cancel() is safe to call from any thread.
class IAIProvider {
public:
    virtual ~IAIProvider() = default;

    // ── Metadata ──

    [[nodiscard]] virtual std::string name()    const = 0;
    [[nodiscard]] virtual std::string version() const = 0;
    [[nodiscard]] virtual bool        is_local() const { return false; }

    // ── Lifecycle ──

    /// Initialize the provider. Called once before first use.
    /// Returns false on unrecoverable error (missing API key, model not found, etc.).
    virtual bool initialize() { return true; }

    /// Shut down the provider. Called when the engine is destroyed.
    virtual void shutdown() {}

    // ── Configuration ──

    /// Set generation parameters. The provider may ignore unsupported fields.
    virtual void configure(const AIProviderConfig& cfg) { config_ = cfg; }
    [[nodiscard]] const AIProviderConfig& config() const { return config_; }

    // ── Send ──

    /// Send conversation history to the AI and begin streaming the response.
    ///
    /// The system prompt is the first entry in `messages` with role == System,
    /// followed by alternating User/Agent messages.
    ///
    /// Results arrive asynchronously via the signals below.
    /// Call cancel() to abort an in-flight request.
    virtual void send_message(std::span<const Message> messages) = 0;

    /// Cancel the current request (if any). Safe to call when idle.
    virtual void cancel() = 0;

    /// True if a request is currently in flight.
    [[nodiscard]] virtual bool is_busy() const noexcept { return busy_; }

    // ── Signals (callbacks from the provider) ──

    /// Fired for each partial text chunk (streaming).
    Signal<const std::string&> on_text_chunk;

    /// Fired when the complete response is ready.
    Signal<const std::string&> on_response_complete;

    /// Fired on unrecoverable error (network, auth, etc.).
    Signal<const std::string&> on_error;

protected:
    AIProviderConfig config_;
    bool busy_ = false;
};

/// Factory: create a provider that echoes the last user message back.
/// Useful for testing the conversation pipeline without a real LLM.
std::shared_ptr<IAIProvider> create_echo_ai_provider();

} // namespace exd::voice
