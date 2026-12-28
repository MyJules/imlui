// The audio feature as an add-on (imlui.features.linked): what a program that links it (the CMake target
// imlui_feature_audio, named by imlui_add_app's FEATURES or imlui_set_features: `audio`) lists in its generated
// linkedFeatures(), so `imlui.native` gets its functions, the program's types get AudioPlayer and Microphone, the DSL
// runs its part (playSound, AudioPlayer, ui.audio, onAudioDevicesChanged, Microphone, microphones,
// onMicrophonesChanged), the skin test kit draws AudioPlayer's transport and the
// core calls its hooks. Declarations only: linked.cpp defines them in the target that
// holds the feature's files (imlui.embedded.imlui_feature_audio), as a skin's linked.cpp does.
export module imlui.features.audio.linked;

import std;

import imlui.features.audio.lua_functions;
import imlui.features.linked;
import imlui.resources;
import imlui.resources.package;
import imlui.types.registry;

export namespace imlui::audio {

/// A new Lua state: the previous state's voices stop and its sounds are forgotten.
void newStateHook();
/// No microphone is on in the background.
void foregroundHook(bool on);
/// Engine::run ends: the output device closes, and the microphones.
void shutdownHook();
/// Registers AudioPlayer and Microphone.
void registerTypes(TypeRegistry& types);
/// AudioPlayer's transport (`controls = true`), for the skin test kit.
[[nodiscard]] std::span<const FeatureControl> controls();
/// The feature's files: its Lua part (imlui:/imlui/_features/audio.lua) and its editor definitions
/// (imlui:/definitions/features/audio.lua), from resources.lua.
[[nodiscard]] std::vector<ResourcePackage> packages();
/// Mounts those files (their source folder in a dev build, the embedded copy or the archive otherwise).
void mount(Resources& resources);

/// Audio in a program's list of linked features.
inline constexpr LinkedFeature linkedFeature{
    .name = "audio",
    .permissions = {}, // `microphone` is the core's own name (imlui.runtime.permissions)
    .functions = &luaFunctions,
    .newState = &newStateHook,
    .shutdown = &shutdownHook,
    .packages = &packages,
    .mount = &mount,
    .registerTypes = &registerTypes,
    .controls = &controls,
    .sampleElements = R"(AudioPlayer { id = "k_AudioPlayer", controls = true },
        Microphone { id = "k_Microphone", active = false },)",
    .foreground = &foregroundHook,
};

} // namespace imlui::audio
