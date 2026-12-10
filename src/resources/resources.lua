-- The library's own resources (imlui_add_resources(imlui resources/resources.lua NAME imlui) in src/CMakeLists.txt):
-- embedded into the imlui library as the module imlui.embedded.imlui, so an app runs without these files next to it.
-- Format: docs/architecture.md, "Resource manifests". Paths are relative to this file's folder (src/resources/).
return {
    -- The Lua side: imlui:/imlui.lua, its parts (imlui:/imlui/_dsl/) and whatever lands next to it (a manifest never
    -- matches itself), and the window icon, imlui:/icon/icon.png. Not embedded: icon/icon.jpg, its source art (white
    -- background, not square), and icon/icon.ico, the executable icon imlui_add_resources compiles into an app on
    -- Windows.
    { prefix = "imlui", base = ".", include = "**", exclude = { "icon/*.jpg", "icon/*.ico" } },
    -- No fonts: each skin carries its design's faces in a manifest of its own, at imlui:/fonts/ (Material's Roboto:
    -- src/imlui/skin/material/resources.lua; Fluent's Selawik: src/imlui/skin/fluent/resources.lua), and so does each
    -- icon pack (src/imlui/icons/<pack>/resources.lua).
}
