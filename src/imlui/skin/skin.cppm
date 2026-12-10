// Skins: what the controls look like (see imlui.skin.base). Umbrella: the Skin class, the registry (skin(),
// registerSkin()) and the linked skins (imlui.skin.linked). Every skin is an add-on, Material included: a program
// imports one (`import imlui.skin.material;`, `import imlui.skin.fluent;`) only when it links it.
export module imlui.skin;

export import imlui.skin.base;
export import imlui.skin.linked;
export import imlui.skin.registry;
