-- "highContrast": a design built on Material from Lua for high contrast, dark by default: black and white surfaces and
-- text, yellow (dark) or black (light) accents, thicker strokes and focus rings. The skin test kit checks it as it checks
-- a skin (tests/CMakeLists.txt: imlui_skin_tests' DESIGNS); its text contrast is what matters most.
registerDesign("highContrast", {
    base = "material",
    label = "High contrast",
    dark = true,
    modes = {
        light = {
            seed = "#000000",
            colors = {
                primary = "#000000", onPrimary = "#FFFFFF",
                surface = "#FFFFFF", onSurface = "#000000", onSurfaceVariant = "#000000",
                outline = "#000000",
            },
        },
        dark = {
            seed = "#FFFF00",
            colors = {
                primary = "#FFFF00", onPrimary = "#000000",
                surface = "#000000", onSurface = "#FFFFFF", onSurfaceVariant = "#FFFFFF",
                outline = "#FFFFFF",
            },
            imgui = { WindowBg = "surface", Text = "onSurface" },
        },
    },
    tokens = { strokeWidth = 2, focusStrokeWidth = 4 },
})
