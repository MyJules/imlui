// The icon pack "fluent", an add-on (imlui.theme.linked_icons): a subset of Fluent UI System Icons at 16, 20 and 24px,
// drawing the Material names its table maps (imlui.icons.fluent.names). What a program that links it (the CMake target
// imlui_icons_fluent: the Fluent skin's pack, or imlui_add_app's ICONS) lists in its generated linkedIconPacks().
// Declarations only: linked.cpp defines them in the target that holds the pack's files
// (imlui.embedded.imlui_icons_fluent).
export module imlui.icons.fluent.linked;

import std;

import imlui.resources;
import imlui.resources.package;
import imlui.theme.icon_pack;
import imlui.theme.linked_icons;

export namespace imlui::fluent_icons {

/// The pack's name: Fluent's design draws with it (Design::iconPack), `"fluent:dismiss"` names it.
inline constexpr std::string_view packName = "fluent";

/// The subset at imlui:/fonts/FluentSystemIcons-Regular.ttf with its codepoints, the Material name table iconNames(),
/// the design sizes 20, 16 and 24 (20 first: at 18 and 22px, halfway between two sizes, the 20px design), glyphs
/// centered on their ink.
[[nodiscard]] IconPack pack();
/// The pack's files at imlui:/fonts/: the font, its codepoints and its license (src/imlui/icons/fluent/resources.lua).
[[nodiscard]] std::vector<ResourcePackage> packages();
/// Mounts those files (their source folder in a dev build, the embedded copy or the archive otherwise).
void mount(Resources& resources);

/// The pack in a program's list of linked packs.
inline constexpr LinkedIconPack linkedIconPack{.name = packName, .pack = &pack, .packages = &packages, .mount = &mount};

} // namespace imlui::fluent_icons
