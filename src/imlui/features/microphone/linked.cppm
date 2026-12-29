// The microphone feature as an add-on (imlui.features.linked): what a program that links it (the CMake target
// imlui_feature_microphone, named by imlui_add_app's FEATURES or imlui_set_features: `microphone`, which brings
// `audio`) lists in its generated linkedFeatures(): the Microphone element registered with the program's types, the
// DSL's `Microphone`, `microphones` and `onMicrophonesChanged` (its Lua part), and the microphones turned off in the
// background and at the program's end. Declarations only: linked.cpp defines them in the target that holds the
// feature's files, as a skin's linked.cpp does.
export module imlui.features.microphone.linked;

import std;

import imlui.features.linked;
import imlui.features.microphone.lua_functions;
import imlui.resources;
import imlui.resources.package;
import imlui.types.registry;

export namespace imlui::microphone {

/// Registers Microphone.
void registerTypes(TypeRegistry& types);
void newStateHook();
void foregroundHook(bool on);
/// Engine::run ends: the backend's thread too.
void shutdownHook();
/// The feature's files: its Lua part (imlui:/imlui/_features/microphone.lua) and its editor definitions
/// (imlui:/definitions/features/microphone.lua), from resources.lua.
[[nodiscard]] std::vector<ResourcePackage> packages();
/// Mounts those files (their source folder in a dev build, the embedded copy or the archive otherwise).
void mount(Resources& resources);

/// Microphone in a program's list of linked features.
inline constexpr LinkedFeature linkedFeature{
    .name = "microphone",
    .permissions = {}, // `microphone` is the core's own name (imlui.runtime.permissions)
    .functions = &luaFunctions,
    .newState = &newStateHook,
    .shutdown = &shutdownHook,
    .packages = &packages,
    .mount = &mount,
    .registerTypes = &registerTypes,
    .sampleElements = R"(Microphone { id = "k_Microphone", active = false },)",
    .foreground = &foregroundHook,
};

} // namespace imlui::microphone
