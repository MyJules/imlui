// Material as a skin a program chooses (imlui.skin.linked): what a program that lists it (imlui_add_app's SKINS,
// imlui_set_skins: `material`) has in its generated linkedSkins(), so the registry registers "material" with its
// design. Its code is still part of imlui_core (the base Skin draws Material, and other skins fall back on it), so
// choosing it links no target of its own; its icons are the pack "material" (imlui_icons_material), which a program
// that chooses it links. Its fonts (Roboto) are the library's own files, so it has no resource packages.
export module imlui.skin.material.linked;

import std;

import imlui.skin.linked;
import imlui.skin.material.design;
import imlui.skin.material.material_skin;
import imlui.skin.registry;

export namespace imlui::material {

/// Registers MaterialSkin with design() under "material", through registerSkin(name, design, factory).
void addSkin() {
    registerSkin(std::string{designName}, design(), [] { return std::make_unique<MaterialSkin>(); });
}

/// Material in a program's list of linked skins.
inline constexpr LinkedSkin linkedSkin{.name = designName, .add = &addSkin};

} // namespace imlui::material
