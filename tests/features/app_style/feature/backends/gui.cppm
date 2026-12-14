// The app_style feature's part for the gui backend (imlui_feature_backend, an app's defaults: the module
// app_style.backends.gui, the entry ::app_style::backends::gui::linkedPart), which only remembers whether it is used.
export module app_style.backends.gui;

import std;

import imlui.features.linked;

export namespace app_style::backends::gui {

/// Whether the part is in use.
[[nodiscard]] bool inUse();
void use(bool on);

inline constexpr imlui::FeatureBackendPart linkedPart{.feature = "app_style", .backend = "gui", .use = &use};

} // namespace app_style::backends::gui

module :private;

namespace app_style::backends::gui {

namespace {

bool partInUse = false;

} // namespace

bool inUse() { return partInUse; }
void use(bool on) { partInUse = on; }

} // namespace app_style::backends::gui
