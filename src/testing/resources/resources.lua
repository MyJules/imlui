-- The UI test support's own files (imlui_add_resources(imlui_testing resources/resources.lua NAME imlui_testing) in
-- src/testing/CMakeLists.txt): embedded into imlui_testing as the module imlui.embedded.imlui_testing, never into the
-- library, so an app carries them only in its UI test executable. Format: docs/architecture.md, "Resource manifests".
-- Paths are relative to this file's folder (src/testing/resources/).
return {
    -- The Lua side of the UI tests: imlui:/uitest/init.lua, `require "uitest"`.
    { prefix = "imlui", mount = "uitest", base = "uitest", include = "**/*.lua" },
}
