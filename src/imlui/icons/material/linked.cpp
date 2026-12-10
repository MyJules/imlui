// The definitions of imlui.icons.material.linked. Compiled into the target that holds the pack's files
// (imlui_icons_material in the build tree, imlui_icons_material_files_install for an install:
// src/imlui/icons/CMakeLists.txt), not with the module, so one compiled module serves both. Module-only translation
// unit.
module imlui.icons.material.linked;

import std;

import imlui.embedded.imlui_icons_material;
import imlui.resources;
import imlui.resources.package;
import imlui.theme.icon_pack;

namespace imlui::material_icons {

IconPack pack() {
    return {.name = std::string{packName},
            .font = "imlui:/fonts/MaterialIconsRound-Regular.otf",
            .codepoints = "imlui:/fonts/MaterialIconsRound-Regular.codepoints",
            .names = {},
            .sizes = {},
            .centerInk = false};
}

std::vector<ResourcePackage> packages() { return embedded::imlui_icons_material::packages(); }

void mount(Resources& resources) { embedded::imlui_icons_material::mount(resources); }

} // namespace imlui::material_icons
