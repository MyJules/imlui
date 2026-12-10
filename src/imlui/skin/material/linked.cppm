// The Material skin as an add-on (imlui.skin.linked): what a program that links it (the CMake target
// imlui_skin_material, chosen by imlui_add_app's SKINS or imlui_set_skins: `material`) lists in its generated
// linkedSkins(), so the registry registers "material" with its design and defaultConfig() mounts its fonts. Its icons
// are the icon pack "material" (imlui_icons_material), which a program that chooses it links with it. Declarations
// only: linked.cpp defines them in the target that holds Material's files (imlui.embedded.imlui_skin_material), as the
// Fluent skin's linked.cpp does.
export module imlui.skin.material.linked;

import std;

import imlui.resources;
import imlui.resources.package;
import imlui.skin.linked;
import imlui.skin.material.design;

export namespace imlui::material {

/// Registers MaterialSkin with design() under "material", through registerSkin(name, design, factory).
void addSkin();
/// Material's files, at imlui:/fonts/ (the names its design uses): Roboto Regular and Medium, and their license
/// (src/imlui/skin/material/resources.lua).
[[nodiscard]] std::vector<ResourcePackage> packages();
/// Mounts those files (their source folder in a dev build, the embedded copy or the archive otherwise).
void mount(Resources& resources);

/// Material in a program's list of linked skins.
inline constexpr LinkedSkin linkedSkin{.name = designName, .add = &addSkin, .packages = &packages, .mount = &mount};

} // namespace imlui::material
