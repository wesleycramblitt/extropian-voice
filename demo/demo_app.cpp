// demo_app.cpp — interactive conversation demo
//
// Tests the full pipeline: listening → transcription → AI → synthesis → playback.
// Run from the terminal:
//   ./demo_app [--no-mic]
//
// Interactive controls:
//   [Enter] type text to "speak" (injects user message)
//   [  !  ] interrupt agent speech
//   [  m  ] toggle mic listening
//   [  h  ] show message history
//   [  q  ] quit
//
// Without whisper/piper compiled in, null providers are used:
//   - STT: emits periodic fake transcripts
//   - TTS: plays silence
//   - AI:  EchoAIProvider echoes user input back
//
// To enable real providers, rebuild with:
//   cmake -DEXD_VOICE_WHISPER=ON -DEXD_VOICE_PIPER=ON

#include <exd/voice/voice.hpp>
#include <exd/voice/ai_provider.hpp>
#include <exd/voice/conversation_engine.hpp>
#include <exd/voice/transcription.hpp>
#include <exd/voice/synthesis.hpp>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>

#ifdef _WIN32
#include <conio.h>
#else
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>
#endif

using namespace exd::voice;

// ── Terminal helpers ──

static std::atomic<bool> g_running{true};
static std::atomic<bool> g_has_input{false};
static std::string        g_input_buffer;

void signal_handler(int) { g_running = false; }

#ifndef _WIN32
// Set terminal to non-blocking mode
struct termios orig_termios;
void enable_raw_mode() {
    tcgetattr(STDIN_FILENO, &orig_termios);
    struct termios raw = orig_termios;
    raw.c_lflag &= ~(ICANON | ECHO);
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
    fcntl(STDIN_FILENO, F_SETFL, O_NONBLOCK);
}
void disable_raw_mode() {
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig_termios);
}

// Read a key if available
int read_key() {
    char c;
    if (read(STDIN_FILENO, &c, 1) == 1) return c;
    return -1;
}
#else
void enable_raw_mode() {}
void disable_raw_mode() {}
int read_key() { return _kbhit() ? _getch() : -1; }
#endif

// ── Display helpers ──

void clear_screen() { std::cout << "\033[2J\033[H"; }

const char* state_color(ConversationState s) {
    switch (s) {
        case ConversationState::Idle:         return "\033[90m";
        case ConversationState::Listening:    return "\033[36m";
        case ConversationState::UserSpeaking: return "\033[32m";
        case ConversationState::Processing:   return "\033[33m";
        case ConversationState::Thinking:     return "\033[35m";
        case ConversationState::Speaking:     return "\033[34m";
        case ConversationState::Interrupted:  return "\033[31m";
    }
    return "\033[0m";
}

void draw_energy_bar(EnergyLevel energy, int width = 30) {
    int filled = static_cast<int>(energy * static_cast<float>(width));
    if (filled > width) filled = width;
    if (filled < 0) filled = 0;

    std::cout << "[";
    for (int i = 0; i < width; i++) {
        if (i < filled) {
            if (energy < 0.3f)      std::cout << "\033[32m█\033[0m";
            else if (energy < 0.7f) std::cout << "\033[33m█\033[0m";
            else                    std::cout << "\033[31m█\033[0m";
        } else {
            std::cout << " ";
        }
    }
    std::cout << "]";
}

// ── Demo app ──

class DemoApp {
public:
    DemoApp(bool use_mic) : use_mic_(use_mic) {
        setup_engine();
    }

    void run() {
        enable_raw_mode();
        signal(SIGINT, signal_handler);

        // Start conversation
        AgentConfig agent;
        agent.name = "EchoBot";
        agent.system_prompt = "You are a helpful assistant that echoes user input back.";
        agent.voice_id = "default";

        display_message("Agent", "Starting session with: " + agent.name, "\033[35m");
        display_message("System", agent.system_prompt, "\033[90m");

        engine_->start_session(agent);

        // Main loop
        while (g_running) {
            // Pump engine
            engine_->update();

            // Process keyboard input
            int key = read_key();
            while (key != -1) {
                handle_key(key);
                key = read_key();
            }

            // Render
            render();

            // Sleep to control frame rate (~50fps)
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }

        disable_raw_mode();
        engine_->end_session();
        display_message("Demo", "Goodbye.", "\033[0m");
    }

private:
    void setup_engine() {
        ConversationEngine::Config cfg;
        cfg.ai_provider = create_echo_ai_provider();
        cfg.barge_in_energy_threshold = 0.3f;
        cfg.barge_in_min_duration_ms = 200;

        // ── Configure STT provider ──
        // Look for whisper model relative to the executable
        std::string whisper_model = find_model("ggml-tiny.en.bin");
#ifdef EXD_VOICE_HAS_WHISPER
        if (!whisper_model.empty()) {
            cfg.voice_config.transcriber = create_whisper_transcriber(whisper_model, 4);
            provider_status_ = "Whisper STT";
        } else
#endif
        {
            cfg.voice_config.transcriber = create_null_transcriber();
            provider_status_ = "Null STT";
        }

        // ── Configure TTS provider ──
        std::string piper_model = find_model("en_US-lessac-medium.onnx");
        std::string piper_config = find_model("en_US-lessac-medium.onnx.json");
        std::string espeak_data = find_espeak_data();
#ifdef EXD_VOICE_HAS_PIPER
        if (!piper_model.empty() && !piper_config.empty() && !espeak_data.empty()) {
            cfg.voice_config.synthesizer = create_piper_synthesizer(
                piper_model, piper_config, espeak_data);
            provider_status_ += " + Piper TTS";
        } else
#endif
        {
            cfg.voice_config.synthesizer = create_null_synthesizer();
            provider_status_ += " + Null TTS";
        }

        engine_ = std::make_unique<ConversationEngine>(cfg);

        // Wire events
        engine_->on_state_changed.connect([this](ConversationState old_s, ConversationState new_s) {
            (void)old_s;
            state_changes_.push_back(new_s);
        });

        engine_->on_user_transcript.connect([this](const std::string& text) {
            last_user_text_ = text;
            add_output("You", text);
        });

        engine_->on_agent_text_chunk.connect([this](const std::string& chunk) {
            agent_stream_ += chunk;
        });

        engine_->on_agent_response.connect([this](const std::string& text) {
            last_agent_text_ = text;
            add_output("Agent", text);
        });

        engine_->on_interrupted.connect([this]() {
            add_output("!", "Interrupted!");
        });

        engine_->on_error.connect([this](const std::string& err) {
            add_output("ERROR", err);
        });

        engine_->on_user_energy.connect([this](EnergyLevel e) {
            current_energy_ = e;
        });
    }

    void handle_key(int key) {
        switch (key) {
            case 'q':
            case 'Q':
                g_running = false;
                break;

            case '!':
                engine_->interrupt();
                break;

            case 'm':
            case 'M':
                use_mic_ = !use_mic_;
                if (use_mic_) {
                    engine_->start_listening();
                    add_output("Mic", "Listening enabled", "\033[36m");
                } else {
                    engine_->stop_listening();
                    add_output("Mic", "Listening disabled", "\033[33m");
                }
                break;

            case 'h':
            case 'H':
                show_history_ = !show_history_;
                break;

            case '\n':
            case '\r':
                // Submit typed text as user speech
                if (!input_line_.empty()) {
                    std::string text = input_line_;
                    input_line_.clear();
                    cursor_pos_ = 0;

                    if (text == "/help") {
                        add_output("Help",
                            "Commands: [Enter]=speak  [q]=quit  [!]=interrupt  [m]=toggle mic  [h]=history",
                            "\033[90m");
                    } else if (text == "/history") {
                        show_history_ = true;
                    } else {
                        engine_->inject_user_text(text);
                    }
                }
                break;

            case 127:  // backspace
            case '\b':
                if (cursor_pos_ > 0) {
                    input_line_.erase(input_line_.begin() + cursor_pos_ - 1);
                    cursor_pos_--;
                }
                break;

            default:
                if (key >= 32 && key < 127) {
                    input_line_.insert(input_line_.begin() + cursor_pos_, static_cast<char>(key));
                    cursor_pos_++;
                }
                break;
        }
    }

    void render() {
        clear_screen();

        // ── Header ──
        std::cout << "╔══════════════════════════════════════════════════════════════╗\n";
        std::cout << "║  extropian-voice  ·  Conversation Demo                       ║\n";
        std::cout << "╠══════════════════════════════════════════════════════════════╣\n";

        // ── State line ──
        auto s = engine_->state();
        std::cout << "║ State: " << state_color(s) << to_string(s) << "\033[0m";

        // Energy bar
        std::cout << "  Energy: ";
        draw_energy_bar(current_energy_, 20);
        std::cout << "  " << current_energy_;
        std::cout << std::string(10, ' ') << "║\n";

        // Mic status
        std::cout << "║ Mic: " << (use_mic_ ? "\033[32mON\033[0m" : "\033[31mOFF\033[0m");
        std::cout << "   Provider: " << provider_status_;
        std::cout << std::string(20, ' ') << "║\n";

        std::cout << "╠══════════════════════════════════════════════════════════════╣\n";

        // ── Conversation output area ──
        int output_lines = show_history_ ? 30 : 12;
        int total_lines = static_cast<int>(output_buffer_.size());
        int start = std::max(0, total_lines - output_lines);

        for (int i = start; i < total_lines; i++) {
            std::cout << "║ " << output_buffer_[i] << "\033[0m\n";
        }

        // Fill remaining space
        for (int i = total_lines - start; i < output_lines; i++) {
            std::cout << "║\n";
        }

        std::cout << "╠══════════════════════════════════════════════════════════════╣\n";

        // ── Input line ──
        std::cout << "║ > " << input_line_;
        // Draw cursor
        std::cout << "\033[0m";
        std::cout << std::string(55 - input_line_.size(), ' ') << "║\n";

        std::cout << "╠══════════════════════════════════════════════════════════════╣\n";
        std::cout << "║ [Enter] speak  [q] quit  [!] interrupt  [m] toggle mic     ║\n";
        std::cout << "║ [h] history    Type /help for more                          ║\n";
        std::cout << "╚══════════════════════════════════════════════════════════════╝\n";
        std::cout << std::flush;
    }

    void add_output(const std::string& who, const std::string& text,
                    const char* color = "\033[0m") {
        std::ostringstream oss;
        oss << color << std::left << std::setw(8) << (who + ":") << text;
        output_buffer_.push_back(oss.str());

        // Trim buffer
        while (output_buffer_.size() > 500) {
            output_buffer_.erase(output_buffer_.begin());
        }
    }

    void display_message(const std::string& who, const std::string& text,
                         const char* color = "\033[0m") {
        std::cout << color << "[" << who << "] " << text << "\033[0m\n";
    }

    // ── Model/path helpers ──

    /// Search for a model file in common locations.
    /// Returns empty string if not found.
    static std::string find_model(const std::string& filename) {
        namespace fs = std::filesystem;
        std::vector<std::string> search_paths = {
            "../models/" + filename,
            "../../models/" + filename,
            "models/" + filename,
        };
        for (const auto& p : search_paths) {
            if (fs::exists(p)) return p;
        }
        return {};
    }

    /// Find espeak-ng-data directory.
    static std::string find_espeak_data() {
        namespace fs = std::filesystem;
        std::vector<std::string> search_paths = {
            "../deps/prefix/share/espeak-ng-data",
            "../../deps/prefix/share/espeak-ng-data",
            "deps/prefix/share/espeak-ng-data",
            "/home/wes/code/extropian-voice/deps/prefix/share/espeak-ng-data",
        };
        for (const auto& p : search_paths) {
            if (fs::is_directory(p)) return p;
        }
        return {};
    }

    bool use_mic_ = true;
    std::unique_ptr<ConversationEngine> engine_;
    std::vector<std::string> output_buffer_;
    std::vector<ConversationState> state_changes_;
    std::string input_line_;
    int cursor_pos_ = 0;
    std::string last_user_text_;
    std::string last_agent_text_;
    std::string agent_stream_;
    std::string provider_status_ = "Null STT + Null TTS";
    EnergyLevel current_energy_ = 0.0f;
    bool show_history_ = false;
};

// ── main ──

int main(int argc, char** argv) {
    bool use_mic = true;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--no-mic") == 0) {
            use_mic = false;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            std::cout << "extropian-voice demo\n";
            std::cout << "  --no-mic   Disable microphone (keyboard-only mode)\n";
            std::cout << "  --help     Show this help\n";
            return 0;
        }
    }

    std::cout << "Starting extropian-voice demo...\n";
    std::cout << "Microphone: " << (use_mic ? "enabled" : "disabled") << "\n\n";

    DemoApp app(use_mic);
    app.run();

    return 0;
}
