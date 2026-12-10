// The definitions of imlui.skin.linked, except linkedSkins(), which the build generates for each program
// (cmake/ImluiSkins.cmake). An implementation unit rather than the interface's private module fragment: a module with a
// private fragment can have no other unit ([module.private.frag]). Module-only translation unit.
module imlui.skin.linked;

import std;

import imlui.resources;
import imlui.resources.package;

namespace imlui {

std::vector<ResourcePackage> linkedSkinPackages() {
    std::vector<ResourcePackage> all;
    for (const LinkedSkin& skin : linkedSkins()) {
        if (!skin.packages) continue;
        std::vector<ResourcePackage> packages = skin.packages();
        all.insert(all.end(), std::make_move_iterator(packages.begin()), std::make_move_iterator(packages.end()));
    }
    return all;
}

void mountLinkedSkins(Resources& resources) {
    for (const LinkedSkin& skin : linkedSkins())
        if (skin.mount) skin.mount(resources);
}

} // namespace imlui
