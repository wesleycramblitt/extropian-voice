# extropian-voice — Audio Infrastructure Plan

> Reusable audio infrastructure: microphone capture, voice activity detection,
> speech-to-text, and text-to-speech. Platform-agnostic core with SDL3 and
> Web Audio API backends.

## 1. Purpose

extropian-voice provides audio I/O and voice processing as a reusable library. It is the audio equivalent of `extropian-render` in the dependency stack — low-level infrastructure with no knowledge of conversations, AI agents, or product identity.

It answers:

> How do we capture, detect, transcribe, and synthesize speech?

extropian-voice owns:

- microphone audio capture
- speaker audio playback
- voice activity detection (VAD)
- speech-to-text transcription (STT)
- text-to-speech synthesis (TTS)
- provider abstraction (local and cloud backends)
- audio streaming and buffering
- voice state machine (`VoiceService`, `ConversationEngine`)

extropian-voice does NOT own:

- conversation state or turn-taking policy (belongs to extropian-conductor)
- visual feedback for speaking state (belongs to canvas-web / canvas)
- what to do with transcript text (belongs to conductor)
- UI rendering (belongs to canvas-web / canvas)

## 2. Position in the Stack

```
Conductor (conversation orchestration)
    │  Owns: turn-taking, barge-in, transcript → AI routing
    │  Uses: extropian-voice for capture, VAD, STT, TTS
    │
extropian-voice (audio infrastructure)  ← THIS LIBRARY
    │  Owns: capture, playback, VAD, STT providers, TTS providers
    │  Uses: platform audio APIs (SDL3 or Web Audio API)
    │
Core (ECS, events, timing)
```

Dependency rules:
- Conductor → extropian-voice (allowed: orchestration uses audio infra)
- Conductor shell → extropian-voice (allowed: shell wires voice events)
- Composer → extropian-voice (NOT allowed)
- Canvas → extropian-voice (NOT allowed)
- Renderer → extropian-voice (NOT allowed)

## 3. Platform Abstraction

**AudioCapture** and **AudioPlayback** are dispatched by platform. The shared VAD, `VoiceService`, and `ConversationEngine` compile for both WASM and native.

### Platform: SDL3 (desktop)

`src/platform/sdl3/capture.cpp` — Uses `SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_RECORDING)`, `SDL_CreateAudioStream`, `SDL_GetAudioStreamData`.

`src/platform/sdl3/playback.cpp` — Uses `SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK)`, `SDL_PutAudioStreamData`.

### Platform: Web (browser)

`src/platform/web/capture.cpp` — Uses Web Audio API via Emscripten's `EM_JS`:
- `navigator.mediaDevices.getUserMedia({ audio: true })`
- `AudioContext.createScriptProcessor(1024, 1, 1)`
- `onaudioprocess` → copies PCM to WASM heap → calls `on_audio_frame`

`src/platform/web/playback.cpp` — Uses Web Audio API:
- `AudioContext.createBufferSource()`
- `offlineAudioContext.startRendering()` for transcoding
- Direct `AudioContext.destination` output

### Shared core (compiles to WASM)

- `vad.cpp` — `VoiceActivityDetector` (pure math on PCM)
- `conversation_engine.cpp` — `ConversationEngine` (state machine, turn-taking)
- `voice_service.cpp` — `VoiceService` (wires capture → VAD → transcribe → synthesize → playback)

## 4. Core Types

### AudioFormat

```cpp
struct AudioFormat {
    uint32_t sample_rate = 16000;   // Hz
    uint8_t  channels    = 1;       // 1 = mono
    uint8_t  bits_per_sample = 16;  // 16-bit PCM
};

constexpr AudioFormat kVoiceFormat{16000, 1, 16};
```

### VoiceState

```cpp
enum class VoiceState : uint8_t {
    Idle,            // Not capturing, not playing
    Listening,       // Mic active, waiting for speech
    UserSpeaking,    // VAD detected speech energy
    Processing,      // Transcribing after speech ended
    Speaking,        // TTS output in progress
    Interrupted      // Speech was cancelled
};
```

### EnergyLevel

```cpp
using EnergyLevel = float;  // 0.0 (silence) to 1.0+ (loud)
```

## 5. AudioCapture

Microphone input stream. Platform implementation dispatched behind the interface:

```cpp
class AudioCapture {
public:
    struct Config {
        AudioFormat format = kVoiceFormat;
        uint32_t    buffer_ms = 20;
        const char* device_name = nullptr;
    };

    explicit AudioCapture(const Config& cfg);
    ~AudioCapture();

    VoiceError start();
    void stop();
    bool is_capturing() const noexcept;
    std::optional<AudioFrame> poll_frame();
    uint64_t total_frames() const noexcept;
    AudioFormat actual_format() const noexcept;

    Signal<const AudioFrame&> on_frame;
    Signal<VoiceError> on_error;
};
```

## 6. VoiceActivityDetector (VAD)

Real-time speech detection from audio frames. Pure math — compiles to WASM unchanged.

```cpp
class VoiceActivityDetector {
public:
    struct Config {
        float speech_start_threshold = 0.02f;
        float speech_end_threshold   = 0.01f;
        uint32_t silence_timeout_ms  = 600;
        uint32_t min_speech_duration_ms = 100;
    };

    explicit VoiceActivityDetector(const Config& cfg);
    VoiceState process_frame(const AudioFrame& frame);
    EnergyLevel speaking_energy() const noexcept;
    VoiceState state() const noexcept;
    void reset();

    Signal<> on_speech_started;
    Signal<> on_speech_ended;
    Signal<EnergyLevel> on_energy;
};
```

## 7. Transcription (Speech-to-Text)

```cpp
class ITranscriptProvider {
public:
    virtual ~ITranscriptProvider() = default;
    virtual std::string name() const = 0;
    virtual std::string version() const = 0;
    virtual Result<void> begin_session(const AudioFormat& format) = 0;
    virtual void feed_audio(std::span<const int16_t> pcm_samples) = 0;
    virtual void end_audio() = 0;
    virtual void cancel() = 0;

    Signal<const TranscriptResult&> on_transcript;
    Signal<std::string_view> on_error;
};
```

### Cloud Providers (work on both platforms)

| Provider | Type | Transport |
|---|---|---|
| **Deepgram** | Cloud STT | HTTP (curl on desktop, fetch on web) |
| **ElevenLabs** | Cloud TTS | HTTP (curl on desktop, fetch on web) |
| **OpenAI** | Cloud STT/TTS | HTTP |

### Local Providers (desktop only)

| Provider | Type | Engine | Why desktop-only |
|---|---|---|---|
| **Whisper** | Local STT | whisper.cpp | Model files (50MB-3GB), CPU/GPU inference |
| **Piper** | Local TTS | Piper + onnxruntime | Model files, C++ linking, system libs |
| **Edge** | Free TTS | WebSocket | Available everywhere if network available |

## 8. Synthesis (Text-to-Speech)

```cpp
class ISynthesisProvider {
public:
    virtual ~ISynthesisProvider() = default;
    virtual std::string name() const = 0;
    virtual void synthesize(const std::string& text) = 0;
    virtual void cancel() = 0;
    virtual bool is_speaking() const = 0;

    Signal<const SynthesisChunk&> on_chunk;
    Signal<> on_complete;
    Signal<std::string_view> on_error;
};
```

## 9. VoiceService

Convenience class wiring capture → VAD → transcription + synthesis → playback:

```cpp
class VoiceService {
public:
    VoiceError start_listening();
    void stop_listening();
    bool is_listening() const noexcept;
    VoiceError speak(const std::string& text);
    void interrupt_speech();
    bool is_speaking() const noexcept;

    VoiceState state() const noexcept;
    EnergyLevel speaking_energy() const noexcept;
    bool user_speaking() const noexcept;
    bool assistant_speaking() const noexcept;

    void update();  // call per-frame

    Signal<VoiceState> on_state_changed;
    Signal<EnergyLevel> on_speaking_energy;
    Signal<const TranscriptResult&> on_transcript;
    Signal<> on_speech_complete;
};
```

## 10. Dependencies

| Dependency | Desktop | Web (WASM) |
|---|---|---|
| SDL3 | Capture + playback | ❌ |
| Web Audio API | ❌ | Capture + playback |
| whisper.cpp | Optional (local STT) | ❌ |
| Piper + onnxruntime | Optional (local TTS) | ❌ |
| Emscripten | ❌ | Web platform |
| extropian-core | Signal<T>, timing | Same (WASM) |

## 11. File Layout

```
include/exd/voice/
├── voice.hpp              # umbrella
├── types.hpp              # AudioFormat, VoiceState, EnergyLevel, Signal
├── capture.hpp            # AudioCapture (abstract interface)
├── playback.hpp           # AudioPlayback (abstract interface)
├── vad.hpp                # VoiceActivityDetector (shared)
├── transcription.hpp      # ITranscriptProvider, TranscriptResult
├── synthesis.hpp          # ISynthesisProvider, SynthesisChunk
├── ai_provider.hpp        # IAIProvider (for conversation engine)
├── conversation_engine.hpp # ConversationEngine (shared)
├── conversation_types.hpp  # ConversationSession, Message, AgentConfig
└── voice_service.hpp      # VoiceService (shared)

src/
├── capture.cpp            # dispatch → platform
├── playback.cpp           # dispatch → platform
├── vad.cpp                # shared (WASM + native)
├── voice_service.cpp      # shared (WASM + native)
├── conversation_engine.cpp # shared (WASM + native)
├── platform/
│   ├── sdl3/
│   │   ├── capture_sdl3.cpp
│   │   └── playback_sdl3.cpp
│   └── web/
│       ├── capture_web.cpp    # Web Audio API via EM_JS
│       └── playback_web.cpp   # Web Audio API via EM_JS
└── providers/
    ├── null_provider.cpp
    ├── echo_ai_provider.cpp    # Test echo (always built)
    ├── whisper_provider.cpp    # Local STT (desktop only)
    ├── deepgram_provider.cpp   # Cloud STT
    ├── piper_provider.cpp      # Local TTS (desktop only)
    └── elevenlabs_provider.cpp  # Cloud TTS
```

## 12. Non-Goals

- No conversation meaning or interpretation (conductor)
- No visual feedback or UI rendering (canvas-web / canvas)
- No semantic document generation (composer)
- No GPU rendering (renderer)
