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

namespace imlui::material {

void addSkin() {
    registerSkin(std::string{designName}, design(), [] { return std::make_unique<MaterialSkin>(); });
}

std::vector<ResourcePackage> packages() { return embedded::imlui_skin_material::packages(); }

void mount(Resources& resources) { embedded::imlui_skin_material::mount(resources); }

} // namespace imlui::material
