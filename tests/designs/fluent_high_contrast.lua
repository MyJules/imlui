-- "fluentHighContrast": a design built on Fluent from Lua for high contrast, dark by default, made with Fluent's own
-- alias color tokens (theming.md, Tokens): like Fluent 2's high-contrast theme, the canvas, its text and one highlight
-- color, after Windows' "Night sky" (dark) and "Desert" (light) contrast themes. The skin test kit checks it as it checks
-- a skin (tests/CMakeLists.txt: imlui_skin_tests' DESIGNS): its text contrast, and that each token it sets still
-- changes what Fluent draws.
local function contrast(canvas, text, gray, highlight, onHighlight, link, hover)
    return {
        neutralForeground1 = text, neutralForeground2 = text, neutralForeground3 = text, neutralForeground4 = text,
        neutralForeground2Hover = text, neutralForeground2Pressed = text,
        neutralForeground3Hover = text, neutralForeground3Pressed = text,
        neutralForeground2BrandHover = highlight, neutralForeground2BrandPressed = highlight,
        neutralForeground2BrandSelected = highlight,
        neutralForegroundDisabled = gray, neutralForegroundOnBrand = onHighlight,
        brandForeground1 = highlight, brandForegroundLink = link, brandForegroundLinkHover = link,
        brandForegroundLinkPressed = link, compoundBrandForeground1 = highlight,
        compoundBrandForeground1Hover = highlight, compoundBrandForeground1Pressed = highlight,
        neutralBackground1 = canvas, neutralBackground2 = canvas, neutralBackground3 = canvas,
        neutralBackground4 = canvas, neutralBackground6 = canvas, neutralBackgroundDisabled = canvas,
        neutralBackground1Hover = hover, neutralBackground1Pressed = hover, neutralBackground1Selected = hover,
        neutralBackground3Hover = hover, neutralBackground3Pressed = hover,
        subtleBackgroundHover = hover, subtleBackgroundPressed = hover, subtleBackgroundSelected = hover,
        brandBackground = highlight, brandBackgroundHover = highlight, brandBackgroundPressed = highlight,
        brandBackgroundSelected = highlight, compoundBrandBackground = highlight,
        compoundBrandBackgroundHover = highlight, compoundBrandBackgroundPressed = highlight,
        neutralStroke1 = text, neutralStroke2 = text, neutralStrokeAccessible = text,
        neutralStroke1Hover = highlight, neutralStroke1Pressed = highlight,
        neutralStrokeAccessibleHover = highlight, neutralStrokeAccessiblePressed = highlight,
        neutralStrokeDisabled = gray, brandStroke1 = highlight, compoundBrandStroke = highlight,
        compoundBrandStrokeHover = highlight, compoundBrandStrokePressed = highlight,
        strokeFocus2 = text,
    }
end

registerDesign("fluentHighContrast", {
    base = "fluent",
    label = "Fluent high contrast",
    dark = true,
    modes = {
        light = {
            seed = "#903909",
            tokens = contrast("#FFFAEF", "#202020", "#676767", "#903909", "#FFF5E3", "#00009F", "#F2E6D0"),
        },
        dark = {
            seed = "#8EE3F0",
            tokens = contrast("#000000", "#FFFFFF", "#A6A6A6", "#8EE3F0", "#263B50", "#75E9FC", "#262626"),
        },
    },
    tokens = { strokeWidth = 2, focusStrokeWidth = 3 },
})
