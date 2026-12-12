// The audio feature's service: sounds loaded from bytes, voices playing them through the mixer
// (imlui.features.audio.mixer), and the output device SDL plays the mix on. Main thread, except what the mixer and the
// device do on SDL's audio thread.
//
// A sound is decoded at load (a short one: kept as samples in the mixer's format, every voice shares them) or streamed
// (a long one: its file stays encoded in memory, each voice decodes it as it plays, on the audio thread). The device is
// opened at the first play, on the output chosen (the system's default unless setOutput named one), and closed by
// shutdown(). A voice that ends is reported to the main thread: post() wakes the loop, and takeEnded() gives the ids.
// Devices plugged in or removed set a flag takeDevicesChanged() reads; when the chosen output goes, the default takes
// over. In a browser the mix stays silent, voices waiting, until the user's first click, tap or key press: the page may
// not play sound before (the autoplay rule).
//
// Offline mode (tests): no device is opened; renderOffline() runs the mixer for a number of frames on the calling
// thread and hands back what it would have played.
module;

#include <SDL3/SDL.h>

export module imlui.features.audio.service;

import std;

import imlui.features.audio.decoders;
import imlui.features.audio.mixer;
import imlui.log;
import imlui.runtime.main_thread;

export namespace imlui::audio {

using SoundId = std::uint64_t;

struct SoundInfo {
    bool streamed = false;
    std::optional<double> duration; ///< seconds, when known
    int channels = 0;               ///< the file's
    int rate = 0;                   ///< the file's
};

struct VoiceInfo {
    bool playing = false;
    bool paused = false;
    double position = 0;            ///< seconds
    std::optional<double> duration; ///< seconds, when known
    float gain = 0;
};

struct Output {
    std::uint32_t id = 0;
    std::string name;
};

/// Sounds decoded at load when they last at most this long and `stream` isn't said: longer ones stream.
inline constexpr double streamFromSeconds = 20.0;

/// Loads a sound from a file's bytes (WAV, Ogg Vorbis, MP3, FLAC). `stream`: stream it (true), decode it now (false),
/// or by its length (nullopt: streamFromSeconds). `name` is for messages.
[[nodiscard]] std::expected<SoundId, std::string> load(std::vector<std::byte> bytes, std::string_view name,
                                                       std::optional<bool> stream);
[[nodiscard]] std::optional<SoundInfo> soundInfo(SoundId sound);
/// Forgets a sound; voices playing it go on.
void release(SoundId sound);

/// Plays `sound`. The message when it can't: an unknown sound, or no output device (then logged once too).
[[nodiscard]] std::expected<VoiceId, std::string> play(SoundId sound, const Mixer::PlayOptions& options);
void stop(VoiceId voice, float fadeSeconds);
void pause(VoiceId voice);
void resume(VoiceId voice);
void fade(VoiceId voice, float gain, float seconds);
void setPan(VoiceId voice, float pan);
void setLoop(VoiceId voice, bool loop);
void seek(VoiceId voice, double seconds);
/// nullopt for an id that never was, or whose end takeEnded() already gave.
[[nodiscard]] std::optional<VoiceInfo> voiceInfo(VoiceId voice);
/// The voices that ended since the last call, in order; they are forgotten.
[[nodiscard]] std::vector<VoiceId> takeEnded();

[[nodiscard]] float masterGain();
void setMasterGain(float gain);

/// The output devices there are now (none before the audio system starts: the first call starts it).
[[nodiscard]] std::vector<Output> outputs();
/// The output chosen, nullopt for the system's default.
[[nodiscard]] std::optional<Output> output();
/// Plays on `id` (nullopt: the system's default) from now on; an open device moves, voices go on.
[[nodiscard]] std::expected<void, std::string> setOutput(std::optional<std::uint32_t> id);
/// Whether output devices were added or removed since the last call.
[[nodiscard]] bool takeDevicesChanged();

/// A new Lua state: every voice stops at once (no end reported), every sound is forgotten.
void newState();
/// The program ends (Engine::run): the device closes, the audio system stops. A later play opens it again.
void shutdown();

/// Tests: no device from now on (true), or a real one again (false). Turning it on closes an open device.
void setOffline(bool offline);
/// Tests, offline: mixes `frames` frames on this thread; the interleaved stereo samples.
[[nodiscard]] std::vector<float> renderOffline(std::size_t frames);
/// Tests: holds the mix as a browser does before the first gesture (true), or releases it.
void setHeld(bool held);

} // namespace imlui::audio

module :private;

namespace imlui::audio {

namespace {

/// A Source that decodes a file as it plays, converting to the mixer's format through an SDL_AudioStream.
class StreamSource final : public Source {
public:
    static std::unique_ptr<StreamSource> open(std::shared_ptr<const std::vector<std::byte>> bytes) {
        auto decoder = openDecoder(std::move(bytes));
        if (!decoder) return nullptr;
        auto source = std::unique_ptr<StreamSource>(new StreamSource(std::move(*decoder)));
        return source->m_stream ? std::move(source) : nullptr;
    }
    ~StreamSource() override {
        if (m_stream) SDL_DestroyAudioStream(m_stream);
    }
    std::size_t read(float* out, std::size_t frames) override {
        const int frameBytes = static_cast<int>(sizeof(float)) * mixChannels;
        const int wanted = static_cast<int>(frames) * frameBytes;
        while (!m_flushed && SDL_GetAudioStreamAvailable(m_stream) < wanted) {
            const std::size_t got = m_decoder->read(m_chunk.data(), chunkFrames);
            if (got == 0) {
                SDL_FlushAudioStream(m_stream);
                m_flushed = true;
            } else {
                SDL_PutAudioStreamData(m_stream, m_chunk.data(),
                                       static_cast<int>(got * static_cast<std::size_t>(m_decoder->channels()) *
                                                        sizeof(float)));
            }
        }
        const int bytes = SDL_GetAudioStreamData(m_stream, out, wanted);
        return bytes > 0 ? static_cast<std::size_t>(bytes / frameBytes) : 0;
    }
    bool seek(std::uint64_t frame) override {
        const auto at = frame * static_cast<std::uint64_t>(m_decoder->rate()) / mixRate;
        if (!m_decoder->seek(at)) return false;
        SDL_ClearAudioStream(m_stream);
        m_flushed = false;
        return true;
    }
    [[nodiscard]] std::optional<std::uint64_t> length() const override {
        if (!m_decoder->frames()) return std::nullopt;
        return *m_decoder->frames() * mixRate / static_cast<std::uint64_t>(m_decoder->rate());
    }

private:
    static constexpr std::size_t chunkFrames = 4096;
    explicit StreamSource(std::unique_ptr<Decoder> decoder) : m_decoder{std::move(decoder)} {
        m_chunk.resize(chunkFrames * static_cast<std::size_t>(m_decoder->channels()));
        const SDL_AudioSpec from{SDL_AUDIO_F32, m_decoder->channels(), m_decoder->rate()};
        const SDL_AudioSpec to{SDL_AUDIO_F32, mixChannels, mixRate};
        m_stream = SDL_CreateAudioStream(&from, &to);
    }
    std::unique_ptr<Decoder> m_decoder;
    std::vector<float> m_chunk;
    SDL_AudioStream* m_stream = nullptr;
    bool m_flushed = false;
};

struct Sound {
    std::shared_ptr<const std::vector<std::byte>> bytes; // streamed
    std::shared_ptr<const Clip> clip;                    // decoded
    SoundInfo info;
};

struct Voice {
    std::shared_ptr<VoiceState> state;
};

struct State {
    Mixer mixer;
    std::unordered_map<SoundId, Sound> sounds;
    SoundId nextSound = 1;
    std::unordered_map<VoiceId, Voice> voices;

    std::mutex endedLock;
    std::vector<VoiceId> ended; // filled on the audio thread

    std::atomic<bool> devicesChanged{false};
    bool audioStarted = false; // SDL_INIT_AUDIO
    bool watching = false;     // the event watch is installed
    SDL_AudioStream* device = nullptr;
    std::optional<std::uint32_t> chosen;
    bool offline = false;
    bool deviceFailedLogged = false;
    std::vector<float> buffer; // audio thread: the device callback's

    State() {
        mixer.setEndedHandler([this](std::span<const VoiceId> ids) {
            bool wasEmpty = false;
            {
                const std::lock_guard lock{endedLock};
                wasEmpty = ended.empty();
                ended.insert(ended.end(), ids.begin(), ids.end());
            }
            if (wasEmpty) post([] {}); // wakes the loop, whose frame reads them (takeEnded)
        });
    }
};

State& state() {
    static State s;
    return s;
}

void SDLCALL deviceCallback(void* userdata, SDL_AudioStream* stream, int additional, int /*total*/) {
    auto& s = *static_cast<State*>(userdata);
    const std::size_t frames = static_cast<std::size_t>(additional) / (sizeof(float) * mixChannels);
    if (frames == 0) return;
    if (s.buffer.size() < frames * mixChannels) s.buffer.resize(frames * mixChannels);
    s.mixer.render(s.buffer.data(), frames);
    SDL_PutAudioStreamData(stream, s.buffer.data(), static_cast<int>(frames * mixChannels * sizeof(float)));
}

bool SDLCALL watchEvents(void* userdata, SDL_Event* event) {
    auto& s = *static_cast<State*>(userdata);
    switch (event->type) {
    case SDL_EVENT_AUDIO_DEVICE_ADDED:
    case SDL_EVENT_AUDIO_DEVICE_REMOVED:
        if (!event->adevice.recording && !s.devicesChanged.exchange(true)) post([] {});
        break;
#if defined(__EMSCRIPTEN__)
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_FINGER_DOWN: s.mixer.setHeld(false); break;
#endif
    default: break;
    }
    return true;
}

bool startAudio(State& s) {
    if (s.audioStarted) return true;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        log::warn("audio: no audio system ({})", SDL_GetError());
        return false;
    }
    s.audioStarted = true;
    if (!s.watching) {
        s.watching = SDL_AddEventWatch(&watchEvents, &s);
    }
    return true;
}

void closeDevice(State& s) {
    if (s.device) {
        SDL_DestroyAudioStream(s.device); // closes the device it opened; the callback no longer runs after
        s.device = nullptr;
    }
}

bool openDevice(State& s) {
    if (s.device) return true;
    if (!startAudio(s)) return false;
    const SDL_AudioSpec spec{SDL_AUDIO_F32, mixChannels, mixRate};
    const SDL_AudioDeviceID id = s.chosen ? *s.chosen : SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
    s.device = SDL_OpenAudioDeviceStream(id, &spec, &deviceCallback, &s);
    if (!s.device && s.chosen) { // the chosen output is gone: the default
        s.chosen.reset();
        s.device = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &deviceCallback, &s);
    }
    if (!s.device) {
        if (!s.deviceFailedLogged) log::warn("audio: no output device ({})", SDL_GetError());
        s.deviceFailedLogged = true;
        return false;
    }
#if defined(__EMSCRIPTEN__)
    s.mixer.setHeld(true);
    log::info("audio: sound waits for the first click, tap or key press (the browser's autoplay rule)");
#endif
    SDL_ResumeAudioStreamDevice(s.device);
    return true;
}

std::optional<Output> findOutput(std::uint32_t id) {
    for (auto& o : outputs())
        if (o.id == id) return o;
    return std::nullopt;
}

} // namespace

std::expected<SoundId, std::string> load(std::vector<std::byte> bytes, std::string_view name,
                                         std::optional<bool> stream) {
    auto shared = std::make_shared<const std::vector<std::byte>>(std::move(bytes));
    auto decoder = openDecoder(shared);
    if (!decoder) return std::unexpected{std::format("sound '{}': {}", name, decoder.error())};
    Decoder& d = **decoder;
    Sound sound;
    sound.info.channels = d.channels();
    sound.info.rate = d.rate();
    if (d.frames()) sound.info.duration = static_cast<double>(*d.frames()) / d.rate();
    const bool streamIt = stream.value_or(!sound.info.duration || *sound.info.duration > streamFromSeconds);
    if (streamIt) {
        sound.bytes = std::move(shared);
        sound.info.streamed = true;
    } else {
        std::vector<float> samples;
        std::vector<float> chunk(4096 * static_cast<std::size_t>(d.channels()));
        if (d.frames()) samples.reserve(static_cast<std::size_t>(*d.frames()) * static_cast<std::size_t>(d.channels()));
        while (const std::size_t got = d.read(chunk.data(), 4096))
            samples.insert(samples.end(), chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(got * static_cast<std::size_t>(d.channels())));
        auto clip = std::make_shared<Clip>();
        if (!samples.empty()) {
            const SDL_AudioSpec from{SDL_AUDIO_F32, d.channels(), d.rate()};
            const SDL_AudioSpec to{SDL_AUDIO_F32, mixChannels, mixRate};
            Uint8* out = nullptr;
            int outBytes = 0;
            if (!SDL_ConvertAudioSamples(&from, reinterpret_cast<const Uint8*>(samples.data()),
                                         static_cast<int>(samples.size() * sizeof(float)), &to, &out, &outBytes))
                return std::unexpected{std::format("sound '{}': can't convert it ({})", name, SDL_GetError())};
            const auto* f = reinterpret_cast<const float*>(out);
            clip->samples.assign(f, f + static_cast<std::size_t>(outBytes) / sizeof(float));
            SDL_free(out);
        }
        sound.info.duration = static_cast<double>(clip->frames()) / mixRate;
        sound.clip = std::move(clip);
    }
    State& s = state();
    const SoundId id = s.nextSound++;
    s.sounds.emplace(id, std::move(sound));
    return id;
}

std::optional<SoundInfo> soundInfo(SoundId sound) {
    const auto it = state().sounds.find(sound);
    if (it == state().sounds.end()) return std::nullopt;
    return it->second.info;
}

void release(SoundId sound) { state().sounds.erase(sound); }

std::expected<VoiceId, std::string> play(SoundId soundId, const Mixer::PlayOptions& options) {
    State& s = state();
    const auto it = s.sounds.find(soundId);
    if (it == s.sounds.end()) return std::unexpected{std::string{"unknown sound"}};
    if (!s.offline && !openDevice(s)) return std::unexpected{std::string{"no audio output device"}};
    std::unique_ptr<Source> source;
    if (it->second.clip) {
        source = std::make_unique<ClipSource>(it->second.clip);
    } else {
        source = StreamSource::open(it->second.bytes);
        if (!source) return std::unexpected{std::string{"can't stream the sound"}};
    }
    auto [id, voiceState] = s.mixer.play(std::move(source), options);
    s.voices.emplace(id, Voice{std::move(voiceState)});
    return id;
}

void stop(VoiceId voice, float fadeSeconds) { state().mixer.stop(voice, fadeSeconds); }
void pause(VoiceId voice) { state().mixer.pause(voice); }
void resume(VoiceId voice) { state().mixer.resume(voice); }
void fade(VoiceId voice, float gain, float seconds) { state().mixer.fade(voice, gain, seconds); }
void setPan(VoiceId voice, float pan) { state().mixer.setPan(voice, pan); }
void setLoop(VoiceId voice, bool loop) { state().mixer.setLoop(voice, loop); }
void seek(VoiceId voice, double seconds) {
    state().mixer.seek(voice, static_cast<std::uint64_t>(std::max(0.0, seconds) * mixRate));
}

std::optional<VoiceInfo> voiceInfo(VoiceId voice) {
    const auto it = state().voices.find(voice);
    if (it == state().voices.end()) return std::nullopt;
    const VoiceState& v = *it->second.state;
    VoiceInfo info;
    info.playing = v.playing.load();
    info.paused = v.paused.load();
    info.position = static_cast<double>(v.position.load()) / mixRate;
    if (v.length) info.duration = static_cast<double>(*v.length) / mixRate;
    info.gain = v.gain.load();
    return info;
}

std::vector<VoiceId> takeEnded() {
    State& s = state();
    std::vector<VoiceId> out;
    {
        const std::lock_guard lock{s.endedLock};
        out.swap(s.ended);
    }
    for (const VoiceId id : out) s.voices.erase(id);
    return out;
}

float masterGain() { return state().mixer.masterGain(); }
void setMasterGain(float gain) { state().mixer.setMasterGain(gain); }

std::vector<Output> outputs() {
    State& s = state();
    if (s.offline || !startAudio(s)) return {};
    int count = 0;
    SDL_AudioDeviceID* ids = SDL_GetAudioPlaybackDevices(&count);
    std::vector<Output> out;
    for (int i = 0; ids && i < count; ++i) {
        const char* name = SDL_GetAudioDeviceName(ids[i]);
        out.push_back(Output{ids[i], name ? name : ""});
    }
    SDL_free(ids);
    return out;
}

std::optional<Output> output() {
    const State& s = state();
    if (!s.chosen) return std::nullopt;
    return findOutput(*s.chosen);
}

std::expected<void, std::string> setOutput(std::optional<std::uint32_t> id) {
    State& s = state();
    if (id && !findOutput(*id)) return std::unexpected{std::format("no output device with id {}", *id)};
    if (s.chosen == id) return {};
    s.chosen = id;
    if (s.device) {
        closeDevice(s);
        if (!openDevice(s)) return std::unexpected{std::string{"can't open the output device"}};
    }
    return {};
}

bool takeDevicesChanged() {
    State& s = state();
    const bool changed = s.devicesChanged.exchange(false);
    // The chosen output was unplugged: the default takes over (a device SDL lost plays nothing).
    if (changed && s.chosen && !findOutput(*s.chosen)) {
        s.chosen.reset();
        if (s.device) {
            closeDevice(s);
            (void)openDevice(s);
        }
    }
    return changed;
}

void newState() {
    State& s = state();
    s.mixer.stopAll();
    if (s.offline) { // nothing renders between states: apply it now
        std::array<float, mixChannels> none{};
        s.mixer.render(none.data(), 0);
    }
    s.sounds.clear();
    s.voices.clear();
    const std::lock_guard lock{s.endedLock};
    s.ended.clear();
}

void shutdown() {
    State& s = state();
    closeDevice(s);
    s.mixer.stopAll();
    std::array<float, mixChannels> none{};
    s.mixer.render(none.data(), 0); // the device is closed: drop the voices here
    s.voices.clear();
    if (s.watching) {
        SDL_RemoveEventWatch(&watchEvents, &s);
        s.watching = false;
    }
    if (s.audioStarted) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        s.audioStarted = false;
    }
    s.deviceFailedLogged = false;
}

void setOffline(bool offline) {
    State& s = state();
    if (offline) closeDevice(s);
    s.offline = offline;
}

std::vector<float> renderOffline(std::size_t frames) {
    std::vector<float> out(frames * mixChannels);
    state().mixer.render(out.data(), frames);
    return out;
}

void setHeld(bool held) { state().mixer.setHeld(held); }

} // namespace imlui::audio
