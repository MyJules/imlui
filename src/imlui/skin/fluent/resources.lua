-- The Fluent skin's resources (imlui_add_resources(imlui_skin_fluent resources.lua NAME imlui_skin_fluent) in this
-- folder's CMakeLists.txt): embedded into the Fluent target as the module imlui.embedded.imlui_skin_fluent, so only a
-- program that links the skin carries them. Format: docs/architecture.md, "Resource manifests". Paths are relative to
-- this file's folder (src/imlui/skin/fluent/).
return {
    -- The Fluent design's faces and icons, at imlui:/fonts/ next to the library's own (src/resources/resources.lua),
    -- where the design names them: Selawik (SIL OFL 1.1) and a subset of Fluent UI System Icons (MIT), with their
    -- licenses.
    {
        prefix = "imlui",
        mount = "fonts",
        base = "../../../../external/fonts",
        files = {
            "Selawik-Regular.ttf", "Selawik-Semibold.ttf", "LICENSE-Selawik.txt",
            "FluentSystemIcons-Regular.ttf", "FluentSystemIcons-Regular.codepoints", "LICENSE-FluentSystemIcons.txt",
        },
    },
}
