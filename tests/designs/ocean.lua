-- "ocean": a design built on Material from Lua, with every field a design takes but `dark`. The skin test kit checks it as it
-- checks a skin (tests/CMakeLists.txt: imlui_skin_tests' DESIGNS), and lua_design_test.cpp loads it.
registerDesign("ocean", {
    base = "material",
    label = "Ocean",
    seed = "#006874",
    colors = { tertiary = "#7A5BA6" },
    imgui = { TextSelectedBg = "primary/0.3" },
    modes = {
        light = { colors = { surface = "#F5FAFB" } },
        dark = { seed = "#4FD8EB", colors = { surface = "#0B1416" }, imgui = { WindowBg = "surface" } },
    },
    tokens = { controlRadius = 8, density = 0.95 },
    shape = { medium = 16 },
    spacing = 8,
    type = { bodyMedium = { size = 15, lineHeight = 22 }, labelLarge = { weight = "regular" } },
    fonts = { regular = "imlui:/fonts/Selawik-Regular.ttf", medium = "imlui:/fonts/Selawik-Semibold.ttf" },
    icons = { close = "material:close_fullscreen" },
    style = { ScrollbarRounding = 0 },
})
