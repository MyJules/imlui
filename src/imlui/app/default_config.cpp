// defaultConfig() (declared in imlui.app.config): defaultConfigWith() with the library's own files and those of the
// add-on skins, icon packs and features the program links (imlui.skin.linked: Fluent's fonts when it chose Fluent;
// imlui.theme.linked_icons: each pack's font and codepoints; imlui.features.linked: each feature's Lua part). An
// implementation
// unit of imlui.app.config compiled into the target that holds the generated module imlui.embedded.imlui (`imlui` in
// the build tree, imlui_files_install for an install: src/CMakeLists.txt), not into imlui_core. So imlui_core never
// refers to the library's files: one compiled imlui_core serves both variants, and an app's link line (imlui, then
// imlui_core) has no reference back. Module-only translation unit (headers only in the global module fragment).
module imlui.app.config;

import std;

import imlui.embedded.imlui;
import imlui.features.linked;
import imlui.platform.startup;
import imlui.resources.package;
import imlui.skin.linked;
import imlui.theme.linked_icons;

namespace imlui {

namespace {

/// defaultConfigWith() with this variant's files, the linked skins', icon packs' and features' after them, and `debug`
/// policy: IMLUI_FULL_DEBUG_LIBRARY is set on the target that compiles this file (src/CMakeLists.txt), from
/// IMLUI_DEV_PATHS for the build tree's `imlui`, off for an install.
EngineConfig withLibraryFiles(int argc, char** argv, std::vector<ResourcePackage> app) {
    std::vector<ResourcePackage> library = embedded::imlui::packages();
    std::ranges::move(linkedSkinPackages(), std::back_inserter(library));
    std::ranges::move(linkedIconPackPackages(), std::back_inserter(library));
    std::ranges::move(linkedFeaturePackages(), std::back_inserter(library));
    EngineConfig cfg = defaultConfigWith(argc, argv, std::move(library), std::move(app));
#if IMLUI_FULL_DEBUG_LIBRARY
    cfg.fullDebugLibrary = true;
    cfg.memoryDiagnostics = true; // the memory overlay's hotkey and the leak warnings: dev builds only
    cfg.freshReloadHotkey = "Ctrl+Shift+R"; // a reload with every state at its initial values: dev builds only
    cfg.missingIconWarnings = true;         // a warning for each icon name no linked pack draws: dev builds only
    cfg.unknownPropWarnings = true;         // a warning for each prop an element's type doesn't take: dev builds only
#endif
    applyMemoryOverlayEnvironment(cfg);
    return cfg;
}

} // namespace

void mountLibraryFiles(Resources& resources) {
    embedded::imlui::mount(resources);
    mountLinkedSkins(resources);
    mountLinkedIconPacks(resources);
    mountLinkedFeatures(resources);
}

EngineConfig defaultConfig(int argc, char** argv, std::vector<ResourcePackage> app) {
    startup::mark("until defaultConfig (the loader, static initializers)");
    EngineConfig config = withLibraryFiles(argc, argv, std::move(app));
    startup::mark("defaultConfig (resources mounted)");
    return config;
}

EngineConfig defaultConfig(int argc, char** argv, std::initializer_list<std::vector<ResourcePackage>> apps) {
    std::vector<ResourcePackage> all;
    for (const auto& packages : apps)
        all.insert(all.end(), packages.begin(), packages.end());
    return withLibraryFiles(argc, argv, std::move(all));
}

} // namespace imlui
