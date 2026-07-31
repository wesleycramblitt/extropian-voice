// EchoAIProvider — test provider that echoes user input back
//
// Simulates a streaming AI response for testing the full conversation pipeline
// without requiring a real LLM backend.
//
// The provider:
//   - Receives conversation history
//   - Extracts the last user message
//   - Echoes it back with a prefix, word by word (simulating streaming)
//   - All callbacks fire synchronously (no threads, no blocking)

#include <exd/voice/ai_provider.hpp>
#include <exd/voice/conversation_types.hpp>
#include <sstream>
#include <string>
#include <vector>

namespace exd::voice {
namespace {

class EchoAIProvider final : public IAIProvider {
public:
    std::string name()    const override { return "EchoAI"; }
    std::string version() const override { return "1.0"; }
    bool        is_local() const override { return true; }

    void send_message(std::span<const Message> messages) override {
        if (cancelled_) return;
        busy_ = true;

        // Find the last user message
        std::string last_user_text;
        for (auto it = messages.rbegin(); it != messages.rend(); ++it) {
            if (it->role == MessageRole::User) {
                last_user_text = it->text;
                break;
            }
        }

        // Count how many exchanges have occurred
        int exchange_count = 0;
        for (const auto& m : messages) {
            if (m.role == MessageRole::User) exchange_count++;
        }

        // Build response
        std::string response;
        if (last_user_text.empty()) {
            response = "I didn't hear anything. Could you repeat that?";
        } else {
            // Vary the response based on conversation depth
            if (exchange_count == 1) {
                response = "I heard you say: " + last_user_text;
            } else {
                response = "You said: " + last_user_text;
            }
        }

        // Simulate streaming: emit word by word
        // All signals fire synchronously — no delays, no threads.
        // Real providers would queue these on a background thread.
        std::istringstream stream(response);
        std::string word;
        std::string accumulated;

        while (stream >> word) {
            if (cancelled_) {
                busy_ = false;
                return;
            }
            accumulated += (accumulated.empty() ? "" : " ") + word;
            on_text_chunk.emit(word + " ");
        }

        if (!cancelled_) {
            on_response_complete.emit(accumulated);
        }

        busy_ = false;
    }

    void cancel() override {
        cancelled_ = true;
        busy_ = false;
    }

private:
    bool cancelled_ = false;
};

} // anonymous namespace

std::shared_ptr<IAIProvider> create_echo_ai_provider() {
    return std::make_shared<EchoAIProvider>();
}

} // namespace exd::voice
