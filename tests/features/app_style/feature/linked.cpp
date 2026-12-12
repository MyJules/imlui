// The definitions of app_style.feature, in the target that holds the feature's files (imlui_feature_app_style).
// Module-only translation unit.
module app_style.feature;

import std;

import imlui.embedded.imlui_feature_app_style;
import imlui.resources;
import imlui.resources.package;

namespace app_style {

std::vector<imlui::ResourcePackage> packages() { return imlui::embedded::imlui_feature_app_style::packages(); }

void mount(imlui::Resources& resources) { imlui::embedded::imlui_feature_app_style::mount(resources); }

} // namespace app_style
