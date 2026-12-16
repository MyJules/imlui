-- The page tests/compare_renderers.ps1 shows with each renderer (see docs/development.md, "Comparing the renderers"):
-- text at several sizes, icons, controls, images (filtered and nearest), Canvas and Plot. Nothing in it moves.
local s = state { on = true, v = 0.4 }
theme { seed = "#6750A4", dark = false }
return ApplicationWindow {
    title = "imlui renderer compare", width = 720, height = 560,
    Column {
        spacing = 10,
        Text { text = "Renderer comparison", style = "headlineSmall" },
        Text { text = "Body text: The quick brown fox jumps over the lazy dog 0123456789", style = "bodyMedium" },
        Row {
            spacing = 12,
            Button { text = "Filled", icon = "check" },
            Button { text = "Outlined", variant = "outlined" },
            Switch { checked = bind(s, "on") },
            Slider { value = bind(s, "v"), width = 160 },
        },
        Row {
            spacing = 12,
            Image { source = "rgba_4x2.png", width = 96, height = 48 },
            Image { source = "rgba_4x2.png", width = 96, height = 48, smooth = false },
            Image { source = "orange_8x8.jpg", width = 48, height = 48, rounding = 24, fillMode = "crop" },
            Image { source = "orange_8x8.jpg", width = 48, height = 48, smooth = false },
        },
        Canvas { height = 120, onPaint = function(_, p)
            p:rect(0, 0, p.width, p.height, "surfaceContainer", 12)
            p:polyline({ 10, p.height - 10, p.width / 2, 20, p.width - 10, p.height - 10 }, "primary", 3)
            p:circle(60, 60, 30, "tertiary")
            p:circle(140, 60, 30, "#FF000080")
            p:rect(200, 30, 120, 60, { 0, 0.5, 1, 0.5 }, 8)
            p:line(340, 20, 520, 100, "error", 2)
            p:text(360, 40, "Canvas text", "onSurface", "titleMedium")
            p:icon(560, 60, "favorite", 40, "primary")
        end },
        Plot { values = { 1, 3, 2, 5, 4, 6, 3, 7, 5, 8 }, title = "Plot", height = 120 },
    },
}
