// The video feature as an add-on (imlui.features.linked): what a program that links it (the CMake target
// imlui_feature_video, named by imlui_add_app's FEATURES or imlui_set_features: `video`, which brings `audio`) lists in
// its generated linkedFeatures(): the Video element registered with the program's types, the DSL's `Video` (its Lua
// part), and the end of its decoders' threads with the program's. Declarations only: linked.cpp defines them in the
// target that holds the feature's files, as a skin's linked.cpp does.
export module imlui.features.video.linked;

import std;

import imlui.features.linked;
import imlui.resources;
import imlui.resources.package;
import imlui.types.registry;

export namespace imlui::video {

/// Registers Video.
void registerTypes(TypeRegistry& types);
/// Engine::run ends: the decoders' threads too.
void shutdownHook();
/// The feature's files: its Lua part (imlui:/imlui/_features/video.lua) and its editor definitions
/// (imlui:/definitions/features/video.lua), from resources.lua; and the pictures taken, `picture:/`.
[[nodiscard]] std::vector<ResourcePackage> packages();
/// Mounts those files (their source folder in a dev build, the embedded copy or the archive otherwise).
void mount(Resources& resources);

/// Video in a program's list of linked features.
inline constexpr LinkedFeature linkedFeature{
    .name = "video",
    .permissions = {}, // the camera comes with the Camera element
    .shutdown = &shutdownHook,
    .packages = &packages,
    .mount = &mount,
    .registerTypes = &registerTypes,
    .sampleElements = R"(Video { id = "k_Video", width = 320, height = 40 },)",
};

} // namespace imlui::video
