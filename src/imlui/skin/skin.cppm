// Skins: what the controls look like (see imlui.skin.base). Umbrella: the Skin class, the registry (skin(),
// registerSkin()), the linked skins (imlui.skin.linked) and the Material skin's code, with its design's data (part of
// the library, registered only when the program's build chose it: imlui.skin.material.linked). The add-on skins are
// not part of it: a program imports one (`import imlui.skin.fluent;`) only when it links it.
export module imlui.skin;

export import imlui.skin.base;
export import imlui.skin.linked;
export import imlui.skin.registry;
export import imlui.skin.material.design;
export import imlui.skin.material.material_skin;
