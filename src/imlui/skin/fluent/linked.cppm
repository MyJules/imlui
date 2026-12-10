// The Fluent skin as an add-on (imlui.skin.linked): what a program that links it (the CMake target imlui_skin_fluent,
// chosen by imlui_add_app's SKINS or imlui_set_skins) lists in its generated linkedSkins(), so the registry registers
// "fluent" and defaultConfig() mounts its fonts. Declarations only: linked.cpp defines them in the target that holds
// Fluent's files (imlui.embedded.imlui_skin_fluent), as default_config.cpp does for the library's, so the modules
// are compiled once for the build tree's files and an install's.
export module imlui.skin.fluent.linked;

import std;

import imlui.resources;
import imlui.resources.package;
import imlui.skin.fluent.design;
import imlui.skin.linked;

export namespace imlui::fluent {

/// Registers FluentSkin with design() under "fluent", through registerSkin(name, design, factory).
void addSkin();
/// Fluent's files, at imlui:/fonts/ (the names its design uses): Selawik Regular and Semibold, Fluent UI System Icons
/// and its codepoints, and their licenses (src/imlui/skin/fluent/resources.lua).
[[nodiscard]] std::vector<ResourcePackage> packages();
/// Mounts those files (their source folder in a dev build, the embedded copy or the archive otherwise).
void mount(Resources& resources);

/// Fluent in a program's list of linked skins.
inline constexpr LinkedSkin linkedSkin{.name = designName, .add = &addSkin, .packages = &packages, .mount = &mount};

} // namespace imlui::fluent
