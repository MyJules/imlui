// The charts feature as an add-on (imlui.features.linked): what a program that links it (the CMake target
// imlui_feature_charts, named by imlui_add_app's FEATURES or imlui_set_features: `charts`) lists in its generated
// linkedFeatures(): the Plot element registered with the program's types, the DSL's `Plot` (its Lua part), the tokens
// its looks take (`charts.lineWidth`, ...) and its control for the skin test kit. Its looks for the skins
// (looks/<skin>.cppm) are targets of their own, linked when a program has both (imlui_feature_look). Declarations only:
// linked.cpp defines them in the target that holds the feature's files, as a skin's linked.cpp does.
export module imlui.features.charts.linked;

import std;

import imlui.features.linked;
import imlui.resources;
import imlui.resources.package;
import imlui.theme.skin_tokens;
import imlui.theme.theme;
import imlui.types.registry;

export namespace imlui::charts {

/// Registers Plot.
void registerTypes(TypeRegistry& types);
/// The tokens its looks take (chartTokenSpecs()).
[[nodiscard]] std::span<const TokenSpec> tokens();
/// Their values under a theme: its design's skin's chart look's (tokensOf()).
[[nodiscard]] std::vector<TokenResolved> tokenValues(const Theme& t);
/// The chart, for the skin test kit.
[[nodiscard]] std::span<const FeatureControl> controls();
/// The feature's files: its Lua part (imlui:/imlui/_features/charts.lua) and its editor definitions
/// (imlui:/definitions/features/charts.lua), from resources.lua.
[[nodiscard]] std::vector<ResourcePackage> packages();
/// Mounts those files (their source folder in a dev build, the embedded copy or the archive otherwise).
void mount(Resources& resources);

/// The charts in a program's list of linked features.
inline constexpr LinkedFeature linkedFeature{
    .name = "charts",
    .permissions = {}, // none: a chart asks the OS for nothing
    .packages = &packages,
    .mount = &mount,
    .registerTypes = &registerTypes,
    .tokens = &tokens,
    .tokenValues = &tokenValues,
    .controls = &controls,
    .sampleElements = R"(Plot { id = "k_Plot", height = 60, values = { 3, 1, 4, 1, 5 } },)",
};

} // namespace imlui::charts
