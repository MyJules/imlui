// A feature declared as an app declares its own (tests/CMakeLists.txt: imlui_feature(app_style DIR ...) outside imlui's
// source folder, so the app's defaults: the module app_style.feature, the entry ::app_style::linkedFeature). Its part
// of the DSL adds one function, appStyleGreet (its NAMES): a program without the feature gets the "isn't linked" error
// for it, as for imlui's own features. Declarations only: linked.cpp defines them in the target with its files.
export module app_style.feature;

import std;

import imlui.features.linked;
import imlui.resources;
import imlui.resources.package;

export namespace app_style {

/// Its files: its part of the DSL (imlui:/imlui/_features/app_style.lua) and its editor definitions.
[[nodiscard]] std::vector<imlui::ResourcePackage> packages();
/// Mounts those files.
void mount(imlui::Resources& resources);

/// The feature in a program's list of linked features.
inline constexpr imlui::LinkedFeature linkedFeature{
    .name = "app_style",
    .permissions = {},
    .functions = nullptr,
    .newState = nullptr,
    .shutdown = nullptr,
    .appIcon = nullptr,
    .permissionBlocked = nullptr,
    .packages = &packages,
    .mount = &mount,
};

} // namespace app_style
