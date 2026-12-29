// The microphone feature's functions in `imlui.native` (imlui.features.linked's FeatureFunction): what its Lua part
// (resources/imlui/_features/microphone.lua: microphones, onMicrophonesChanged) and the UI tests' runner call.
export module imlui.features.microphone.lua_functions;

import std;

import lua;
import imlui.features.linked;
import imlui.features.microphone.backend;
import imlui.features.microphone.microphones;
import imlui.types.lua_convert;

export namespace imlui::microphone {

/// microphoneDevices, microphoneVersion, and for tests microphoneNone.
[[nodiscard]] std::span<const FeatureFunction> luaFunctions();

} // namespace imlui::microphone

// Microphones as microphones() lists them (MicrophoneDevice, resources/definitions/features/microphone.lua).
template <>
struct imlui::LuaFields<imlui::microphone::MicrophoneDevice> {
    using T = imlui::microphone::MicrophoneDevice;
    static constexpr std::string_view name = "MicrophoneDevice";
    static constexpr std::tuple fields{field("id", &T::id), field("name", &T::name), field("default", &T::isDefault)};
};

module :private;

namespace imlui::microphone {

namespace {

// microphoneDevices() -> the list (MicrophoneDevice), or nil while it isn't known: starts to look for microphones.
int devicesFn(lua::State* state) {
    const std::vector<MicrophoneDevice>* const all = microphones();
    if (all)
        LuaConvert<std::vector<MicrophoneDevice>>::push(state, *all);
    else
        lua::pushnil(state);
    return 1;
}

// microphoneVersion() -> how often the list changed; 0 until it is known.
int versionFn(lua::State* state) {
    lua::pushinteger(state, static_cast<lua::Integer>(microphonesVersion()));
    return 1;
}

// microphoneNone(): tests: the system's microphones aren't here, so none is turned on (the UI tests' runner). The made-up
// ones a test's setUp chose are.
int noneFn(lua::State*) {
    usePlatformMicrophones(nullptr);
    return 0;
}

constexpr std::array functions{
    FeatureFunction{.name = "microphoneDevices", .fn = &devicesFn},
    FeatureFunction{.name = "microphoneVersion", .fn = &versionFn},
    FeatureFunction{.name = "microphoneNone", .fn = &noneFn},
};

} // namespace

std::span<const FeatureFunction> luaFunctions() { return functions; }

} // namespace imlui::microphone
