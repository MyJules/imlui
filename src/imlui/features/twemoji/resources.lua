-- The twemoji feature's resources (imlui_feature(twemoji) in this folder's CMakeLists.txt): embedded into the feature's
-- target as the module imlui.embedded.imlui_feature_twemoji (or packed into imlui_feature_twemoji.pak), so only a
-- program that links the feature carries them. Format: docs/architecture.md, "Resource manifests". Paths are relative
-- to this file's folder.
return {
    -- Twemoji as Mozilla's COLR font, unmodified, and its license, at imlui:/fonts/ next to the library's own fonts.
    {
        prefix = "imlui",
        mount = "fonts",
        base = "../../../../external/fonts",
        files = { "Twemoji.Mozilla.ttf", "LICENSE-Twemoji.txt" },
    },
}
