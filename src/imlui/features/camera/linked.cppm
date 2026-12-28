// The camera feature as an add-on (imlui.features.linked): what a program that links it (the CMake target
// imlui_feature_camera, named by imlui_add_app's FEATURES or imlui_set_features: `camera`, which brings `video` and
// `audio`) lists in its generated linkedFeatures(): the Camera element registered with the program's types, the DSL's
// `Camera`, `cameras` and `onCamerasChanged` (its Lua part), and the cameras turned off in the background and at the
// program's end. Declarations only: linked.cpp defines them in the target that holds the feature's files, as a skin's
// linked.cpp does.
export module imlui.features.camera.linked;

import std;

import imlui.features.camera.lua_functions;
import imlui.features.linked;
import imlui.resources;
import imlui.resources.package;
import imlui.types.registry;

export namespace imlui::camera {

/// Registers Camera.
void registerTypes(TypeRegistry& types);
void newStateHook();
void foregroundHook(bool on);
/// Engine::run ends: the cameras' threads too.
void shutdownHook();
/// The feature's files: its Lua part (imlui:/imlui/_features/camera.lua) and its editor definitions
/// (imlui:/definitions/features/camera.lua), from resources.lua.
[[nodiscard]] std::vector<ResourcePackage> packages();
/// Mounts those files (their source folder in a dev build, the embedded copy or the archive otherwise).
void mount(Resources& resources);

/// Camera in a program's list of linked features.
inline constexpr LinkedFeature linkedFeature{
    .name = "camera",
    .permissions = {}, // `camera` is the core's own name (imlui.runtime.permissions)
    .functions = &luaFunctions,
    .newState = &newStateHook,
    .shutdown = &shutdownHook,
    .packages = &packages,
    .mount = &mount,
    .registerTypes = &registerTypes,
    .sampleElements = R"(Camera { id = "k_Camera", active = false, width = 320, height = 40 },)",
    .foreground = &foregroundHook,
};

} // namespace imlui::camera
