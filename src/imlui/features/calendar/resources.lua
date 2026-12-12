-- The calendar feature's resources (imlui_feature(calendar) in this folder's CMakeLists.txt): embedded into the
-- feature's target as the module imlui.embedded.imlui_feature_calendar (or packed into imlui_feature_calendar.pak), so
-- only a program that links the feature carries them. Format: docs/architecture.md, "Resource manifests". Paths are
-- relative to this file's folder.
return {
    -- Its part of the DSL, imlui:/imlui/_features/calendar.lua, which src/resources/imlui.lua runs when the feature is
    -- linked, and its editor definitions, imlui:/definitions/features/calendar.lua.
    { prefix = "imlui", base = "resources", include = "**" },
}
