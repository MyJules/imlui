-- The Material skin's resources (imlui_skin(material) in this folder's CMakeLists.txt: the manifest of its files,
-- embedded into its target as the module imlui.embedded.imlui_skin_material), so only a program that links the skin
-- carries them. Format: docs/architecture.md, "Resource manifests". Paths are relative to this file's folder
-- (src/imlui/skin/material/).
return {
    -- The Material design's faces, at imlui:/fonts/ next to the library's own files (src/resources/resources.lua), where
    -- the design names them: Roboto (Apache 2.0), and its arrows from Inter (SIL OFL 1.1), with their licenses. Its icons
    -- are the icon pack "material"'s (src/imlui/icons/material/resources.lua), which a program that chooses the skin links
    -- with it.
    {
        prefix = "imlui",
        mount = "fonts",
        base = "../../../../external/fonts",
        files = { "Roboto-Regular.ttf", "Roboto-Medium.ttf", "LICENSE-Roboto.txt",
                  "Inter-Arrows-Roboto-Regular.ttf", "Inter-Arrows-Roboto-Medium.ttf", "LICENSE-Inter.txt" },
    },
}
