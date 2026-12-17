// The twemoji feature as an add-on (imlui.features.linked): what a program that links it (the CMake target
// imlui_feature_twemoji, named by imlui_add_app's FEATURES or imlui_set_features: `twemoji`) lists in its generated
// linkedFeatures(): its files (Twemoji.Mozilla.ttf and its license at imlui:/fonts/) and that font as the first emoji
// font (LinkedFeature::emojiFont), before the system's. No Lua names. Declarations only: linked.cpp defines them in the
// target that holds the feature's files, as a skin's linked.cpp does.
export module imlui.features.twemoji.linked;

import std;

import imlui.features.linked;
import imlui.resources;
import imlui.resources.package;

export namespace imlui::twemoji {

/// The feature's files: the font and its license (resources.lua).
[[nodiscard]] std::vector<ResourcePackage> packages();
/// Mounts those files (their source folder in a dev build, the embedded copy or the archive otherwise).
void mount(Resources& resources);

/// Twemoji in a program's list of linked features.
inline constexpr LinkedFeature linkedFeature{
    .name = "twemoji",
    .permissions = {},
    .packages = &packages,
    .mount = &mount,
    .luaPart = false,
    .emojiFont = "imlui:/fonts/Twemoji.Mozilla.ttf",
};

} // namespace imlui::twemoji
