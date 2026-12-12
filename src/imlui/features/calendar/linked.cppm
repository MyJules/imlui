// The calendar feature as an add-on (imlui.features.linked): what a program that links it (the CMake target
// imlui_feature_calendar, named by imlui_add_app's FEATURES or imlui_set_features: `calendar`) lists in its generated
// linkedFeatures(): the DatePicker, Calendar and TimePicker elements registered with the program's types, the DSL's
// names for them (its Lua part) and its controls for the skin test kit. Its looks for the skins (looks/<skin>.cppm) are
// targets of their own, linked when a program has both (imlui_feature_look). Declarations only: linked.cpp defines
// them in the target that holds the feature's files, as a skin's linked.cpp does.
export module imlui.features.calendar.linked;

import std;

import imlui.features.linked;
import imlui.resources;
import imlui.resources.package;
import imlui.types.registry;

export namespace imlui::calendar {

/// Registers DatePicker, Calendar and TimePicker.
void registerTypes(TypeRegistry& types);
/// The calendar's views, for the skin test kit.
[[nodiscard]] std::span<const FeatureControl> controls();
/// The feature's files: its Lua part (imlui:/imlui/_features/calendar.lua) and its editor definitions
/// (imlui:/definitions/features/calendar.lua), from resources.lua.
[[nodiscard]] std::vector<ResourcePackage> packages();
/// Mounts those files (their source folder in a dev build, the embedded copy or the archive otherwise).
void mount(Resources& resources);

/// The calendar in a program's list of linked features.
inline constexpr LinkedFeature linkedFeature{
    .name = "calendar",
    .permissions = {}, // none: a calendar asks the OS for nothing
    .packages = &packages,
    .mount = &mount,
    .registerTypes = &registerTypes,
    .controls = &controls,
    .sampleElements = R"(DatePicker { id = "k_DatePicker", label = "Date", date = "2026-12-18" },
TimePicker { id = "k_TimePicker", time = "09:30" }, Calendar { id = "k_Calendar", date = "2026-12-18" },)",
};

} // namespace imlui::calendar
