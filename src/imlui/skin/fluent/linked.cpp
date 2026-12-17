// The definitions of imlui.skin.fluent.linked. Compiled into the target that holds Fluent's files (imlui_skin_fluent in
// the build tree, imlui_skin_fluent_files_install for an install: src/imlui/skin/fluent/CMakeLists.txt), not with the
// modules, so one compiled set of Fluent modules serves both, as default_config.cpp does for the library's files.
// Module-only translation unit.
module imlui.skin.fluent.linked;

import std;

import imlui.embedded.imlui_skin_fluent;
import imlui.resources;
import imlui.resources.package;
import imlui.skin.base;
import imlui.skin.fluent.design;
import imlui.skin.fluent.fluent_skin;
import imlui.skin.registry;
import imlui.theme.font_library;

namespace imlui::fluent {

void addSkin() {
    setFaceCompanions(std::string{regularFont}, {{std::string{regularLetters}}, {std::string{regularArrows}}});
    setFaceCompanions(std::string{mediumFont}, {{std::string{mediumLetters}}, {std::string{mediumArrows}}});
    registerSkin(std::string{designName}, design(), [] { return std::make_unique<FluentSkin>(); });
}

std::vector<ResourcePackage> packages() { return embedded::imlui_skin_fluent::packages(); }

void mount(Resources& resources) { embedded::imlui_skin_fluent::mount(resources); }

} // namespace imlui::fluent
