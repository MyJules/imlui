-- The Fluent skin's resources (imlui_add_resources(imlui_skin_fluent resources.lua NAME imlui_skin_fluent) in this
-- folder's CMakeLists.txt): embedded into the Fluent target as the module imlui.embedded.imlui_skin_fluent, so only a
-- program that links the skin carries them. Format: docs/architecture.md, "Resource manifests". Paths are relative to
-- this file's folder (src/imlui/skin/fluent/).
return {
    -- The Fluent design's faces, at imlui:/fonts/ next to the library's own (src/resources/resources.lua), where the
    -- design names them: Selawik, and for what it lacks the letters of Noto Sans and the arrows of Inter (all SIL OFL
    -- 1.1), with their licenses. Its icons are the icon pack "fluent"'s (src/imlui/icons/fluent/resources.lua), which a
    -- program that chooses the skin links with it.
    {
        prefix = "imlui",
        mount = "fonts",
        base = "../../../../external/fonts",
        files = { "Selawik-Regular.ttf", "Selawik-Semibold.ttf", "LICENSE-Selawik.txt",
                  "NotoSans-Regular.ttf", "NotoSans-Semibold.ttf", "LICENSE-NotoSans.txt",
                  "Inter-Arrows-Selawik-Regular.ttf", "Inter-Arrows-Selawik-Semibold.ttf", "LICENSE-Inter.txt" },
    },
}
