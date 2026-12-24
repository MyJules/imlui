// The video feature as an add-on (imlui.features.linked): what a program that links it (the CMake target
// imlui_feature_video, named by imlui_add_app's FEATURES or imlui_set_features: `video`, which brings `audio`) lists in
// its generated linkedFeatures(). No element, no Lua functions and no files yet: an app's C++ imports the modules.
export module imlui.features.video.linked;

import std;

import imlui.features.linked;

export namespace imlui::video {

/// Video in a program's list of linked features.
inline constexpr LinkedFeature linkedFeature{
    .name = "video",
    .permissions = {},
};

} // namespace imlui::video
