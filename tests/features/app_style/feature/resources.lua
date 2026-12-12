-- The app_style test feature's resources (tests/CMakeLists.txt): its part of the DSL and its editor definitions, under
-- the prefix imlui as a feature's are. Format: docs/architecture.md, "Resource manifests".
return {
    { prefix = "imlui", base = "resources", include = "**" },
}
