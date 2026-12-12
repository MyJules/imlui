// The colorpicker feature as an add-on (imlui.features.linked): what a program that links it (the CMake target
// imlui_feature_colorpicker, named by imlui_add_app's FEATURES or imlui_set_features: `colorpicker`) lists in its
// generated linkedFeatures(): the ColorPicker element registered with the program's types, the DSL's `ColorPicker` (its
// Lua part) and its control for the skin test kit. Its looks for the skins (looks/<skin>.cppm) are targets of their
// own, linked when a program has both (imlui_feature_look). Declarations only: linked.cpp defines them in the target
// that holds the feature's files, as a skin's linked.cpp does.
export module imlui.features.colorpicker.linked;

import std;

import imlui.features.linked;
import imlui.resources;
import imlui.resources.package;
import imlui.types.registry;

export namespace imlui::colorpicker {

/// Registers ColorPicker.
void registerTypes(TypeRegistry& types);
/// The color field, for the skin test kit.
[[nodiscard]] std::span<const FeatureControl> controls();
/// The feature's files: its Lua part (imlui:/imlui/_features/colorpicker.lua) and its editor definitions
/// (imlui:/definitions/features/colorpicker.lua), from resources.lua.
[[nodiscard]] std::vector<ResourcePackage> packages();
/// Mounts those files (their source folder in a dev build, the embedded copy or the archive otherwise).
void mount(Resources& resources);

/// The color picker in a program's list of linked features.
inline constexpr LinkedFeature linkedFeature{
    .name = "colorpicker",
    .permissions = {}, // none: a color picker asks the OS for nothing
    .packages = &packages,
    .mount = &mount,
    .registerTypes = &registerTypes,
    .controls = &controls,
    .sampleElements = R"(ColorPicker { id = "k_ColorPicker", color = "#336699" },)",
};

} // namespace imlui::colorpicker
