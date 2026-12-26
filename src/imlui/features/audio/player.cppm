// AudioPlayer: one sound (a resource, or a file by its full path) played as an element, its state in properties
// (playing, position, volume, ...) that bindings follow, headless or with a transport drawn from the skin's controls
// (`controls = true`, imlui.features.audio.transport).
//
// It ticks from its creation, rendered or not (Element::setTicking, like Timer), so a headless player works anywhere
// in the script. While it plays it reads its voice's position about 15 times a second and asks for frames at that
// rate; paused, stopped or ended it asks for none. Its voice stops when it leaves the tree: a container dropped it (a
// Repeater delegate, a Loader page; Element::dropped(), also when a variable still holds it: `playing` turns false,
// the position stays) or Lua collected its table. And when the Lua state closed (a hot reload, where the audio
// feature's newState hook has already stopped every voice). One never put in a tree is never dropped: a headless
// player a script keeps to control plays until it's stopped or collected. A sound is loaded through the audio feature's
// Lua part (the loader it registers, audioPlayerLoader), which keeps a resource's loaded once per Lua state, shared with
// playSound; a file's is the player's own, released with its source.
export module imlui.features.audio.player;

import std;

import imgui;
import lua;
import imlui.features.audio.mixer;
import imlui.features.audio.service;
import imlui.features.audio.transport;
import imlui.lua.errors;
import imlui.runtime.clock;
import imlui.runtime.frame_request;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.lua_convert;
import imlui.types.type_builder;
import imlui.ui.enum_names;

export namespace imlui::audio {

/// Where the audio feature's Lua part leaves its sound loader in the registry (audioPlayerLoader): a function
/// (base, name, stream) -> sound id, whether it is shared | nil, message.
inline constexpr const char* playerLoaderKey = "imlui.audio.playerLoader";

/// A sound as an element.
///
/// Props:   source = "" (positional; a resource name, relative ones resolved against the creating script's folder, or a
///          full path of a file), stream = unset (true: decoded as it plays; false: at load; unset: by its length),
///          playbackRate = 1 (0.25 to 4), loop = false, autoplay = false, controls = false
/// Two-way: playing, position (seconds; a write seeks), volume = 1, muted = false (the transport's)
/// Read-only: status ("empty", "loading", "ready", "error"), duration (seconds, 0 while unknown)
/// Raw:     __base (the creating script)
/// Signals: onEnded(self), onError(self, message)
class AudioPlayer final : public Element {
public:
    enum class Status { Empty, Loading, Ready, Error };

    static void declare(TypeBuilder<AudioPlayer>& type);

    AudioPlayer();

    void render(Frame& frame) override;
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;
    void tick(double now) override;
    void dropped() override;
    void destroyed() override;

    [[nodiscard]] const std::string& source() const;
    void setSource(std::string source);
    [[nodiscard]] std::optional<bool> stream() const;
    void setStream(std::optional<bool> stream);
    [[nodiscard]] double volume() const;
    void setVolume(double volume);
    [[nodiscard]] bool muted() const { return m_muted; }
    void setMuted(bool muted);
    [[nodiscard]] double playbackRate() const { return m_playbackRate; }
    void setPlaybackRate(double rate);
    [[nodiscard]] bool loop() const;
    void setLoop(bool loop);
    [[nodiscard]] bool autoplay() const;
    void setAutoplay(bool autoplay);
    [[nodiscard]] bool controls() const;
    void setControls(bool controls);
    [[nodiscard]] bool playing() const;
    void setPlaying(bool playing);
    [[nodiscard]] double position() const;
    /// Seeks there (clamped to the sound), now or when it next plays.
    void setPosition(double seconds);
    [[nodiscard]] double duration() const;
    [[nodiscard]] Status status() const;

    void play();
    void pause();
    void stop();

private:
    /// The element's own field `name` as a string, or `otherwise`.
    [[nodiscard]] std::string rawString(const char* name, std::string_view otherwise) const;
    /// Loads `source` (the old voice stops), when it or `stream` changed, or to try again one that failed.
    void load();
    /// `source` can't be played: `status` says so, `playing` turns false, and onError has why (a script error without
    /// a handler).
    void fail(const std::string& message);
    /// Lets the sound go, when it is the player's own.
    void releaseSound();
    /// Makes the voice follow the properties: starts, pauses or resumes it, seeks, notices its end, reads its position
    /// (at most every pollInterval) and asks for the next frame while it plays.
    void update(double now);
    /// The voice ended by itself: playing turns false, the position goes back to 0, onEnded.
    void ended();
    /// Starts a voice at `position`. False when it can't (no output device is no error: the log says why).
    bool start();
    void stopVoice();
    /// Whether the voice should be playing: `playing`, unless it ended while `playing` is a function binding that
    /// still returns true.
    [[nodiscard]] bool wantsToPlay() const;
    [[nodiscard]] bool playingIsFunction() const;
    void setPlayingFromHere(bool playing);
    void setPositionFromHere(double seconds);
    void setDuration(double seconds);
    void setStatus(Status status);
    /// `volume` as the mixer takes it: not negative, 1 for one that isn't a number; 0 while muted.
    [[nodiscard]] float gain() const;

    std::string m_source;
    std::optional<bool> m_stream;
    double m_volume = 1.0;
    bool m_muted = false;
    double m_playbackRate = 1.0;
    bool m_loop = false;
    bool m_autoplay = false;
    bool m_controls = false;
    bool m_playing = false;
    double m_position = 0.0;
    double m_duration = 0.0;
    Status m_status = Status::Empty;

    bool m_ticked = false;
    bool m_sourceChanged = false;
    SoundId m_sound = 0;
    bool m_ownsSound = false;           ///< nobody else has it: a file's
    VoiceId m_voice = 0;
    bool m_paused = false;              ///< the voice is paused (what we asked: the mixer applies it later)
    bool m_seekPending = false;         ///< `position` was set: seek there
    std::optional<double> m_seekStale;  ///< the voice's position when it sought: ignored until the seek shows
    bool m_stoppedUnderBinding = false; ///< ended while `playing` is a function binding that returned true
    double m_nextPoll = 0.0;            ///< the app clock time the position is read again
};

} // namespace imlui::audio

template <>
struct imlui::EnumNames<imlui::audio::AudioPlayer::Status> {
    static constexpr std::string_view name = "AudioPlayerStatus";
    static constexpr std::string_view doc =
        "Where an AudioPlayer is: empty (no source), loading (until its first frame), ready or error.";
    static constexpr std::pair<imlui::audio::AudioPlayer::Status, std::string_view> values[] = {
        {imlui::audio::AudioPlayer::Status::Empty, "empty"},
        {imlui::audio::AudioPlayer::Status::Loading, "loading"},
        {imlui::audio::AudioPlayer::Status::Ready, "ready"},
        {imlui::audio::AudioPlayer::Status::Error, "error"},
    };
};

module :private;

namespace imlui::audio {

namespace {

/// How often a playing player reads its position (and asks for a frame): enough for a slider and a time label.
constexpr double pollInterval = 1.0 / 15.0;

/// The base a relative source resolves against without `__base` (an element made outside a script).
constexpr std::string_view defaultBase = "app:/";

} // namespace

void AudioPlayer::declare(TypeBuilder<AudioPlayer>& type) {
    type.doc("A sound as an element: `playing`, `position` and `volume` are properties that bindings follow "
             "and set. Headless by default (it takes no space); `controls = true` draws a transport from the skin's "
             "own controls (play / pause, the time, a position slider). It plays whether or not it is rendered (a "
             "hidden page), and stops when it leaves the tree (its container drops it: `playing` turns false, also "
             "when a variable still holds it) or the script reloads. One never put in a tree plays until stopped.\n"
             "`AudioPlayer { \"music/track.ogg\" }` sets `source`.")
        .property("source", &AudioPlayer::source, &AudioPlayer::setSource)
        .doc("A sound file (WAV, Ogg Vorbis, MP3 or FLAC): a resource name (`\"app:/music/track.ogg\"`, or relative to "
             "the folder of the script that created the player) or the full path of a file (`\"C:/music/track.ogg\"`). "
             "The positional value. A change stops the old sound; `\"\"`: none.")
        .property("stream", &AudioPlayer::stream, &AudioPlayer::setStream)
        .doc("`true` decodes as it plays (long music), `false` all at load; unset: by its length, like `playSound`.")
        .property("volume", &AudioPlayer::volume, &AudioPlayer::setVolume)
        .doc("**Two-way** (the transport's slider sets it). The gain, `1` (default) as recorded, `0` silent; more than 1 "
             "amplifies. Not negative.")
        .property("muted", &AudioPlayer::muted, &AudioPlayer::setMuted)
        .doc("**Two-way** (the transport's button sets it). Silent, keeping `volume` (`false`).")
        .property("playbackRate", &AudioPlayer::playbackRate, &AudioPlayer::setPlaybackRate)
        .doc("How fast it plays, `1` (default) as recorded: `2` twice as fast, `0.5` half. The pitch stays. Held to "
             "`0.25` to `4`. `position` and `duration` stay the sound's own seconds.")
        .property("loop", &AudioPlayer::loop, &AudioPlayer::setLoop)
        .doc("Starts over at the end instead of ending (`false`). A looping player never sends `onEnded`.")
        .property("autoplay", &AudioPlayer::autoplay, &AudioPlayer::setAutoplay)
        .doc("Starts playing as soon as its sound is loaded (`false`), and again whenever `source` changes.")
        .property("controls", &AudioPlayer::controls, &AudioPlayer::setControls)
        .doc("Draws a transport: a play / pause button, the time played, a position slider, the length, a mute button "
             "and, where it is wide enough, a volume slider, from the skin's own controls (`false`: headless, no space "
             "taken). After an error its button tries again. Natural width 320dp; `width` sets it.")
        .property("playing", &AudioPlayer::playing, &AudioPlayer::setPlaying)
        .doc("**Two-way.** Whether it plays: set it to play or pause. It turns `false` when the sound ends (with "
             "`onEnded`), when its file can't be played (set it again to try again) or when there is no output "
             "device.")
        .property("position", &AudioPlayer::position, &AudioPlayer::setPosition)
        .animatable(false)
        .doc("**Two-way.** Seconds played, read about 15 times a second while playing; setting it seeks (clamped to "
             "the sound). Back to `0` at the end. `Slider { value = bind(player, \"position\"), max = bind(player, "
             "\"duration\") }` is a seek bar.")
        .property("duration", &AudioPlayer::duration)
        .doc("Read-only: the sound's length in seconds, `0` without a sound (or while a stream's length is unknown).")
        .property("status", &AudioPlayer::status)
        .doc("Read-only: `\"empty\"` (no source), `\"loading\"` (until the frame after its `source` was set), "
             "`\"ready\"` or `\"error\"`.")
        .defaultProperty("source")
        .method("play", &AudioPlayer::play)
        .doc("`playing = true`. After a file that couldn't be loaded it tries again.")
        .method("pause", &AudioPlayer::pause)
        .doc("`playing = false`, keeping the position.")
        .method("stop", &AudioPlayer::stop)
        .doc("Stops and goes back to the start: `playing = false`, `position = 0`. No `onEnded`.")
        .signal<>("onEnded")
        .doc("Called when the sound played to its end (not after `stop()`, a pause or a `source` change).")
        .signal<std::string>("onError", {"message"})
        .doc("Called when the sound can't be played: the file is missing, damaged or of a kind there is no decoder for. "
             "Without a handler the message is reported as a script error.");
}

AudioPlayer::AudioPlayer() { setTicking(true); }

void AudioPlayer::dropped() {
    if (!m_voice && !wantsToPlay()) return;
    // Where it was: playing again starts there.
    if (m_voice && !m_seekPending && !m_seekStale)
        if (const auto info = voiceInfo(m_voice)) setPositionFromHere(info->position);
    stopVoice();
    setPlayingFromHere(false);
}

void AudioPlayer::destroyed() {
    stopVoice();
    releaseSound();
    setTicking(false);
}

void AudioPlayer::tick(double now) {
    if (m_status == Status::Error && wantsToPlay()) m_sourceChanged = true; // played again: another try
    if (m_sourceChanged) load();
    // The Lua part took a source it was made with for one that loads: it was a binding to none, or is gone.
    if (!std::exchange(m_ticked, true) && m_status == Status::Empty && rawString("status", "") != "empty")
        notify("status");
    update(now);
}

std::string AudioPlayer::rawString(const char* name, std::string_view otherwise) const {
    std::string value{otherwise};
    lua::State* state = luaState();
    if (!state || !pushSelf()) return value;
    if (lua::getfield(state, -1, name) == lua::Type::String) value = lua::tostring(state, -1);
    lua::pop(state, 2);
    return value;
}

void AudioPlayer::releaseSound() {
    if (m_ownsSound) release(m_sound);
    m_ownsSound = false;
    m_sound = 0;
}

void AudioPlayer::load() {
    m_sourceChanged = false;
    stopVoice();
    releaseSound();
    if (m_status == Status::Error) m_stoppedUnderBinding = false; // it stopped for what failed
    m_seekPending = false;
    m_seekStale.reset();
    setPositionFromHere(0.0);
    setDuration(0.0);
    lua::State* state = luaState();
    if (m_source.empty() || !state) {
        setStatus(Status::Empty);
        return;
    }
    const std::string base = rawString("__base", defaultBase);
    const int top = lua::gettop(state);
    if (lua::getfield(state, lua::registryIndex, playerLoaderKey) != lua::Type::Function) {
        lua::settop(state, top);
        fail("the audio feature's Lua part didn't load");
        return;
    }
    lua::pushstring(state, base);
    lua::pushstring(state, m_source);
    if (m_stream)
        lua::pushboolean(state, *m_stream);
    else
        lua::pushnil(state);
    if (lua::pcall(state, 3, 2, 0) != 0) {
        const std::string message{lua::tostring(state, -1)};
        lua::settop(state, top);
        fail(message);
        return;
    }
    if (!lua::isinteger(state, -2)) {
        const std::string message = lua::type(state, -1) == lua::Type::String ? std::string{lua::tostring(state, -1)}
                                                                               : std::string{"can't load " + m_source};
        lua::settop(state, top);
        fail(message);
        return;
    }
    m_sound = static_cast<SoundId>(lua::tointeger(state, -2));
    m_ownsSound = !lua::toboolean(state, -1);
    lua::settop(state, top);
    if (const auto info = soundInfo(m_sound); info && info->duration) setDuration(*info->duration);
    setStatus(Status::Ready);
    if (m_autoplay && !m_playing) setPlayingFromHere(true);
}

void AudioPlayer::fail(const std::string& message) {
    setStatus(Status::Error);
    setPlayingFromHere(false);
    if (!emit("onError", message)) luaui::reportError("AudioPlayer: " + message);
}

bool AudioPlayer::start() {
    Mixer::PlayOptions options;
    options.gain = gain();
    options.loop = m_loop;
    options.rate = m_playbackRate;
    const auto voice = audio::play(m_sound, options);
    if (!voice) {
        if (voice.error() == "no audio output device")
            setPlayingFromHere(false);
        else
            fail(voice.error());
        return false;
    }
    m_voice = *voice;
    m_paused = false;
    m_seekStale.reset();
    if (m_position > 0.0 && (m_duration <= 0.0 || m_position < m_duration)) {
        seek(m_voice, m_position);
        m_seekStale = 0.0;
    } else if (m_position > 0.0) {
        setPositionFromHere(0.0); // played to the end before: from the start
    }
    return true;
}

void AudioPlayer::update(double now) {
    if (m_voice) {
        const auto info = voiceInfo(m_voice);
        if (!info || !info->playing) {
            ended();
            return;
        }
    }
    if (m_seekPending) {
        // Set from Lua as it came: clamped here, and written back when that changed it.
        const double end = m_duration > 0.0 ? m_duration : std::numeric_limits<double>::max();
        setPositionFromHere(std::isfinite(m_position) ? std::clamp(m_position, 0.0, end) : 0.0);
    }
    const bool want = wantsToPlay() && m_status == Status::Ready;
    if (want && !m_voice) {
        m_seekPending = false; // start() seeks to `position`
        if (!start()) return;
        m_nextPoll = now + pollInterval;
    } else if (want && m_paused) {
        resume(m_voice);
        m_paused = false;
        m_nextPoll = now + pollInterval;
    } else if (!want && m_voice && !m_paused) {
        audio::pause(m_voice);
        m_paused = true;
        // Where it stopped: no more reads until it plays again.
        if (const auto info = voiceInfo(m_voice); info && !m_seekPending && !m_seekStale)
            setPositionFromHere(info->position);
    }
    if (m_seekPending) {
        m_seekPending = false;
        if (m_voice) {
            const auto info = voiceInfo(m_voice);
            m_seekStale = info ? std::optional<double>{info->position} : std::nullopt;
            seek(m_voice, m_position);
            m_nextPoll = now + pollInterval;
        }
    }
    if (!m_voice || m_paused) return; // nothing moves: no frames
    if (now >= m_nextPoll) {
        m_nextPoll = now + pollInterval;
        if (const auto info = voiceInfo(m_voice)) {
            if (info->duration && *info->duration != m_duration) setDuration(*info->duration);
            if (m_seekStale && info->position == *m_seekStale) {
                // The mixer hasn't applied the seek yet: keep the position that was asked for.
            } else {
                m_seekStale.reset();
                setPositionFromHere(info->position);
            }
        }
    }
    requestFrameAfter(m_nextPoll - now);
}

void AudioPlayer::ended() {
    m_voice = 0;
    m_paused = false;
    m_seekStale.reset();
    setPositionFromHere(0.0);
    setPlayingFromHere(false);
    emit("onEnded");
}

void AudioPlayer::stopVoice() {
    if (m_voice) audio::stop(m_voice, 0.0f);
    m_voice = 0;
    m_paused = false;
}

bool AudioPlayer::wantsToPlay() const { return m_playing && !m_stoppedUnderBinding; }

bool AudioPlayer::playingIsFunction() const {
    lua::State* state = luaState();
    if (!state || !pushSelf()) return false;
    const bool function = lua::getfield(state, -1, "playing") == lua::Type::Function;
    lua::pop(state, 2);
    return function;
}

void AudioPlayer::setPlayingFromHere(bool playing) {
    if (playing == wantsToPlay()) return;
    if (!playing && m_playing && playingIsFunction()) {
        // The function returns its own value at every sync: remember the stop until it returns false.
        m_stoppedUnderBinding = true;
        emit("onPlayingChanged", false);
        return;
    }
    m_stoppedUnderBinding = false;
    m_playing = playing;
    notify("playing");
}

void AudioPlayer::setPositionFromHere(double seconds) {
    if (seconds == m_position) return;
    m_position = seconds;
    notify("position");
}

void AudioPlayer::setDuration(double seconds) {
    if (seconds == m_duration) return;
    m_duration = seconds;
    notify("duration");
}

void AudioPlayer::setStatus(Status status) {
    if (status == m_status) return;
    m_status = status;
    notify("status");
}

void AudioPlayer::render(Frame& frame) {
    if (!m_controls) {
        ImGui::Dummy({0.0f, 0.0f});
        return;
    }
    const TransportState s{.playing = wantsToPlay(),
                           .position = m_position,
                           .duration = m_duration,
                           .enabled = m_status == Status::Ready || m_status == Status::Error,
                           .seekable = m_status == Status::Ready,
                           .volume = m_volume,
                           .muted = m_muted,
                           .characters = frame.characters()};
    const TransportResult r = transport("##transport", s, frame.resolvedWidth(transportNaturalWidth()), &frame);
    if (r.muted && *r.muted != m_muted) {
        setMuted(*r.muted);
        notify("muted");
    }
    if (r.volume && *r.volume != m_volume) {
        setVolume(*r.volume);
        notify("volume");
    }
    if (!r.toggled && !r.seekTo) return;
    if (r.seekTo) {
        m_position = *r.seekTo;
        m_seekPending = true;
        notify("position");
    }
    if (r.toggled) setPlayingFromHere(!wantsToPlay());
    update(clockTime());
}

std::optional<ImVec2> AudioPlayer::intrinsicSize(const Frame& frame, float maxWidth) {
    if (!m_controls) return ImVec2{0.0f, 0.0f};
    return transportSize(frame.widthIn(maxWidth, transportNaturalWidth()));
}

void AudioPlayer::play() { setPlayingFromHere(true); }
void AudioPlayer::pause() { setPlayingFromHere(false); }
void AudioPlayer::stop() {
    stopVoice();
    m_seekPending = false;
    m_seekStale.reset();
    setPlayingFromHere(false);
    setPositionFromHere(0.0);
}

const std::string& AudioPlayer::source() const { return m_source; }
void AudioPlayer::setSource(std::string source) {
    if (source == m_source) return;
    m_source = std::move(source);
    m_sourceChanged = true;
}
std::optional<bool> AudioPlayer::stream() const { return m_stream; }
void AudioPlayer::setStream(std::optional<bool> stream) {
    if (stream == m_stream) return;
    m_stream = stream;
    m_sourceChanged = true;
}
double AudioPlayer::volume() const { return m_volume; }
void AudioPlayer::setVolume(double volume) {
    m_volume = volume;
    if (m_voice) fade(m_voice, gain(), 0.0f);
}
void AudioPlayer::setMuted(bool muted) {
    m_muted = muted;
    if (m_voice) fade(m_voice, gain(), 0.0f);
}
void AudioPlayer::setPlaybackRate(double rate) {
    if (rate == m_playbackRate) return;
    m_playbackRate = rate;
    if (m_voice) setRate(m_voice, rate);
}
float AudioPlayer::gain() const {
    if (m_muted) return 0.0f;
    return std::isfinite(m_volume) ? static_cast<float>(std::max(0.0, m_volume)) : 1.0f;
}
bool AudioPlayer::loop() const { return m_loop; }
void AudioPlayer::setLoop(bool loop) {
    m_loop = loop;
    if (m_voice) audio::setLoop(m_voice, loop);
}
bool AudioPlayer::autoplay() const { return m_autoplay; }
void AudioPlayer::setAutoplay(bool autoplay) { m_autoplay = autoplay; }
bool AudioPlayer::controls() const { return m_controls; }
void AudioPlayer::setControls(bool controls) { m_controls = controls; }
bool AudioPlayer::playing() const { return m_playing; }
void AudioPlayer::setPlaying(bool playing) {
    if (!playing) m_stoppedUnderBinding = false;
    m_playing = playing;
}
double AudioPlayer::position() const { return m_position; }
void AudioPlayer::setPosition(double seconds) {
    m_position = seconds; // clamped by update(), which writes it back
    m_seekPending = true;
}
double AudioPlayer::duration() const { return m_duration; }
AudioPlayer::Status AudioPlayer::status() const { return m_status; }

} // namespace imlui::audio
