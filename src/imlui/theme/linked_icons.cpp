// The definitions of imlui.theme.linked_icons, except linkedIconPacks(), which the build generates for each program
// (cmake/ImluiSkins.cmake). An implementation unit rather than a private module fragment, which would forbid that other
// unit. Module-only translation unit.
module imlui.theme.linked_icons;

import std;

import imlui.resources;
import imlui.resources.package;

namespace imlui {

std::vector<ResourcePackage> linkedIconPackPackages() {
    std::vector<ResourcePackage> all;
    for (const LinkedIconPack& pack : linkedIconPacks()) {
        if (!pack.packages) continue;
        std::vector<ResourcePackage> packages = pack.packages();
        all.insert(all.end(), std::make_move_iterator(packages.begin()), std::make_move_iterator(packages.end()));
    }
    return all;
}

void mountLinkedIconPacks(Resources& resources) {
    for (const LinkedIconPack& pack : linkedIconPacks())
        if (pack.mount) pack.mount(resources);
}

} // namespace imlui
