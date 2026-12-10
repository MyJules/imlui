// The icon packs a program links. No pack is part of the library: each is an add-on, a CMake target with its font,
// its codepoints and its license (imlui's: imlui_icons_material, Material Icons Round, and imlui_icons_fluent, a
// subset of Fluent UI System Icons; an app's or a third party's own, declared with imlui_add_icon_pack). A program
// links the packs of the skins it chooses and those it adds (imlui_add_app's SKINS and ICONS, imlui_set_skins;
// cmake/ImluiSkins.cmake), so a font it doesn't draw with neither grows it nor is mounted.
//
// imlui_core refers to no pack: as for the add-on skins (imlui.skin.linked), the build generates linkedIconPacks()'s
// definition for each program, an implementation unit of this module that lists the packs it chose
// (imlui_app/<target>/imlui_icons.cpp; for a program that chose none, the object library imlui_skins_default: every
// pack imlui ships). imlui.theme.icons calls it, so the definition is always linked. Declarations only: linked_icons.cpp
// defines the rest.
export module imlui.theme.linked_icons;

import std;

import imlui.resources;
import imlui.resources.package;
import imlui.theme.icon_pack;

export namespace imlui {

/// One icon pack, as its module describes it to the programs that link it (Fluent's: fluent_icons::linkedIconPack).
struct LinkedIconPack {
    std::string_view name; ///< its IconPack::name
    /// Its description: font, codepoints, Material name table, design sizes. Called when imlui.theme.icons first lists
    /// the packs, after static initialization.
    IconPack (*pack)() = nullptr;
    /// Its resource packages (the font, the codepoints, the license), which defaultConfig() mounts with the library's
    /// own; null: none.
    std::vector<ResourcePackage> (*packages)() = nullptr;
    /// Mounts its packages' files, as `imlui::embedded::<name>::mount()` does (a test harness, which mounts without
    /// defaultConfig()); null: none.
    void (*mount)(Resources&) = nullptr;
};

/// The icon packs this program links, in the order they were declared (imlui's material, then fluent, then the app's
/// own). Empty: none, every icon draws the missing-icon placeholder. Defined by the unit the build generates for the
/// program (see above), not by imlui_core.
[[nodiscard]] std::span<const LinkedIconPack> linkedIconPacks();

/// The resource packages of every linked pack, in order: what defaultConfig() adds to the library's own.
[[nodiscard]] std::vector<ResourcePackage> linkedIconPackPackages();

/// Mounts the files of every linked pack (LinkedIconPack::mount).
void mountLinkedIconPacks(Resources& resources);

} // namespace imlui
