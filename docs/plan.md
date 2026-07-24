# extropian-voice — Audio Infrastructure Plan

> extropian-voice is the reusable audio infrastructure library for the Conductor
> ecosystem. It provides microphone capture, voice activity detection,
> speech-to-text transcription, and text-to-speech synthesis as provider-neutral
> interfaces. It is the audio equivalent of extropian-render in the dependency
> stack — low-level infrastructure with no knowledge of conversations, AI
> agents, or product identity.

---

## 1. Purpose

extropian-voice provides audio I/O and voice processing as a reusable library.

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
- partial/final transcript delivery
- synthesis streaming (audio chunks as they're generated)

extropian-voice does NOT own:

- conversation state or turn-taking policy (belongs to Conductor)
- visual feedback for speaking state (belongs to application shell → Canvas)
- what to do with transcript text (belongs to Conductor's conversation module)
- session management (belongs to Conductor)
- UI rendering (belongs to Canvas → Renderer)

---

## 2. Position in the Stack

```text
Conductor (voice/ orchestration)
    │  Owns: turn-taking, barge-in, transcription → conversation routing
    │  Uses: extropian-voice for capture, VAD, STT, TTS
    │
extropian-voice (audio infrastructure)  ← THIS LIBRARY
    │  Owns: mic capture, speaker output, VAD, STT providers, TTS providers
    │  Uses: platform audio APIs, provider SDKs
    │
Core
    │  Owns: ECS, events, jobs, timing
    │
```

Dependency rules:

```
conductor       → extropian-voice  (allowed: orchestration uses audio infra)
conductor/shell → extropian-voice  (allowed: shell wires voice events → visuals)
composer        → extropian-voice  (NOT allowed: composer has no audio knowledge)
canvas          → extropian-voice  (NOT allowed: canvas has no audio knowledge)
renderer        → extropian-voice  (NOT allowed: renderer has no audio knowledge)
```

---

## 3. Design Goals

- **Provider-neutral**: swap Whisper for Deepgram, Piper for ElevenLabs without changing callers
- **Streaming**: deliver partial transcripts and synthesis audio as they arrive, not after completion
- **Realtime**: voice activity detection operates at audio frame rate (<20ms latency)
- **Local-first**: local providers (Whisper, Piper) work offline with no API keys
- **Cloud-optional**: cloud providers (Deepgram, ElevenLabs, Edge TTS) for higher quality when available
- **Deterministic state machine**: capture/listening/speaking/idle states are explicit
- **No conversation knowledge**: produces audio events, does not interpret them
- **Reusable outside Conductor**: any app needing voice I/O can use this library

---

## 4. Repository Structure

```text
extropian-voice/
├── CMakeLists.txt
├── docs/
│   └── plan.md
├── include/
│   └── exd/voice/
│       ├── voice.hpp              # Umbrella header
│       ├── types.hpp              # AudioFormat, VoiceState, EnergyLevel, etc.
│       ├── capture.hpp            # AudioCapture — mic input stream
│       ├── playback.hpp           # AudioPlayback — speaker output stream
│       ├── vad.hpp                # VoiceActivityDetector
│       ├── transcription.hpp      # ITranscriptProvider, TranscriptResult
│       └── synthesis.hpp          # ISynthesisProvider, SynthesisChunk
├── src/
│   ├── capture.cpp
│   ├── playback.cpp
│   ├── vad.cpp
│   ├── providers/
│   │   ├── whisper_transcribe.cpp    # Local: whisper.cpp STT
│   │   ├── deepgram_transcribe.cpp   # Cloud: Deepgram STT
│   │   ├── piper_synthesize.cpp      # Local: Piper TTS
│   │   ├── elevenlabs_synthesize.cpp # Cloud: ElevenLabs TTS
│   │   └── edge_synthesize.cpp       # Free: Microsoft Edge TTS
│   └── platform/
│       └── audio_device.cpp         # Platform audio capture/playback
└── tests/
    ├── unit/
    ├── integration/
    └── benchmark/
```

---

## 5. Core Types

### 5.1 AudioFormat

```cpp
struct AudioFormat {
    uint32_t sample_rate;      // e.g. 16000 (voice), 44100 (music)
    uint8_t  channels;         // 1 = mono, 2 = stereo
    uint8_t  bits_per_sample;  // 16
};

// Default voice format: 16kHz mono 16-bit PCM
constexpr AudioFormat kVoiceFormat{16000, 1, 16};
```

### 5.2 VoiceState

```cpp
enum class VoiceState {
    Idle,         // Not capturing, not playing
    Listening,    // Mic active, waiting for speech
    UserSpeaking, // VAD detected speech energy
    Processing,   // Transcription in progress after speech ended
    Speaking,     // TTS output in progress
    Interrupted   // Speech was cancelled/interrupted
};
```

### 5.3 EnergyLevel

```cpp
// Normalized voice energy: 0.0 (silence) to 1.0+ (loud, may exceed 1.0)
using EnergyLevel = float;
```

---

## 6. AudioCapture

Microphone input as a streaming audio source.

```cpp
class AudioCapture {
public:
    struct Config {
        AudioFormat format = kVoiceFormat;
        uint32_t    buffer_size_ms = 20;  // audio frame duration
    };

    explicit AudioCapture(const Config& config);

    // Lifecycle
    Result<void> start();
    void stop();
    bool is_capturing() const;

    // Get the latest audio frame (non-blocking)
    // Returns nullopt if no new data
    std::optional<AudioFrame> poll_frame();

    // Signal: fires when a new audio frame is available
    Signal<void(const AudioFrame&)> on_frame;

    // Signal: fires on device error or disconnect
    Signal<void(std::string_view error)> on_error;
};
```

---

## 7. VoiceActivityDetector

Real-time speech detection from audio frames.

```cpp
class VoiceActivityDetector {
public:
    struct Config {
        float speech_start_threshold = 0.6f;   // energy ratio to trigger speaking
        float speech_end_threshold   = 0.3f;    // energy ratio to end speaking
        uint32_t silence_duration_ms = 500;     // silence before considering speech ended
        uint32_t min_speech_duration_ms = 100;  // minimum speech to trigger
    };

    explicit VoiceActivityDetector(const Config& config);

    // Feed an audio frame. Returns the current voice state.
    VoiceState process_frame(const AudioFrame& frame);

    // Current speaking energy (0.0 to ~2.0)
    EnergyLevel speaking_energy() const;

    // Signal: fires when speech starts
    Signal<void()> on_speech_started;

    // Signal: fires when speech ends (silence threshold reached)
    Signal<void()> on_speech_ended;

    // Signal: fires every frame with current speaking energy
    Signal<void(EnergyLevel)> on_energy;

    // Reset state (e.g. after interruption)
    void reset();
};
```

---

## 8. Transcription (Speech-to-Text)

### 8.1 TranscriptResult

```cpp
struct TranscriptResult {
    std::string text;          // partial or final transcript
    bool        is_final;      // true = final, false = partial/streaming
    float       confidence;    // 0.0–1.0
    std::chrono::milliseconds audio_offset; // timestamp in audio stream
};
```

### 8.2 ITranscriptProvider

```cpp
class ITranscriptProvider {
public:
    virtual ~ITranscriptProvider() = default;

    // Provider metadata
    virtual std::string name() const = 0;
    virtual std::string version() const = 0;

    // Start a transcription session
    virtual Result<void> begin_session(const AudioFormat& format) = 0;

    // Feed raw PCM audio (accumulates, may produce partial results)
    virtual void feed_audio(std::span<const int16_t> pcm_samples) = 0;

    // Signal end of audio input (forces finalization)
    virtual void end_audio() = 0;

    // Cancel current session
    virtual void cancel() = 0;

    // Signal: fires when a new partial or final transcript is available
    Signal<void(const TranscriptResult&)> on_transcript;

    // Signal: fires on provider error
    Signal<void(std::string_view error)> on_error;
};
```

### 8.3 Providers

| Provider | Type | Quality | Latency | Requirements |
|---|---|---|---|---|
| **Whisper** (whisper.cpp) | Local | Good | Moderate (model-dependent) | No network, GPU optional (CoreML/CUDA) |
| **Deepgram** | Cloud | Excellent | Low (streaming) | API key, network |

Whisper is the default local option. `whisper.cpp` is a C/C++ port of OpenAI's
Whisper with excellent performance on consumer hardware. Supports multiple model
sizes (tiny through large) for quality/latency tradeoffs.

Deepgram provides streaming transcription with very low latency and high accuracy
for cloud-connected use.

---

## 9. Synthesis (Text-to-Speech)

### 9.1 SynthesisChunk

```cpp
struct SynthesisChunk {
    std::span<const int16_t> pcm_samples;  // PCM audio data
    AudioFormat format;                      // format of this chunk
    bool is_final;                           // true = last chunk
    uint32_t sequence;                       // chunk ordering
};
```

### 9.2 ISynthesisProvider

```cpp
class ISynthesisProvider {
public:
    virtual ~ISynthesisProvider() = default;

    // Provider metadata
    virtual std::string name() const = 0;
    virtual std::string version() const = 0;

    // Available voices
    virtual std::vector<VoiceDescriptor> list_voices() const = 0;
    virtual Result<void> set_voice(const std::string& voice_id) = 0;

    // Begin synthesizing text. Returns audio chunks via signal.
    // Streaming: chunks arrive as they're generated, not all at once.
    virtual Result<void> synthesize(const std::string& text) = 0;

    // Cancel current synthesis
    virtual void cancel() = 0;

    // Signal: fires when an audio chunk is ready
    Signal<void(const SynthesisChunk&)> on_chunk;

    // Signal: fires when synthesis is complete
    Signal<void()> on_complete;

    // Signal: fires on provider error
    Signal<void(std::string_view error)> on_error;
};

struct VoiceDescriptor {
    std::string id;
    std::string name;
    std::string language;   // e.g. "en-US"
    std::string gender;     // "male", "female", "neutral"
    bool        is_local;   // works offline
};
```

### 9.3 Providers

| Provider | Type | Quality | Latency | Requirements |
|---|---|---|---|---|
| **Piper** | Local | Good (neural) | Low | No network, lightweight |
| **ElevenLabs** | Cloud | Excellent (state-of-art) | Moderate | API key, network |
| **Edge TTS** | Cloud | Good | Low | Network (free, no key needed) |

**Piper** is the recommended local default. It's a fast neural TTS engine that
runs on CPU with good quality and very low latency. Multiple voices available.

**ElevenLabs** provides the highest quality voice synthesis available, including
voice cloning and emotional expression. Appropriate for premium-tier users.

**Edge TTS** uses Microsoft's free speech service, providing decent quality with
no API key required. Good for development and free-tier users.

---

## 10. AudioPlayback

Speaker output for synthesized speech.

```cpp
class AudioPlayback {
public:
    struct Config {
        AudioFormat format = kVoiceFormat;
        uint32_t    buffer_size_ms = 20;
    };

    explicit AudioPlayback(const Config& config);

    // Queue audio for playback (non-blocking)
    Result<void> enqueue(const SynthesisChunk& chunk);

    // Clear playback queue (interrupt current speech)
    void flush();

    // Playback state
    bool is_playing() const;
    bool is_queue_empty() const;

    // Signal: fires when playback finishes naturally
    Signal<void()> on_playback_complete;
};
```

---

## 11. High-Level VoiceService

A convenience class that wires capture → VAD → transcription together.

```cpp
class VoiceService {
public:
    struct Config {
        AudioCapture::Config      capture;
        VoiceActivityDetector::Config vad;
        std::shared_ptr<ITranscriptProvider> transcriber;
    };

    explicit VoiceService(const Config& config);

    // Start listening (capture + VAD + auto-transcribe)
    Result<void> start_listening();
    void stop_listening();

    // Current state
    VoiceState state() const;
    EnergyLevel speaking_energy() const;

    // Signals (forwarded from subsystems)
    Signal<void(VoiceState)>           on_state_changed;
    Signal<void(EnergyLevel)>          on_speaking_energy;   // per-frame
    Signal<void(const TranscriptResult&)> on_transcript;
    Signal<void(std::string_view)>     on_error;
};
```

---

## 12. Dependency Rules

```
extropian-voice → Core       (allowed: timing, events, Result<T>)
extropian-voice → platform   (SDL3 audio or miniaudio or PortAudio)

extropian-voice does NOT depend on:
  - conductor
  - composer
  - canvas
  - renderer
  - app
  - any AI provider SDKs (adapters are self-contained)
```

---

## 13. Initial Milestones

| M0 | Repository foundation: CMake, core dependency, test framework |
| M1 | AudioCapture: platform audio input (SDL3 audio or miniaudio) |
| M2 | AudioPlayback: platform audio output |
| M3 | VoiceActivityDetector: energy-based VAD with configurable thresholds |
| M4 | ITranscriptProvider + Whisper provider (whisper.cpp integration) |
| M5 | ISynthesisProvider + Piper provider (piper TTS integration) |
| M6 | Cloud providers: Deepgram STT, ElevenLabs TTS |
| M7 | VoiceService: convenience class wiring capture → VAD → transcription |
| M8 | Streaming: partial transcripts, synthesis chunk streaming |
| M9 | Provider fallback: local → cloud escalation |
| M10 | Production hardening: error recovery, device hotplug, performance |

---

## 14. Testing Strategy

### Unit tests
- VAD: correct state transitions for known audio patterns
- AudioCapture: mock device, frame delivery
- AudioPlayback: queue, flush, completion signals
- Provider interface contracts

### Integration tests
- Capture → VAD → transcript provider (with sample audio files)
- Synthesis → playback (verify PCM output)
- VoiceService end-to-end (capture, VAD, transcribe)

### Performance benchmarks
- VAD latency (<5ms per frame)
- Whisper transcription latency (per model size)
- Piper synthesis latency (time to first audio chunk)

---

## 15. Open Decisions

### 15.1 Audio backend: miniaudio vs SDL3 audio vs PortAudio

- **miniaudio**: Single-header C library, cross-platform, very simple API. Good
  for initial implementation.
- **SDL3 audio**: Already a project dependency (via extropian-app). Zero
  additional dependency. Good path.
- **PortAudio**: Battle-tested, but adds a dependency.

**Recommendation**: Use SDL3 audio since it's already in the dependency tree.
SDL3's audio API is adequate for capture and playback of voice-quality audio.

### 15.2 VAD algorithm: energy-based vs ML-based

- **Energy-based**: Simple RMS thresholding. Fast, no model needed. Good enough
  for initial versions.
- **ML-based** (Silero VAD, WebRTC VAD): More accurate, handles noisy
  environments. Adds a model dependency.

**Recommendation**: Start with energy-based VAD. Upgrade to Silero VAD when
accuracy becomes a bottleneck.

### 15.3 Provider configuration: compile-time vs runtime

**Recommendation**: Runtime registration. Applications register providers at
startup. This allows the same library to support different provider
combinations per product.

---

## 16. Non-Goals (Initial Versions)

- Voice cloning or custom voice training
- Speaker diarization (who is speaking)
- Emotion detection from voice
- Music or sound effect playback (this is speech-only)
- Real-time voice translation
- Audio effects or processing chains
- Multi-language simultaneous transcription
- Wake word detection ("Hey Conductor") — future milestone

---

## 17. Definition of Done

extropian-voice is successful when:

- Voice activity detection runs at audio frame rate with deterministic state
- Whisper transcription produces partial and final transcripts from mic input
- Piper synthesis produces streaming audio from text
- Providers are swappable without changing consumer code
- The library has no knowledge of conversations, AI agents, or visual feedback
- It can be used by any application, not just Conductor
- It works offline with local providers
- Streaming results arrive incrementally, not after full processing
