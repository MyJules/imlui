# Theming

The theme is plain data, decided in Lua. `theme{...}` builds an `imlui::Theme`, which holds the design (the skin
that draws the controls), a Material 3 color scheme generated from one seed color, a shape scale, spacing, font scale
and the text fonts. It can also override
any color role, any raw `ImGuiCol_*` color and many `ImGuiStyle` fields. The engine applies it **between frames**. Scripts start
from the default theme on every (re)load: the app's default design (the first skin its build lists, see
[Designs](#designs)), seed `#6750A4`, dark, `preset = "design"`.

## The theme table

```lua
theme {
    design    = "material",   -- the skin that draws the controls: "material" or "fluent"; see Designs
    tokens    = { controlHeight = 32, controlRadius = 4 }, -- the design's metrics and its skin's own; see Tokens
    preset    = "design",     -- or "imgui-dark" | "imgui-light" | "imgui-classic"
    seed      = "#6750A4",    -- any color spec; the scheme is generated from it
    dark      = true,         -- or "system": the OS's light or dark mode; see System colors and dynamic color
    dynamicColor = false,     -- true: Android 12+'s dynamic color (the wallpaper's colors); elsewhere the seed's
    highContrast  = "system", -- true | false | "system": the OS's contrast theme; see High contrast
    reducedMotion = "system", -- true | false | "system": no animations; see Reduced motion
    spacing   = 8,            -- base spacing unit (dp)
    fontScale = 1.0,
    shape     = { extraSmall = 4, small = 8, medium = 12, large = 16, extraLarge = 28 },
    colors    = { primary = "#FF5722", surface = "surfaceContainerLow" }, -- override any color role
    imgui     = { WindowBg = "#101010" },                      -- override any ImGuiCol_*
    style     = { FrameRounding = 6, ItemSpacing = { 10, 6 } }, -- override ImGuiStyle fields
    fonts     = { regular = "app:/fonts/Inter-Regular.ttf", mono = "app:/fonts/JetBrainsMono.ttf" }, -- see Fonts
    icons     = { close = "dismiss" },                         -- the app's icon aliases; see Icons
}
```

| Field | Type | Default | Meaning |
|---|---|---|---|
| `design` | string | `"material"` | The design: a skin that draws and measures the controls (`"material"`, `"fluent"`, or a skin the app registered in C++), or a design registered from Lua on one ([Designs from Lua](#designs-from-lua)). The theme starts from the design's values; its own win. An unknown name (or a value that isn't a string) reports an error (`theme.design: unknown design 'x' (registered: 'fluent', 'material'; ...)`) and keeps `"material"`. See [Designs](#designs). |
| `tokens` | `{ token = value }` | the design's | Overrides of the design's tokens: the shared metrics every skin draws with (control height, radii, strokes, focus and underline styles, padding, density), the selection, hover and pressed fills of the features' neutral looks, and the design's skin's own (Fluent's alias colors, Material's state-layer opacities and ripple; `tokensOf(design)` lists them). An unknown token, or a value of the wrong kind or out of range, reports an error and keeps the default. See [Tokens](#tokens). |
| `preset` | string | `"design"` | `"design"` has the design map the theme onto `ImGuiStyle` (under Material the scheme and the tokens, see [Tokens under Material](#tokens-under-material); under design `"fluent"`: the Fluent colors and its tokens, see [The Fluent design](#the-fluent-design); a design with no mapping of its own: the scheme's colors and the spacing and shape scale). `"imgui-dark"`, `"imgui-light"` and `"imgui-classic"` use ImGui's stock styles instead. The skins always draw with the scheme. Another name (or a value that isn't a string) reports an error (`theme.preset: unknown preset 'x' (one of: 'design', 'imgui-dark', 'imgui-light', 'imgui-classic')`) and keeps `"design"`. |
| `seed` | color | `"#6750A4"` | Seed color: hex, `{r,g,b,a}`, or a role (`"primary"`, `"tertiary/1"`) of the theme currently in effect. An invalid value reports an error and keeps the default. |
| `dark` | bool or `"system"` | the design's `dark` (its default mode), else `true` | Dark or light scheme. `"system"` follows the OS's light or dark mode (Android's dark theme, Windows' app mode, macOS's appearance), dark where it doesn't say; see [System colors and dynamic color](#system-colors-and-dynamic-color). Another string reports an error (`theme.dark: expected a boolean or "system"`) and keeps `true`. |
| `dynamicColor` | bool | `false` | Material You: on Android 12 and later the scheme is made from the system's dynamic color palettes (the wallpaper's colors), and `seed` is ignored; elsewhere `seed` makes it as usual. See [System colors and dynamic color](#system-colors-and-dynamic-color). |
| `highContrast` | bool or `"system"` | `"system"` | High contrast: the colors of the OS's contrast theme, or imlui's own where it has none, in place of the design's and this table's. `"system"`: when the user has it on. See [High contrast](#high-contrast). |
| `reducedMotion` | bool or `"system"` | `"system"` | No animations: what would move is at its end at once. `"system"`: when the user turned animations off. See [Reduced motion](#reduced-motion). |
| `spacing` | number | `8` | Base unit for ImGui paddings and spacings. It's also the default gap in `Column` and `Row`. 0 to 10000. |
| `fontScale` | number | `1.0` | Multiplies every text size. Glyphs are rasterized at the final size, so text stays sharp. 0.25 to 4; text is at most 512 pixels tall whatever the scale, zoom and monitor (see [Typography](#typography)). |
| `shape` | table | see above | Material shape scale: corner radii in dp, each 0 to 10000. Material's controls and looks read it (a card's and a scroll view's corners, menus, `overlayRadius`'s default), and so does ImGui's style under a design with no mapping of its own; Fluent's controls don't: every design's corners are the [tokens](#tokens) `controlRadius` and `overlayRadius`, which Fluent reads alone. A few parts drawn the same under every design take it too: a clickable element's focus ring (`medium`), a drag preview (`small`), a popup's offset from its anchor (`extraSmall`). |
| `colors` | `{ role = color }` | — | Overrides generated roles. Values are [color specs](#color-specs); role names refer to the scheme generated from this table's `seed`/`dark` (before any overrides). An unknown role or invalid color reports an error. |
| `imgui` | `{ ImGuiColName = color }` | — | Raw ImGui color overrides by name (`"WindowBg"`, `"Text"`, ...), applied after the preset. Values are [color specs](#color-specs), with roles from this table's generated scheme. An unknown name or invalid color reports an error. |
| `style` | `{ Field = n \| {x, y} }` | — | Raw `ImGuiStyle` overrides, applied after the preset. An unknown field or a value out of range (below) reports an error. |
| `fonts` | `{ key = resource name }` | the design's faces (Material's Roboto) | The type scale's faces, named fonts and glyph fallbacks. See [Fonts](#fonts). |
| `icons` | `{ name = icon name }` | none | The app's icon aliases: a plain icon name -> the name it draws, plain or qualified (`{ close = "dismiss", back = "material:arrow_back" }`), looked up before the icon packs (see [Icons](#icons)). A key that isn't a plain name or a value that isn't an icon name reports an error (`theme.icons.close: expected an icon name ...`) and is left out. |

The table fields (`tokens`, `shape`, `colors`, `imgui`, `style`, `fonts`, `icons`) must be tables: another value
reports an error (`theme.colors: expected a table`) and the section keeps its defaults. In `tokens`, `colors`, `imgui`,
`style`, `fonts` and `icons`, a key that isn't a name (`colors = { "#FF0000" }`) reports an error (`theme.colors: keys
must be role names`) and is skipped. A field the theme doesn't take (a typo such as `dakr`, or a design's own field
such as `label`) reports an error with the fields it takes (`theme: unknown field 'dakr' (known: colors, dark, ...)`),
as [`registerDesign`](#designs-from-lua) does, and the rest of the table still applies.

**The window's title bar follows the theme.** On Windows the engine colors the native title bar with the theme's
`WindowBg` and `Text` colors (whatever the preset or overrides make them): Windows 11 takes both exactly; Windows 10
(20H1 and later) switches the title bar to dark mode when `WindowBg` is dark. It's set before the window first
shows and follows every theme change. Other platforms keep their own title bar.

`style` accepts these fields: `Alpha`, `DisabledAlpha`, `WindowPadding`, `WindowRounding`, `WindowBorderSize`,
`WindowMinSize`, `WindowTitleAlign`, `ChildRounding`, `ChildBorderSize`, `PopupRounding`, `PopupBorderSize`,
`FramePadding`, `FrameRounding`, `FrameBorderSize`, `ItemSpacing`, `ItemInnerSpacing`, `CellPadding`,
`IndentSpacing`, `ScrollbarSize`, `ScrollbarRounding`, `GrabMinSize`, `GrabRounding`, `TabRounding`,
`TabBorderSize`, `TabBarBorderSize`, `TabBarOverlineSize`, `ButtonTextAlign`, `SelectableTextAlign`,
`SeparatorTextBorderSize`, `SeparatorTextAlign`, `SeparatorTextPadding`. A number sets a scalar field, and
`{x, y}` sets a vector field (a number sets both of its components; a table needs both).

Values are checked, since ImGui asserts on some of them: every component must be a finite number of at most 10000
in magnitude, `Alpha` and `DisabledAlpha` must be in 0..1, both components of the text alignments (`WindowTitleAlign`,
`ButtonTextAlign`, `SelectableTextAlign`, `SeparatorTextAlign`: 0 is left or top, 1 right or bottom) in 0..1, and
both components of `WindowMinSize` at least 1. A style
value, `spacing`, `fontScale` or a radius out of its range, or one that isn't a number, reports an error
(`theme.style.Alpha: must be in 0..1`) and is ignored: the field keeps its default. A `Theme` built in C++ is held to the same limits by `setTheme`, which
clamps `fontScale`, `spacing`, the radii and every color (`seed`, the scheme's roles, `imguiColors`: to 0..1, NaN as 0) and drops style overrides it can't apply (`styleValueProblem`). Sizes are
scaled by the DPI scale and zoom like the defaults (ImGui truncates them to whole pixels); `WindowMinSize` stays at
least 1 pixel at any zoom, and `ItemSpacing.x` is applied as at least 0 (ImGui's menus store it as an unsigned
width; a negative `ItemSpacing.y` is kept).

After the preset and the overrides, every style size is scaled by the DPI factor
(`ImGuiStyle::ScaleAllSizes`, which truncates to whole pixels). Line widths are the exception: a border or line that
is set (`WindowBorderSize`, `ChildBorderSize`, `PopupBorderSize`, `FrameBorderSize`, `TabBorderSize`,
`TabBarBorderSize`, `TabBarOverlineSize`, `SeparatorTextBorderSize`, and ImGui's `SeparatorSize`, `ImageBorderSize`,
`DragDropTargetBorderSize`, `TreeLinesSize`, `InputTextCursorSize`) becomes `max(1, round(width × scale))`, as the
skins round their strokes, so a 1dp border is 1px at 50% or 90% zoom (truncated, it was 0 and ImGui drew none) and
2px at 150%, like a skin's; a width of 0 stays 0.

`theme()` returns the generated scheme. Related functions: `scheme()`, `schemeFor(t)`, `themeState{}` and
`color.*`. See [Lua API](lua-api.md#theme).

## Designs

`design` picks the **skin**: the C++ object that draws every control (buttons, toggles, fields, menus, cards,
dialogs, tooltips, ...), reports its natural size, and gives the chrome some elements draw themselves (window and bar
backgrounds, table rules). imlui has two, `"material"` (Material 3) and `"fluent"` (Fluent 2 as Fluent UI React v9
draws it on the web, the look of Teams and Office on the web and on macOS: the same on every OS). An app has the ones
its build names, and the first one it names is its default design, what a theme with no `design` draws with. An app
adds its own in C++ with `registerSkin(name, factory)` (see [Writing a skin](extending.md#skins)), or a whole design
with `registerSkin(name, design, factory)` (see [Registering a design](extending.md#registering-a-design)), and a
script picks it by name:

```lua
theme { design = "fluent", dark = false }               -- Fluent's own brand blue, #0F6CBD
theme { design = "fluent", dark = false, seed = "#7E3BD8" } -- a brand ramp of this hue
```

**Which skins an app has** is decided when it is built, and every app decides: there is no default. Its CMake lists
the skins it draws with, and only those are registered. Every skin is an *add-on skin*: its code and its fonts are
in a target of their own, Material's in `imlui::skin_material` (with Roboto), Fluent's in `imlui::skin_fluent` (with
Selawik), which an app links only when it chooses it, so an app that draws with one doesn't carry the other (an
Android app's library and APK stay smaller, and stay so as more skins are added). The library itself has no look and
no fonts of its own. Each skin draws with an
[icon pack](#icons), an add-on too, which comes with it: Material's is `material` (Material Icons), Fluent's `fluent`
(Fluent UI System Icons).

```cmake
imlui_add_app(my_app main.cpp BACKENDS gui SKINS material)         # Material only, with Material Icons
imlui_add_app(my_app main.cpp BACKENDS gui SKINS fluent)           # Fluent only, with Fluent's icons: no Material design at all
imlui_add_app(my_app main.cpp BACKENDS gui SKINS material fluent)  # both, each with its icons; Material is the default design
imlui_add_app(my_app main.cpp BACKENDS gui SKINS fluent material)  # both; Fluent is the default design
imlui_set_skins(my_tool material)                                     # the same for a target made with add_executable
```

The first skin listed is the app's default design: a theme with no `design` draws with it, and so does a theme whose
`design` the app doesn't have. A program that links `imlui::imlui` and lists no skin stops the configure with an error
that names it and shows the line to add; so does `imlui_add_app` without `SKINS` (unless the cache variable
`IMLUI_SKINS` gives the list, e.g. `-DIMLUI_SKINS=material` for every app of a build; it is empty by default).
`ICONS` adds packs besides the skins' (see [Icons](#icons)); `IMLUI_ICONS` is its default. The app's UI test
executable is a program of its own that takes the app's list, in the same order
(`imlui_add_ui_tests(my_app_uitests APP my_app)`, see [UI tests](ui-tests.md)). A program that links imlui and draws
no UI chooses `none` (`imlui_set_skins(my_tool none)`, see [Getting started](getting-started.md#2-srccmakeliststxt)).
How it works:
[Add-on skins](architecture.md#add-on-skins); a skin of your own as an add-on: [Adding a design](extending.md#adding-a-design).

A script asks which designs there are with `designs()` (`ui.designs()`, see **Listing them** below): every
registered skin (an entry without `base`: `"fluent"` and `"material"` in an app built with both, the skins the app's
build chose and those it registered in C++) and the designs built on them, sorted by name, so a settings page can
offer exactly those:

```lua
local names = {}
for _, d in ipairs(designs()) do names[#names + 1] = d.name end
ComboBox {
    label = "Look", options = names,
    onValueChanged = function(self, name) theme { design = name } end,
}
```

A design the app doesn't have is an error, reported with the ones it has, and the theme keeps the default design:
`theme { design = "fluent" }` in an app built with `SKINS material` logs `theme.design: unknown design 'fluent'
(registered: 'material'; ...): using 'material'`.

A skin decides how controls look and how big they are; the rest of the theme stays what it is under every design:
the color scheme and its roles (a skin draws with them), `spacing`, `fontScale`, the fonts and the ImGui `preset`.
`shape` stays too, but it is Material's scale: Fluent's corners are the `controlRadius` and `overlayRadius` tokens,
the radii every design takes (see `shape` in the table above). The design switches with the theme, at the start of the next frame, and layouts follow the new sizes on
that frame. `themeState` works too (`themeState { design = "material" }`).

Besides its skin, a design brings defaults for the parts of the theme it changes: a seed (Material's `#6750A4`,
Fluent's brand blue), its tokens, its type ramp, its text faces, its icons and its mapping of ImGui's own style. A
theme's own values still win over them (`seed`, `tokens`, `fonts`, `style`, `imgui`). A design registered with a skin
alone takes the default design's.

Material and Fluent are peers: each skin, with its controls and its design's data, lives in its own folder,
`src/imlui/skin/material/` (`MaterialSkin`, the `md::` controls, and `material::design()`, module
`imlui.skin.material.design`: Material 3's tokens and type scale, the seed, the Roboto faces, the name of its icon pack
and its ImGui style) and `src/imlui/skin/fluent/` (`FluentSkin` and `fluent::design()`), each with its own manifest of
fonts, `resources.lua`. The icon packs have folders of their own, `src/imlui/icons/material/` and
`src/imlui/icons/fluent/`. The core knows no design by name: an unknown name falls back to the app's default design,
the first skin its build chose. A skin of your own usually derives from `MaterialSkin` or `FluentSkin`, and keeps that
skin's controls where it overrides none ([Writing a skin](extending.md#skins)).

### Designs from Lua

A script makes a design of its own, without C++, by registering it on one the app has: `registerDesign(name, t)`
(`ui.registerDesign`). The new design draws with its base's skin, and its table changes the rest: the seed and the
colors (for both modes or for each), the tokens, the shape scale and spacing, the type ramp, the fonts, the icon
aliases and ImGui's own style. A theme then picks it by name like a skin:

```lua
registerDesign("ocean", {
    base = "material",                 -- required: the design it is built on, registered before it
    label = "Ocean",                   -- what designs() lists; default: the name
    seed = "#006874",                  -- both modes; a mode's section wins (below)
    colors = { tertiary = "#7A5BA6" },
    imgui = { TextSelectedBg = "primary/0.3" },
    dark = "system",                   -- the mode of a theme with no `dark`: true, false or "system"
    modes = {                          -- each mode's own, over the values for both
        light = { colors = { surface = "#F5FAFB" } },
        dark = { seed = "#4FD8EB", colors = { surface = "#0B1416" }, imgui = { WindowBg = "surface" } },
    },
    tokens = { controlRadius = 8, density = 0.95 },
    shape = { medium = 16 }, spacing = 8,
    type = { bodyMedium = { size = 15, lineHeight = 22 }, labelLarge = { weight = "regular" } },
    fonts = { regular = "fonts/Inter-Regular.ttf", medium = "fonts/Inter-Medium.ttf" },
    icons = { close = "material:close_fullscreen" },
    style = { ScrollbarRounding = 0 },
})

theme { design = "ocean", tokens = { density = 1 } } -- the theme's own values win
```

| Field | Meaning |
|---|---|
| `base` | Required. The design it is built on: a skin (`"material"`, `"fluent"`, an app's) or a design a script registered before. Its skin draws the controls. |
| `label` | The name a settings page shows (`designs()`); default: the design's name. |
| `seed`, `colors`, `imgui` | As the theme's: the seed of a theme with this design and no `seed` of its own, color role overrides and raw ImGui colors, in both modes. Color specs whose roles are the scheme the theme generates (before any override). |
| `dark` | The design's default mode, as the theme's `dark`: `true`, `false` or `"system"`, the mode of a theme with no `dark` of its own (the theme's `dark` wins). `"system"` follows the OS's mode, and the theme is made again when it changes, as `theme { dark = "system" }` is. A table here is reported (a mode's values go in `modes`). |
| `modes` | `{ light = { ... }, dark = { ... } }`: each a table of `seed`, `colors`, `imgui` and `tokens` for that mode, over the ones for both. (`light` at the top level is reported as an unknown field that points here.) |
| `tokens` | Its tokens over its base's ([Tokens](#tokens)): the shared ones and its skin's own (a design on `"fluent"` sets Fluent's alias colors, `neutralBackground1 = "#000000"`). A mode's `tokens` win over these, per token. |
| `shape`, `spacing` | The shape scale and spacing a theme with the design starts from. |
| `type` | Its type ramp: the text styles it changes in its base's, by name, each `{ size = dp, lineHeight = dp, weight = "regular" \| "medium" }` (any of them). |
| `fonts` | As the theme's ([Fonts](#fonts)), relative names resolved against the folder of the script that registers the design. Each must be a file when the design is registered (an app's or the library's, or a system font, `system:/fonts/<file>`, the OS has; a folder isn't one), else it is reported and the base's stays (a `fallback` list keeps the base's when none of its files is there); it loads when a theme uses it. A system font this run can't read isn't reported: it is left out the same way, and a named one is still declared ([Fonts](#fonts), "System fonts"). |
| `icons` | Icon aliases, as the theme's. |
| `style` | Raw `ImGuiStyle` overrides, as the theme's. |

**What wins.** A theme with the design is made from, in order: its base design, the design's values for both modes,
the design's section for the theme's mode, the theme's own table. Maps merge per key (a theme's `colors = { primary =
... }` keeps the design's `tertiary`; a theme's `fonts = { medium = ... }` keeps the design's `regular`), scalars
replace. Only a theme sets `design`, `dynamicColor`, `fontScale` and `preset`; only a design `base`, `label`, `modes`
and `type`; both set the rest (`dark` in both is the mode: the theme's, else the design's default).

**A snapshot.** A design is its base as it was when it was registered, with its table over it: registering the base
again later changes nothing in it. The base must be registered first (a skin, or a Lua design registered earlier),
and a design can't be its own ancestor: registering it again on itself, or on a design built on it, is an error
(`registerDesign('a').base: 'b' is built on 'a'; a design can't be its own ancestor`). Its icon pack is its base's. A
Lua design can't take the name of a design registered in C++ (`"material"`, `"fluent"`, an app's skin); when C++
registers a skin under a Lua design's name later (`registerSkin`), the name is the skin's from then on, and a reload
no longer clears it. Registering a Lua design again replaces it; when the
theme in effect names it, the theme is made again with it (its seed and colors are made with the theme).

**Errors.** A problem with the call registers nothing and is an error at the caller: a name that isn't a letter
followed by letters, digits, `_` or `-`, a `t` that isn't a table, an unknown `base` (`registerDesign('ocean').base:
unknown design 'materia' (registered: 'fluent', 'material'; a Lua design is built on a design registered before
it)`), a base that would make it its own ancestor, a C++ design's name. A field's problem is reported as the theme's are, named after the design, and the field is
skipped: `registerDesign('ocean').tokens.controlHeight: expected a number in 8..200`, `registerDesign('ocean'): unknown
field 'colours' (known: base, colors, dark, ...)`, `registerDesign('ocean').fonts.regular: no font file
'app:/fonts/Inter.ttf'`. A theme that names a design before it is registered gets the unknown design error (which says
to register it first).

**The script's designs.** The designs a script registers are its own: a reload (a changed file, `ui.reload()`) starts
without them and the script registers them again; a reload that fails puts them back with the theme. Designs
registered in C++ are never touched.

**Listing them.** `designs()` (`ui.designs()`) gives every name a theme accepts, sorted by name, as `{ name, label,
base, skin, dark, source }` (`base` nil for a skin): `{ { name = "fluent", label = "Fluent", skin = "fluent" }, { name =
"material", label = "Material", skin = "material" }, { name = "ocean", label = "Ocean", base = "material", skin =
"material", dark = "system", source = "app:/main.lua" } }`. `dark` is the design's default mode, the mode of a theme
with no `dark` of its own (`true`, `false` or `"system"`; nil when the design has none, as Material and Fluent: a
theme is then dark); `source` is the script that registered a Lua design (its full resource name; nil for a design
registered in C++, or when the registering script isn't known: a tail call `return registerDesign(...)`, a chunk from
`load()` or C++, whose relative font names resolve against `app:/`), so a page can tell the designs one file adds; the skins alone are the entries without `base`. `schemeFor { design = "ocean" }` gives the scheme a theme with it
would have, and `tokensOf("ocean")` the tokens it takes ([Tokens](#tokens)).

**Under Fluent.** A design built on `"fluent"` draws with Fluent's skin (the same instance: switching between them
makes no new skin), with its tokens and its brand: Fluent's controls make their brand ramp from the seed, or from
`colors.primary`, and the design's `imgui` colors apply over Fluent's ImGui style. The other color roles don't change
Fluent's controls; its alias colors do, as [Fluent's tokens](#fluents-tokens), for both modes or per mode. A
high-contrast design on Fluent (the one the skin test kit checks, `tests/designs/fluent_high_contrast.lua`):

```lua
local function contrast(canvas, text, highlight, onHighlight)
    return { neutralBackground1 = canvas, neutralForeground1 = text, neutralStroke1 = text,
             brandBackground = highlight, neutralForegroundOnBrand = onHighlight, strokeFocus2 = text --[[ ... ]] }
end
registerDesign("fluentHighContrast", {
    base = "fluent", dark = true,
    modes = {
        light = { seed = "#903909", tokens = contrast("#FFFAEF", "#202020", "#903909", "#FFF5E3") },
        dark = { seed = "#8EE3F0", tokens = contrast("#000000", "#FFFFFF", "#8EE3F0", "#263B50") },
    },
    tokens = { strokeWidth = 2, focusStrokeWidth = 3 },
})
```

In C++, the same starting values make a `Theme` with `themeFor(design, dark)` (`imlui.theme.theme_for`); a design's
parts are the fields of `Design` ([Registering a design](extending.md#registering-a-design)).

### The Fluent design

`design = "fluent"` draws with the [tokens](#tokens) (Fluent 2's medium size, plus the theme's `tokens`) and the
[Fluent colors](#fluent-colors): Fluent 2's alias tokens for light and dark, with Fluent's neutral greys and a brand
ramp made from the theme's `seed` (or its `primary`, when `colors = { primary = ... }` sets one). A Lua theme with
design `"fluent"` and no `seed` takes Fluent's web brand blue, `#0F6CBD`, and then draws exactly Fluent's
`webLightTheme` / `webDarkTheme` colors. Text follows Fluent 2's type ramp (see [Typography](#typography)); control
labels are in Fluent's body size (`bodyMedium`, 14dp).

The look is Fluent 2's cross-platform (web) flavour, not Windows 11's: no Mica, no darker bottom edge on controls,
no translucent WinUI fills, and nothing read from the OS, so an app looks the same on Windows, macOS and Linux. The
values come from Microsoft's MIT-licensed sources, [microsoft/fluentui](https://github.com/microsoft/fluentui)
`packages/tokens/src` at commit `8382188946052f341180ac87c0ad8884322b00c8` (`alias/lightColor.ts`,
`alias/darkColor.ts`, `global/colors.ts`, `global/brandColors.ts`, `global/borderRadius.ts`, `global/spacings.ts`,
`global/strokeWidths.ts`, `global/fonts.ts`, `global/typographyStyles.ts`, `global/durations.ts`, `global/curves.ts`,
`utils/shadows.ts`) and the v9 component
styles (`react-button`'s Button, `react-input`'s Input, `react-tabster`'s focus outline; for the containers
`react-card`, `react-menu`, `react-combobox`'s Listbox, `react-popover`, `react-tooltip`, `react-dialog`, `react-toast`,
`react-message-bar`, `react-tabs`, `react-accordion`, `react-nav`, `react-drawer`, `react-table`; their motion from
`react-motion-components-preview` and the components' `*Motion` and `*.styles.ts` files).

**Fonts and icons.** Fluent draws text with **Selawik** Regular and Semibold (the Medium weight: titles, labels),
Microsoft's open-source stand-in for Segoe UI with its metrics (SIL OFL 1.1), and icons with **Fluent UI System Icons**
Regular (MIT, its icon pack `fluent`), bundled with the Fluent skin and its pack (`imlui:/fonts/`). A face the theme
sets in `fonts` wins over Selawik, each face on its own. Selawik has Latin alone: Cyrillic, Greek, Vietnamese and the
rest of Latin come from **Noto Sans** (SIL OFL 1.1), bundled too, matched to each weight; its arrows from **Inter**, as
Material's ([Fonts](#fonts)). Under Fluent, a name its pack has (Fluent's own names: `home`,
`settings`, `search`, `add`, `dismiss`, `checkmark`, `chevron_down`, ...; see [Icons](#icons)) draws the Fluent glyph;
any other name draws with the app's other icon packs (Material Icons when it links it), unless the theme's `icons` map
gives the app's name a Fluent one. Material always uses the theme's fonts and its own pack first.

**Steps 1 to 4.** The colors, tokens, fonts and icons (step 1), the controls (step 2: buttons, toggles,
ranges, inputs, tags and toggle-button groups follow Fluent UI React v9's component styles, `react-button`,
`react-checkbox`, `react-radio`, `react-switch`, `react-slider`, `react-progress`, `react-spinner`, `react-field`,
`react-input`, `react-textarea`, `react-spinbutton`, `react-combobox`, `react-tags` at the same commit, in their
rest, hover, pressed, disabled, focus and checked states, at the medium size and following the tokens) and the
containers (step 3: Fluent's shadows, cards, menus and flyouts, tooltips, dialogs, the snackbar, tabs, navigation,
accordions, tables, windows) and the polish (step 4: motion, line heights, the three sizes in light and dark) are
Fluent 2's. What is left is listed in the [Roadmap](roadmap.md).

**Motion.** Fluent 2's duration tokens (`durationUltraFast` 50ms, `Faster` 100, `Fast` 150, `Normal` 200, `Gentle`
250, `Slow` 300, `Slower` 400, `UltraSlow` 500) and curves (`curveEasyEase` `cubic-bezier(0.33, 0, 0.67, 1)`,
`curveDecelerateMid` `(0, 0, 0, 1)`, `curveDecelerateMax` `(0.1, 0.9, 0.2, 1)`, `curveAccelerateMid` `(1, 0, 1, 1)`,
`curveAccelerateMin` `(0.8, 0, 0.78, 1)`, ...) drive the controls' motion
([how](architecture.md#fluent-motion-shadows-and-colors)). Each control moves as its v9 component does:

| What | Motion |
|---|---|
| Buttons, icon buttons, tags, segments | background, border and colors fade between rest, hover and pressed over `durationFaster` along `curveEasyEase`; into disabled at once |
| `Switch` | the thumb's slide and the track's colors over `durationNormal` along `curveEasyEase` |
| `Checkbox`, `RadioButton`, `Slider` | none: v9's indicators and thumb change at once |
| An input's underline | in over `durationNormal` along `curveDecelerateMid`, out over `durationUltraFast` along `curveAccelerateMid` |
| `TabBar`, `SegmentedButton` | the indicator slides over `durationSlow` along `curveDecelerateMax` |
| `NavigationItem` | the selection over `durationFaster`, linear |
| Menus, the `ComboBox` list, the `ColorPicker` flyout | enter only: a fade and a 10dp slide from the anchor's side over `durationSlower` along `curveDecelerateMid` (MenuSurfaceMotion, PopoverSurfaceMotion); they close at once |
| `Dialog` | enter: a fade and a scale from 0.85 over `durationGentle` along `curveDecelerateMid`; exit: back to them over `durationGentle` along `curveAccelerateMin`, drawn but taking no input until it has gone (DialogSurfaceMotion); the backdrop fades out with it over `durationGentle` along `curveEasyEase` (DialogBackdropMotion) |
| `ModalNavigationDrawer` | in over `durationGentle` along `curveDecelerateMid`, out along `curveAccelerateMin`, the pane fading with its slide (OverlayDrawerMotion, size small) |
| Snackbar (Toast) | a fade over `durationSlower` along `curveEasyEase`, in and out (CollapseDelayed's; its room in a toast stack isn't needed by one floating toast) |

A surface's enter motion fades, moves and scales what its window drew; its layout and hit area stay put while it
moves. With [reduced motion](#reduced-motion) none of it runs.

**Line heights.** Text of several lines spaces them by Fluent 2's line heights (`lineHeightBase*` / `Hero*`: body1 20dp
for its 14dp text, caption1 16dp, body2 and subtitle2 22dp, subtitle1 28dp, ...), as Material's does by Material 3's:
see [Typography](#typography).

**Sizes and modes.** The small, medium and large [token presets](#tokens) were checked together in light and dark:
the controls a form puts in a row (buttons, text fields, spin boxes, combo boxes, color fields, segmented buttons,
tags, icon buttons) are `controlHeight` high at each, their labeled fields one height, the icons the preset's
`iconSize` (`fluent_presets_test.cpp`).

**Shadows.** Fluent 2 lifts its surfaces with shadows instead of borders (their stroke is transparent): `shadow4`
under a card, `shadow8` under a tooltip or a toast, `shadow16` under a menu or a list flyout, `shadow28` under a
floating window, `shadow64` under a dialog or the overlay drawer. Each token is two CSS box shadows, an ambient one
(`0 0 blur`) and a key one (`0 y blur`), black at 12% / 14% in light and 24% / 28% in dark.
Both are drawn together around the element's rounded outline, nothing inside it (its opaque fill covers that), at
about a microsecond a shadow ([how](architecture.md#fluent-motion-shadows-and-colors)).

Every control is Fluent-drawn:

| What | Fluent look |
|---|---|
| `Button` | Fluent UI React v9's Button (medium): `controlHeight` high (32dp), `paddingX` (12dp) on each side, the label in body1Strong (14dp **Semibold**, `labelLarge` under Fluent), an `iconSize` (20dp) icon 6dp from it (three quarters of `gap`, v9's spacingHorizontalSNudge), at least **96dp wide** (8 × `paddingX`, at most 96dp × `density`: 64dp at the small preset, as v9's small button); icon-only (`text = ""` with an `icon`) a `controlHeight` square, v9's iconOnly. 4dp corners (`controlRadius`). `filled` and `tonal` are the **primary** button, `brandBackground` (Hover, Pressed; an accent outline with `tokens = { buttonFill = "outline" }`), `outlined` and `elevated` the **secondary** button (`neutralBackground1` inside a 1dp `neutralStroke1` border, their Hover and Pressed), `text` the **subtle** button (transparent at rest, `subtleBackgroundHover` / `Pressed`, its icon `neutralForeground2BrandHover` / `BrandPressed`), `fab` a primary button 16dp taller with the overlay radius (square without a label; no minimum width). Disabled: `neutralBackgroundDisabled` and `neutralForegroundDisabled`, a `neutralStrokeDisabled` border on the secondary button only (the subtle one stays transparent). Keyboard focus (Tab, arrows; Space or Enter clicks) shows v9's focus indicator: a `focusStrokeWidth` (2dp) `strokeFocus2` stroke at the control's edge (`focusOffset` 0; with a larger offset a thin `strokeFocus1` inner stroke shows too), and on a primary button a 1dp `neutralForegroundOnBrand` ring inside it while not hovered. A mouse click shows none. |
| `IconButton` | v9's icon-only Button and ToggleButton: a `controlHeight` square (32dp; Material's is a 48dp touch target) with the control radius and an `iconSize` icon. `standard` is a **subtle** button (its icon turning brand on hover and press), `filled` a **primary** one, `tonal` and `outlined` **secondary** ones. A toggle (`checked` set) draws v9's ToggleButton: `filled` unchecked is secondary and checked a primary toggle (`brandBackgroundSelected` at rest); `tonal` and `outlined` checked are a checked secondary toggle (`neutralBackground1Selected` inside `neutralStroke1`); `standard` checked is a checked subtle toggle (`subtleBackgroundSelected`, `neutralForeground2Selected`). Hovered and pressed, a checked toggle takes the unchecked button's fills. `color` tints the icon unless disabled. |
| `Checkbox` | v9's Checkbox (medium): a **16dp box** (`iconSize` − 4: v9's large 20dp at `iconSize = 24`) with 2dp corners (half the control radius, borderRadiusSmall). Unchecked a 1dp `neutralStrokeAccessible` outline (Hover, Pressed) and no fill; checked a `compoundBrandBackground` fill and border (Hover, Pressed) with v9's 12dp check (Checkmark12Filled) in `neutralForegroundInverted` (white in light, grey 14 in dark); disabled a `neutralStrokeDisabled` outline, no fill, a `neutralForegroundDisabled` check. The check shows at once (v9's has no transition). The layout is v9's: the box `gap` (8dp) in from the left, the label (body text) `gap` × 1.5 (12dp) after it and `gap` after the label; without a label `gap` on both sides (a 32dp square). The label is `neutralForeground3` unchecked (Hover `neutralForeground2`, Pressed `neutralForeground1`), `neutralForeground1` checked, `neutralForegroundDisabled` disabled. `controlHeight` high (at least the box); the whole item is the hit area and the focus rectangle's frame. `checked = "mixed"` is v9's mixed state: no fill, a `compoundBrandStroke` border (Hover, Pressed) around a `compoundBrandForeground1` square half the box with 1.5dp corners (v9's Square12Filled; Hover, Pressed), the label `neutralForeground1`; disabled `neutralStrokeDisabled` and `neutralForegroundDisabled`. A click checks it. |
| `RadioButton`, `RadioGroup` | v9's Radio: a 16dp circle with a 1dp border, unchecked like the checkbox; checked a `compoundBrandStroke` ring (Hover, Pressed) around a 10dp `compoundBrandForeground1` dot (0.625 of the circle; it grows in) and no fill; disabled `neutralStrokeDisabled` and a `neutralForegroundDisabled` dot. Layout and label colors as the checkbox. |
| `Switch` | v9's Switch (medium): a 40 × 20dp pill (2 `iconSize` × `iconSize`; 32 × 16dp at the small preset, v9's small switch) with a 1dp border and a 14dp thumb (0.7 of the track) that slides between the ends. Off a `neutralStrokeAccessible` border and thumb (Hover, Pressed) and no fill; on a `compoundBrandBackground` fill (Hover, Pressed) with no border and a `neutralForegroundInverted` thumb (dark on the light brand in dark). Disabled: off `neutralStrokeDisabled`, on `neutralBackgroundDisabled`, the thumb `neutralForegroundDisabled`. The thumb slides and the colors change over 200ms (`durationNormal`, `curveEasyEase`). `showIcons` is ignored (Fluent's thumb has no icon). Layout as the checkbox's; the label `neutralForeground1`. |
| `Chip` | v9's **InteractionTag** (medium, rounded). `filter` and `input` are filled tags (`neutralBackground3`, Hover, Pressed, with `neutralForeground2` text), `suggestion` and `assist` outline tags (no fill, the subtle fills on hover and press, inside a `neutralStroke1` border; the icon turns `neutralForeground2BrandHover` / `BrandPressed`). A selected chip (but `assist`, which has no selected look) is v9's selected tag: `brandBackground` (Hover, Pressed) with `neutralForegroundOnBrand` text and a `brandStroke1` border; `buttonFill` doesn't apply. Disabled: filled `neutralBackgroundDisabled`, outline `neutralStrokeDisabled`, `neutralForegroundDisabled` text. No check on a selected filter chip (the fill shows it); a leading `icon` stays. `controlHeight` high; v9's widths: `paddingX` / 2 + 1dp (7dp) on each side, the `iconSize` icon and `gap` / 2 (4dp), the label in body text with 2dp on each side. `dismissible` adds v9's **InteractionTagSecondary** after it, a button of its own: the primary part's right padding becomes `gap` (8dp), then a `strokeWidth` divider (`neutralStroke1`; selected `neutralStrokeOnBrand2`, disabled `neutralStrokeDisabled`), the tag padding − 2dp (5dp), the `iconSize` dismiss icon, 5dp and the border (32dp at medium), square corners on its left. Its fill follows its own hover and press like the tag's, its icon the tag's text color turning `neutralForeground2BrandHover` / `BrandPressed` (but on a selected tag); the focus rectangle frames it alone. |
| `SegmentedButton` | A group of v9 **ToggleButtons** (secondary, medium) joined edge to edge: one `neutralStroke1` border around the group, rounded at its outer corners (`controlRadius`), a 1dp `neutralStroke1` divider between segments; each segment a secondary button (`neutralBackground1`, its Hover and Pressed fills), the selected one a checked ToggleButton (`neutralBackground1Selected`). That fill alone hardly shows next to the others (in dark, grey 22 beside grey 16), so the selection is marked as TabList marks its selected tab: the selected label Semibold in `neutralForeground1`, the others Regular in `neutralForeground2` (Hover, Pressed), and a 3dp `compoundBrandStroke` indicator (Hover, Pressed) along the selected segment's bottom, 12dp in from its sides (at most a quarter of its width), sliding to a newly selected segment; the indicator has at least 3:1 contrast with the fills in both modes. The options' icons show on every segment, 6dp from the label. Disabled: `neutralBackgroundDisabled`, `neutralStrokeDisabled`, `neutralForegroundDisabled`. Not a TabList: that is navigation, and `TabBar`'s look, while a segmented button picks a value. `controlHeight` high; each segment `paddingX` + room for an icon + 6dp + the widest label + `paddingX`; `width` sizes the whole. |
| `Slider` | v9's Slider (medium): a 4dp rail ((`iconSize` − 12) / 2: v9's small 2dp at the small preset) with round ends, `neutralStrokeAccessible` with the value part in `compoundBrandBackground` (Hover, Pressed), running between the thumb's radii; steps (at most 40, at least 4dp apart) cut 1dp `neutralBackground1` notches into it. The thumb: `iconSize` (20dp) across, a `neutralBackground1` ring a fifth of it wide around a 12dp `compoundBrandBackground` dot, inside a `neutralStroke1` border a twentieth of it wide; it stays the dot's radius inside the rail's ends. Disabled: the rail `neutralBackgroundDisabled`, the value, dot and border `neutralForegroundDisabled`. While dragging, the value shows in a flyout-colored tooltip above the thumb. `controlHeight` high (at least the thumb), 200dp natural width (unset: fills). Keyboard focus shows the focus rectangle 4dp × 2dp inside the item (v9's offsets); while focused, Left/Right step the value (by `stepSize`, or a hundredth of the range when continuous), PageDown/PageUp by a tenth of the range, Home/End go to `min`/`max` (Up/Down and Tab move the focus on); a keyboard activation leaves the value alone (only the mouse drags). |
| `ProgressBar` | v9's ProgressBar (medium): a 2dp `neutralBackground6` track with the `compoundBrandBackground` bar over it, both with round ends, 240dp natural width; indeterminate, a bar a third of the width sweeps from −33% to 100% in 3 s, its ends fading into the track. |
| `CircularProgress`, `BusyIndicator` | v9's Spinner: a `brandStroke2` (brandStroke2Contrast) track ring with a `brandStroke1` arc, `thickness` dp wide, 3dp when unset (v9's medium spinner); 32dp across unless `size` sets it. Determinate, the arc runs clockwise from the top. Indeterminate, v9's motion: the ring turns once in 1.5 s while the arc grows from 30° to 255° and back (ease-in-out halves). |
| `TextField`, `TextArea` | v9's **Field** with an **Input** (a `TextArea`: a Textarea). The `label` is the field's label above the box (body text, `neutralForeground1`; 2dp, a 20dp line, 4dp: 26dp), `supportingText` the hint below it (caption, `neutralForeground3`, 2dp above a 16dp line); with `error` it is the validation message, `statusDanger.foreground1` after a 12dp error icon and 4dp. The box `controlHeight` high (a `TextArea`'s `height`, 120dp by default, is the label and the box together): `neutralBackground1`, a `strokeWidth` `neutralStroke1` border whose bottom edge is `neutralStrokeAccessible` (Hover; Pressed while focused), `controlRadius` corners. Focused, the **underline** (`compoundBrandStroke`, `inputUnderlineWidth` 2dp; `compoundBrandStrokePressed` while the mouse is held) grows from the middle in 200ms (v9's durationNormal, decelerating) and shrinks back in 50ms on blur (durationUltraFast); keyboard focus shows the underline too, no focus rectangle (v9's). `tokens = { inputUnderline = false }`: a brand border instead, and no darker bottom edge. `error` makes the whole border `statusDanger.border2` while not focused. Disabled transparent inside `neutralStrokeDisabled`, text and placeholder `neutralForegroundDisabled`. Text in body text at `paddingX`, the placeholder `neutralForeground4` (shown whenever the text is empty, as the label is outside). `icon` (`iconSize`, `neutralForeground3`) `paddingX` − 2dp in, the text 4dp after it; `trailingIcon` (or a password's reveal toggle) mirrored at the right, a transparent inner button (`controlHeight` − 8dp square; the icon `neutralForeground2BrandHover` / `BrandPressed`), not a tab stop. Natural width 280dp, as Material's. `variant` doesn't change the look. `required`: v9's Label asterisk 4dp (spacingHorizontalXS) after the label, `paletteRedForeground3` (`neutralForegroundDisabled` when disabled). `labelPosition = "side"`: v9's `orientation="horizontal"`, the label in a column 33% of the field's width (12dp kept free at its right, cut there), its line centered on the box's first `controlHeight`, the box and the hint in the other 67%, no label above; without a label the column stays empty. The natural width is the box's over 0.67. Both apply to every field below. |
| `SpinBox` | v9's **SpinButton**: the field and box as above, the number `paddingX` − 2dp in, and the increment and decrement buttons stacked in a column three quarters of `controlHeight` wide (24dp) at the box's right edge, each half its height: transparent (`subtleBackgroundHover` / `Pressed`), chevrons in `neutralForeground3` (Hover, Pressed), disabled at the range's end. Natural width 200dp. |
| `ComboBox` | v9's **Dropdown** (outline): the field and box as for the text box (the Pressed strokes and the underline while open or focused, `error` the danger border), the selected item in body text at `paddingX` (after the `icon`, as the text box's), a chevron (`iconSize`, `neutralStrokeAccessible`) `paddingX` − 2dp from the right. It opens the menus' flyout surface 4dp below, at least the control's width, scrolling past 8 rows, holding v9's **listbox**: 4dp padding, rows `controlHeight` high and 2dp apart, the `controlRadius` highlight `neutralBackground1Hover` / `Pressed`, text `neutralForeground1`, a 16dp checkmark before the selected row's text (every row keeps its room: 8dp, the check, 6dp, the text), the option's icon after it. With no selected option the box shows no text. Keyboard: the control and the rows are navigable; the active row shows a 2dp `strokeFocus2` border 2dp outside it. Natural width 240dp. |
| `KeyHints` (`FEATURES keyhints`) | Each key a keycap: a `neutralStroke1` outline with borderRadiusSmall (2dp), its name in caption `neutralForeground1`, the keys of a chord 2dp apart; the hint's text in caption `neutralForeground2` (as a menu's shortcut), 6dp after the keys. A hint `compactHeight` high (24dp) with `gap` (8dp) at each end, hovered and pressed as a subtle button (`subtleBackgroundHover` / `Pressed`, the control radius); disabled `neutralForegroundDisabled`. |
| `ColorPicker` (`FEATURES colorpicker`) | A v9 Dropdown showing the color: a swatch (`controlHeight` − 12dp square, half the control radius, a `neutralStrokeAccessible` border), the hex value and the chevron, the `label` as the field's label. It opens a flyout (as the combo box's, 16dp padding) with the color picker (240dp: imlui's, drawn as ImGui's with the Fluent ImGui style's border) and a Fluent text box for the hex value. |
| `DatePicker`, `Calendar` (`FEATURES calendar`) | v9's **DatePicker** and **Calendar** (react-datepicker-compat, react-calendar-compat). The field is the text box above with a `calendar_today` icon. Its flyout, 4dp below, holds the days and, where the window is wide enough (and not for a finger), the year's months beside them, 12dp on both sides of a `neutralStroke2` line. A header of a 14dp Semibold title and two arrows; the weekdays' initials and six weeks of 28dp cells in caption text, the neighbor months' in `neutralForeground4`. Hover, press and the selected day are 24dp squares (`controlRadius`) in the `brandBackgroundInverted` colors, light in both themes, the selected one with a `brandStroke1` border; today a 20dp `brandBackground` circle. Months and years: 4 columns of 40dp squares, the current one `brandBackground`. **Deviations**: a "Clear" link beside "Go to today" when `clearable`, 44dp cells for a finger, and the week's count of rows is always six, so the popup keeps its size. No slide between months. |
| `TimePicker` (`FEATURES calendar`) | v9's **TimePicker**: the text box with the combo box's chevron, and its listbox of times (every `minuteStep` minutes, 30 by default) at most 12 rows high, as wide as the field, the selected time with the checkmark and in view. **Deviation**: when `clearable`, a "Clear" row over a divider above the times, which scroll below it (v9 puts a dismiss icon in the chevron's place). |
| `Card` | Fluent 2's Card (size medium): `elevated` (default) is v9's `filled` card, `neutralBackground1` with a `shadow4` and no stroke; `filled` is `filled-alternative`, `neutralBackground2` with a `shadow4`; `outlined` is `outline`, no fill of its own (the surface it is on) with a `neutralStroke1` stroke and no shadow. The control radius (`controlRadius`, borderRadiusMedium, 4dp) unless `rounding` is set; `color` replaces the fill. The shadow takes the card's height from the frame before (another frame follows when it changed), like Material's. The sizes are Material's (320dp natural width, the content plus `padding` on both sides): the tokens change the look, not the size. The fill it pushes as the surface is opaque (the card fill painted over what it is on). |
| `Dialog` | Fluent 2's Dialog: the `backgroundOverlay` backdrop, `neutralBackground1` with no visible border and a `shadow64`, the overlay radius (borderRadiusXLarge, 8dp), 24dp padding, 320-600dp wide (v9's maxWidth; or `width`), the title in `titleLarge` (Fluent's subtitle1, 20dp Semibold) on a 28dp line, 8dp (v9's gap) above the content. An `icon` is centered above the title in `brandBackground`. Its `actions` are v9's DialogActions: a row 8dp (v9's gap) below the content, the actions 8dp apart, end-aligned (`actionsPosition = "start"`: at the start); they are `Button`s, so Fluent buttons. It leaves with v9's exit motion (see Motion). Opening, closing (Escape or Back closes the top-most popup only) and the shrink-to-fit content are Material's. |
| Snackbar (`ui.snackbar`) | Fluent 2's **Toast** (a transient message floating over the app; a MessageBar is an inline, persistent bar) at the bottom: `neutralBackground1`, no visible border, a `shadow8`, the control radius, 12dp of padding inside a 1dp border, on v9's `auto 1fr auto` grid. The `intent`'s icon (16dp; ToastTitle's media) 8dp before the message (v9's ToastTitle: body text Semibold, `neutralForeground1`): `info` (default) the `info` icon in `neutralForeground2`, `success` `checkmark_circle` in `statusSuccess.foreground1`, `warning` `warning` in `statusWarning.foreground1`, `error` `dismiss_circle` in `statusDanger.foreground1`. v9 draws the Filled InfoFilled, CheckmarkCircleFilled, WarningFilled and DiamondDismissFilled: the bundled icons are Regular only and have no diamond dismiss, so these are the nearest Regular ones. A `body` lies 6dp below the message in its column (v9's ToastBody: body text Regular, `neutralForeground1`). The action a link 12dp after the message, on its first line (`brandForegroundLink`, hover and pressed, underlined while hovered); the close icon a `standard` Fluent `IconButton` (subtle, a `controlHeight` square). 46dp high, 20dp more per wrapped line, and 6dp + 20dp a body line more with a body; the width (from the wider of the message and the body) and the wrapping are Material's. It fades in and out in place over 400ms (`durationSlower`, `curveEasyEase`; `Skin::snackbarTiming()`). |
| `tooltip` | Fluent 2's Tooltip. Its default `normal` appearance: `neutralBackground1`, no visible border, Tooltip's shadow (`shadow8`), the control radius, 12dp padding at the sides and 5dp / 7dp above and below (plus half of caption1's leading), `bodySmall` (Fluent's caption1) in `neutralForeground1`, wrapping at 240dp. Placed as v9's default positioning: centered above the element, 4dp away (below it without room), not at the mouse. `tooltipAppearance = "inverted"` is v9's `inverted` appearance: the same tooltip in `neutralBackgroundStatic` (g20 / g24, dark in both themes) with `neutralForegroundStaticInverted` (white) text. |
| `Divider` | A 1dp `neutralStroke2` line (Material's size and insets). In a menu, Fluent 2's MenuDivider: across the whole menu, 11dp high with the line 5dp down (4dp and the menu list's 2dp gap on each side, less the rows' half gaps), no insets. |
| `Table` | Fluent 2's Table / DataGrid (size medium): `neutralStroke2` rules, the selected row in `subtleBackgroundSelected` with primary text, 8dp cell padding (`spacingHorizontalS`), a 32dp header (`controlHeight`), 44dp rows (`controlHeight` + 12dp, TableCell's medium height) unless the Table sets `rowHeight`; header and body cells in body text (v9's header cells are Regular) and `neutralForeground1`; a header that sorts is `subtleBackgroundHover` / `subtleBackgroundPressed` under the mouse, with a 16dp arrow while the rows are sorted by it; a table with a `border` sits in an outlined Fluent card. |
| `Plot` (`FEATURES charts`) | Material's chart (axis, sizes, gaps, hover) with the series in `brandBackground` (or `color`), `neutralStroke2` gridlines over a `neutralStrokeAccessible` base line, axis labels in `neutralForeground2`, bars with the control radius at the top, and a flyout for the hover readout. |
| `TopAppBar` | WinUI's title/command bar: a 48dp top row (`small`, `center`); `medium` and `large` are 104dp and 128dp with the title below the row. The current surface's color, the title in the primary text color, the same while content scrolls under it. |
| `TitleBar` | Windows 11's title bar (WinUI's TitleBar), the one place the look follows Windows rather than the web: a 32dp bar (Windows' caption height), 16dp of padding, no background of its own. The caption buttons are Windows 11's: 46dp wide and the bar's full height at its very right end, no corners, transparent at rest, `subtleBackgroundHover` / `subtleBackgroundPressed` under the pointer (faded as the buttons' fills are); the close button `#C42B1C` (Windows' caption red; 90% of it pressed) with a `neutralForegroundOnBrand` (white) glyph. The glyphs are Segoe Fluent Icons' caption glyphs drawn as lines (Windows' own, which Fluent UI System Icons' maximize and restore squares aren't): 10dp, a 1dp stroke on whole pixels, a line, a square with 1dp corners, two overlapped squares while maximized, an X (its diagonals between the centers of the corner pixels, with anti-aliased ends); `neutralForeground1`, `neutralForegroundDisabled` while the window isn't active (full again under the pointer). Under Material: a 48dp bar with standard icon buttons (`remove`, `crop_square` / `filter_none`, `close`), their icons at 38% `onSurfaceVariant` while the window isn't active. |
| `Divider`, `Link` | A divider's label in `neutralForeground2`; a link in `brandForegroundLink` (Fluent 2's Link). |
| `ApplicationWindow` | `neutralBackground2`, the app canvas the controls' `neutralBackground1` stands on (unless `imgui = { WindowBg = ... }` sets it). |
| `Window` | `neutralBackground1` with no visible border, title bars of the app's background (`neutralBackground2`); floating (not docked), a `shadow28` with the window radius. Docked, it lies on its area's pane (below). |
| `DockSpace` (docked windows) | Each area a `neutralBackground1` pane with the overlay radius (borderRadiusXLarge, 8dp, a window's), no stroke, on `neutralBackground3`, which the `DockSpace` (and a floating group) paints under its areas (`#F5F5F5` light, `#141414` dark; on the app's `neutralBackground2`, `#FAFAFA`, the white panes barely stood out), the panes 8dp apart (`spacing`) with that background in the gaps; a hovered splitter shows a 3dp `neutralStrokeAccessibleHover` pill 32dp long in its gap (dragged: `compoundBrandStroke`, 48dp). The tab bar at the top of the pane is a TabList (`subtle`): no fill at rest, `subtleBackgroundHover` / `Pressed` (the control radius) under a hovered or pressed tab, which also shows the pending indicator (`neutralStroke1Hover` / `Pressed`); labels in body text, `neutralForeground2` unselected and Semibold (body1Strong) `neutralForeground1` selected; the selected tab's indicator a 3dp `compoundBrandStroke` pill 12dp inside its sides, sliding between tabs; no divider under the bar; the focus rectangle inside a tab. A floating group of docked windows has a floating window's `shadow28`. See [Docking](#docking). |
| `ScrollView` | The overlay radius (8dp) when it has no `rounding`. |
| `ListItem` | WinUI's list row: `controlHeight` + 8dp high (40dp; + 24dp, 56dp, with `supportingText`; the extras scale with `density`), 320dp natural width. A subtle item: transparent at rest, the subtle hover and press fills on a highlight 4dp inside the row's sides and 2dp inside its top and bottom, `controlRadius` corners. `selected`: `subtleBackgroundSelected` (hovered `subtleBackgroundHover`, pressed `subtleBackgroundPressed`) and the **selection indicator**, a 3dp x 16dp `compoundBrandStroke` pill at the highlight's left edge (10dp while pressed). Body text (14dp), the supporting line and `trailingText` in the caption style (12dp) and `neutralForeground2`, `iconSize` icons. With an `onTrailingClicked` the trailing icon is a subtle icon button `controlHeight` across. Keyboard focus shows the focus rectangle. |
| `Section` | Fluent 2's AccordionHeader (size medium, the expand icon at the start): no fill (v9's header shows no hover), `controlHeight` + 12dp high (44dp, its minHeight; + 28dp, 60dp, with `supportingText`; scaled by `density`), 320dp natural width; 10dp, the expand icon (a 20dp chevron, right collapsed and down expanded) and 8dp before the title in body text and `neutralForeground1`, the supporting text in caption and `neutralForeground2` under it; the focus rectangle around the header. |
| `Menu`, `MenuItem`, a `menu` prop | Fluent 2's Menu: the MenuPopover, `neutralBackground1` with no visible border, a `shadow16`, the control radius (borderRadiusMedium), 4dp above and below the rows, at least 138dp wide (also a menu-bar menu and a submenu). Rows: a 32dp item (`compactHeight` + 8dp, the 8dp scaled by `density`) and the list's 2dp gap (34dp); the item's highlight 5dp inside the menu's sides and 1dp inside the row, with the control radius, `neutralBackground1Hover` / `Pressed`; inside it 6dp, the icon slot (`iconSize`, 20dp, and 4dp), the body label 2dp further, in `neutralForeground2` (`Hover`, `Pressed`), a hovered row's icon in `neutralForeground2BrandSelected`, the `keys` in caption and `neutralForeground3`, right-aligned 8dp inside the highlight; disabled `neutralForegroundDisabled`. A submenu's row (a `Menu` inside a menu) is such a row with a 20dp `chevron_right` at its right, highlighted while its submenu is open; the submenu's top is at that highlight's (v9's `after` and `top`), its side `submenuGap` (4dp) from the menu's edge, where v9's covers the menu's 5dp of padding. The checkmark slot (v9's MenuItemCheckbox / MenuItemRadio, `checked` or `group`): while any row of a menu is checkable, every row of it (a submenu's too) has a 16dp column and 4dp before the icon slot, a checked row the 16dp `checkmark` there (Regular: v9's is Checkmark16Filled) in the icon's color. `supportingText` (v9's subText): a second line in caption (caption1; v9's is caption2, which imlui's ramp has only as Semibold) and `neutralForeground3`, the row higher by the caption's 16dp line, the label, check and icon on the first line, the keys and chevron centered. A `split` submenu (v9's MenuSplitGroup): the main part's highlight square at the right, then a 31dp trigger: a 1dp `neutralStroke1` divider 24dp high (v9's `::before`), 4dp, the chevron, 6dp, its highlight square at the left. A dropdown shows 8 rows before it scrolls. Opening, choosing, a checkable item keeping the menu open: as under Material. |
| `TabBar` | Fluent 2's TabList (size medium): `controlHeight` + 12dp high (44dp) for both variants; the tabs share the width (natural: each as wide as the widest tab's icon and label, measured Semibold, plus 12dp on both sides). The icon (20dp) 6dp before the label; unselected `neutralForeground2` (`Hover`, `Pressed`); the selected tab's label Semibold (`body1Strong`) in `neutralForeground1`, its icon `compoundBrandForeground1`, and its indicator, a 3dp `compoundBrandStroke` pill along the tab's bottom edge 12dp in from its sides (`Hover`, `Pressed`), sliding to the new tab; a hovered or pressed unselected tab shows the pending indicator there (`neutralStroke1Hover` / `Pressed`). `primary` is TabList's `transparent` appearance (no fill), `secondary` its `subtle` one (the subtle fills on a hovered or pressed tab). |
| `NavigationItem` | Fluent 2's NavItem: a subtle item (the subtle hover and press fills); selected, no fill, the label Semibold, the icon `neutralForeground2BrandSelected`, and the indicator, a 4 x 20dp `compoundBrandForeground1` pill. Labels and icons in `neutralForeground2`. As a drawer item (outside a bar or rail, or in a `ModalNavigationDrawer`): a 40dp item and NavDrawerBody's 2dp gap (42dp, scaled by `density`), 260dp natural width (NavDrawer's); its highlight 10dp in from the row's left and 4dp from its right (the drawer body's padding), the indicator 6dp left of the highlight; inside it 10dp, the icon (`iconSize`, 20dp), 16dp, the body label; `badge` is a badge at the right (a `brandBackground` pill with `neutralForegroundOnBrand` text, a dot for `"."`). In a `NavigationRail`: `controlHeight` + 24dp high (56dp), the icon over a caption label (Semibold selected), the indicator at its left edge. In a `NavigationBar`: 80dp high (the bar's; no `density`), the icon over a caption label, selected in `brandForeground1` with the indicator under the label. A bar or rail `badge` is an InfoBadge on the icon. |
| `NavigationBar`, `NavigationRail`, `NavigationSuite` | The bar on `neutralBackground1`, the rail on the window background (`neutralBackground2`), unless they have a `color`. The bar is as high as its destinations (80dp). A rail label with a word too wide for the rail is drawn smaller than caption1's 12dp, down to caption2's 10dp (`labelSmall`), the same selected or not; a word too wide even then is broken across two lines at 12dp. A `NavigationSuite` draws its bar and rail layouts as these, and its permanent drawer on the rail's color with NavItem drawer items (a NavDrawer inline, as Fluent 2's NavigationView pane). |
| `Image` (broken) | A missing or undecodable image's placeholder: the standard control fill with its stroke and a broken-image icon in `neutralForeground2`. |
| `ModalNavigationDrawer` | Fluent 2's NavDrawer as an OverlayDrawer: the `backgroundOverlay` backdrop over the window, the pane in `neutralBackground4` (NavDrawer's) with OverlayDrawer's `shadow64` (fading in with it) and square corners, sliding in from the left; its content from the pane's edges (the navigation items carry the drawer body's padding). Escape, Back and a click on the backdrop close it, as under Material. |
| ImGui's own style | With the `"design"` preset: `FrameRounding`, `TabRounding`, `GrabRounding`, `PopupRounding` and `ChildRounding` = `controlRadius` (Fluent 2's borderRadiusMedium: controls, menus, popovers, cards); `WindowRounding` = `overlayRadius` (borderRadiusXLarge, a dialog's); the border sizes = `strokeWidth`; `FramePadding` from `paddingX` and `controlHeight` (an ImGui frame is as high as a Fluent control); `ItemInnerSpacing.x` = `gap`; the colors from the Fluent colors (`WindowBg` = `neutralBackground2`, `PopupBg` and `FrameBg` = `neutralBackground1`, `Border`, `Separator` and table borders = `neutralStroke2`, `Header*` = the subtle fills, scrollbars = `neutralStrokeAccessible*`, `CheckMark` = `compoundBrandForeground1`, `SliderGrab` = `compoundBrandBackground`, `TextLink` = `brandForegroundLink`, `NavCursor` = `strokeFocus2`, the modal dim = `backgroundOverlay`, ...). So raw ImGui (scrollbars, popups, `InputText`, `TreeNode`, menu bars, `ImGuiDemo`) matches. `style` and `imgui` overrides still apply after it; the `imgui-*` presets are untouched. |

### Docking

The areas `Window`s dock into (a `DockSpace`'s, and a floating group of docked windows) and their tab bars are the
skin's too, through its look of the `docking` [feature](getting-started.md#optional-features) (`docking::DockLook`,
[Feature looks](extending.md#feature-looks)): `chrome()` gives the look (the pane's color and corners, the floating
group's background, the divider under a tab bar, the selected tab's indicator, the splitter handle), `tab()` draws a
tab (its state layer, label, close button and focus ring) and `floatingFrame()` what sets a floating group apart (its
outline or shadow). A skin without a dock look of its own (nor a base with one) draws the neutral look: panes of its
Window surface, its tabs' roles and its own focus ring. ImGui still lays the areas out, moves the splitters and handles the tabs (clicks, drags,
reordering, undocking); imlui makes its own drawing of them transparent and draws the skin's look over it at the end
of each frame (see [Architecture](architecture.md#docking)). The gap between areas is ImGui's `DockingSeparatorSize`,
the theme's `spacing` (8dp) under both designs, unless the look has its own (`DockChrome::gap`). Under Material nothing is drawn in it, so it shows what is under the
areas (`DockChrome::dockSpace` is unset). Under Fluent a `DockSpace` paints its rect `neutralBackground3` under its
areas, a step darker than the app's `neutralBackground2` in light and dark, as Teams sets its panes on its canvas; the
app's background stays `neutralBackground2` (cards, scroll views, the NavigationRail and plain windows are drawn
against it), so a `DockSpace` meant to fill the window goes in an `ApplicationWindow { padding = 0 }`. A theme that
sets ImGui's `WindowBg` keeps that color under the panes.

**Material** follows Material 3's pane layout: each area is a pane of a window's color (`surfaceContainerLow`) with the
shape scale's `medium` corners (12dp) on the app's background (`surface`, or the `ApplicationWindow`'s `color`); a
hovered splitter shows a 4dp `primary` pill (60 %) 40dp long in the middle of its gap, a dragged one 48dp in full
`primary`. The tab bar lies at the top of the pane, joined with the window under it: Material 3 **secondary tabs**, no
box and no overline, the labels in Title Small (`onSurface` selected, `onSurfaceVariant` not) centered in each tab,
the state layer (`onSurface`, `primary` on the selected tab) at 8 % hovered and 10 % pressed, a 2dp `primary` line
under the selected tab's whole width (sliding to a newly selected tab) over a 1dp `outlineVariant` divider the pane's
width, and the focus ring inside a tab that has the keyboard focus. A closable window's tab has a close button (an
`onSurface` state layer circle when hovered); there is no close-all or window-menu button. A floating group of docked
windows is a group of panes on the app's background with a floating window's 1dp `outlineVariant` outline, square
once it is an OS window of its own. **Fluent** is in the table above (`DockSpace`). **The terminal** skin's is in
[In a terminal](terminal.md#docking): its gap is two columns or one row with a line in it (`DockLook::gaps()`, given every
gap of a dock tree at once, and a floating group's frame, so that the lines meet each other and the frame's border), its areas are whole cells (`DockChrome::cell`).

ImGui's own tabs elsewhere (an ImGui `TabBar`, a window's tab in the docking preview) are flat under Material too:
`Tab` transparent, `TabHovered` an `onSurface` 8 % layer, `TabSelected` the window color under that layer,
`TabBarOverlineSize` 0.

### Tokens

Tokens are a design's named values. The **shared** tokens, below, are a flat design's metrics, which every skin draws
with; a skin also declares **its own** ([A skin's own tokens](#a-skins-own-tokens)): Fluent's alias colors
([Fluent's tokens](#fluents-tokens)), Material's state-layer opacities and ripple ([Material's
tokens](#materials-tokens)). Each design has defaults; `tokens = { ... }` overrides some of them by name (lengths in
dp, scaled by the DPI factor and zoom like everything else):

```lua
theme { design = "fluent", tokens = { controlHeight = 40, controlRadius = 8, density = 0.9 } }
theme { design = "fluent", tokens = { neutralBackground1 = "#FAFAFA", strokeFocus2 = "primary" } } -- Fluent's own
theme { design = "material", tokens = { hoverOpacity = 0.12, ripple = false } }                   -- Material's own
theme { tokens = { submenuGap = 8 } }                     -- submenus 8dp from their menus; 0: edge to edge
```

The shared tokens:

| Token | Type | Range | Fluent | Material | Meaning |
|---|---|---|---|---|---|
| `controlHeight` | number | 8..200 | 32 | 40 | A standard control's height: buttons, text fields, combo boxes. |
| `compactHeight` | number | 8..200 | 24 | 32 | A compact control's height: menu rows, small buttons. |
| `controlRadius` | number | 0..100 | 4 | 20 | The corner radius of controls. |
| `overlayRadius` | number | 0..100 | 8 | 28 (`shape.extraLarge`) | The corner radius of overlays and containers: cards, flyouts, dialogs. |
| `strokeWidth` | number | 0..8 | 1 | 1 | A control's border width; 0: none. |
| `focusStrokeWidth` | number | 0..8 | 2 | 3 | The keyboard focus indicator's (outer) stroke; 0: none. |
| `focusOffset` | number | 0..16 | 0 | 2 | How far the focus rectangle lies outside the control. |
| `inputUnderline` | boolean | | `true` | `true` | Inputs carry an accent underline at their bottom edge when focused. |
| `inputUnderlineWidth` | number | 0..8 | 2 | 2 | The focused underline's width (1dp at rest). |
| `buttonFill` | `"filled"` or `"outline"` | | `"filled"` | `"filled"` | How accent buttons (`filled`, `tonal`) are drawn: an accent fill, or an accent outline with accent text. |
| `paddingX` | number | 0..100 | 12 | 24 | The horizontal padding inside controls. |
| `gap` | number | 0..100 | 8 | 8 | The gap between a control's parts: icon and label, label and glyph. |
| `iconSize` | number | 8..64 | 20 | 18 | The size of icons inside controls. |
| `submenuGap` | number | 0..100 | 0 | 0 | The space between a menu and the submenu beside it, at every level and on either side, in whole pixels; 0 (the default): edge to edge. The pointer crosses it without the submenu closing. In a terminal whole columns: 8dp each, less is none. |
| `density` | number | 0.5..2 | 1 | 1 | Multiplies heights, paddings and gaps (not radii, strokes or `submenuGap`): below 1 compact, above 1 roomy. |
| `selectedFill` | color | | `subtleBackgroundSelected` | `secondaryContainer` | A selected row's or item's background in the optional features' neutral looks (a Table's selected row). |
| `selectedContent` | color | | `neutralForeground1` | `onSecondaryContainer` | Text and icons on `selectedFill`. |
| `hoverFill` | color | | `subtleBackgroundHover` | `onSurface` at `hoverOpacity` (0.08) | The layer over a hovered row or item in the neutral looks (a sorting header, a dock tab, a calendar day, a key hint). Under Material (and the designs built on it), `tokens { hoverOpacity = ... }` moves it with the controls' state layer; a `hoverFill` of the theme's wins. |
| `pressedFill` | color | | `subtleBackgroundPressed` | `onSurface` at `pressedOpacity` (0.10) | The layer over a pressed row or item in the neutral looks. Under Material (and the designs built on it) it moves with `pressedOpacity`, as strong as a pressed control's state layer (`pressedOpacity / hoverOpacity` times the hover layer's alpha as drawn). A design that sets none, and a `hoverFill` set without a `pressedFill` in the same `tokens`, press at `hoverFill` with 1.5 times its alpha; a hover fill too opaque for that (alpha above 2/3, Fluent's) presses opaque with `onSurface` at 8% over it, so a pressed row is never the hovered color. |

The four colors are what the optional features' **neutral looks** draw a selection, a hover and a press with: the look a
feature's control has under a skin with no look of its own for it ([Features](features.md#features-and-skins)). Any
color spec sets them (`"#RRGGBB[AA]"`, a role, `"role/alpha"`). A design that sets none (a skin written from scratch,
a design registered from Lua) takes the scheme's: `secondaryContainer`, `onSecondaryContainer`, `onSurface` at 8% and
at 1.5 times that pressed, so its tables and dock tabs follow its colors with no code. Material's and Fluent's own looks draw
with their own colors (the same ones), so under them the four change only what a neutral look draws.

The Fluent column is Fluent 2's **medium** size (Fluent UI React v9): `controlHeight` 32, the small size's 24 as
`compactHeight`, `borderRadiusMedium` (4) and `borderRadiusXLarge` (8), `strokeWidthThin` (1) and a
`strokeWidthThick` (2) focus stroke at the control's edge, `spacingHorizontalM` (12) padding, `spacingHorizontalS`
(8) gaps, 20dp icons and `spacingHorizontalXS` (4) between a menu and its submenu (imlui's: v9's submenu has no
offset). Fluent 2's other sizes are token presets:

| Fluent 2 size | Tokens | What changes |
|---|---|---|
| small | `{ controlHeight = 24, paddingX = 8, iconSize = 16 }` | v9's small Button and Input: 24dp high, `spacingHorizontalS` padding, a 64dp minimum button width, v9's small slider (16dp thumb, 2dp rail) and switch (32 × 16dp) (its text is caption1, 12dp, and its button labels Regular: set the controls' `font`, or a `fontScale`, for that) |
| medium | the defaults | 32dp, `spacingHorizontalM` padding, 20dp icons |
| large | `{ controlHeight = 40, paddingX = 16, iconSize = 24 }` | v9's large Button and Input: 40dp high, `spacingHorizontalL` padding, v9's large 20dp checkbox (its text is body2, 16dp) |

`density` scales any of them (`density = 0.75` brings a medium control to 24dp, with proportionally smaller paddings
and gaps).

Every token takes effect under both designs; `skin().tokens()` returns the design's defaults with the theme's
overrides. Without overrides, Material draws exactly Material 3's metrics. A wrong token reports an error and is ignored, the token keeping its default: `theme.tokens: unknown token 'x'
(known: controlHeight, ...)`, `theme.tokens.controlHeight: expected a number in 8..200`,
`theme.tokens.inputUnderline: expected a boolean`, `theme.tokens.buttonFill: expected "filled" or "outline"`. A
`Theme` built in C++ is held to the same rules by `setTheme`, which drops an override with a problem
(`tokenProblem`).

#### A skin's own tokens

A skin declares tokens of its own, with the same rules as the shared ones: each has a name, a kind (a number in a
range, a boolean, one of some names, or a color), a default per mode and a doc line. A theme's and a design's
`tokens` set them by their plain names, in the same table as the shared ones: a name is looked up among the shared
tokens, then among the design's skin's (no two may share a name: registering a skin whose token takes a shared name
logs an error). So the tokens a theme takes depend on its design: `neutralBackground1` is a token under `"fluent"` and
any design built on it, `hoverOpacity` under `"material"` and its designs.

- **A color token** is a [color spec](#color-specs): hex, `{r, g, b, a}`, a role (`"primary"`) or `"role/alpha"`.
  Roles resolve against the theme's final scheme (its seed, mode and `colors` overrides), when the theme is applied.
- **Per mode.** A design's `tokens` are for both modes; its `modes.light.tokens` and `modes.dark.tokens` win over
  them, per token, and the theme's `tokens` over both ([Designs from Lua](#designs-from-lua)). A theme's `tokens` are
  one list: a theme is one mode.
- **Errors.** A token another linked skin declares says whose it is: `theme.tokens: unknown token 'hoverOpacity' for
  design 'fluent' (skin 'fluent'); it is a token of skin 'material'`; any other unknown name lists the design's (`theme.tokens: unknown token 'x' (known: controlHeight, ...,
  neutralForeground1, ...)`). A wrong value: `theme.tokens.hoverOpacity: expected a number in 0..1`,
  `theme.tokens.ripple: expected a boolean`, `registerDesign('hc').modes.dark.tokens.neutralStroke1: invalid color:
  unknown role 'surfce'`. Each is reported and skipped, the token keeping its value.
- **Listing them.** `tokensOf(design)` (`ui.tokensOf`; nil: the theme's design) lists every token a design takes, the
  shared ones then its skin's, each `{ name, kind, skin, min, max, choices, doc, default = { light, dark }, value }`:
  `kind` is `"number"`, `"boolean"`, `"enum"` or `"color"`, `skin` the skin that declares it (nil for a shared one),
  `default` what the design gives each mode (colors as `"#RRGGBBAA"`), `value` the one in effect (only for the theme's
  own design). A settings page can build an editor from it:

  ```lua
  for _, t in ipairs(tokensOf("fluent")) do
      if t.kind == "color" then print(t.name, t.default.light, t.default.dark, t.doc) end
  end
  ```

  A color written back as `tokensOf()` gives it (`"#RRGGBBAA"`) is the default exactly, though the default isn't on
  the 8-bit grid (a shadow's 12 % alpha): the value it overrides is kept when they're the same at 8 bits a channel.
- **In the editor.** The generated Lua definitions (`--lua-defs`, [Lua definitions](extending.md#editor-support-lua-definitions))
  include `skin_tokens.lua`: a `ThemeTokens` field per token of each linked skin, with its skin, range or choices and
  doc, so `tokens = { ... }` completes them.

A skin's tokens are resolved once, when the theme is applied (`resolveSkinTokens`): drawing reads the values, with no
lookup by name and no Lua. The [skin test kit](development.md#the-skin-test-kit) checks that every token a design takes
changes what it draws (DeclaredTokens) and that setting each to its listed default changes nothing (TokenDefaults).
How a skin declares them: [Declaring tokens for a new skin](extending.md#declaring-tokens-for-a-new-skin).

#### A feature's tokens

An [optional feature](architecture.md#optional-features) with controls may declare tokens for its looks, named
`<feature>.<name>`, which every design takes while the program links the feature (and only then): the charts'
(`FEATURES charts`) are

| Token | Type | Range | Material | Fluent | Neutral | Meaning |
|---|---|---|---|---|---|---|
| `charts.lineWidth` | number | 0.5..8 | 2 | 2 | twice `strokeWidth` (1..8) | A line chart's line width. |
| `charts.areaOpacity` | number | 0..1 | 0.28 | 0.24 | 0.2 | The area under a line, at its top (it fades to 0 at the bottom); 0: none. |
| `charts.barRadius` | number | 0..32 | 6 | `controlRadius` | `controlRadius` | The corner radius at a bar's far end. |

Each look gives its own defaults (the Neutral column: the look a skin without one of its own draws with, from the
shared tokens); a theme's or a design's `tokens` override them by name, per mode as a skin's tokens are, and
`tokensOf()` lists them after the skin's:

```lua
theme { design = "fluent", tokens = { ["charts.lineWidth"] = 3, ["charts.areaOpacity"] = 0 } }
```

In a program that doesn't link the feature, a token named after one (`charts.lineWidth`) is ignored with a one-time
warning in the log, not reported as an error, so one design file serves programs with and without the feature.

The `calendar` and `colorpicker` features declare no tokens. Their Material and Fluent looks draw with the skin's own
tokens, as before; their neutral looks (a skin without a look of its own) with the scheme's roles and the shared
tokens: the selected day filled with `primary` (its text `onPrimary`), today outlined in `primary`, the other months'
days in `onSurfaceVariant`, hover and press an `onSurface` overlay, the cells' corners `controlRadius`, the date
popup a `surfaceContainerHigh` surface with `overlayRadius` corners and an `outlineVariant` border of `strokeWidth`,
the focus the skin's own ring; a color field is the skin's text field, and a time list its menu. Fluent's
`brandBackgroundInvertedHover`, `...Pressed`, `...Selected`, `brandForegroundOnLightHover`, `neutralForeground1Static`
and `neutralForeground4` are drawn only by its calendar look, so a program without the calendar feature draws
nothing with them (the skin test kit checks them where it's linked).

#### Tokens under Material

The Material controls draw their metrics from the tokens, Material 3's being the defaults: a height is the token
plus what that control adds to it, and a padding scales with `paddingX` (Material's 24dp is 1), so with the defaults
every size is Material 3's.

| Token | Under Material |
|---|---|
| `controlHeight` | Buttons (40dp), segmented buttons, the checkbox, radio button and switch rows (and their state layer); `+ 8dp`: the icon button's touch target (its container is `controlHeight`), a button's minimum width, menu rows, a submenu's too (48dp; 64dp with `supportingText`, `+ 24dp`), tabs (48dp), a `Section` header (48dp; 64dp with `supportingText`, `+ 24dp`); `+ 16dp`: text fields, spin boxes, combo boxes and color pickers (56dp), one-line list items (56dp; two-line 72dp, `+ 32dp`), navigation drawer items (56dp), the FAB (56dp), table headers; `+ 24dp`: tabs with icons (64dp). |
| `compactHeight` | Chips (32dp). |
| `controlRadius` | Buttons, icon buttons, segmented buttons and navigation drawer items. At half of `controlHeight` or more (Material's 20 of 40) the corners are full: a pill (a circle for icon buttons) whatever the control's actual height. The other corners follow `shape` (chips `small`, cards and list items `medium`, text fields and menus `extraSmall`, the FAB `large`). |
| `overlayRadius` | Dialogs. Its default is `shape.extraLarge`, so `shape` still sets it. |
| `strokeWidth` | The outline of outlined buttons, icon buttons, chips, segmented buttons (and their dividers), outlined cards, outlined text fields and color pickers at rest. 0: none. The checkbox, radio and switch keep their 2dp strokes. |
| `focusStrokeWidth`, `focusOffset` | The focus ring: 3dp wide, 2dp outside the control. 0: no ring. |
| `inputUnderline`, `inputUnderlineWidth` | A focused filled field's active indicator (2dp; 1dp at rest) and a focused outlined field's (and open color picker's) outline. `inputUnderline = false`: the indicator keeps its rest width when focused, only its color changes. |
| `buttonFill` | `"outline"`: `filled` and `tonal` buttons are a `primary` outline with `primary` text, no container, no elevation. |
| `paddingX` | Buttons (24dp; 16dp beside an icon, 12dp for `text`), chips (16dp; 8dp beside an icon), segmented buttons, the insets of text fields, spin boxes, combo boxes, list items, `Section` headers, navigation drawer items (16dp) and menu rows (12dp), table cells. |
| `gap` | Between a button's, chip's or segmented button's icon and label (8dp). |
| `iconSize` | The icons of buttons, chips and segmented buttons (18dp). The 24dp icons of icon buttons, fields, lists, menus, tabs and navigation stay 24dp. |
| `density` | Multiplies all of the heights, paddings and gaps above. |
| `submenuGap` | Between a menu and its submenu (0: edge to edge; `density` leaves it as it is). |

**Short filled fields.** A filled text field, combo box, spin box or color picker floats its label 8dp below the top
and puts its text on a 24dp line 8dp above the bottom, from Material's 56dp up. Shorter (a smaller `controlHeight`,
`density` < 1) the label and the text keep their sizes and move closer: the space left between their glyphs (28dp at
56dp: 8dp above the label, 8dp between, 12dp below the text) shrinks in those proportions, so they never overlap
(`controlHeight = 32, density = 0.85`, a 40.8dp field, leaves about 3.7dp each above and between). A field too short
for both (less than 2dp would be left between them: below about 35dp with the default fonts) doesn't float its label:
the label shows at rest, in an empty field that isn't focused, and fades out as the field takes focus or a value,
while the text is centered (a spin box, always holding a value, then shows no label). Outlined fields, whose label
sits on the outline, and multi-line ones are unaffected.

What the tokens don't cover keeps Material 3's metrics: the checkbox, radio and switch marks, the slider, the progress
indicators, the navigation bar and rail, the snackbar, cards' and dialogs' padding, the FAB's own padding and icon.
ImGui's own style (the `"design"` preset, under design `"material"` or any design that keeps Material's mapping,
`material::applyImGuiStyle`) follows the same
tokens, Material's values being the defaults, so without overrides it is the scheme, `spacing` and `shape` mapping it
always was. `spacing` and `shape` still set it; each token moves a field relative to Material's value:

| ImGuiStyle field | Token |
|---|---|
| `FramePadding` | x: `spacing` × 1.5 scaled with `paddingX` (24dp is 1); y: `spacing` plus half of what `controlHeight` adds to 40dp (an ImGui frame grows and shrinks with the controls; never below 0). Both times `density`. |
| `CellPadding` | x: `spacing` scaled with `paddingX`; y: `spacing` / 2. Both times `density`. |
| `ItemInnerSpacing.x` | `spacing` scaled with `gap` (8dp is 1), times `density`. |
| `FrameRounding`, `GrabRounding`, `TabRounding` | `controlRadius` below full corners (less than half of `controlHeight` × `density`, as the buttons have it). At full corners (Material's 20 of 40) they keep `shape.extraSmall`, a full round grab and `shape.small`: ImGui frames (a multi-line input, a list box) can't all be pills. |
| `WindowRounding`, `ChildRounding`, `PopupRounding` | `shape.large`, `shape.medium`, `shape.extraSmall`, capped at `overlayRadius` when it is below `shape.extraLarge` (its default). A larger one doesn't round them further. |
| `ChildBorderSize`, `TabBarBorderSize`, `SeparatorTextBorderSize` | `strokeWidth` (the lines Material draws; 0: none). The window, popup, frame and tab borders stay 0. |

`ItemSpacing`, `WindowPadding`, `IndentSpacing`, the scrollbar, grab and docking sizes stay on `spacing` alone (the
space between controls and inside windows, which no token covers), `ScrollbarRounding` full, `TabBarOverlineSize` 2dp;
`compactHeight`, `iconSize`, `submenuGap`, the focus and underline tokens and `buttonFill` have no ImGui counterpart. `style`
overrides still apply after the mapping. The tokens are the design's (`designTokens(theme)`, `Skin::tokens()`'s
default); a skin subclass that overrides `tokens()` restyles its controls, not ImGui's style.

#### Material's tokens

Material's own tokens: its state layers and its ripple (Material 3's values the defaults, the same in both modes).

| Token | Type | Range | Default | Meaning |
|---|---|---|---|---|
| `hoverOpacity` | number | 0..1 | 0.08 | The state layer's opacity over a hovered control. |
| `focusOpacity` | number | 0..1 | 0.10 | The state layer's opacity over a control with the keyboard focus. |
| `pressedOpacity` | number | 0..1 | 0.10 | The opacity of the ripple (the pressed state layer) over a pressed control. |
| `disabledContentOpacity` | number | 0..1 | 0.38 | The opacity of a disabled control's content (`onSurface` at it): labels, icons and marks. |
| `disabledContainerOpacity` | number | 0..1 | 0.12 | The opacity of a disabled control's container and outline (`onSurface` at it). |
| `ripple` | boolean | | `true` | Whether a press spreads as a ripple from where it went down; `false`: the pressed state layer covers the control at once. |
| `rippleDuration` | number | 0.01..2 | 0.225 | How long a ripple takes to spread over its control, seconds. |

They apply to every Material control and to the designs built on Material (a design from Lua, the `flat` example's
Material controls). Elevation's surface tint has no token.

#### Fluent's tokens

Fluent's own tokens are its alias colors ([Fluent colors](#fluent-colors)): every one Fluent's skin paints with, the
status colors flattened (`statusDanger.foreground1` is `statusDangerForeground1`) and the two shadow colors its
shadows are made of. Their defaults are Fluent's (`gN` a grey of N percent, `bN` a brand ramp slot); the brand ramp
itself stays made from the seed (or `colors.primary`), so a token set to a brand color doesn't move the others. Each is
a color spec, so a token may follow the scheme (`neutralBackground1 = "surface"`). The ones in italics no Fluent
control draws yet, or draws only where the [skin test kit](development.md#the-skin-test-kit) doesn't reach; the kit
lists them as skipped.

| Token | Light / dark | What it paints |
|---|---|---|
| `neutralForeground1` | g14 / white | Primary text |
| `neutralForeground2` | g26 / g84 | Secondary text, a subtle button's label |
| `neutralForeground2Hover` | g14 / white |  |
| `neutralForeground2Pressed` | g14 / white |  |
| `neutralForeground2BrandHover` | b80 / b100 | A subtle button's icon on hover |
| `neutralForeground2BrandPressed` | b70 / b90 |  |
| `neutralForeground2BrandSelected` | b80 / b100 |  |
| `neutralForeground3` | g38 / g68 | Tertiary text, placeholders |
| `neutralForeground3Hover` | g26 / g84 |  |
| `neutralForeground3Pressed` | g26 / g84 |  |
| `neutralForeground4` | g44 / g60 |  |
| `neutralForegroundDisabled` | g74 / g36 |  |
| `neutralForegroundOnBrand` | white | Text on a brand fill |
| `neutralForegroundInverted` | white / g14 | Text on neutralBackgroundInverted |
| `neutralForeground1Static` | g14 / g14 | Text on a brandBackgroundInverted fill |
| `neutralForegroundStaticInverted` | white / white | Text on neutralBackgroundStatic (an inverted tooltip) |
| `brandForeground1` | b80 / b100 | Brand text and icons, a checked radio's dot |
| `brandForeground2` | b70 / b110 | *a calendar's pressed header part or link* |
| `brandForegroundLink` | b70 / b100 | Links |
| `brandForegroundLinkHover` | b60 / b110 |  |
| `brandForegroundLinkPressed` | b40 / b90 |  |
| `brandForegroundOnLightHover` | b70 / b70 | On a brandBackgroundInverted fill |
| `brandForegroundOnLightPressed` | b50 / b50 | *a calendar's pressed header part or link* |
| `compoundBrandForeground1` | b80 / b100 | A slider's thumb, a checked indicator's foreground |
| `compoundBrandForeground1Hover` | b70 / b110 |  |
| `compoundBrandForeground1Pressed` | b60 / b90 |  |
| `neutralBackground1` | white / g16 |  |
| `neutralBackground1Hover` | g96 / g24 |  |
| `neutralBackground1Pressed` | g88 / g12 |  |
| `neutralBackground1Selected` | g92 / g22 |  |
| `neutralBackground2` | g98 / g12 | Imlui's window background (the app canvas) |
| `neutralBackground2Hover` | g94 / g20 | *not drawn yet* |
| `neutralBackground2Pressed` | g86 / g8 | *not drawn yet* |
| `neutralBackground2Selected` | g90 / g18 | *not drawn yet* |
| `neutralBackground3` | g96 / g8 |  |
| `neutralBackground3Hover` | g92 / g16 |  |
| `neutralBackground3Pressed` | g84 / g4 |  |
| `neutralBackground3Selected` | g88 / g14 | *not drawn yet* |
| `neutralBackground4` | g94 / g4 |  |
| `neutralBackground5` | g92 / black | *not drawn yet* |
| `neutralBackground6` | g90 / g20 | A progress bar's track |
| `neutralBackgroundInverted` | g16 / white | An inverted surface; *not drawn yet* |
| `neutralBackgroundStatic` | g20 / g24 | Dark in both themes (an inverted tooltip's fill) |
| `neutralBackgroundDisabled` | g94 / g8 | A disabled button or toggle fill |
| `subtleBackground` | transparent | Subtle buttons, list rows, menu items, tabs |
| `subtleBackgroundHover` | g96 / g22 |  |
| `subtleBackgroundPressed` | g88 / g18 |  |
| `subtleBackgroundSelected` | g92 / g20 |  |
| `transparentBackground` | transparent |  |
| `backgroundOverlay` | black 40% / 50% | The dim behind a modal |
| `brandBackground` | b80 / b70 | A primary button, a checked checkbox or switch |
| `brandBackgroundHover` | b70 / b80 |  |
| `brandBackgroundPressed` | b40 / b40 |  |
| `brandBackgroundSelected` | b60 / b60 |  |
| `compoundBrandBackground` | b80 / b100 | A slider's or progress bar's value |
| `compoundBrandBackgroundHover` | b70 / b110 |  |
| `compoundBrandBackgroundPressed` | b60 / b90 |  |
| `brandBackground2` | b160 / b20 | A tinted surface; *not drawn yet* |
| `brandBackground2Hover` | b150 / b40 | *not drawn yet* |
| `brandBackground2Pressed` | b130 / b10 | *not drawn yet* |
| `brandBackgroundInvertedHover` | b160 / b160 | Light in both themes (a calendar's day) |
| `brandBackgroundInvertedPressed` | b140 / b140 |  |
| `brandBackgroundInvertedSelected` | b150 / b150 |  |
| `neutralStrokeAccessible` | g38 / g68 | An input's bottom edge, an unchecked checkbox's outline |
| `neutralStrokeAccessibleHover` | g34 / g74 |  |
| `neutralStrokeAccessiblePressed` | g30 / g70 |  |
| `neutralStrokeAccessibleSelected` | b80 / b100 | *not drawn yet* |
| `neutralStroke1` | g82 / g40 | A control's border |
| `neutralStroke1Hover` | g78 / g46 |  |
| `neutralStroke1Pressed` | g70 / g42 |  |
| `neutralStroke1Selected` | g74 / g44 | *not drawn yet* |
| `neutralStroke2` | g88 / g32 | Dividers |
| `neutralStroke3` | g94 / g24 | *not drawn yet* |
| `neutralStrokeSubtle` | g88 / g4 | *not drawn yet* |
| `neutralStrokeOnBrand` | white / g16 | *not drawn yet* |
| `neutralStrokeOnBrand2` | white |  |
| `neutralStrokeDisabled` | g88 / g26 |  |
| `brandStroke1` | b80 / b100 |  |
| `brandStroke2` | b140 / b50 |  |
| `compoundBrandStroke` | b80 / b100 | An input's focused underline, a checked outline |
| `compoundBrandStrokeHover` | b70 / b110 |  |
| `compoundBrandStrokePressed` | b60 / b90 |  |
| `transparentStroke` | transparent (a border only high contrast shows) |  |
| `strokeFocus1` | white / black | The focus indicator's inner stroke; *only with a `focusOffset` wider than `focusStrokeWidth`* |
| `strokeFocus2` | black / white | The focus indicator |
| `statusDangerBackground1` | Fluent's shared color | danger (cranberry): background1: a light fill; *not drawn yet* |
| `statusDangerBackground3` | Fluent's shared color | danger (cranberry): background3: a strong fill; *not drawn yet* |
| `statusDangerForeground1` | Fluent's shared color | danger (cranberry): foreground1: text and icons |
| `statusDangerForeground3` | Fluent's shared color | danger (cranberry): foreground3: a secondary foreground; *not drawn yet* |
| `statusDangerBorder1` | Fluent's shared color | danger (cranberry): border1: a light border; *not drawn yet* |
| `statusDangerBorder2` | Fluent's shared color | danger (cranberry): border2: a strong border |
| `statusSuccessBackground1` | Fluent's shared color | success (green): background1: a light fill; *not drawn yet* |
| `statusSuccessBackground3` | Fluent's shared color | success (green): background3: a strong fill; *not drawn yet* |
| `statusSuccessForeground1` | Fluent's shared color | success (green): foreground1: text and icons |
| `statusSuccessForeground3` | Fluent's shared color | success (green): foreground3: a secondary foreground; *not drawn yet* |
| `statusSuccessBorder1` | Fluent's shared color | success (green): border1: a light border; *not drawn yet* |
| `statusSuccessBorder2` | Fluent's shared color | success (green): border2: a strong border; *not drawn yet* |
| `statusWarningBackground1` | Fluent's shared color | warning (orange): background1: a light fill; *not drawn yet* |
| `statusWarningBackground3` | Fluent's shared color | warning (orange): background3: a strong fill; *not drawn yet* |
| `statusWarningForeground1` | Fluent's shared color | warning (orange): foreground1: text and icons |
| `statusWarningForeground3` | Fluent's shared color | warning (orange): foreground3: a secondary foreground; *not drawn yet* |
| `statusWarningBorder1` | Fluent's shared color | warning (orange): border1: a light border; *not drawn yet* |
| `statusWarningBorder2` | Fluent's shared color | warning (orange): border2: a strong border; *not drawn yet* |
| `paletteRedForeground3` | red primary #D13438 / red tint30 #E37D80 | A required field's asterisk |
| `neutralShadowAmbient` | black 12% / 24% | A shadow's ambient blur |
| `neutralShadowKey` | black 14% / 28% | A shadow's key (offset) blur |

### Fluent colors

The Fluent skin paints with Fluent 2's **alias color tokens** (Fluent's `tokens.color*` without the `color` prefix;
in C++, see [Fluent motion, shadows and colors](architecture.md#fluent-motion-shadows-and-colors)). Every value is Fluent's own, from `alias/lightColor.ts` and
`alias/darkColor.ts` (webLightTheme, webDarkTheme): each token is one of Fluent's greys (`fluent::grey(n)`, the sRGB
grey of n percent: `grey(14)` is `#242424`) or a slot of the brand ramp, so they are opaque except the transparent,
overlay and shadow ones.

**The brand ramp** (Fluent's `BrandVariants`: slots 10, 20, ..., 160, dark to light) is made from one key color: the
theme's `seed`, or its `primary` when `colors = { primary = ... }` overrides it.

The ramp keeps Fluent's web brand ramp's lightness ladder (`brandWeb`, the
ramp of `#0F6CBD`) and carries the key's hue and chroma over, in OKLCH: each slot has `brandWeb`'s lightness, its
chroma times the key's chroma over `#0F6CBD`'s, and its hue turned by the key's hue minus `#0F6CBD`'s (gamut-mapped
by lowering the chroma). So `#0F6CBD` gives `brandWeb` back exactly (and with it `webLightTheme` / `webDarkTheme`), a
grey key gives a grey ramp, and Teams' key `#5B5FC7` comes within a few percent of Fluent's own `brandTeams`.

This is the same idea as imlui's Material tonal palettes (a fixed lightness ladder, the seed's hue and chroma), with
Fluent's ladder instead of Material's tones; Fluent's theme designer bends its curve through the key color instead,
which puts an arbitrary key at a slot of its own lightness and moves every token with it. The ladder keeps the
contrast Fluent designed for (white text on `brandBackground`, brand text on `neutralBackground1`) whatever the seed.

The **neutrals** are Fluent's greys whatever the seed: the scheme's other roles (`surface`, `onSurface`, ...) don't
reach the Fluent colors. The other way, the design sets the scheme's `error`, `success` and `warning` roles to its
status colors ([Status colors](#color-roles)), so a Canvas painter, a `Text { color = "error" }` or a feature's look
that reads the scheme gets Fluent's red, as the Fluent controls draw it. `colors = { ... }` overrides restyle the Material roles that Canvas painters and
`Text { color = "primary" }` use, and `primary` the brand. Every alias color below is also a token a theme or a design
sets (`tokens = { neutralBackground1 = "#FAFAFA" }`, or a role: `"surface"`): see [Fluent's tokens](#fluents-tokens).

| Token (light / dark) | Used for |
|---|---|
| `neutralForeground1` (g14 / white), `2` (g26 / g84), `3` (g38 / g68), `4` (g44 / g60), `Disabled` (g74 / g36) | text: primary, secondary (subtle buttons, descriptions, shortcuts), tertiary (an input's icons), placeholders, disabled |
| `neutralForeground2Hover` / `Pressed`, `neutralForeground2Brand*`, `neutralForeground3Hover` / `Pressed` | a subtle control's text and icon per state |
| `neutralForegroundOnBrand` (white), `neutralForegroundInverted` (white / g14) | text on a brand fill (a primary button, a selected tag); a checked checkbox's check and switch's thumb, text on `neutralBackgroundInverted` |
| `neutralForegroundStaticInverted` (white / white) | text on `neutralBackgroundStatic`: an inverted tooltip's |
| `brandForeground1` (b80 / b100), `brandForeground2`, `brandForegroundLink` (b70 / b100, `Hover`, `Pressed`) | brand text and icons (a selected bar item, an outline accent button); links (the snackbar's action) |
| `compoundBrandForeground1` (b80 / b100, `Hover`, `Pressed`) | a checked radio's dot, a mixed checkbox's square; ImGui's check marks |
| `neutralBackground1` (white / g16, `Hover` g96 / g24, `Pressed` g88 / g12, `Selected`) | the surface of controls, inputs, cards, menus, dialogs, windows, the navigation bar |
| `neutralBackground2` (g98 / g12, `Hover`, `Pressed`, `Selected`) | the window background (the app canvas), the navigation rail, title bars |
| `neutralBackground3` (g96 / g8, `Hover`, `Pressed`)..`5`, `neutralBackground6` (g90 / g20) | deeper layers; a filled tag (`Chip`); a progress bar's track |
| `neutralBackgroundInverted`, `neutralBackgroundDisabled` (g94 / g8) | inverted surfaces; a disabled button's, toggle's or badge's fill |
| `neutralBackgroundStatic` (g20 / g24) | a surface dark in both themes: an inverted tooltip's fill |
| `subtleBackground` (transparent), `Hover` (g96 / g22), `Pressed` (g88 / g18), `Selected` (g92 / g20) | subtle buttons, list rows, menu items, tabs, navigation items; a selected row, a table's selected row |
| `transparentBackground`, `backgroundOverlay` (black 40% / 50%) | a disabled input; the dim behind a modal and the modal navigation drawer |
| `brandBackground` (b80 / b70, `Hover` b70 / b80, `Pressed` b40, `Selected` b60) | primary buttons (`Selected`: a checked primary toggle), a selected tag, the badge, chart series |
| `compoundBrandBackground` (b80 / b100, `Hover`, `Pressed`) | checked checkboxes and switches, a slider's value and thumb dot, a progress bar |
| `brandBackground2` (b160 / b20, `Hover`, `Pressed`) | tinted surfaces |
| `brandBackgroundInvertedHover` (b160), `Pressed` (b140), `Selected` (b150), with `neutralForeground1Static` (g14), `brandForegroundOnLightHover` (b70), `Pressed` (b50) on them; the same in both themes | a calendar's hovered, pressed and selected days, its months and arrows |
| `neutralStrokeAccessible` (g38 / g68, `Hover`, `Pressed`, `Selected`) | an input's bottom edge, a drop-down's chevron, unchecked toggles' outlines (and an off switch's thumb), a slider's rail, a chart's base line, scrollbars |
| `neutralStroke1` (g82 / g40, `Hover`, `Pressed`, `Selected`) | a standard control's border, an input's border |
| `neutralStroke2` (g88 / g32), `neutralStroke3`, `neutralStrokeSubtle` | dividers, table rules, chart gridlines, menu dividers |
| `neutralStrokeOnBrand`, `neutralStrokeOnBrand2`, `neutralStrokeDisabled` (g88 / g26) | strokes on brand; disabled strokes |
| `brandStroke1` (b80 / b100), `brandStroke2` (b140 / b50) | the spinner's arc and its track ring; a selected tag's border |
| `compoundBrandStroke` (b80 / b100, `Hover`, `Pressed`) | the focused input underline, a checked radio's ring, the selection indicator, an outline accent button's stroke |
| `transparentStroke`, `strokeFocus1` (white / black), `strokeFocus2` (black / white) | the focus indicator: `strokeFocus2` outside, `strokeFocus1` inside |
| `statusDanger`, `statusSuccess`, `statusWarning` (`background1`, `background3`, `foreground1`, `foreground3`, `border1`, `border2`) | Fluent's status colors (cranberry, green, orange shared colors); `statusDanger.border2` is an input's border in error, `statusDanger.foreground1` its validation message (v9 uses the red palette's: imlui keeps to the status tokens); the snackbar's `success`, `warning` and `error` icons take `foreground1` |
| `paletteRedForeground3` (red primary #D13438 / red tint30 #E37D80) | a required field's asterisk (v9's Label) |
| `shadow2`, `shadow4`, `shadow8`, `shadow16`, `shadow28`, `shadow64` | Fluent's two-part shadows (`fluent::Shadow`: an ambient blur and a key offset and blur, black 12% / 14% in light, 24% / 28% in dark): cards (4), tooltips and toasts (8), menus and flyouts (16), floating windows (28), dialogs and the overlay drawer (64); see [The Fluent design](#the-fluent-design) |

Some colors are picked per control: the three button appearances (accent = Fluent 2's primary button, standard =
secondary, subtle = subtle; Fluent UI React v9's Button styles) and their checked ToggleButton fills
(`brandBackgroundSelected`, `neutralBackground1Selected`, `subtleBackgroundSelected` at rest), a checked checkbox's or
switch's fill (`compoundBrandBackground`, whatever `buttonFill` says) and glyph (`neutralForegroundInverted`), an
unchecked toggle's outline (`neutralStrokeAccessible`) over no fill, and a slider thumb's ring (`neutralBackground1`).
Tags pick theirs too. Where in the code: [Fluent motion, shadows and colors](architecture.md#fluent-motion-shadows-and-colors).

## Scheme generation

`generateScheme(seed, dark)` (`imlui.theme.scheme`) works in **OKLCH**. The seed is converted to OKLCH, and six
tonal palettes, each a hue and a chroma, are derived from it (the last few schemes generated are cached, so making
`Theme`s, which generate their default scheme, costs little):

| Palette | Hue | Chroma |
|---|---|---|
| primary | seed hue | seed chroma clamped to 0.12–0.22 |
| secondary | seed hue | 0.045 |
| tertiary | seed hue + 60° | 0.07 |
| neutral | seed hue | 0.008 |
| neutral variant | seed hue | 0.018 |
| error | 25° | 0.19 |
| success | 145° | 0.14 |
| warning | 70° | 0.15 |

Material 3 has no success or warning roles: imlui adds them from palettes of their own, a green and an amber that are
the same for every seed, as error's red is (a warning turned toward the seed's hue could come close to an error's
red). They take the tones of error's roles, so each on-color
has the same contrast as `onError` on `error`.

A grey seed (OKLCH chroma below `1e-4`, where its hue is only rounding noise) has no hue to give: every palette but
error, success and warning gets chroma 0, so the scheme is grey apart from those roles (success and warning aren't
turned).

`TonalPalette::tone(t)` maps the Material tone `t` (CIE L\*, 0 = black, 100 = white) to OKLab lightness. It is
exact for greys. The color is then converted back to sRGB, with chroma reduced until it fits the gamut.

### Tones used

| Role | Palette | Light | Dark |
|---|---|---|---|
| `primary` / `secondary` / `tertiary` / `error` / `success` / `warning` | own | 40 | 80 |
| `onPrimary` / `onSecondary` / `onTertiary` / `onError` / `onSuccess` / `onWarning` | own | 100 | 20 |
| `*Container` | own | 90 | 30 |
| `on*Container` | own | 10 | 90 |
| `surface` | neutral | 98 | 6 |
| `onSurface` | neutral | 10 | 90 |
| `surfaceVariant` | neutral variant | 90 | 30 |
| `onSurfaceVariant` | neutral variant | 30 | 80 |
| `surfaceDim` | neutral | 87 | 6 |
| `surfaceBright` | neutral | 98 | 24 |
| `surfaceContainerLowest` | neutral | 100 | 4 |
| `surfaceContainerLow` | neutral | 96 | 10 |
| `surfaceContainer` | neutral | 94 | 12 |
| `surfaceContainerHigh` | neutral | 92 | 17 |
| `surfaceContainerHighest` | neutral | 90 | 22 |
| `outline` | neutral variant | 50 | 60 |
| `outlineVariant` | neutral variant | 80 | 30 |
| `inverseSurface` | neutral | 20 | 90 |
| `inverseOnSurface` | neutral | 95 | 20 |
| `inversePrimary` | primary | 80 | 40 |
| `scrim`, `shadow` | — | black | black |

## System colors and dynamic color

A theme can follow the OS's colors, as a native app does:

```lua
theme { dark = "system", dynamicColor = true, seed = "#6750A4" }
```

- **`dark = "system"`**: the scheme is light or dark as the OS is (Android's dark theme, Windows' app mode, macOS's
  appearance; dark where the OS doesn't say). When the user switches, the theme is made again from its table and the
  app redraws in the other mode. `isDark()` tells which one is in effect.
- **`dynamicColor = true`**: on Android 12 (API 31) and later, the scheme comes from the five tonal palettes the system
  derives from the wallpaper (or from the colors picked in its settings), as Material's `DynamicColors` gives native
  apps. Elsewhere (a desktop, older Android, an activity that isn't imlui's) the seed makes it, so `seed` is the
  fallback. The seed in effect becomes the system's primary color (`accent1` at tone 40), which design `"fluent"` takes
  as its brand color: a Fluent app follows the wallpaper too.

Both are opt-in: without them a theme has the same colors everywhere (but in [high contrast](#high-contrast)). `colors`, `imgui` and every other field apply over the
system's scheme as over a generated one (role names in `colors` mean the system's scheme). When the OS's colors change
the theme is made again from its table (`theme{}`'s or a `themeState`'s current values); a theme that doesn't follow
them stays as it is. `systemColors()` returns what the OS said: `{ dark = true | false | nil, palettes = { accent1 =
{ [0] = "#FFFFFF", [10] = ..., [1000] = "#000000" }, accent2, accent3, neutral1, neutral2 } | nil }`, Android's
palettes by its stop names (`system_accent1_600` is `palettes.accent1[600]`), and `highContrast`, `contrast` and
`reducedMotion` ([High contrast](#high-contrast), [Reduced motion](#reduced-motion)).

Android's palettes have 13 stops, at tones 100, 99, 95, 90, 80, 70, ..., 10 and 0 (stops 0, 10, 50, 100, 200, ...,
900, 1000). `schemeFromPalettes(palettes, dark)` (`imlui.theme.scheme`) gives every role the tone of
[Tones used](#tones-used), from these palettes:

| Palette | Roles |
|---|---|
| `accent1` | `primary`, `onPrimary`, `primaryContainer`, `onPrimaryContainer`, `inversePrimary` |
| `accent2` | `secondary`, `onSecondary`, `secondaryContainer`, `onSecondaryContainer` |
| `accent3` | `tertiary`, `onTertiary`, `tertiaryContainer`, `onTertiaryContainer` |
| `neutral1` | `surface`, `onSurface`, `surfaceDim`, `surfaceBright`, the `surfaceContainer*` roles, `inverseSurface`, `inverseOnSurface` |
| `neutral2` | `surfaceVariant`, `onSurfaceVariant`, `outline`, `outlineVariant` |
| (none) | the error roles: the generated scheme's error palette (hue 25°), as the system has none; the success and warning roles: the generated scheme's palettes too |

So light `primary` is `system_accent1_600` (tone 40) and dark `primary` `system_accent1_200` (tone 80), as in a native
app. A tone the system has no stop for (`surface`'s 98, the dark surfaces' 4 to 24) is that tone's lightness with the
hue and chroma interpolated between the two stops around it (in OKLab), as Material's components take one (an
`lStar` over a system color).

Where: the platform side and the events in [System colors](architecture.md#system-colors); on Android the palettes
come from `ImluiActivity` ([Getting started](getting-started.md#android)). Windows' accent color isn't
read.

## High contrast

Every app follows the OS's high contrast, with nothing to set: a theme's `highContrast` is `"system"` unless it says
otherwise, and an app that sets no theme follows it too.

| | Read from | Colors |
|---|---|---|
| Windows | a contrast theme is on (Settings, Accessibility) | the contrast theme's own |
| Android | the highest contrast (Android 14 and later) | imlui's, light or dark as the OS is |
| Web | `prefers-contrast: more`, `forced-colors` | imlui's, light or dark as the browser is |
| macOS, Linux | not read yet | `highContrast = true` gives imlui's |

A contrast theme is six colors (window, text, highlight and its text, link, disabled text), and the whole theme is made
from them: the scheme (`schemeFromContrast`), the mode (dark when the window is darker than its text) and the skin's own
colors. Text is at least 7:1 on every surface it is drawn on, outlines are drawn in the text's color, and what a design
tells apart by a shade alone (Material's cards, dialogs, menus and sheets, Fluent's `transparentStroke`) gets an
outline. The theme's and the design's colors don't apply: `colors`, `imgui`, color `tokens`, `seed` and `dark`. The
metrics (other tokens, `shape`, `spacing`, fonts) do. When the user switches it on or off, the theme is made again.

```lua
Canvas {
    width = 200, height = 120,
    onPaint = function(_, p) -- a color of the app's own, but in high contrast
        p:rect(0, 0, p.width, p.height, isHighContrast() and "surface" or "#0B3D2E")
    end,
}
```

Roles (`"primary"`, `s.onSurface`) need nothing. A color the app gives itself, a prop's `"#0B3D2E"` or one drawn in a
`Canvas`, stays as it is: `isHighContrast()` says when to take a role instead. `highContrast = false` opts out, which
leaves a user who needs it without it; `true` is for an app's own switch, and for looking at it.

## Reduced motion

Every app also follows the OS's setting for fewer animations (Windows' "Animation effects", Android's "Remove
animations", a browser's `prefers-reduced-motion`; macOS and Linux aren't read yet), unless the theme's `reducedMotion`
says `true` or `false`.

With it, every transition ends in the frame it starts: a `transition` prop, `enter` and `exit`, a dialog, menu or
drawer opening, a switch's thumb, the ripple. Handlers that wait for an animation's end run as they would. What isn't
decoration still moves: scrolling and its fling, a drag, a busy indicator, a sound's position. So does what an app
draws by the clock (`Canvas { animated = true }`, `ui.time()`); `isReducedMotion()` says when to hold it still.

## Color roles

All 42 roles, usable anywhere a color is accepted and in `theme{ colors = ... }`:

`primary`, `onPrimary`, `primaryContainer`, `onPrimaryContainer`,
`secondary`, `onSecondary`, `secondaryContainer`, `onSecondaryContainer`,
`tertiary`, `onTertiary`, `tertiaryContainer`, `onTertiaryContainer`,
`error`, `onError`, `errorContainer`, `onErrorContainer`,
`success`, `onSuccess`, `successContainer`, `onSuccessContainer`,
`warning`, `onWarning`, `warningContainer`, `onWarningContainer`,
`surface`, `onSurface`, `surfaceVariant`, `onSurfaceVariant`,
`surfaceDim`, `surfaceBright`,
`surfaceContainerLowest`, `surfaceContainerLow`, `surfaceContainer`, `surfaceContainerHigh`, `surfaceContainerHighest`,
`outline`, `outlineVariant`,
`inverseSurface`, `inverseOnSurface`, `inversePrimary`,
`scrim`, `shadow`.

**Status colors.** `error`, `success` (what went well: saved, added, passed) and `warning` (what needs a look) are a
family each, used the same way: the color for text, icons and strokes on a surface, or as a fill under its `on*`
color; the container for a tinted area (a message bar, a badge, a row) with its `on*Container` text. Material 3 has
`error` only; the other two are imlui's, from palettes of their own ([Scheme generation](#scheme-generation)).
Every design has them, light and dark, and a theme or a design that doesn't set them gets the generated ones, so a
theme that sets every role there was before keeps loading as it did:

| Design | `error` light / dark | `success` light / dark | `warning` light / dark | Where they come from |
|---|---|---|---|---|
| `material` (and a design of the app's) | `#B10D1E` / `#FFAEA7` | `#167224` / `#89DE8D` | `#835200` / `#FFB65A` | generated: Material's error palette, and green and amber tonal palettes, the same for every seed, at error's tones |
| `fluent` | `#B10E1C` / `#DC626D` | `#0E700E` / `#54B054` | `#BC4B09` / `#FAA06B` | Fluent 2's status colors: `statusDanger` / `statusSuccess` / `statusWarning` `foreground1`, the containers their `background1`, `on*` white / `neutralForegroundInverted` (dark `onError`: black, as the neutral is 4.4:1 on the red) |
| `terminal` | `#B32046` / `#F7768E` | `#33691E` / `#9ECE6A` | `#8A5300` / `#E0AF68` | the terminal palette's red, green and yellow; the containers generated |

In [high contrast](#high-contrast) they are a green and an amber only where they can be read on the window (7:1), else
the text color, as `error` is.

```lua
Text { "Saved", color = "success" }
Text { "The disk is almost full", color = "warning" }
```

With the `design` preset (and design `"material"`), ImGui's own colors are mapped from the roles: `WindowBg` = `surface`,
`Text` = `onSurface`, `PopupBg` = `surfaceContainer`, `FrameBg` = `surfaceContainerHighest`,
`Border` and `Separator` = `outlineVariant`, `TextLink` = `primary`, and so on. That way raw ImGui widgets, such
as those in `ImGuiDemo`, match the theme. Under design `"fluent"` they map from the
[Fluent colors](#fluent-colors) instead.

## Color specs

Element color props (`color = ...`), Canvas painter colors and `color.*` functions accept:

| Spec | Example |
|---|---|
| role name | `"primary"` |
| role with alpha (a number in 0..1; anything else, such as `"onSurface/O.6"` or `"primary/2"`, is an invalid color) | `"onSurface/0.6"` |
| hex: `#RGB`, `#RGBA`, `#RRGGBB` or `#RRGGBBAA` (the `#` is required) | `"#FF5722"`, `"#00000080"` |
| table `{r, g, b[, a]}` in 0..1 (clamped to it; NaN reads as 0) | `{ 1, 0.34, 0.13, 1 }` |

A string without `#` is always a role name, also when it is made of hex digits: `"face"` or `"00FF00"` is an unknown
role, reported as one (`unknown role 'face' (a hex color needs its '#': '#face')`), not a color. So a mistyped role
never passes for a color. (Hex without `#` used to be accepted.)

Roles are resolved against the scheme **currently in effect**, so `color = "primary"` follows theme changes. The
theme table itself (`seed`, `colors`, `imgui`) accepts the same specs, but there `colors` and `imgui` roles mean the
scheme generated from that table's seed, so `colors = { surface = "surfaceContainerLow" }` uses the new scheme's
`surfaceContainerLow`. `seed` roles come from the theme in effect before the call.

## Typography

The Material 3 type scale, with Roboto **Regular** and **Medium**; under design `"fluent"`, Fluent 2's type ramp on
the same style names, with Selawik **Regular** and **Semibold** (the Medium weight). Use these names for
`Text { style = ... }`, `textSize(text, style)` and `p:text(..., style)`. The weights' faces can be replaced, and other
fonts added, from the theme (see [Fonts](#fonts)). The design switches the scale with the theme (its
`Design::typeScale`, a `TypeScale`: `useTypeScale(material::typeScale())` or `useTypeScale(fluent::typeScale())`;
`textStyleInfo(style, scale)` reads any).

| Style | Material (dp) | Weight | Fluent (dp) | Fluent 2 style | Weight |
|---|---|---|---|---|---|
| `displayLarge` | 57 | Regular | 68 | display | Semibold |
| `displayMedium` | 45 | Regular | 40 | largeTitle | Semibold |
| `displaySmall` | 36 | Regular | 32 | title1 | Semibold |
| `headlineLarge` | 32 | Regular | 28 | title2 | Semibold |
| `headlineMedium` | 28 | Regular | 24 | title3 | Semibold |
| `headlineSmall` | 24 | Regular | 20 | subtitle1 | Semibold |
| `titleLarge` | 22 | Regular | 20 | subtitle1 | Semibold |
| `titleMedium` | 16 | Medium | 16 | subtitle2 | Semibold |
| `titleSmall` | 14 | Medium | 14 | body1Strong | Semibold |
| `bodyLarge` | 16 | Regular | 16 | body2 | Regular |
| `bodyMedium` | 14 | Regular | 14 | body1 | Regular |
| `bodySmall` | 12 | Regular | 12 | caption1 | Regular |
| `labelLarge` | 14 | Medium | 14 | body1Strong | Semibold |
| `labelMedium` | 12 | Medium | 12 | caption1Strong | Semibold |
| `labelSmall` | 11 | Medium | 10 | caption2Strong | Semibold |

**A size is the em size**, as in the design specs, CSS, Android and Qt: 14dp text has a 14dp em in any font, the
bundled ones, the app's, a system font and each fallback, whatever its ascender and descender (ImGui by itself makes
the font's height, ascender to descender, the size, so 14dp Roboto had an em of 10.6dp). A font that doesn't give a
usable em (`unitsPerEm` outside 16 to 16384, or a height that isn't between a half and four of it) is drawn at
ImGui's size. Icon fonts aren't text: an icon's size is its own.

**Lines.** One line of text is as high as its font size under both designs, so an accented capital's accent and a
descender's end reach a little outside it (up to 0.2 of the size), as with CSS's `line-height: 1`. They are drawn there,
also at the edge of a scroll area and in inputs. Text of several lines (a `Text` with line breaks or `wrap`, a tooltip,
a `TextArea`) spaces them by the design's line heights (`lineAdvance(style)`, `TextStyleInfo::lineHeight`), in dp, in
proportion to the font, so they follow `fontScale` and the zoom:

| Style | Material | Fluent |
|---|---|---|
| `displayLarge`, `displayMedium`, `displaySmall` | 64, 52, 44 | 92, 52, 40 |
| `headlineLarge`, `headlineMedium`, `headlineSmall` | 40, 36, 32 | 36, 32, 28 |
| `titleLarge`, `titleMedium`, `titleSmall` | 28, 24, 20 | 28, 22, 20 |
| `bodyLarge`, `bodyMedium`, `bodySmall` | 24, 20, 16 | 22, 20, 16 |
| `labelLarge`, `labelMedium`, `labelSmall` | 20, 16, 16 | 20, 16, 14 |

So `n` lines are the font size plus `n - 1` line heights high. Line breaks in a Canvas's `p:text`, in `textSize()` and
in an unwrapped `Text` over 2000 bytes keep ImGui's lines, a font size apart: draw a line at a time where that is
tight.

**Larger than the scale.** `Text { "21°", style = "displayLarge", size = 96 }` draws a style's face and weight at any
size in dp (a hero number above `displayLarge`; `0`, the default, is the style's size), measured and laid out at it,
its line height in proportion. It is rasterized at the size it shows at, like a type-scale style, so it
stays crisp at any zoom and DPI scale, up to the 512-pixel limit below. In C++, a `TextSizeScope{sizeDp}`
(`imlui.theme.typography`) gives every style that size while it lives. On a canvas, `p:scale` draws `p:text` larger,
rasterized at its size too ([transforms](elements.md#canvas-transforms)).

Final pixel size = size × `fontScale` × DPI scale, at most 512 pixels (`maxTextPixels`, ImGui's own limit for a pushed
font: text measured or drawn with an explicit size keeps to it too). The limit keeps the largest glyph inside ImGui's
8192-pixel font atlas: a font's glyphs may be at most 8 em wide or tall, or 14 em by 4 (Arabic fonts have a ligature 12
em long), and `checkFont` rejects a font with a larger one (see [Fonts](#fonts)). So one is at most 4096 pixels, or 7168
by 2048, where a glyph larger than the atlas would abort the program ("Out of texture memory"). Very large text with
many distinct glyphs in one frame can still fill the atlas; ImGui frees sizes no longer drawn (two frames unused, when
the atlas needs room). Each whole-pixel size drawn is baked once: a `size` that animates bakes the sizes it passes
through, freed when it settles. ImGui (since 1.92) rasterizes glyphs on demand at each size, so one font file per weight
covers everything. The faces come with the design (Roboto with the Material skin, Selawik with the Fluent skin). The
app's default design's faces are the built-in ones: when one of them is missing (its skin's files aren't mounted), a
warning is logged and ImGui's own default font is used. Another design's face that is missing (a theme that selects
that design in an app whose default is another) is logged like a theme's own font that fails, as a
`theme.fonts.regular` or `theme.fonts.medium` warning (once), and the default design's face is used instead. A theme
can replace both faces with the app's own typeface (see [Fonts](#fonts)).

## Fonts

`theme { fonts = { ... } }` declares the app's text fonts by [resource name](lua-api.md#resources) (TrueType or
OpenType files): a full name such as `"app:/fonts/Inter-Regular.ttf"`, or a name relative to the folder of the script
that declares the theme, like `ui.resource.url` and `Image { source }` (`"fonts/Inter-Regular.ttf"` in
`app:/main.lua` is `app:/fonts/Inter-Regular.ttf`; in `app:/pages/settings.lua` it is
`app:/pages/fonts/Inter-Regular.ttf`). A `themeState` resolves against the script that created it, every time it
re-applies.

```lua
theme {
    fonts = {
        regular  = "app:/fonts/Inter-Regular.ttf",  -- the Regular face of the type scale
        medium   = "app:/fonts/Inter-Medium.ttf",   -- the Medium face (titles, labels, buttons)
        fallback = { "app:/fonts/NotoSansJP-Regular.otf" }, -- or one name as a string
        mono     = "app:/fonts/JetBrainsMono-Regular.ttf",  -- any other key: a named font (`mono`: inline code too)
    },
}
```

| Key | Meaning |
|---|---|
| `regular`, `medium` | Replace the design's faces, Roboto Regular / Medium under Material (Selawik Regular / Semibold under Fluent, carried by each skin), for every text style of that weight, app-wide. Unset: the design's face. |
| `fallback` | Fonts merged, in order, into every text font (the type-scale faces, built-in or not, and the named fonts), for the glyphs it lacks: other scripts, symbols. The icon font is separate and unaffected. A list runs to its largest index: an entry that isn't a name (a `nil` too) is reported, and the names after it still count. |
| any other key | A **named font**, drawn by elements with `font = "<key>"` (`Text`, `Label`, `Button`), by `p:text(..., style, font)` in a Canvas and measured by `textSize(text, style, font)`, at the size of their text style. `"regular"` and `"medium"` name the type-scale faces. |

- **Loading.** `theme{}` loads the fonts at once (so problems are reported while the script runs) and switches to
  them with the rest of the theme at the start of the next frame. Fonts are size-independent in ImGui (since 1.92), so one
  file per face covers every style, `fontScale` and DPI. The font data is read through Resources without a copy,
  so fonts embedded in the executable work the same as files.
- **Symbol fonts** (Wingdings, Webdings) have no Unicode character map: their characters are at U+F020 to U+F0FF, the
  font's own code plus F000 (`"\u{F04A}"` is Wingdings' `J`, a smiling face).
- **Errors.** A missing file, a file that isn't a font, a damaged font, a name that leaves its prefix's root
  (`../../x.ttf`) or a value that isn't a string is reported in the error overlay
  (`theme.fonts.regular: font 'app:/fonts/Inter.ttf' not found`,
  `theme.fonts.mono: font 'app:/fonts/Mono.ttf' is damaged: table 'glyf' lies outside the file`). The type-scale
  face then stays the built-in one (the app's default design's: Roboto in an app whose first skin is Material; with
  none, ImGui's own default font), a named font draws in its style's face, and a missing fallback is left out. Fonts are
  checked before they reach ImGui (a truncated or garbled file would otherwise abort the program inside its font
  parser); see `imlui.theme.font_check` in [Architecture](architecture.md#resources).
- **System fonts.** A font installed with the OS is named `system:/fonts/<file>` (`"system:/fonts/segoeui.ttf"`,
  `"system:/fonts/consola.ttf"`): a file in the OS's font folder (on Windows the one the shell reports,
  `C:\Windows\Fonts`), spelled as on disk. There is none on other systems. System fonts are off in UI tests (so text
  measures the same on every machine). A system font this run can't read (another system, a Windows without it,
  system fonts off) is **left out, not an error**: a face stays the design's, a fallback is skipped (the ones after it
  still count) and a named font is still declared, drawing in its style's face. Where system fonts are on, the log
  notes it once (`system font 'system:/fonts/x.ttf' isn't on this system: left out`, at info level, so a misspelt name
  shows); in tests nothing is said. `ui.resource.exists("system:/fonts/<file>")` tells beforehand whether a theme
  that names it loads it. So one theme serves every platform, and its tests:

  ```lua
  local CJK = "system:/fonts/msyh.ttc" -- Microsoft YaHei, for Chinese and Japanese on Windows
  theme {
      fonts = {
          fallback = ui.resource.exists(CJK) and CJK or nil, -- or name it as it is, noted once where it is missing
          mono = "system:/fonts/consola.ttf", -- declared everywhere: Consolas where there is one, else the style's face
      },
  }
  ```

  Neither design reads system fonts: the Fluent design's Selawik and Noto Sans are bundled (see
  [The Fluent design](#the-fluent-design)).
- **Arrows.** Both designs' faces draw `← ↑ → ↓ ↔ ↕ ↖ ↗ ↘ ↙ ↩ ↪ ↰ ↱ ↳ ↴ ↵ ↺ ↻ ⇐ ⇒ ⇔ ⇞ ⇟ ⇤ ⇥ ⇧ ⇪`, from **Inter** (SIL OFL
  1.1), bundled with each skin and matched to each weight. Roboto has an up and a down arrow of its own, half as wide,
  which these replace. A face the theme sets draws its own, and `fallback` what it lacks.
- **Emoji.** On Windows, emoji in any text (`Text`, `Button`, `TextField`, list items, a Canvas's `p:text`) draw in
  color with no setup: every text font gets the system's emoji font, Segoe UI Emoji (`system:/fonts/seguiemj.ttf`),
  merged in last, after `fallback` and the design's own extra fonts, so a character a text font has (digits, `©`,
  arrows) keeps its text look. The file (13 MB) is read the first time a text needs an emoji, once for every face, so
  an app that shows none never reads it; that first emoji takes the read and a check of the file (see
  [Architecture](architecture.md#resources) for the cost).
- **The same emoji everywhere: `FEATURES twemoji`.** An app that names the [`twemoji` feature](features.md#twemoji)
  carries Twemoji, a color emoji font (1.47 MB), and draws its emoji with it on every platform, Windows included, so
  they look the same on Windows, Android, Linux, macOS and the web. An emoji Twemoji lacks (it has Emoji 14, so
  🩷 U+1FA77 and later ones are missing) comes from the system's emoji font where there is one (Segoe UI Emoji on
  Windows). Each file is read only when first needed: Twemoji on the first emoji, the system's only for an emoji
  Twemoji lacks. The theme's fonts and `fallback` still come first. UI tests run with system fonts off, so with the
  feature an app's emoji draw the same in its tests on every machine. Fading, `opacity` and disabled text apply to an emoji as to
  text, and a disabled control's emoji is faded in every design; its colors don't follow the text color. A symbol
  that has an emoji form but is usually text (`▶` U+25B6, `☺` U+263A, `✔` U+2714) comes from the emoji font too when the
  theme's fonts lack it, and may then be in color. Variation selectors (U+FE0E, U+FE0F) and zero width joiners draw
  nothing and take no width, also where no emoji font is found.
- **Color fonts.** A font with color glyphs in the COLR format, version 0 (layers of flat colors, the format Segoe UI
  Emoji also carries), draws them in color wherever a theme names it, for example in `fallback` on a system without
  Segoe UI Emoji: `fallback = { "app:/fonts/MyEmoji.ttf" }`. A layer in the text's own color draws gray when its glyph
  has other colors too (a color glyph isn't tinted), and a glyph whose every layer takes the text's color draws as
  text.
- **Emoji limits.** Without the [`textshaping` feature](features.md#textshaping), sequences made by joining
  characters show as their parts: families and other zero-width-joiner sequences, flags (two regional indicator
  letters), skin tones (the tone after the emoji), keycaps, and a variation selector doesn't choose between a text and
  an emoji look. With it they are one glyph and the selector chooses, in displayed text, rich text and the
  editors. Neither draws COLR version 1 gradients, bitmap emoji fonts (CBDT, sbix) or SVG ones. Only Windows has an
  emoji font by default: on Android, Linux, macOS and the web an app that wants emoji names `FEATURES twemoji`, or a
  COLR version 0 font of its own in `fallback`.
- **Arabic, Hebrew, Devanagari and other complex scripts.** They need the [`textshaping`
  feature](features.md#textshaping) (joined letters, right-to-left order, reordered and stacked signs) and a font that
  has them: none of the bundled faces does. Name one in `fallback`, a system font or one the app ships. On Windows:
  `fallback = { "system:/fonts/segoeui.ttf", "system:/fonts/Nirmala.ttc" }` (Segoe UI: Arabic, Hebrew; Nirmala UI:
  Devanagari and the other Indic scripts).
- **Unknown names.** An element whose `font` names no declared font draws in its style's face, and the name is logged
  once as a warning (`unknown font 'mono': declare it in ui.theme { fonts = { ... } }`), which catches a misspelt
  name. A declared font that couldn't be loaded draws in the style's face without it (its error, if any, was reported
  when the theme was set). For a font only some systems have, declare it anyway, a system font being left out quietly
  where it is missing (above), rather than declaring it only where `ui.resource.exists` finds it.
- **Reuse and hot reload.** Each fallback file is read once per set applied, for all its faces. Each face (with its
  fallbacks) becomes one atlas font, reused while its file is
  unchanged: re-applying a theme, `themeState` changes and script reloads don't add fonts. The fonts of the set in
  use and of the one before it are kept (switching back and forth between two themes reuses both); a font neither
  needs leaves the atlas, with its bytes, when another theme is applied, so going through many themes doesn't grow
  the atlas. The declared font files
  are watched in dev builds: editing one reloads the script and replaces its atlas font (the old one is removed,
  and with it the old file contents: the library holds a font's bytes exactly as long as its atlas font).

## Icons

An icon name belongs to an **icon pack**: an icon font with its codepoints, whose names are its own. imlui ships two:

| Pack | Font | Names | Skin |
|---|---|---|---|
| `material` | Material Icons Round (`MaterialIconsRound-Regular.otf`, Apache 2.0, about 400 KB) | about 2,200: `"add"`, `"home"`, `"close"`, `"favorite_border"`, ... (browse them at <https://fonts.google.com/icons>, Round style) | Material |
| `fluent` | a subset of Fluent UI System Icons Regular (`FluentSystemIcons-Regular.ttf`, MIT, about 90 KB) | 178: `"add"`, `"home"`, `"dismiss"`, `"chevron_down"`, `"checkmark"`, ... (listed below) | Fluent |

There is no translation between packs: `"close"` is Material Icons' close, and Fluent's is `"dismiss"`. A name both
packs have (`"home"`, `"add"`, `"search"`) draws each pack's own glyph.

**Which packs an app has** is decided when it is built, like its skins (see [Designs](#designs)): each pack is a
target of its own (`imlui::icons_material`, `imlui::icons_fluent`) with its font, its codepoints and its license, and
an app carries and mounts only the packs it links, so no icon font is part of the library itself. It links the packs
of the skins it chooses (`SKINS`), and those `ICONS` adds:

```cmake
imlui_add_app(my_app main.cpp BACKENDS gui SKINS material fluent)       # material and fluent
imlui_add_app(my_app main.cpp BACKENDS gui SKINS fluent)                # fluent alone
imlui_add_app(my_app main.cpp BACKENDS gui SKINS fluent ICONS material) # fluent and material: Material Icons' names too
imlui_add_app(my_app main.cpp BACKENDS gui SKINS material)              # material alone
imlui_set_skins(my_tool fluent ICONS material)                             # the same for a target made with add_executable
```

`ICONS all` links every pack declared (after the skins' packs, the others in declaration order: imlui's own in folder
name order, `fluent` then `material`, then the app's own); the cache variable `IMLUI_ICONS` is the default of `ICONS` (none). A script
lists the packs with `iconPacks()` (`ui.iconPacks()`), in their order: `{ "material", "fluent" }` with both skins. A
skin of your own that names no pack, in an app that adds none with `ICONS`, stops the configure: every icon would be a
placeholder. An app or
a third party adds a pack of its own with `imlui_add_icon_pack` (see
[Adding an icon pack](extending.md#adding-an-icon-pack)).

**Which glyph a name draws.** A plain name the app gives (`icon = "close"`) is resolved in this order:

1. the theme's **`icons` map**, the app's aliases (below; only for the app's own names, not the icons a skin draws for
   its controls);
2. the design's own pack (Material's design names `material`, Fluent's `fluent`), by that pack's own name;
3. the app's other packs, in the order the app names them (its skins' packs in the order of its `SKINS`, then its
   `ICONS`: `material`, `fluent` in an app built with `SKINS material fluent`), by their own names;
4. else it is missing (below).

So switching the design switches the icons whose name both packs have. A **qualified name**, `"<pack>:<name>"`, is
that pack's own glyph only: `"fluent:dismiss"`, `"material:home"` (the names in the pack's `.codepoints` file, without
Fluent's size suffix).

**The `icons` map** gives an app's names to the icons it wants, per theme. A value is a plain name (resolved by steps
2 and 3) or a qualified one; it is not looked up in the map again:

```lua
theme {
    design = "fluent",
    icons = { close = "dismiss", back = "arrow_left", favorite = "material:favorite" },
}
```

An app written with Material Icons' names that switches to the Fluent design keeps drawing Material Icons' glyphs
(when it links that pack) until its theme maps them. The map is checked like the theme's other sections: a key must be
a plain name, a value a non-empty plain or qualified name (`theme.icons.close: expected an icon name ...`), and a bad
entry is reported and left out. A `themeState`'s `icons` work the same, re-applied when they change. The map applies
to the icons the app names, and only those: an element's icon props (`Icon`, `Button`'s and `Chip`'s `icon`,
`IconButton`'s `icon` and `checkedIcon`, `TextField`'s `icon` and `trailingIcon`, `ComboBox`'s `icon`, `ListItem`,
`MenuItem`, `NavigationItem`, `Tab`, `Dialog`, `TopAppBar`'s `navigationIcon`, the `icon` of a `SegmentedButton`'s or `ComboBox`'s option), a
painter's `p:icon` and `hasIcon`. The icons a skin draws for its controls (a checkbox's check, a chip's close, a
field's chevron) always come from the skin's own pack: aliasing `check` changes an app's `Icon { "check" }`, not the
checkbox.

**A missing icon**, a name nothing draws (a typo, a qualified name whose pack the app doesn't link, Material Icons'
name in an app built with `SKINS fluent`), draws a small **placeholder box** in its place, half the icon's size, in
dev and release builds alike: a control still makes room for its icon, so the gap shows. A dev build also logs a
warning, once per name, naming the linked packs (`icon 'pets' isn't in any linked icon pack (fluent)`);
`EngineConfig::missingIconWarnings` turns it on for a host that builds its own config. `hasIcon(name)` (`ui.hasIcon`)
tells whether an app's name draws, by the same resolution (the map included).

**A skin's icons.** Each skin draws its own pack's names: Material's controls draw Material Icons' (`check`,
`visibility`, `chevron_left`, ...), Fluent's draw Fluent's (`checkmark`, `eye`, `chevron_left`, ...). Each skin lists
them (`Skin::iconNames()`), and the skin test kit checks that its pack has every one and that its controls
draw no other, so an app that links only its skins' packs draws its controls whole.

**Fluent's icons** are **Fluent UI System Icons** Regular (`external/fonts/FluentSystemIcons-Regular.ttf`, MIT, from
[microsoft/fluentui-system-icons](https://github.com/microsoft/fluentui-system-icons) at commit
`a3de63245b4fa49c30e20d9838593a105affe774`). Fluent draws each icon for a pixel size, so the bundled font has the 16,
20 and 24px designs and a glyph takes the one nearest the pixels drawn (below 18px the 16, up to 22px the 20, else the
24). The bundled font is a subset: the 17 icons the Fluent skin draws and 161 common ones for apps. An app under the
Fluent design can use only these by Fluent's names, unless it adds a pack of its own (the whole Fluent font, re-encoded
below U+10000, see [Adding an icon pack](extending.md#adding-an-icon-pack)). The bundled names:
`add`, `add_circle`, `add_square`, `alert`, `alert_off`, `apps`, `archive`, `arrow_clockwise`, `arrow_down`,
`arrow_download`, `arrow_left`, `arrow_maximize`, `arrow_minimize`, `arrow_next`, `arrow_previous`, `arrow_redo`,
`arrow_repeat_all`, `arrow_reply`, `arrow_right`, `arrow_sort`, `arrow_sync`, `arrow_undo`, `arrow_up`, `arrow_upload`,
`attach`, `backspace`, `board`, `book`, `bookmark`, `bug`, `calendar`, `calendar_ltr`, `calendar_month`,
`calendar_today`, `call`, `camera`, `caret_down`, `caret_left`, `caret_right`, `caret_up`, `cart`, `chat`,
`checkbox_checked`, `checkbox_unchecked`, `checkmark`, `checkmark_circle`, `checkmark_starburst`, `chevron_down`,
`chevron_left`, `chevron_right`, `chevron_up`, `chevron_up_down`, `clipboard_paste`, `clock`, `clock_alarm`, `cloud`,
`cloud_arrow_down`, `cloud_arrow_up`, `code`, `color`, `compass_northwest`, `contact_card`, `copy`, `cut`, `dark_theme`,
`data_bar_vertical`, `data_line`, `data_pie`, `database`, `delete`, `desktop`, `dismiss`, `dismiss_circle`,
`document_copy`, `document_pdf`, `document_text`, `drafts`, `edit`, `emoji`, `error_circle`, `eye`, `eye_off`,
`eyedropper`, `fast_forward`, `filter`, `flag`, `flash`, `folder`, `folder_open`, `full_screen_maximize`,
`full_screen_minimize`, `globe`, `grid`, `heart`, `history`, `home`, `image`, `image_off`, `info`, `key`, `keyboard`,
`laptop`, `layer`, `lightbulb`, `link`, `list`, `location`, `lock_closed`, `lock_open`, `mail`, `mail_inbox`, `map`,
`maximize`, `megaphone`, `mic`, `mic_off`, `money`, `more_circle`, `more_horizontal`, `more_vertical`, `music_note_2`,
`navigation`, `next`, `note`, `number_symbol`, `open`, `options`, `paint_brush`, `paint_bucket`, `pause`, `people`,
`people_team`, `person`, `person_add`, `person_circle`, `phone`, `pin`, `play`, `power`, `previous`, `print`,
`prohibited`, `question_circle`, `re_order_dots_horizontal`, `rewind`, `save`, `search`, `send`, `server`, `settings`,
`share`, `shield`, `sign_out`, `speaker_1`, `speaker_2`, `speaker_mute`, `square_multiple`, `star`, `stop`, `subtract`,
`table`, `tag`, `text_bold`, `text_bullet_list_ltr`, `text_italic`, `text_underline`, `thumb_dislike`, `thumb_like`,
`timer`, `translate`, `warning`, `weather_moon`, `weather_sunny`, `wifi_1`, `window_console`, `wrench`, `zoom_in`,
`zoom_out`.
The font is a subset of Fluent's (2.9 MB, every icon at every size), re-encoded into the Private Use Area from U+E000:
`tools/fonts/subset_fluent_icons.py` makes it from the upstream font, the Fluent skin's `iconNames()` and `tools/fonts/fluent_icons.txt` (see
[Development](development.md#resource-tools)).

Icon props: `icon` on `Icon`, `Button`, `IconButton`, `Chip`, `ListItem`, `NavigationItem`, `MenuItem`, `Tab`, `Dialog`,
`TextField`, `TextArea`, `ComboBox`; `trailingIcon` on `TextField`, `TextArea` and `ListItem`;
`checkedIcon` on `IconButton`; `navigationIcon` on `TopAppBar`; an option's `icon` in the `options` of
`SegmentedButton` and `ComboBox`; `p:icon` in Canvas. Each takes a plain or a qualified name, resolved as above.

## States: hover, press, disabled

These are Material's. The Fluent skin changes fills instead of drawing state layers, uses Fluent's disabled colors,
and shows a focus rectangle for keyboard focus (see [The Fluent design](#the-fluent-design)).

- **State layers.** Interactive widgets draw an animated overlay in their content color: **8%** on hover and
  **10%** while they have the keyboard focus, fading in and out per widget ID. A finger hovers nothing: on a touch
  screen the press is all there is.
- **Ripples.** A press shows as a **ripple** at the pressed opacity (**10%**), as Compose's Material ripple draws it:
  a circle of 30% of the control's longer side around the press point that grows in 225ms (fast-out-slow-in) to cover
  the control (half its diagonal plus 10dp), its center moving to the control's center, faded in over 75ms; held, it
  stays; let go, it fades out in 150ms once it has spread. It is clipped to the control's shape (a button's pill, a
  list row, an icon button's circle, a navigation destination's indicator, the 40dp circle of a checkbox, radio button
  or switch) and drawn in its content color. A press from the keyboard spreads from the center. A touch press on a row
  of a scrolling list waits, as Android's tap timeout does: the ripple shows when the touch lifts as a tap or after
  100ms held still, and never when the finger moves on to scroll the list. Buttons, icon buttons, chips, segmented
  buttons, tabs, list items and expanders, navigation items (drawer, bar, rail), checkboxes, radio buttons, switches,
  the color field and the snackbar's action ripple; a slider's handle keeps its uniform 10% pressed layer, and menu
  rows ImGui's 10% pressed fill. With [reduced motion](#reduced-motion) the press shows at once, without spreading. C++:
  `md::drawStateLayer` (`imlui.skin.material.state_layer`).
- **Disabled.** `enabled = false` wraps the element in `ImGui::BeginDisabled()`. Widgets detect this and use the
  Material disabled colors instead of ImGui's global alpha: **containers at 12%** and **content at 38%** of
  `onSurface`. Elevation shadows are dropped. With the `design` preset, ImGui's own `DisabledAlpha` is also set
  to 0.38 for raw ImGui widgets.
- **Surfaces.** Cards, dialogs, colored `ScrollView`s and windows push their background as the "current surface".
  Widgets that need a cutout (for example, the `TopAppBar` default background) read it.
- **On scroll.** A `TopAppBar` rests in the surface color, as Material 3's does, and takes **`surfaceContainer`**
  (what elevation level 2 tints a surface to) while the content below it is scrolled, eased by a critically damped
  spring (Compose's): the first `ScrollView` or `ListView` its parent renders after it tells it. Its background
  under a phone's status bar changes with it. The Fluent design keeps its bar as it is.
- **Keyboard focus.** Every control is reachable with Tab and the arrow keys, and Space or Enter activates it (a
  focused `Slider` steps with Left/Right, PageUp/PageDown and Home/End). The focused control shows Material's focus
  indicator, a 3dp ring in `secondary` 2dp outside it, while the focus came from the keyboard (not after a click), and
  with it comes before an app's [`Shortcut`](elements.md#shortcut) on its keys;
  text fields and menu items show ImGui's nav rectangle in the same color.
- **Submenus.** The row of a `Menu` inside a menu is a `MenuItem`'s row: as high, with its paddings, `bodyLarge` label,
  check mark slot, state layers and disabled colors, and a trailing 24dp `chevron_right` in `onSurfaceVariant` (Material
  Web's sub-menu), the row's padding from its end. It keeps the hover layer while its submenu is open. A `split` one has
  a divider before the arrow. The submenu's top is at the row's, its side `submenuGap` from the menu's edge. Its surface
  is every menu's: `surfaceContainer`, the extra-small corners, the shadow of elevation level 2, no border.
- **Focus and selection.** Text fields switch to `primary` (or `error`) for the indicator, label and caret.
  Selected list, navigation and segmented items use `secondaryContainer` / `onSecondaryContainer`.
