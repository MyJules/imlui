// The add-on skins a program links. Material is part of the library (imlui.skin.material.*, registered by
// imlui.skin.registry), always. Every other skin, the ones imlui ships (Fluent: the CMake target imlui_skin_fluent)
// and any an app or a third party declares with imlui_add_skin, is an add-on: a program links it only when its build
// chooses it (imlui_add_app's SKINS, imlui_set_skins; cmake/ImluiSkins.cmake), so neither its code nor its files
// (fonts, icons) grow a program that doesn't use it.
//
// imlui_core refers to no add-on: the build generates linkedSkins()'s definition for each program, an implementation
// unit of this module that lists the skins it chose (imlui_app/<target>/imlui_skins.cpp in the target's binary
// folder; for a program that chose none, the library imlui_skins_default: every skin imlui ships), the way
// default_config.cpp defines defaultConfig() outside imlui_core. imlui.skin.registry calls it, so the definition is
// always linked (a program without one fails to link) and no static initializer that a linker drops is involved.
// Declarations only: linked.cpp defines the rest (a module with a private fragment can have no other unit).
export module imlui.skin.linked;

import std;

import imlui.resources;
import imlui.resources.package;

export namespace imlui {

/// One add-on skin, as its module describes it to the programs that link it (Fluent's: fluent::linkedSkin).
struct LinkedSkin {
    std::string_view name; ///< the design name it registers (`theme { design = "fluent" }`)
    /// Registers the skin and its design (registerSkin(name, design, factory)). Called once, when the registry
    /// registers Material, at static initialization: it must not rely on its module's other globals being made.
    void (*add)() = nullptr;
    /// Its resource packages (fonts, icons), which defaultConfig() mounts with the library's own; null: none.
    std::vector<ResourcePackage> (*packages)() = nullptr;
    /// Mounts its packages' files, as `imlui::embedded::<name>::mount()` does (a test harness, which mounts without
    /// defaultConfig()); null: none.
    void (*mount)(Resources&) = nullptr;
};

/// The add-on skins this program links, in the order its build listed them (none: Material only). Defined by the
/// unit the build generates for the program (see above), not by imlui_core.
[[nodiscard]] std::span<const LinkedSkin> linkedSkins();

/// The resource packages of every linked skin, in order: what defaultConfig() adds to the library's own.
[[nodiscard]] std::vector<ResourcePackage> linkedSkinPackages();

/// Mounts the files of every linked skin (LinkedSkin::mount), after the library's own.
void mountLinkedSkins(Resources& resources);

} // namespace imlui
