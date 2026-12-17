// The definitions of imlui.skin.material.linked. Compiled into the target that holds Material's files
// (imlui_skin_material in the build tree, imlui_skin_material_files_install for an install: cmake/ImluiSkins.cmake's
// imlui_skin()), not with the modules, so one compiled set of Material modules serves both, as default_config.cpp does
// for the library's files. Module-only translation unit.
module imlui.skin.material.linked;

import std;

import imlui.embedded.imlui_skin_material;
import imlui.resources;
import imlui.resources.package;
import imlui.skin.base;
import imlui.skin.material.design;
import imlui.skin.material.material_skin;
import imlui.skin.registry;
import imlui.theme.font_library;

namespace imlui::material {

void addSkin() {
    const auto arrows = [](std::string_view font) {
        return std::vector{FaceCompanion{.font = std::string{font}, .replacesFrom = U'\u2190', .replacesTo = U'\u21FF'}};
    };
    setFaceCompanions(std::string{regularFont}, arrows(regularArrows));
    setFaceCompanions(std::string{mediumFont}, arrows(mediumArrows));
    registerSkin(std::string{designName}, design(), [] { return std::make_unique<MaterialSkin>(); });
}

std::vector<ResourcePackage> packages() { return embedded::imlui_skin_material::packages(); }

void mount(Resources& resources) { embedded::imlui_skin_material::mount(resources); }

} // namespace imlui::material
