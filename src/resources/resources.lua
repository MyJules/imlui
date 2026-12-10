-- The library's own resources (imlui_add_resources(imlui resources/resources.lua NAME imlui) in src/CMakeLists.txt):
-- embedded into the imlui library as the module imlui.embedded.imlui, so an app runs without these files next to it.
-- Format: docs/architecture.md, "Resource manifests". Paths are relative to this file's folder (src/resources/).
return {
    -- The Lua side: imlui:/imlui.lua, its parts (imlui:/imlui/_dsl/) and whatever lands next to it (a manifest never
    -- matches itself), and the window icon, imlui:/icon/icon.png. Not embedded: icon/icon.jpg, its source art (white
    -- background, not square), and icon/icon.ico, the executable icon imlui_add_resources compiles into an app on
    -- Windows.
    { prefix = "imlui", base = ".", include = "**", exclude = { "icon/*.jpg", "icon/*.ico" } },
    -- The Material design's fonts and their codepoints, with their licenses. An add-on skin's fonts are in its own
    -- manifest, at the same mount point (Fluent's: src/imlui/skin/fluent/resources.lua).
    {
        prefix = "imlui",
        mount = "fonts",
        base = "../../external/fonts",
        files = {
            "Roboto-Regular.ttf", "Roboto-Medium.ttf", "LICENSE-Roboto.txt",
            "MaterialIconsRound-Regular.otf", "MaterialIconsRound-Regular.codepoints", "LICENSE-MaterialIcons.txt",
        },
    },
}
