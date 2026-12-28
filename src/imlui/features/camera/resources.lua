-- The camera feature's resources (imlui_feature(camera) in this folder's CMakeLists.txt): embedded into the feature's
-- target as the module imlui.embedded.imlui_feature_camera (or packed into imlui_feature_camera.pak), so only a program
-- that links the feature carries them. Format: docs/architecture.md, "Resource manifests". Paths are relative to this
-- file's folder.
return {
    -- Its part of the DSL, imlui:/imlui/_features/camera.lua, which src/resources/imlui.lua runs when the feature is
    -- linked, and its editor definitions, imlui:/definitions/features/camera.lua.
    { prefix = "imlui", base = "resources", include = "**" },
}
