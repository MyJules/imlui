// The gallery feature as an add-on (imlui.features.linked): what a program that links it (the CMake target
// imlui_feature_gallery, named by imlui_add_app's FEATURES or imlui_set_features: `gallery`) lists in its generated
// linkedFeatures(), so `imlui.native` gets its functions and the DSL runs its part (saveToGallery). Declarations only:
// linked.cpp defines them in the target that holds the feature's files (imlui.embedded.imlui_feature_gallery), as a
// skin's linked.cpp does.
export module imlui.features.gallery.linked;

import std;

import imlui.features.gallery.lua_functions;
import imlui.features.linked;
import imlui.resources;
import imlui.resources.package;

export namespace imlui::gallery {

/// A new Lua state: the last one's injected gallery (native.injectGallery) goes.
void newState();
/// The feature's files: its Lua part (imlui:/imlui/_features/gallery.lua) and its editor definitions
/// (imlui:/definitions/features/gallery.lua), from resources.lua.
[[nodiscard]] std::vector<ResourcePackage> packages();
/// Mounts those files (their source folder in a dev build, the embedded copy or the archive otherwise).
void mount(Resources& resources);

/// The gallery in a program's list of linked features.
inline constexpr LinkedFeature linkedFeature{
    .name = "gallery",
    .permissions = {},
    .functions = &luaFunctions,
    .newState = &newState,
    .packages = &packages,
    .mount = &mount,
};

} // namespace imlui::gallery
