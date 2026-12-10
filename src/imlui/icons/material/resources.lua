-- The icon pack "material"'s resources (imlui_add_resources(... NAME imlui_icons_material) in
-- src/imlui/icons/CMakeLists.txt): embedded into the pack's target as the module imlui.embedded.imlui_icons_material,
-- so only a program that links the pack carries them. Format: docs/architecture.md, "Resource manifests". Paths are
-- relative to this file's folder (src/imlui/icons/material/).
return {
    -- Material Icons Round (Apache 2.0) and its name -> codepoint table, with its license, at imlui:/fonts/ next to
    -- the library's own fonts (src/resources/resources.lua).
    {
        prefix = "imlui",
        mount = "fonts",
        base = "../../../../external/fonts",
        files = { "MaterialIconsRound-Regular.otf", "MaterialIconsRound-Regular.codepoints", "LICENSE-MaterialIcons.txt" },
    },
}
