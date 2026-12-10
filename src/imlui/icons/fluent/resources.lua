-- The icon pack "fluent"'s resources (imlui_add_resources(... NAME imlui_icons_fluent) in
-- src/imlui/icons/CMakeLists.txt): embedded into the pack's target as the module imlui.embedded.imlui_icons_fluent, so
-- only a program that links the pack carries them. Format: docs/architecture.md, "Resource manifests". Paths are
-- relative to this file's folder (src/imlui/icons/fluent/).
return {
    -- The bundled subset of Fluent UI System Icons (MIT; tools/fonts/subset_fluent_icons.py makes it from names.cppm)
    -- and its codepoints, with its license, at imlui:/fonts/ next to the library's own fonts.
    {
        prefix = "imlui",
        mount = "fonts",
        base = "../../../../external/fonts",
        files = {
            "FluentSystemIcons-Regular.ttf", "FluentSystemIcons-Regular.codepoints", "LICENSE-FluentSystemIcons.txt",
        },
    },
}
