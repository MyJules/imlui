// The keyhints feature as an add-on (imlui.features.linked): what a program that links it (the CMake target
// imlui_feature_keyhints, named by imlui_add_app's FEATURES or imlui_set_features: `keyhints`) lists in its generated
// linkedFeatures(): the KeyHints element registered with the program's types, the DSL's `KeyHints` (its Lua part) and
// its control for the skin test kit. Its looks for the skins (looks/<skin>.cppm) are targets of their own, linked when
// a program has both (imlui_feature_look). Declarations only: linked.cpp defines them in the target that holds the
// feature's files, as a skin's linked.cpp does.
export module imlui.features.keyhints.linked;

import std;

import imlui.features.linked;
import imlui.resources;
import imlui.resources.package;
import imlui.types.registry;

export namespace imlui::keyhints {

/// Registers KeyHints.
void registerTypes(TypeRegistry& types);
/// A line of hints, for the skin test kit.
[[nodiscard]] std::span<const FeatureControl> controls();
/// The feature's files: its Lua part (imlui:/imlui/_features/keyhints.lua) and its editor definitions
/// (imlui:/definitions/features/keyhints.lua), from resources.lua.
[[nodiscard]] std::vector<ResourcePackage> packages();
/// Mounts those files (their source folder in a dev build, the embedded copy or the archive otherwise).
void mount(Resources& resources);

/// The key hints in a program's list of linked features.
inline constexpr LinkedFeature linkedFeature{
    .name = "keyhints",
    .permissions = {}, // none: a hint line asks the OS for nothing
    .packages = &packages,
    .mount = &mount,
    .registerTypes = &registerTypes,
    .controls = &controls,
    .sampleElements =
        R"(KeyHints { id = "k_KeyHints", model = { { key = "Ctrl+S", hint = "save" }, { key = "Escape", hint = "close" } } },)",
};

} // namespace imlui::keyhints
