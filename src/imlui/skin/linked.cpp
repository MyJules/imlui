// The definitions of imlui.skin.linked, except linkedSkins(), which the build generates for each program
// (cmake/ImluiSkins.cmake). An implementation unit rather than the interface's private module fragment: a module with a
// private fragment can have no other unit ([module.private.frag]). Module-only translation unit.
module imlui.skin.linked;

import std;

import imlui.resources;
import imlui.resources.package;

namespace imlui {

namespace {

/// Calls `f` with each skin whose files the program carries: the linked skins, then the ones they derive from, each
/// once.
template <typename F>
void forEachSkinWithFiles(F f) {
    for (const std::span<const LinkedSkin> list : {linkedSkins(), linkedBaseSkins()})
        for (const LinkedSkin& skin : list)
            f(skin);
}

} // namespace

std::vector<ResourcePackage> linkedSkinPackages() {
    std::vector<ResourcePackage> all;
    std::vector<std::vector<ResourcePackage> (*)()> seen;
    forEachSkinWithFiles([&](const LinkedSkin& skin) {
        if (!skin.packages || std::ranges::contains(seen, skin.packages)) return;
        seen.push_back(skin.packages);
        std::vector<ResourcePackage> packages = skin.packages();
        all.insert(all.end(), std::make_move_iterator(packages.begin()), std::make_move_iterator(packages.end()));
    });
    return all;
}

void mountLinkedSkins(Resources& resources) {
    std::vector<void (*)(Resources&)> seen;
    forEachSkinWithFiles([&](const LinkedSkin& skin) {
        if (!skin.mount || std::ranges::contains(seen, skin.mount)) return;
        seen.push_back(skin.mount);
        skin.mount(resources);
    });
}

} // namespace imlui
