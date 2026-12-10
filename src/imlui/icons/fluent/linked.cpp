// The definitions of imlui.icons.fluent.linked. Compiled into the target that holds the pack's files
// (imlui_icons_fluent in the build tree, imlui_icons_fluent_files_install for an install:
// src/imlui/icons/CMakeLists.txt), not with the modules, so one compiled set of modules serves both. Module-only
// translation unit.
module imlui.icons.fluent.linked;

import std;

import imlui.embedded.imlui_icons_fluent;
import imlui.icons.fluent.names;
import imlui.resources;
import imlui.resources.package;
import imlui.theme.icon_pack;

namespace imlui::fluent_icons {

IconPack pack() {
    IconPack p{.name = std::string{packName},
               .font = "imlui:/fonts/FluentSystemIcons-Regular.ttf",
               .codepoints = "imlui:/fonts/FluentSystemIcons-Regular.codepoints",
               .names = {},
               .sizes = {20, 16, 24},
               .centerInk = true};
    for (const auto& [material, fluent] : iconNames())
        p.names.emplace_back(material, fluent);
    return p;
}

std::vector<ResourcePackage> packages() { return embedded::imlui_icons_fluent::packages(); }

void mount(Resources& resources) { embedded::imlui_icons_fluent::mount(resources); }

} // namespace imlui::fluent_icons
