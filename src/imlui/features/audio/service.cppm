// The audio feature's service: sounds loaded from bytes, voices playing them through the mixer
// (imlui.features.audio.mixer), and the output device miniaudio plays the mix on. Main thread, except what the mixer
// does on miniaudio's audio thread (its data callback).
//
// A sound is decoded at load (a short one: converted to the mixer's format, every voice shares the samples) or
// streamed (a long one: its file stays encoded in memory, each voice decodes it as it plays, on the audio thread). The
// device is opened at the first play, on the output chosen (the system's default unless setOutput named one), and
// closed by shutdown(). A voice that ends is reported to the main thread: a posted function asks for a frame (a wake
// alone renders none), and that frame's tick gives the ids (takeEnded()).
//
// Device changes: miniaudio reports a playing device that moved to another (the default output changed, `rerouted`)
// and one that stopped on its own (unplugged, `stopped`); a lost device is reopened on the default. It has no event for
// a device plugged in or removed, so while watchDevices(true) the device list is read again every two seconds, on the
// main thread (WASAPI's enumeration wants the thread's COM). Either sets the flag takeDevicesChanged() reads, and asks
// for the frame whose tick reads it.
// Android: the device closes when the app goes to the background (SDL's app events) and one is opened when it is back.
// Only stopping it isn't enough: when the output changed meanwhile (a headset, a restarted audio server), Android
// disconnects the stream as it is started again, and miniaudio, which would open another for a device that plays, leaves
// this one stopped without a word.
// A device that is open and takes no sound for a second, whatever the reason, is opened again, and given up when that
// doesn't help: a video goes on by the app's clock then, and the next play tries anew (deviceStands()).
// While Android moves the sound to another output, it disconnects a fresh stream too as that starts, so a device that
// doesn't start gets some more tries, a quarter of a second apart; the voices wait meanwhile (reopenDevice()).
// miniaudio must not open another stream itself during a start (startDevice()).
// A browser starts the page's audio suspended: the voices wait, silent, until the user's first click or tap, when
// miniaudio resumes it (the autoplay rule).
//
// Offline mode (tests): no device is opened; renderOffline() runs the mixer for a number of frames on the calling
// thread and hands back what it would have played. Or the app's clock runs it (followClock(), the UI tests' runner).
//
// A sound of another feature's (a video's) comes as a Source of its own (play(source)), mixed like the rest.
module;

#include "miniaudio.h"
#if defined(__ANDROID__)
#include <SDL3/SDL.h>
#endif

export module imlui.features.audio.service;

import std;

import imlui.features.audio.decoders;
import imlui.features.audio.mixer;
import imlui.log;
import imlui.runtime.clock;
import imlui.runtime.frame_request;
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
    std::uint32_t id = 0;       ///< imlui's: the same device keeps it while the program runs
    std::string name;
    bool isDefault = false;     ///< the system's default output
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
/// Plays a source of the caller's; the calls below take its voice as they take a sound's. A live one gives as many
/// frames as it is asked for, silence for what it doesn't have yet: fewer end the voice. It is read and destroyed on the
/// audio thread, so what it shares with others it holds by a shared_ptr.
[[nodiscard]] std::expected<VoiceId, std::string> play(std::unique_ptr<Source> source,
                                                       const Mixer::PlayOptions& options);
void stop(VoiceId voice, float fadeSeconds);
void pause(VoiceId voice);
void resume(VoiceId voice);
void fade(VoiceId voice, float gain, float seconds);
void setPan(VoiceId voice, float pan);
void setLoop(VoiceId voice, bool loop);
/// Faster or slower from here on, the pitch kept (heldRate()).
void setRate(VoiceId voice, double rate);
void seek(VoiceId voice, double seconds);
/// nullopt for an id that never was, or whose end takeEnded() already gave.
[[nodiscard]] std::optional<VoiceInfo> voiceInfo(VoiceId voice);
/// The voices that ended since the last call, in order; they are forgotten.
[[nodiscard]] std::vector<VoiceId> takeEnded();

/// Whether something takes the mix: an open output device, or renderOffline() in offline mode. False before the first
/// play, and after a device that went away with no other to take over: the voices then stand still. In the background
/// it is as it will be after, and true while another device is being tried.
[[nodiscard]] bool hasOutput();

[[nodiscard]] float masterGain();
void setMasterGain(float gain);

/// The output devices there are now (none before the audio system starts: the first call starts it).
[[nodiscard]] std::vector<Output> outputs();
/// The output chosen, nullopt for the system's default.
[[nodiscard]] std::optional<Output> output();
/// Plays on `id` (nullopt: the system's default) from now on; an open device moves, voices go on.
[[nodiscard]] std::expected<void, std::string> setOutput(std::optional<std::uint32_t> id);
/// Whether output devices were added or removed (as far as the platform tells, see above) since the last call. A lost
/// device is reopened here, on the default, and so is one that takes no sound. Called every frame.
[[nodiscard]] bool takeDevicesChanged();
/// Reads the device list every two seconds (true) or not (false), to see devices plugged in or removed. Off again with
/// a new Lua state.
void watchDevices(bool watch);

/// A new Lua state: every voice stops at once (no end reported), every sound is forgotten.
void newState();
/// The app goes to the background, and is back (Android; the tests): the device closes, and one opens again. The voices
/// wait meanwhile.
void enterBackground();
void enterForeground();
/// The program ends (Engine::run): the device closes, the audio system stops. A later play opens it again.
void shutdown();

/// Tests: no device from now on (true), or a real one again (false). Turning it on closes an open device.
void setOffline(bool offline);
/// Tests: offline from now on, at full volume, the sound's time the app's clock (clockTime()): each frame's takeEnded()
/// first mixes, unheard, what the clock moved since the last. Until setOffline().
void followClock();
[[nodiscard]] bool isOffline();
/// Tests, offline: mixes `frames` frames on this thread; the interleaved stereo samples.
[[nodiscard]] std::vector<float> renderOffline(std::size_t frames);
/// Tests: miniaudio's null backend from now on (a device that consumes in real time, nothing heard), or the platform's
/// again (false). Closes the device and the audio system.
void useNullBackend(bool use);
/// Tests: devices that are open and take no sound, without a word: none, the one open now, or every one from now on.
enum class DeadDevices { None, OpenOne, All };
void setDeadDevices(DeadDevices dead);
/// Tests: the next `times` devices open and don't start.
void failToOpen(int times);

} // namespace imlui::audio

module :private;

namespace imlui::audio {

namespace {

/// A Source that decodes a file as it plays, converted to the mixer's format by the decoder.
class StreamSource final : public Source {
public:
    static std::unique_ptr<StreamSource> open(std::shared_ptr<const std::vector<std::byte>> bytes) {
        auto decoder = openDecoder(std::move(bytes), DecoderOutput{.channels = mixChannels, .rate = mixRate});
        if (!decoder) return nullptr;
        return std::unique_ptr<StreamSource>(new StreamSource(std::move(*decoder)));
    }
    std::size_t read(float* out, std::size_t frames) override { return m_decoder->read(out, frames); }
    bool seek(std::uint64_t frame) override { return m_decoder->seek(frame); }
    [[nodiscard]] std::optional<std::uint64_t> length() const override { return m_decoder->frames(); }

private:
    explicit StreamSource(std::unique_ptr<Decoder> decoder) : m_decoder{std::move(decoder)} {}
    std::unique_ptr<Decoder> m_decoder;
};

struct Sound {
    std::shared_ptr<const std::vector<std::byte>> bytes; // streamed
    std::shared_ptr<const Clip> clip;                    // decoded
    SoundInfo info;
};

struct Voice {
    std::shared_ptr<VoiceState> state;
};

/// Posted from the audio thread (main thread when it runs): what it reports (an end, a device change) is read by the
/// Lua tick of a frame, and the loop renders none for a wake that isn't input.
void askFrameForAudio() { requestFrame(); }

/// A device miniaudio listed, and the id imlui gives it.
struct KnownDevice {
    ma_device_id id;
    std::uint32_t key;
};

struct State {
    Mixer mixer;
    std::unordered_map<SoundId, Sound> sounds;
    SoundId nextSound = 1;
    std::unordered_map<VoiceId, Voice> voices;

    std::mutex endedLock;
    std::vector<VoiceId> ended; // filled on the audio thread

    std::unique_ptr<ma_context> context; // the audio system, started at the first need
    std::unique_ptr<ma_device> device;
    std::mutex deviceLock;               // the device's opening, closing, stopping and starting
    std::atomic<bool> closing{false};    // a `stopped` that is ours, not the device's
    std::atomic<bool> backgrounded{false};
    bool openAfter = false;              // in the background: whether there is to be a device after
    std::atomic<bool> devicesChanged{false};
    std::atomic<bool> deviceLost{false};
    std::optional<std::uint32_t> chosen;
    std::vector<KnownDevice> known;
    std::uint32_t nextKey = 1;
    bool offline = false;
    std::optional<double> mixedUntil; // followClock(): the time of the app's clock the mix is at
    bool nullBackend = false;
    bool deviceFailedLogged = false;
    // deviceStands()
    std::atomic<std::uint32_t> mixes{0}; // how often a device took sound
    std::uint32_t mixesSeen = 0;
    std::chrono::steady_clock::time_point lookedAt;
    std::chrono::duration<double> stoodFor{0};
    bool openedAgain = false; // for that, and none took sound since
    // reopenDevice(): the tries left, 0 when none is due
    int triesLeft = 0;
    bool startFailed = false; // the last one opened and didn't start: another try may do
    std::chrono::steady_clock::time_point nextTry;
    int openingsToFail = 0;
    std::atomic<DeadDevices> dead{DeadDevices::None};
    bool eventWatch = false;

    // watchDevices: a thread that only asks the main thread to look, every two seconds.
    std::thread ticker;
    std::mutex tickerLock;
    std::condition_variable tickerWake;
    bool tickerStop = false;
    std::string lastDevices; // what the last look saw

    State() {
        mixer.setEndedHandler([this](std::span<const VoiceId> ids) {
            bool wasEmpty = false;
            {
                const std::lock_guard lock{endedLock};
                wasEmpty = ended.empty();
                ended.insert(ended.end(), ids.begin(), ids.end());
            }
            // A wake alone renders no frame: the posted function asks for the one whose tick reads them (takeEnded).
            if (wasEmpty) post(&askFrameForAudio);
        });
    }
};

State& state() {
    static State s;
    return s;
}

void dataCallback(ma_device* device, void* out, const void* /*in*/, ma_uint32 frames) {
    auto& s = *static_cast<State*>(device->pUserData);
    if (s.dead.load() != DeadDevices::None) {
        std::fill_n(static_cast<float*>(out), std::size_t{frames} * static_cast<std::size_t>(mixChannels), 0.0f);
        return;
    }
    s.mixes.fetch_add(1, std::memory_order_relaxed);
    s.mixer.render(static_cast<float*>(out), frames);
}

void notificationCallback(const ma_device_notification* notification) {
    auto& s = *static_cast<State*>(notification->pDevice->pUserData);
    switch (notification->type) {
    case ma_device_notification_type_rerouted: // the default output changed, and the device followed it
        if (!s.devicesChanged.exchange(true)) post(&askFrameForAudio);
        break;
    case ma_device_notification_type_stopped: // ours (closing, the background), or the device went away
        if (!s.closing.load() && !s.backgrounded.load() && !s.deviceLost.exchange(true)) post(&askFrameForAudio);
        break;
    default: break;
    }
}

#if defined(__ANDROID__)
bool SDLCALL watchAppEvents(void* /*userdata*/, SDL_Event* event) {
    if (event->type == SDL_EVENT_WILL_ENTER_BACKGROUND)
        enterBackground();
    else if (event->type == SDL_EVENT_DID_ENTER_FOREGROUND)
        enterForeground();
    return true;
}
#endif

bool startAudio(State& s) {
    if (s.context) return true;
    auto context = std::make_unique<ma_context>();
    const ma_context_config config = ma_context_config_init();
    const std::array<ma_backend, 1> nullOnly{ma_backend_null};
    const ma_result r = s.nullBackend ? ma_context_init(nullOnly.data(), 1, &config, context.get())
                                      : ma_context_init(nullptr, 0, &config, context.get());
    if (r != MA_SUCCESS) {
        log::warn("audio: no audio system ({})", ma_result_description(r));
        return false;
    }
    s.context = std::move(context);
#if defined(__ANDROID__)
    if (!s.eventWatch) s.eventWatch = SDL_AddEventWatch(&watchAppEvents, &s);
#endif
    return true;
}

std::uint32_t keyOf(State& s, const ma_device_id& id) {
    for (const KnownDevice& k : s.known)
        if (ma_device_id_equal(&k.id, &id)) return k.key;
    s.known.push_back(KnownDevice{.id = id, .key = s.nextKey});
    return s.nextKey++;
}

std::optional<ma_device_id> idOf(const State& s, std::uint32_t key) {
    for (const KnownDevice& k : s.known)
        if (k.key == key) return k.id;
    return std::nullopt;
}

std::vector<Output> listOutputs(State& s) {
    if (s.offline || !startAudio(s)) return {};
    struct Listing {
        State& state;
        std::vector<Output> outputs;
    } listing{.state = s, .outputs = {}};
    // Not ma_context_get_devices(): it lists the inputs too, and on Android finds out whether there is one by turning
    // the microphone on. There the listing ends at its one output, which comes first.
    const ma_result r = ma_context_enumerate_devices(
        s.context.get(),
        [](ma_context* context, ma_device_type type, const ma_device_info* info, void* data) -> ma_bool32 {
            auto& [state, outputs] = *static_cast<Listing*>(data);
            if (type != ma_device_type_playback) return MA_TRUE;
            outputs.push_back(
                Output{.id = keyOf(state, info->id), .name = info->name, .isDefault = info->isDefault != 0});
            const bool one = context->backend == ma_backend_aaudio || context->backend == ma_backend_opensl;
            return one ? MA_FALSE : MA_TRUE;
        },
        &listing);
    if (r != MA_SUCCESS) return {};
    return std::move(listing.outputs);
}

void closeDevice(State& s) {
    const std::lock_guard lock{s.deviceLock};
    if (!s.device) return;
    s.closing = true;
    ma_device_uninit(s.device.get()); // the data callback no longer runs after
    s.device.reset();
    s.closing = false;
    s.deviceLost = false; // that one was
}

/// ma_device_start(). On Android a stream that is disconnected has miniaudio close it and open another, on a thread of
/// its own, even while this one is still being started: the start then waits in a stream that is closed, for good or
/// until it fails. So miniaudio takes the device for one that closes until it has started, and leaves it alone; what is
/// disconnected meanwhile fails to start, or takes no sound (deviceStands()).
ma_result startDevice(ma_device& device) {
#if defined(__ANDROID__)
    if (device.pContext->backend == ma_backend_aaudio) {
        const auto leaveAlone = [&](ma_bool32 alone) {
            __atomic_store_n(&device.aaudio.isTearingDown.value, alone, __ATOMIC_SEQ_CST);
        };
        leaveAlone(MA_TRUE);
        while (__atomic_load_n(&device.aaudio.pendingReroutes, __ATOMIC_SEQ_CST) > 0)
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        const ma_result result = ma_device_start(&device);
        leaveAlone(MA_FALSE);
        return result;
    }
#endif
    return ma_device_start(&device);
}

bool openOn(State& s, const ma_device_id* id) {
    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    config.playback.pDeviceID = id;
    config.playback.format = ma_format_f32;
    config.playback.channels = static_cast<ma_uint32>(mixChannels);
    config.sampleRate = static_cast<ma_uint32>(mixRate);
    config.dataCallback = &dataCallback;
    config.notificationCallback = &notificationCallback;
    config.pUserData = &s;
    config.noPreSilencedOutputBuffer = MA_TRUE; // the mixer writes every sample, clamped
    config.noClip = MA_TRUE;
    auto device = std::make_unique<ma_device>();
    if (ma_device_init(s.context.get(), &config, device.get()) != MA_SUCCESS) return false;
    if (s.dead.load() == DeadDevices::OpenOne) s.dead = DeadDevices::None;
    if (s.openingsToFail > 0 ? s.openingsToFail-- > 0 : startDevice(*device) != MA_SUCCESS) {
        ma_device_uninit(device.get());
        s.startFailed = true;
        return false;
    }
    s.device = std::move(device);
    s.mixesSeen = s.mixes.load(std::memory_order_relaxed);
    s.lookedAt = std::chrono::steady_clock::now();
    s.stoodFor = {};
    return true;
}

bool openNow(State& s) {
    s.startFailed = false;
    if (!startAudio(s)) return false;
    const std::lock_guard lock{s.deviceLock};
    bool opened = false;
    if (s.chosen) {
        if (const auto id = idOf(s, *s.chosen)) opened = openOn(s, &*id);
        if (!opened) s.chosen.reset(); // the chosen output is gone: the default
    }
    if (!opened) opened = openOn(s, nullptr);
#if defined(__EMSCRIPTEN__)
    if (opened) log::info("audio: sound starts at the first click or tap (the browser's autoplay rule)");
#endif
    return opened;
}

void logNoDevice(State& s) {
    if (!std::exchange(s.deviceFailedLogged, true)) log::warn("audio: no output device");
}

constexpr int mostTries = 5;
constexpr std::chrono::milliseconds betweenTries{250};

/// One of the tries to open a device; takeDevicesChanged() makes the next.
void tryToOpen(State& s) {
    if (openNow(s)) {
        s.triesLeft = 0;
    } else if (--s.triesLeft > 0) {
        s.nextTry = std::chrono::steady_clock::now() + betweenTries;
        requestFrameAfter(std::chrono::duration<double>{betweenTries}.count());
    } else {
        logNoDevice(s);
    }
}

/// In place of one that was open.
void reopenDevice(State& s) {
    s.triesLeft = mostTries;
    tryToOpen(s);
}

/// For a play: true also when a device is to come, after the background or at one of the tries. A computer without an
/// output gets one try.
bool openDevice(State& s) {
    if (s.device || s.triesLeft > 0) return true;
    if (s.backgrounded) {
        s.openAfter = true;
        return true;
    }
    if (openNow(s)) return true;
    if (!s.startFailed) {
        logNoDevice(s);
        return false;
    }
    reopenDevice(s);
    return true;
}

/// Whether the device is open and has taken no sound for a second (every backend asks for it all the time, silence when
/// nothing plays). Only the time between looks close to each other counts, so neither the PC's sleep nor an app that
/// renders nothing passes for it.
bool deviceStands(State& s) {
#if defined(__EMSCRIPTEN__)
    (void)s;
    return false; // it waits for the user's first click
#else
    constexpr std::chrono::duration<double> standsAfter{1.0};
    constexpr std::chrono::duration<double> mostBetweenLooks{0.1};
    if (!s.device) return false;
    const auto now = std::chrono::steady_clock::now();
    const std::chrono::duration<double> passed = now - std::exchange(s.lookedAt, now);
    const std::uint32_t mixes = s.mixes.load(std::memory_order_relaxed);
    if (mixes != std::exchange(s.mixesSeen, mixes)) {
        s.stoodFor = {};
        s.openedAgain = false;
        return false;
    }
    s.stoodFor += std::min(passed, mostBetweenLooks);
    return s.stoodFor > standsAfter;
#endif
}

/// followClock(): plays, for nobody, what the app's clock moved since the last time.
void mixToClock(State& s) {
    const double now = clockTime();
    double& until = *s.mixedUntil;
    std::array<float, 4096 * static_cast<std::size_t>(mixChannels)> unheard;
    for (;;) {
        const double due = std::floor((now - until) * mixRate);
        if (s.voices.empty() || due < 1) break;
        const std::size_t frames = std::min(unheard.size() / static_cast<std::size_t>(mixChannels),
                                            static_cast<std::size_t>(due));
        s.mixer.render(unheard.data(), frames);
        until += static_cast<double>(frames) / mixRate;
    }
    if (s.voices.empty()) until = now;
}

VoiceId startVoice(State& s, std::unique_ptr<Source> source, const Mixer::PlayOptions& options) {
    if (s.mixedUntil) mixToClock(s); // it starts now, not at the last frame's time
    auto [id, voiceState] = s.mixer.play(std::move(source), options);
    s.voices.emplace(id, Voice{std::move(voiceState)});
    return id;
}

std::optional<Output> findOutput(std::uint32_t id) {
    for (auto& o : outputs())
        if (o.id == id) return o;
    return std::nullopt;
}

#if !defined(__EMSCRIPTEN__) // a page has one output: nothing to watch
/// What a look at the device list saw, to compare with the next.
std::string describeOutputs(const std::vector<Output>& list) {
    std::string out;
    for (const Output& o : list) out += std::format("{}{}\n", o.isDefault ? "*" : "", o.name);
    return out;
}

void lookAtDevices() {
    State& s = state();
    if (!s.ticker.joinable()) return; // stopped meanwhile
    std::string now = describeOutputs(listOutputs(s));
    if (now != s.lastDevices) {
        s.lastDevices = std::move(now);
        s.devicesChanged = true;
        requestFrame(); // the frame whose tick reads it: the ticker's wake renders none
    }
}

#endif

void stopTicker(State& s) {
    if (!s.ticker.joinable()) return;
    {
        const std::lock_guard lock{s.tickerLock};
        s.tickerStop = true;
    }
    s.tickerWake.notify_all();
    s.ticker.join();
    s.tickerStop = false;
}

} // namespace

std::expected<SoundId, std::string> load(std::vector<std::byte> bytes, std::string_view name,
                                         std::optional<bool> stream) {
    auto shared = std::make_shared<const std::vector<std::byte>>(std::move(bytes));
    auto decoder = openDecoder(shared, DecoderOutput{.channels = mixChannels, .rate = mixRate});
    if (!decoder) return std::unexpected{std::format("sound '{}': {}", name, decoder.error())};
    Decoder& d = **decoder;
    Sound sound;
    sound.info.channels = d.fileChannels();
    sound.info.rate = d.fileRate();
    if (d.frames()) sound.info.duration = static_cast<double>(*d.frames()) / mixRate;
    const bool streamIt = stream.value_or(!sound.info.duration || *sound.info.duration > streamFromSeconds);
    if (streamIt) {
        sound.bytes = std::move(shared);
        sound.info.streamed = true;
    } else {
        constexpr std::size_t chunk = 4096;
        constexpr auto channels = static_cast<std::size_t>(mixChannels);
        auto clip = std::make_shared<Clip>();
        if (d.frames()) clip->samples.reserve(static_cast<std::size_t>(*d.frames()) * channels);
        for (;;) {
            const std::size_t at = clip->samples.size();
            clip->samples.resize(at + chunk * channels);
            const std::size_t got = d.read(clip->samples.data() + at, chunk);
            clip->samples.resize(at + got * channels);
            if (got == 0) break;
        }
        clip->samples.shrink_to_fit();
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
    return startVoice(s, std::move(source), options);
}

std::expected<VoiceId, std::string> play(std::unique_ptr<Source> source, const Mixer::PlayOptions& options) {
    State& s = state();
    if (!source) return std::unexpected{std::string{"no source"}};
    if (!s.offline && !openDevice(s)) return std::unexpected{std::string{"no audio output device"}};
    return startVoice(s, std::move(source), options);
}

bool hasOutput() {
    const State& s = state();
    return s.offline || s.device || s.triesLeft > 0 || (s.backgrounded && s.openAfter);
}

void stop(VoiceId voice, float fadeSeconds) { state().mixer.stop(voice, fadeSeconds); }
void pause(VoiceId voice) { state().mixer.pause(voice); }
void resume(VoiceId voice) {
    State& s = state();
    if (!s.offline) (void)openDevice(s); // it may have gone meanwhile
    s.mixer.resume(voice);
}
void fade(VoiceId voice, float gain, float seconds) { state().mixer.fade(voice, gain, seconds); }
void setPan(VoiceId voice, float pan) { state().mixer.setPan(voice, pan); }
void setLoop(VoiceId voice, bool loop) { state().mixer.setLoop(voice, loop); }
void setRate(VoiceId voice, double rate) { state().mixer.setRate(voice, rate); }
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
    if (s.mixedUntil) mixToClock(s);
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

std::vector<Output> outputs() { return listOutputs(state()); }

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
    const bool lost = s.deviceLost.exchange(false);
    bool changed = s.devicesChanged.exchange(false) || lost;
    // The device stopped on its own (unplugged), or the chosen output is gone: the default takes over.
    if (changed && s.chosen && !findOutput(*s.chosen)) s.chosen.reset();
    if (lost && s.device) {
        closeDevice(s);
        reopenDevice(s);
    } else if (s.triesLeft > 0) {
        if (std::chrono::steady_clock::now() >= s.nextTry)
            tryToOpen(s);
        else
            requestFrameAfter(std::chrono::duration<double>{s.nextTry - std::chrono::steady_clock::now()}.count());
    } else if (deviceStands(s)) {
        closeDevice(s);
        if (!std::exchange(s.openedAgain, true)) {
            log::info("audio: the output device takes no sound: opening it again");
            reopenDevice(s);
        } else {
            log::warn("audio: the output device takes no sound: there is none until something is played again");
        }
        changed = true;
    }
    return changed;
}

void enterBackground() {
    State& s = state();
    if (s.backgrounded) return;
    s.openAfter = s.device || s.triesLeft > 0;
    s.triesLeft = 0;
    s.backgrounded = true;
    closeDevice(s);
}

void enterForeground() {
    State& s = state();
    if (!s.backgrounded.exchange(false)) return;
    if (std::exchange(s.openAfter, false) && !s.offline) reopenDevice(s);
}

void watchDevices(bool watch) {
    State& s = state();
#if defined(__EMSCRIPTEN__)
    (void)s;
    (void)watch; // a page has one output, the browser's: nothing to watch
#else
    if (!watch || s.offline) {
        stopTicker(s);
        return;
    }
    if (s.ticker.joinable()) return;
    s.lastDevices = describeOutputs(listOutputs(s));
    s.ticker = std::thread([&s] {
        std::unique_lock lock{s.tickerLock};
        while (!s.tickerWake.wait_for(lock, std::chrono::seconds{2}, [&s] { return s.tickerStop; }))
            post(&lookAtDevices);
    });
#endif
}

void newState() {
    State& s = state();
    stopTicker(s);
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
    stopTicker(s);
    closeDevice(s);
    s.mixer.stopAll();
    std::array<float, mixChannels> none{};
    s.mixer.render(none.data(), 0); // the device is closed: drop the voices here
    s.voices.clear();
#if defined(__ANDROID__)
    if (s.eventWatch) SDL_RemoveEventWatch(&watchAppEvents, &s);
#endif
    s.eventWatch = false;
    if (s.context) {
        (void)ma_context_uninit(s.context.get());
        s.context.reset();
    }
    s.known.clear();
    s.chosen.reset();
    s.deviceFailedLogged = false;
    s.backgrounded = false;
    s.openAfter = false;
    s.openedAgain = false;
    s.triesLeft = 0;
    s.deviceLost = false;
    s.devicesChanged = false;
}

void setOffline(bool offline) {
    State& s = state();
    if (offline) {
        stopTicker(s);
        closeDevice(s);
        s.triesLeft = 0;
    }
    s.offline = offline;
    s.mixedUntil.reset();
}

void followClock() {
    setOffline(true);
    setMasterGain(1.0F);
    state().mixedUntil = clockTime();
}

bool isOffline() { return state().offline; }

std::vector<float> renderOffline(std::size_t frames) {
    std::vector<float> out(frames * static_cast<std::size_t>(mixChannels));
    state().mixer.render(out.data(), frames);
    return out;
}

void useNullBackend(bool use) {
    State& s = state();
    if (s.nullBackend == use) return;
    shutdown();
    s.nullBackend = use;
}

void setDeadDevices(DeadDevices dead) { state().dead = dead; }
void failToOpen(int times) { state().openingsToFail = times; }

} // namespace imlui::audio
