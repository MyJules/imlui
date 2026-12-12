// The docking feature as an add-on (imlui.features.linked): what a program that links it (the CMake target
// imlui_feature_docking, named by imlui_add_app's FEATURES or imlui_set_features: `docking`) lists in its generated
// linkedFeatures(): the DockSpace element registered with the program's types, the Windows' docking
// (imlui.ui.window_docking's factory, set with it), the DSL's `DockSpace` (its Lua part), its editor definitions (the
// layout form) and its controls for the skin test kit. Its looks for the skins (looks/<skin>.cppm) are targets of their
// own, linked when a program has both (imlui_feature_look). ImGui's own docking stays in the ImGui build (imgui.cpp);
// ApplicationWindow { docking = true } turns it on only with the feature.
// Declarations only: linked.cpp defines them in the target that holds the feature's files, as a skin's linked.cpp does.
export module imlui.features.docking.linked;

import std;

import imlui.features.linked;
import imlui.resources;
import imlui.resources.package;
import imlui.types.registry;

export namespace imlui::docking {

/// Registers DockSpace, and makes Windows dock through the feature (window_docking::setFactory).
void registerTypes(TypeRegistry& types);
/// The dock tabs in every state and a floating group's frame, for the skin test kit.
[[nodiscard]] std::span<const FeatureControl> controls();
/// The feature's files: its Lua part (imlui:/imlui/_features/docking.lua) and its editor definitions
/// (imlui:/definitions/features/docking.lua), from resources.lua.
[[nodiscard]] std::vector<ResourcePackage> packages();
/// Mounts those files (their source folder in a dev build, the embedded copy or the archive otherwise).
void mount(Resources& resources);

/// The docking in a program's list of linked features.
inline constexpr LinkedFeature linkedFeature{
    .name = "docking",
    .permissions = {}, // none: docking asks the OS for nothing
    .packages = &packages,
    .mount = &mount,
    .registerTypes = &registerTypes,
    .controls = &controls,
    .sampleElements = R"(DockSpace { id = "k_DockSpace", name = "kitDock", height = 120 },)",
};

} // namespace imlui::docking
