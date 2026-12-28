// The audio feature's functions in `imlui.native` (imlui.features.linked's FeatureFunction): what its Lua part
// (resources/imlui/_features/audio.lua: playSound, the sound handles, ui.audio, onAudioDevicesChanged, microphones) and the tests
// call. Added to every Lua state's `imlui.native` when the program links the feature. A bad argument is a Lua error
// here; what can fail for other reasons (a file that isn't a sound, no output device) returns nil and a message, which
// the Lua part raises or passes on.
export module imlui.features.audio.lua_functions;

import std;

import lua;
import imlui.features.audio.files;
import imlui.features.audio.microphone_backend;
import imlui.features.audio.microphones;
import imlui.features.audio.mixer;
import imlui.features.audio.player;
import imlui.features.audio.service;
import imlui.features.linked;
import imlui.types.lua_convert;

export namespace imlui::audio {

/// audioLoad, audioIsPath, audioLoadFile, audioSoundInfo, audioRelease, audioPlay, audioVoice, audioVoiceInfo,
/// audioTakeEnded, audioMasterGain, audioOutputs, audioOutput, audioSetOutput, audioDevicesChanged, audioWatchDevices,
/// audioPlayerLoader, microphoneDevices, microphoneVersion, and for tests audioOffline, audioRenderOffline,
/// audioFollowClock, audioNullBackend, microphoneNone.
[[nodiscard]] std::span<const FeatureFunction> luaFunctions();

} // namespace imlui::audio

// Microphones as microphones() lists them (MicrophoneDevice, resources/definitions/features/audio.lua).
template <>
struct imlui::LuaFields<imlui::audio::MicrophoneDevice> {
    using T = imlui::audio::MicrophoneDevice;
    static constexpr std::string_view name = "MicrophoneDevice";
    static constexpr std::tuple fields{field("id", &T::id), field("name", &T::name), field("default", &T::isDefault)};
};

module :private;

namespace imlui::audio {

namespace {

int pushFailure(lua::State* state, std::string_view message) {
    lua::pushnil(state);
    lua::pushstring(state, message);
    return 2;
}

std::uint64_t idArg(lua::State* state, int idx, const char* fn) {
    if (!lua::isinteger(state, idx) || lua::tointeger(state, idx) < 1)
        lua::error(state, std::format("{}: an id expected (a positive integer), got {}", fn, lua::typeName(state, idx)));
    return static_cast<std::uint64_t>(lua::tointeger(state, idx));
}

float numberArg(lua::State* state, int idx, const char* fn, const char* what, float fallback) {
    if (lua::isnoneornil(state, idx)) return fallback;
    if (!lua::isnumber(state, idx))
        lua::error(state, std::format("{}: `{}` must be a number, got {}", fn, what, lua::typeName(state, idx)));
    const auto n = static_cast<float>(lua::tonumber(state, idx));
    if (!std::isfinite(n)) lua::error(state, std::format("{}: `{}` must be finite", fn, what));
    return n;
}

void pushOptional(lua::State* state, std::optional<double> v) {
    if (v)
        lua::pushnumber(state, *v);
    else
        lua::pushnil(state);
}

int pushLoaded(lua::State* state, const std::expected<SoundId, std::string>& id) {
    if (!id) return pushFailure(state, id.error());
    lua::pushinteger(state, static_cast<lua::Integer>(*id));
    return 1;
}

std::optional<bool> streamArg(lua::State* state, int idx) {
    if (lua::isnoneornil(state, idx)) return std::nullopt;
    return lua::toboolean(state, idx);
}

// audioLoad(bytes, name, stream?) -> id | nil, message
int loadFn(lua::State* state) {
    if (lua::type(state, 1) != lua::Type::String) lua::error(state, "audioLoad: the file's bytes expected");
    const std::string_view bytes = lua::tostring(state, 1);
    const std::string_view name = lua::type(state, 2) == lua::Type::String ? lua::tostring(state, 2) : "?";
    // Copied as a range: memcpy into an empty vector (audioLoad("")) passed its data(), null, which glibc declares
    // nonnull.
    const auto raw = std::as_bytes(std::span{bytes});
    std::vector<std::byte> data(raw.begin(), raw.end());
    return pushLoaded(state, load(std::move(data), name, streamArg(state, 3)));
}

// audioIsPath(name) -> whether it is a file's full path, not a resource's name
int isPathFn(lua::State* state) {
    lua::pushboolean(state, lua::type(state, 1) == lua::Type::String && isFullPath(lua::tostring(state, 1)));
    return 1;
}

// audioLoadFile(path, stream?) -> id | nil, message: a file of the disk's.
int loadFileFn(lua::State* state) {
    if (lua::type(state, 1) != lua::Type::String) lua::error(state, "audioLoadFile: a file's path expected");
    const std::string_view name = lua::tostring(state, 1);
    const auto path = filePath(name);
    if (!path) return pushFailure(state, "a sound's path that isn't valid UTF-8");
    auto bytes = readSoundFile(*path);
    if (!bytes) return pushFailure(state, std::format("sound '{}': {}", name, bytes.error()));
    return pushLoaded(state, load(std::move(*bytes), name, streamArg(state, 2)));
}

// audioSoundInfo(id) -> duration | nil, streamed (nothing for an unknown id)
int soundInfoFn(lua::State* state) {
    const auto info = soundInfo(idArg(state, 1, "audioSoundInfo"));
    if (!info) return 0;
    pushOptional(state, info->duration);
    lua::pushboolean(state, info->streamed);
    return 2;
}

int releaseFn(lua::State* state) {
    release(idArg(state, 1, "audioRelease"));
    return 0;
}

// audioPlay(sound, volume, pan, loop, paused, fadeIn) -> voice | nil, message
int playFn(lua::State* state) {
    const SoundId sound = idArg(state, 1, "audioPlay");
    Mixer::PlayOptions options;
    options.gain = numberArg(state, 2, "playSound", "volume", 1);
    options.pan = numberArg(state, 3, "playSound", "pan", 0);
    options.loop = lua::toboolean(state, 4);
    options.paused = lua::toboolean(state, 5);
    options.fadeIn = numberArg(state, 6, "playSound", "fadeIn", 0);
    if (options.gain < 0) lua::error(state, "playSound: `volume` must not be negative");
    if (options.pan < -1 || options.pan > 1) lua::error(state, "playSound: `pan` must be from -1 to 1");
    const auto voice = play(sound, options);
    if (!voice) return pushFailure(state, voice.error());
    lua::pushinteger(state, static_cast<lua::Integer>(*voice));
    return 1;
}

// audioVoice(voice, op, a?, b?): op is stop (a: fade seconds), pause, resume, fade (a: to, b: seconds), pan (a),
// loop (a: boolean), seek (a: seconds).
int voiceFn(lua::State* state) {
    const VoiceId voice = idArg(state, 1, "audioVoice");
    if (lua::type(state, 2) != lua::Type::String) lua::error(state, "audioVoice: an operation expected");
    const std::string_view op = lua::tostring(state, 2);
    if (op == "stop") {
        const float seconds = numberArg(state, 3, "stop", "seconds", 0);
        stop(voice, std::max(0.f, seconds));
    } else if (op == "pause") {
        pause(voice);
    } else if (op == "resume") {
        resume(voice);
    } else if (op == "fade") {
        const float to = numberArg(state, 3, "fade", "volume", 1);
        const float seconds = numberArg(state, 4, "fade", "seconds", 0);
        if (to < 0) lua::error(state, "fade: the volume must not be negative");
        fade(voice, to, std::max(0.f, seconds));
    } else if (op == "pan") {
        const float pan = numberArg(state, 3, "pan", "pan", 0);
        if (pan < -1 || pan > 1) lua::error(state, "pan: from -1 to 1");
        setPan(voice, pan);
    } else if (op == "loop") {
        setLoop(voice, lua::toboolean(state, 3));
    } else if (op == "seek") {
        seek(voice, static_cast<double>(std::max(0.f, numberArg(state, 3, "seek", "seconds", 0))));
    } else {
        lua::error(state, std::format("audioVoice: unknown operation '{}'", op));
    }
    return 0;
}

// audioVoiceInfo(voice) -> playing, paused, position, duration | nil, volume (nothing once forgotten)
int voiceInfoFn(lua::State* state) {
    const auto info = voiceInfo(idArg(state, 1, "audioVoiceInfo"));
    if (!info) return 0;
    lua::pushboolean(state, info->playing);
    lua::pushboolean(state, info->paused);
    lua::pushnumber(state, info->position);
    pushOptional(state, info->duration);
    lua::pushnumber(state, static_cast<lua::Number>(info->gain));
    return 5;
}

// audioTakeEnded() -> { voice, ... } | nil: the voices that ended since the last call.
int takeEndedFn(lua::State* state) {
    const auto ended = takeEnded();
    if (ended.empty()) return 0;
    lua::createtable(state, static_cast<int>(ended.size()), 0);
    lua::Integer i = 0;
    for (const VoiceId id : ended) {
        lua::pushinteger(state, static_cast<lua::Integer>(id));
        lua::rawseti(state, -2, ++i);
    }
    return 1;
}

// audioMasterGain(gain?) -> gain
int masterGainFn(lua::State* state) {
    if (!lua::isnoneornil(state, 1)) {
        const float gain = numberArg(state, 1, "audio.volume", "volume", 1);
        if (gain < 0) lua::error(state, "audio.volume must not be negative");
        setMasterGain(gain);
    }
    lua::pushnumber(state, static_cast<lua::Number>(masterGain()));
    return 1;
}

void pushOutput(lua::State* state, const Output& o) {
    lua::createtable(state, 0, 3);
    lua::pushinteger(state, static_cast<lua::Integer>(o.id));
    lua::setfield(state, -2, "id");
    lua::pushstring(state, o.name);
    lua::setfield(state, -2, "name");
    lua::pushboolean(state, o.isDefault);
    lua::setfield(state, -2, "default");
}

// audioOutputs() -> { { id, name, default }, ... }
int outputsFn(lua::State* state) {
    const auto list = outputs();
    lua::createtable(state, static_cast<int>(list.size()), 0);
    lua::Integer i = 0;
    for (const Output& o : list) {
        pushOutput(state, o);
        lua::rawseti(state, -2, ++i);
    }
    return 1;
}

// audioOutput() -> { id, name, default } | nil (the system's default)
int outputFn(lua::State* state) {
    const auto o = output();
    if (!o) return 0;
    pushOutput(state, *o);
    return 1;
}

// audioSetOutput(id | nil) -> true | nil, message
int setOutputFn(lua::State* state) {
    std::optional<std::uint32_t> id;
    if (!lua::isnoneornil(state, 1)) {
        if (!lua::isinteger(state, 1)) lua::error(state, "audio.output: an output's id or nil expected");
        id = static_cast<std::uint32_t>(lua::tointeger(state, 1));
    }
    const auto r = setOutput(id);
    if (!r) return pushFailure(state, r.error());
    lua::pushboolean(state, true);
    return 1;
}

int devicesChangedFn(lua::State* state) {
    lua::pushboolean(state, takeDevicesChanged());
    return 1;
}

// audioWatchDevices(on): reads the device list every two seconds while on (an onAudioDevicesChanged handler exists).
int watchDevicesFn(lua::State* state) {
    watchDevices(lua::toboolean(state, 1));
    return 0;
}

// audioPlayerLoader(fn): the Lua part's sound loader, fn(base, name, stream) -> sound id, shared | nil, message,
// which AudioPlayer calls (kept in the registry under playerLoaderKey, so it goes with the Lua state).
int playerLoaderFn(lua::State* state) {
    if (lua::type(state, 1) != lua::Type::Function) lua::error(state, "audioPlayerLoader: a function expected");
    lua::pushvalue(state, 1);
    lua::setfield(state, lua::registryIndex, playerLoaderKey);
    return 0;
}

// audioNullBackend(on): tests: miniaudio's null backend (a device that consumes in real time, nothing heard).
int nullBackendFn(lua::State* state) {
    useNullBackend(lua::toboolean(state, 1));
    return 0;
}

// audioOffline(on): tests: no device; audioRenderOffline mixes instead.
int offlineFn(lua::State* state) {
    setOffline(lua::toboolean(state, 1));
    return 0;
}

// audioRenderOffline(frames) -> peak left, peak right: tests: mixes `frames` frames, offline.
int renderOfflineFn(lua::State* state) {
    const auto frames = idArg(state, 1, "audioRenderOffline");
    if (frames > 48000 * 60) lua::error(state, "audioRenderOffline: at most a minute");
    const auto samples = renderOffline(static_cast<std::size_t>(frames));
    float left = 0;
    float right = 0;
    for (std::size_t i = 0; i + 1 < samples.size(); i += 2) {
        left = std::max(left, std::abs(samples[i]));
        right = std::max(right, std::abs(samples[i + 1]));
    }
    lua::pushnumber(state, static_cast<lua::Number>(left));
    lua::pushnumber(state, static_cast<lua::Number>(right));
    return 2;
}

// audioFollowClock(): tests: no device, and the app's clock moves the sounds (the UI tests' runner).
int followClockFn(lua::State*) {
    followClock();
    return 0;
}

// microphoneDevices() -> the list (MicrophoneDevice), or nil while it isn't known: starts to look for microphones.
int microphoneDevicesFn(lua::State* state) {
    const std::vector<MicrophoneDevice>* const all = microphones();
    if (all)
        LuaConvert<std::vector<MicrophoneDevice>>::push(state, *all);
    else
        lua::pushnil(state);
    return 1;
}

// microphoneVersion() -> how often the list changed; 0 until it is known.
int microphoneVersionFn(lua::State* state) {
    lua::pushinteger(state, static_cast<lua::Integer>(microphonesVersion()));
    return 1;
}

// microphoneNone(): tests: there are no microphones here, so none is turned on (the UI tests' runner).
int microphoneNoneFn(lua::State*) {
    setMicrophoneBackend(nullptr);
    return 0;
}

constexpr std::array functions{
    FeatureFunction{.name = "audioLoad", .fn = &loadFn},
    FeatureFunction{.name = "audioIsPath", .fn = &isPathFn},
    FeatureFunction{.name = "audioLoadFile", .fn = &loadFileFn},
    FeatureFunction{.name = "audioSoundInfo", .fn = &soundInfoFn},
    FeatureFunction{.name = "audioRelease", .fn = &releaseFn},
    FeatureFunction{.name = "audioPlay", .fn = &playFn},
    FeatureFunction{.name = "audioVoice", .fn = &voiceFn},
    FeatureFunction{.name = "audioVoiceInfo", .fn = &voiceInfoFn},
    FeatureFunction{.name = "audioTakeEnded", .fn = &takeEndedFn},
    FeatureFunction{.name = "audioMasterGain", .fn = &masterGainFn},
    FeatureFunction{.name = "audioOutputs", .fn = &outputsFn},
    FeatureFunction{.name = "audioOutput", .fn = &outputFn},
    FeatureFunction{.name = "audioSetOutput", .fn = &setOutputFn},
    FeatureFunction{.name = "audioDevicesChanged", .fn = &devicesChangedFn},
    FeatureFunction{.name = "audioWatchDevices", .fn = &watchDevicesFn},
    FeatureFunction{.name = "audioPlayerLoader", .fn = &playerLoaderFn},
    FeatureFunction{.name = "audioNullBackend", .fn = &nullBackendFn},
    FeatureFunction{.name = "audioOffline", .fn = &offlineFn},
    FeatureFunction{.name = "audioRenderOffline", .fn = &renderOfflineFn},
    FeatureFunction{.name = "audioFollowClock", .fn = &followClockFn},
    FeatureFunction{.name = "microphoneDevices", .fn = &microphoneDevicesFn},
    FeatureFunction{.name = "microphoneVersion", .fn = &microphoneVersionFn},
    FeatureFunction{.name = "microphoneNone", .fn = &microphoneNoneFn},
};

} // namespace

std::span<const FeatureFunction> luaFunctions() { return functions; }

} // namespace imlui::audio
