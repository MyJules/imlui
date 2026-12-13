// Theme: color scheme, shape scale and spacing, and the mapping of all of it
// onto ImGuiStyle.
//
// A Theme is plain data. Lua builds one (see imlui.lua.theme_table and
// src/resources/imlui/_dsl/scripts.lua `ui.theme{}`), can override any color role, any raw ImGui
// color and any ImGuiStyle field, or pick a non-material preset entirely.
//
// A theme names its design (`theme { design = "fluent" }`); what the theme layer draws with under a design (its
// default seed, tokens, type scale, fonts, icon set and ImGui style) is the Design registered under that name
// (registerDesign(), or imlui.skin.registry's registerSkin(name, design, factory)), the default design's when none
// is. The theme layer holds no design's data and knows no design's name: each design's lives with its skin
// (src/imlui/skin/material/, src/imlui/skin/fluent/), registered by imlui.skin.registry at static initialization,
// before main(), and the default design (Theme::design's default; what an unregistered name draws with) is the first
// skin the program's build chose, which the registry sets (setDefaultDesign()). Before that design is registered
// (static initialization, or a program that never imports imlui.skin) it draws with Design{}, a neutral design whose
// every part the theme layer can apply on its own (see Design).
export module imlui.theme.theme;

import std;

import imgui;
import imlui.color;
import imlui.log;
import imlui.theme.dpi;
import imlui.theme.font_library;
import imlui.theme.icons;
import imlui.theme.scheme;
import imlui.theme.skin_tokens;
import imlui.theme.style_fields;
export import imlui.theme.system_colors;
import imlui.theme.typography;

export namespace imlui {

/// The design every theme starts with (Theme::design's default) and the one an unregistered name draws with: the
/// first skin the program's build chose (imlui_add_app's SKINS, imlui_set_skins), which imlui.skin.registry sets
/// before it registers any skin; "" until then. Valid until the next setDefaultDesign().
[[nodiscard]] std::string_view defaultDesign();
/// Sets defaultDesign(). The theme in effect and a pending one take the new one when they name no design, or, before
/// any theme was applied, the old default (made before this call). setTheme() and applyPendingTheme() give a theme
/// with no design the default one, so theme().design is "" only while no default is set. Main thread only;
/// imlui.skin.registry calls it at static initialization.
void setDefaultDesign(std::string name);

/// How ImGui's own style is set: by the design (Design::imguiStyle), or one of ImGui's stock styles. Its Lua names
/// ("design", "imgui-dark", ...; "material", the old name of "design", is still read) are in imlui.ui.enum_names.
enum class ThemePreset { Design, ImguiDark, ImguiLight, ImguiClassic };

struct Theme {
    /// Material 3 shape scale: corner radii in dp.
    struct Shape {
        float extraSmall = 4, small = 8, medium = 12, large = 16, extraLarge = 28;
    };

    /// One raw ImGuiStyle field override, by field name.
    struct StyleOverride {
        std::string name;
        ImVec2 value;
    };

    /// The skin that draws the controls, by its registered name ("material", or one registered with registerSkin()).
    /// Only the name is kept here: the widgets import the theme and the skins import the widgets, so imlui.skin
    /// resolves it (skin(), after the theme changed). An unknown name draws the default design, defaultDesign().
    std::string design{defaultDesign()};
    /// Token overrides, by name, applied in order over the design's: the shared tokens (designTokens(), what the skin's
    /// tokens() draws with) and the design's skin's own (Design::skinTokens, resolveSkinTokens()). Each must pass
    /// tokenProblem() for the theme's design; setTheme() drops one that doesn't.
    std::vector<TokenOverride> tokens;
    /// Under Design, the design maps the theme onto ImGuiStyle (Design::imguiStyle: Material's maps the scheme and
    /// the tokens, Fluent's its own colors and tokens; none: applySchemeStyle()).
    ThemePreset preset = ThemePreset::Design;
    /// The scheme's seed. A Lua theme starts from its design's (Design::both's seed, themeFor()); a C++ Theme{} from
    /// #6750A4, the value's own default (the fallback design's seed too).
    Color seed = *parseHex("#6750A4");
    bool dark = true;
    /// `dark` follows the OS's light or dark mode (theme { dark = "system" }): systemColors().dark when the theme was
    /// made, else dark. The Lua theme is made again when the OS's mode changes.
    bool systemDark = false;
    /// High contrast is in effect (theme { highContrast = ... }): the colors the theme is made of (applyContrast(),
    /// imlui.theme.theme_for). Its scheme is made from them, and the color tokens of the design and of `tokens` are not
    /// applied: a skin's own colors come from these (TokenSchema::defaults reads them).
    std::optional<ContrastColors> contrast{};
    /// `contrast` follows the OS (the default of a Lua theme): the theme is made again when the OS's setting changes.
    bool systemContrast = false;
    /// Whether the UI moves without animations (motion::reduced(), imlui.runtime.animation); nothing: as the OS says.
    std::optional<bool> reducedMotion{};
    /// Dynamic color (theme { dynamicColor = true }): where the OS has dynamic color palettes (Android 12 and later),
    /// the scheme is made from them (schemeFromPalettes()) and the seed is the system's primary color; elsewhere the
    /// seed makes it. The Lua theme is made again when the palettes change.
    bool dynamicColor = false;
    /// The `primary` the system palettes gave the scheme, before the theme's overrides; nothing when the scheme was
    /// generated from the seed.
    std::optional<Color> dynamicPrimary;
    Scheme scheme = generateScheme(seed, dark);
    Shape shape;                                    ///< each in 0..maxStyleValue
    float spacing = 8.0f;                           ///< base spacing unit (dp), in 0..maxStyleValue
    float fontScale = 1.0f;                         ///< in minFontScale..maxFontScale
    std::vector<std::pair<int, Color>> imguiColors; ///< ImGuiCol index -> color
    std::vector<StyleOverride> style;               ///< ImGuiStyle field overrides
    FontSet fonts;                                  ///< type-scale faces, named fonts and fallbacks
    /// The app's icon aliases (theme { icons = { close = "dismiss" } }): a plain icon name is looked up here first
    /// (useIconAliases(), imlui.theme.icons).
    std::vector<IconAlias> icons;
};

/// The range of Theme::fontScale. A larger scale would make glyphs that outgrow ImGui's font atlas (checkFont()'s
/// limit on a glyph's size assumes sizes this side of it).
inline constexpr float minFontScale = 0.25f;
inline constexpr float maxFontScale = 4.0f;

/// Whether a token of `t` may be set to a color: not in high contrast, whose colors are the OS's or the user's choice.
[[nodiscard]] inline bool takesColorTokens(const Theme& t) { return !t.contrast; }

/// The theme currently in effect.
[[nodiscard]] const Theme& theme();

/// A count that moves every time the theme in effect changes (applyPendingTheme()). What depends on the theme beyond
/// the frame it was computed on (a color role resolved by a property sync, the active skin) compares it.
[[nodiscard]] std::uint64_t themeGeneration();

/// A design's default mode: what a theme with this design and no `dark` of its own takes.
enum class DesignMode {
    Light,
    Dark,
    System, ///< the OS's light or dark mode (`dark = "system"`)
};

/// A design's values for both modes (Design::both) or one (Design::light, Design::dark). The colors are color specs as
/// text (a hex color, a role, "role/alpha"; imlui.theme.scheme_color), resolved when a theme is made from the design
/// (themeFor(), imlui.theme.theme_for; the Lua theme table) against the scheme that theme generates, before any
/// override; the tokens' when a theme is applied, against its final scheme.
struct DesignSection {
    /// The seed of a theme with this design and no `seed` of its own; empty: none here. A role resolves against the
    /// theme in effect, as a theme's own `seed` does.
    std::string seed;
    /// Color role overrides, role name -> color spec, applied in order over the generated scheme.
    std::vector<std::pair<std::string, std::string>> roles;
    /// Raw ImGui color overrides, ImGuiCol name ("WindowBg") -> color spec, applied after the design's ImGui style.
    std::vector<std::pair<std::string, std::string>> imgui;
    /// Token overrides, by name: the shared tokens and the skin's own (Design::skinTokens), over the design's defaults
    /// (Design::tokens, TokenSchema::defaults), under a theme's own `tokens`. A Color token's roles resolve against the
    /// theme's final scheme (after its `colors`).
    std::vector<TokenOverride> tokens;
};

/// The tokens a skin declares beyond the shared ones (docs/extending.md, "Declaring tokens for a new skin"): their
/// specs and their defaults under a theme. A skin keeps one, constant, for the program's life, and its Design points at
/// it (Design::skinTokens); a design built on it shares it. No name may be a shared token's (registerDesign() reports
/// one and the shared token wins).
struct TokenSchema {
    /// The skin's name, for messages ("fluent").
    std::string_view skin{};
    /// Its tokens, in the order of their values.
    std::span<const TokenSpec> specs{};
    /// Their values under a theme, before any override, in the specs' order (Fluent's colors depend on the theme's key
    /// color and mode).
    std::vector<TokenResolved> (*defaults)(const Theme&) = nullptr;
};

/// A design, as the theme layer sees it: what a theme with `design = <name>` draws with besides the skin's own
/// drawing. Registered by name (registerDesign(); a skin brings its own with imlui.skin.registry's
/// registerSkin(name, design, factory); a script registers one with `registerDesign(name, {...})`, built on a
/// registered one, imlui.lua.design_table); each design sets every part it has (Material's and Fluent's: all of them,
/// in their design modules). A default Design is neutral, no design's data: each part's default below is the theme
/// layer's own, what it applies with no design registered. Each part applies from the next theme applied
/// (applyPendingTheme()).
///
/// Starting values (the seed and colors of `both`, `light` and `dark`, `mode`, `shape`, `spacing`) are what a theme
/// made from the design starts from (themeFor(), the Lua theme table), so a theme's own values win; the other parts
/// (the sections' tokens included) apply whenever a theme with the design is applied, under the theme's own (its
/// `tokens`, `fonts`, `icons`, `style`).
struct Design {
    /// The design it was built on (a Lua design's `base`); empty: one made in C++.
    std::string base;
    /// The name a settings page shows (designNames(), Lua's `designs()`); empty: the design's name.
    std::string label;
    /// The values for both modes, then those of the theme's mode (`light` or `dark`) over them: the seed, the color
    /// roles, the raw ImGui colors and the token overrides (Material: its seed #6750A4, Fluent: its web brand #0F6CBD).
    DesignSection both;
    DesignSection light;
    DesignSection dark;
    /// The mode of a theme with no `dark` of its own; nothing: the theme's default, dark.
    std::optional<DesignMode> mode;
    /// The shape scale and the spacing a theme starts from; nothing: the Theme's own defaults.
    std::optional<Theme::Shape> shape;
    std::optional<float> spacing;
    /// The design's shared tokens under a theme, before the sections' and the theme's `tokens` overrides
    /// (designTokens() applies them); empty: SkinTokens{}, the struct's defaults. The skin's computed default
    /// (Material's overlay radius is the theme's `shape.extraLarge`); a design built on it keeps its base's.
    std::function<SkinTokens(const Theme&)> tokens;
    /// The tokens the design's skin declares beyond the shared ones, or none. A design built on another keeps its
    /// base's: it draws with the same skin.
    const TokenSchema* skinTokens = nullptr;
    /// Its type ramp on the text styles: each style's size, weight and line height. Default: baseTypeScale().
    TypeScale typeScale = baseTypeScale();
    /// Its fonts (resource names): the Regular and Medium faces for the type-scale faces a theme's `fonts` leaves
    /// unset (Material's: Roboto, in its skin's files), and fallbacks and named fonts under the theme's
    /// (designFonts()). The default design's faces are also the font library's built-in faces (setBuiltinFaces()), what
    /// text draws with before the first theme and when a face fails; empty: the default design's, else ImGui's own
    /// default font.
    FontSet fonts;
    /// The icon pack it draws with (IconPack::name: "material", "fluent"): a plain icon name tries it first, then the
    /// program's other linked packs in their order (imlui.theme.icons). Empty, or a pack the program doesn't link: the
    /// linked packs in their order.
    std::string iconPack;
    /// Icon aliases, under the theme's own `icons` (a theme's alias of the same name wins).
    std::vector<IconAlias> icons;
    /// Maps a theme onto ImGuiStyle under the "design" preset, so raw ImGui (scrollbars, popups, InputText, trees,
    /// menu bars) matches the design; empty: applySchemeStyle(), the scheme's colors and the spacing and shape scale.
    /// Called on a fresh ImGuiStyle, before `style`, the theme's `style` and `imguiColors` overrides and the DPI scale.
    std::function<void(const Theme&, ImGuiStyle&)> imguiStyle;
    /// Raw ImGuiStyle overrides after the ImGui style (under every preset), before the theme's own `style`. Each must
    /// pass styleValueProblem(); one that doesn't is skipped.
    std::vector<Theme::StyleOverride> style;
};

/// Registers `design` under `name`, replacing a design of that name (the default design included). When it is the
/// design of the theme in effect, that theme is applied again at the next applyPendingTheme(); before any theme was
/// applied, its type scale becomes the one in use at once (what text measures with before the first theme). Main
/// thread only.
void registerDesign(std::string name, Design design);
/// Removes the design registered under `name`; false when there is none. A theme naming it draws with the default
/// design's from the next theme applied (the theme in effect is applied again). References designFor() gave are
/// invalid after it. Main thread only.
bool unregisterDesign(std::string_view name);
/// Whether a design is registered under `name` (the default design is, once imlui.skin.registry registered it).
[[nodiscard]] bool hasDesign(std::string_view name);
/// The design registered under `name`, else defaultDesign()'s, else (none registered) a neutral Design{}. The reference
/// is valid until the next registerDesign().
[[nodiscard]] const Design& designFor(std::string_view name);

/// The shared tokens `t`'s design draws with: its Design::tokens under `t`, with the design's token overrides for both
/// modes, then its mode section's, then `t.tokens` applied (Skin::tokens()'s default).
[[nodiscard]] SkinTokens designTokens(const Theme& t);

/// The values of the tokens `t`'s design's skin declares (Design::skinTokens), in its schema's order: the schema's
/// defaults under `t`, then the design's overrides for both modes, its mode section's and `t.tokens`, each Color's
/// roles resolved against `t.scheme`; a color that is the one it overrides at 8 bits a channel keeps it (so
/// tokensOf()'s
/// "#RRGGBBAA" of a default is the default). Empty when the design's skin declares none.
[[nodiscard]] std::vector<TokenResolved> resolveSkinTokens(const Theme& t);

/// The theme in effect's resolveSkinTokens(), made when it was applied.
struct SkinTokenValues {
    const TokenSchema* schema = nullptr; ///< the schema they are values of; nullptr: none
    std::span<const TokenResolved> values;
    std::uint64_t generation = 0; ///< the themeGeneration() they were made at
};
/// The skin token values of the theme in effect (a skin reads them into the struct it draws with, applyResolved()).
/// Valid until the next theme applies.
[[nodiscard]] SkinTokenValues skinTokenValues();

/// The token `name` of `design`: a shared one, a linked feature's (findFeatureToken()), else its skin's
/// (Design::skinTokens); nullptr when it has none.
[[nodiscard]] const TokenSpec* findToken(const Design& design, std::string_view name);
/// Why `value` can't set token `name` under `design` ("" when it can): "unknown token", or tokenValueProblem().
[[nodiscard]] std::string tokenProblem(const Design& design, std::string_view name, const TokenValue& value);
/// The schemas of the registered designs' skins, each once, in the order of the designs' names.
[[nodiscard]] std::vector<const TokenSchema*> tokenSchemas();

/// The tokens of a linked feature's looks (LinkedFeature::tokens: imlui.features.linked registers them at static
/// initialization), named `<feature>.<name>` ("charts.lineWidth"): every design takes them, under its skin's look for
/// the feature (resolveFeatureTokens()). Registering a feature again replaces its specs. Main thread only.
/// `values`: the values the feature draws with under a theme (its look's for the theme's design, resolved), in the order
/// of `specs`, for tokensOf(); null: not listed with values.
void registerFeatureTokens(std::string_view feature, std::span<const TokenSpec> specs,
                           std::vector<TokenResolved> (*values)(const Theme&) = nullptr);
/// A linked feature's token named `name`, or nullptr.
[[nodiscard]] const TokenSpec* findFeatureToken(std::string_view name);
/// Whether `name` is a feature's token (`<feature>.<name>`) of a feature this program doesn't link: a design or theme
/// shared with a program that links it sets one. It is ignored (setTheme() drops it, as any token it doesn't take), and
/// imlui.lua.theme_table says so once per name instead of reporting an unknown token.
[[nodiscard]] bool isUnlinkedFeatureToken(std::string_view name);
/// The linked features that declare tokens, and their specs, in the order they were registered.
struct FeatureTokens {
    std::string feature;
    std::span<const TokenSpec> specs;
    std::vector<TokenResolved> (*values)(const Theme&) = nullptr; ///< registerFeatureTokens()'s
};
[[nodiscard]] std::span<const FeatureTokens> featureTokens();
/// The values a feature's look draws with under `t`: `defaults` (the look's, in the order of `specs`), then the token
/// overrides of `t`'s design for both modes, its mode section's and `t.tokens`, as resolveSkinTokens() does a skin's.
/// `defaults` of another count than `specs`: returned as they are.
[[nodiscard]] std::vector<TokenResolved> resolveFeatureTokens(std::span<const TokenSpec> specs,
                                                             std::vector<TokenResolved> defaults, const Theme& t);
/// The key color of `t`, what a design that makes its own palette builds it from (Fluent's brand ramp): the scheme's
/// `primary` when the theme overrides it (`colors = { primary = ... }`), else the seed (with dynamic color on
/// Android 12+, the system's primary).
[[nodiscard]] Color keyColor(const Theme& t);

/// The scheme's mapping of `t` onto `st`: the scheme's colors and the spacing and shape scale (without the tokens),
/// Design::imguiStyle's default and the start of Material's and Fluent's ImGui styles.
void applySchemeStyle(const Theme& t, ImGuiStyle& st);

/// The fonts `t` draws with (applyPendingTheme() uses them): its design's (Design::fonts) under its own `fonts`, each
/// key on its own: a face the theme sets wins, its `fallback` list replaces the design's when it has one, and its named
/// fonts are added to the design's (the theme's win by name). The built-in faces where neither sets one.
[[nodiscard]] FontSet designFonts(const Theme& t);

/// Schedules `t` to become the theme at the start of the next frame
/// (safe to call from inside a frame, e.g. from a Lua click handler). Values out of range are brought into it:
/// `fontScale` is clamped (not finite: 1), `spacing` and `shape` radii too (not finite: the default), colors (`seed`,
/// the scheme's roles, `imguiColors`) to 0..1 (clampColor: NaN is 0), and style overrides with a styleValueProblem()
/// are dropped, and so are token overrides with a tokenProblem() for the theme's design. imlui.lua.theme_table reports
/// them to the script first.
void setTheme(Theme t);

/// Applies a pending theme, its fonts included (useFontSet()); call between frames. Returns true if it changed.
bool applyPendingTheme();

/// Re-applies the current theme to ImGuiStyle at the current dpiScale() (after a
/// monitor DPI or zoom change). Call between frames.
void reapplyTheme();

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// The theme in effect. A function-local static, not a global: designs are registered during static initialization
/// (imlui.skin.registry's built-ins, before main()) and registerDesign() reads it, possibly before this module's own
/// globals are initialized (the order across modules is the link order, not the imports: a program's own objects come
/// first, and one of them may register). A global set before its initializer runs would be set again by it.
Theme& currentTheme() {
    static Theme t{};
    return t;
}
/// defaultDesign()'s name: function-local for the same reason (the registry sets it at static initialization).
std::string& defaultDesignName() {
    static std::string name;
    return name;
}
std::optional<Theme> pendingTheme{};
std::uint64_t generation = 0; ///< themeGeneration()

/// skinTokenValues(): the theme in effect's, made when it was applied.
struct AppliedSkinTokens {
    const TokenSchema* schema = nullptr;
    std::vector<TokenResolved> values;
    std::uint64_t generation = 0;
};
AppliedSkinTokens appliedSkinTokens;

using FloatField = float ImGuiStyle::*;

/// The ImGuiStyle fields that are the width of a line (borders, separators, the text cursor): applyNow() keeps one
/// that is set at least a pixel wide at any DPI scale.
constexpr std::array<FloatField, 13> lineWidthFields{
    &ImGuiStyle::WindowBorderSize,
    &ImGuiStyle::ChildBorderSize,
    &ImGuiStyle::PopupBorderSize,
    &ImGuiStyle::FrameBorderSize,
    &ImGuiStyle::TabBorderSize,
    &ImGuiStyle::TabBarBorderSize,
    &ImGuiStyle::TabBarOverlineSize,
    &ImGuiStyle::SeparatorTextBorderSize,
    &ImGuiStyle::SeparatorSize,
    &ImGuiStyle::ImageBorderSize,
    &ImGuiStyle::DragDropTargetBorderSize,
    &ImGuiStyle::TreeLinesSize,
    &ImGuiStyle::InputTextCursorSize,
};

} // namespace

void applySchemeStyle(const Theme& t, ImGuiStyle& st) {
    const Scheme& s = t.scheme;
    const float sp = t.spacing;
    st.WindowPadding = {sp * 2, sp * 2};
    st.FramePadding = {sp * 1.5f, sp};
    st.ItemSpacing = {sp, sp};
    st.ItemInnerSpacing = {sp, sp * 0.5f};
    st.CellPadding = {sp, sp * 0.5f};
    st.IndentSpacing = sp * 3;
    st.ScrollbarSize = sp * 1.5f;
    st.ScrollbarPadding = sp * 0.25f;
    st.GrabMinSize = sp * 1.5f;
    st.WindowRounding = t.shape.large;
    st.ChildRounding = t.shape.medium;
    st.PopupRounding = t.shape.extraSmall;
    st.FrameRounding = t.shape.extraSmall;
    st.ScrollbarRounding = 99.0f;
    st.GrabRounding = 99.0f;
    st.TabRounding = t.shape.small;
    st.WindowBorderSize = 0;
    st.ChildBorderSize = 1;
    st.PopupBorderSize = 0;
    st.FrameBorderSize = 0;
    st.TabBorderSize = 0;
    st.TabBarBorderSize = 1;
    // Material's tabs are flat: no line along a tab's top (a dock area's tabs are the skin's dock look's,
    // imlui.features.docking.dock_chrome).
    st.TabBarOverlineSize = 0;
    st.SeparatorTextBorderSize = 1;
    // Docked windows: no window-menu button on their tab bars, nor a close-all button (a closable window's tab has its
    // own), and a gap of the base spacing between the areas, which the skin draws as panes (Skin::dockChrome).
    st.WindowMenuButtonPosition = ImGuiDir_None;
    st.DockingNodeHasCloseButton = false;
    st.DockingSeparatorSize = sp;
    st.WindowTitleAlign = {0.0f, 0.5f};
    st.DisabledAlpha = 0.38f;

    ImVec4* c = st.Colors;
    auto set = [&](ImGuiCol idx, Color col) { c[idx] = col.vec4(); };
    auto layer = [](Color base, Color on, float o) { return overlay(base, on, o); };

    set(ImGuiCol_Text, s.onSurface);
    set(ImGuiCol_TextDisabled, s.onSurfaceVariant.withAlpha(0.6f));
    set(ImGuiCol_WindowBg, s.surface);
    set(ImGuiCol_ChildBg, Color{0, 0, 0, 0});
    set(ImGuiCol_PopupBg, s.surfaceContainer);
    set(ImGuiCol_InputTextCursor, s.primary);
    set(ImGuiCol_Border, s.outlineVariant);
    set(ImGuiCol_BorderShadow, Color{0, 0, 0, 0});
    set(ImGuiCol_FrameBg, s.surfaceContainerHighest);
    set(ImGuiCol_FrameBgHovered, layer(s.surfaceContainerHighest, s.onSurface, 0.08f));
    set(ImGuiCol_FrameBgActive, layer(s.surfaceContainerHighest, s.onSurface, 0.12f));
    set(ImGuiCol_TitleBg, s.surfaceContainer);
    set(ImGuiCol_TitleBgActive, s.surfaceContainerHigh);
    set(ImGuiCol_TitleBgCollapsed, s.surfaceContainer);
    set(ImGuiCol_MenuBarBg, s.surfaceContainer);
    set(ImGuiCol_ScrollbarBg, Color{0, 0, 0, 0});
    set(ImGuiCol_ScrollbarGrab, s.outlineVariant);
    set(ImGuiCol_ScrollbarGrabHovered, s.outline);
    set(ImGuiCol_ScrollbarGrabActive, s.onSurfaceVariant);
    set(ImGuiCol_CheckMark, s.primary);
    set(ImGuiCol_SliderGrab, s.primary);
    set(ImGuiCol_SliderGrabActive, layer(s.primary, s.onPrimary, 0.12f));
    set(ImGuiCol_Button, s.secondaryContainer);
    set(ImGuiCol_ButtonHovered, layer(s.secondaryContainer, s.onSecondaryContainer, 0.08f));
    set(ImGuiCol_ButtonActive, layer(s.secondaryContainer, s.onSecondaryContainer, 0.12f));
    set(ImGuiCol_Header, s.secondaryContainer);
    set(ImGuiCol_HeaderHovered, s.onSurface.withAlpha(0.08f));
    set(ImGuiCol_HeaderActive, s.onSurface.withAlpha(0.12f));
    set(ImGuiCol_Separator, s.outlineVariant);
    set(ImGuiCol_SeparatorHovered, s.outline);
    set(ImGuiCol_SeparatorActive, s.primary);
    set(ImGuiCol_ResizeGrip, s.primary.withAlpha(0.2f));
    set(ImGuiCol_ResizeGripHovered, s.primary.withAlpha(0.6f));
    set(ImGuiCol_ResizeGripActive, s.primary);
    // ImGui's own tabs (an ImGui TabBar, and a dock tab in the docking preview): flat, a hovered one under an onSurface
    // state layer, the selected one the color of a Window's body (surfaceContainerLow) with the onSurface layer.
    set(ImGuiCol_Tab, Color{0, 0, 0, 0});
    set(ImGuiCol_TabHovered, s.onSurface.withAlpha(0.08f));
    set(ImGuiCol_TabSelected, layer(s.surfaceContainerLow, s.onSurface, 0.08f));
    set(ImGuiCol_TabSelectedOverline, s.primary);
    set(ImGuiCol_TabDimmed, Color{0, 0, 0, 0});
    set(ImGuiCol_TabDimmedSelected, layer(s.surfaceContainerLow, s.onSurface, 0.08f));
    set(ImGuiCol_TabDimmedSelectedOverline, s.outlineVariant);
    set(ImGuiCol_PlotLines, s.primary);
    set(ImGuiCol_PlotLinesHovered, s.tertiary);
    set(ImGuiCol_PlotHistogram, s.primary);
    set(ImGuiCol_PlotHistogramHovered, s.tertiary);
    set(ImGuiCol_TableHeaderBg, s.surfaceContainerHigh);
    set(ImGuiCol_TableBorderStrong, s.outlineVariant);
    set(ImGuiCol_TableBorderLight, s.outlineVariant.withAlpha(0.5f));
    set(ImGuiCol_TableRowBg, Color{0, 0, 0, 0});
    set(ImGuiCol_TableRowBgAlt, s.onSurface.withAlpha(0.04f));
    set(ImGuiCol_TextLink, s.primary);
    set(ImGuiCol_TextSelectedBg, s.primary.withAlpha(0.35f));
    set(ImGuiCol_DragDropTarget, s.tertiary);
    set(ImGuiCol_NavCursor, s.secondary);
    set(ImGuiCol_NavWindowingHighlight, s.inverseSurface);
    set(ImGuiCol_NavWindowingDimBg, s.scrim.withAlpha(0.3f));
    set(ImGuiCol_ModalWindowDimBg, s.scrim.withAlpha(0.32f));
    set(ImGuiCol_DockingPreview, s.primary.withAlpha(0.3f));
    set(ImGuiCol_DockingEmptyBg, s.surface);
}

namespace {

/// The registered designs. Empty until imlui.skin.registry registers the built-in ones (at static initialization).
std::map<std::string, Design, std::less<>>& designs() {
    static std::map<std::string, Design, std::less<>> registered;
    return registered;
}

/// What designFor() gives before the default design is registered: the theme layer's own defaults.
const Design& neutralDesign() {
    static const Design neutral{};
    return neutral;
}

void applyNow(const Theme& t) {
    ImGuiStyle& st = ImGui::GetStyle();
    st = ImGuiStyle{};
    switch (t.preset) {
    case ThemePreset::ImguiLight: ImGui::StyleColorsLight(&st); break;
    case ThemePreset::ImguiClassic: ImGui::StyleColorsClassic(&st); break;
    case ThemePreset::ImguiDark: ImGui::StyleColorsDark(&st); break;
    case ThemePreset::Design:
        if (const Design& design = designFor(t.design); design.imguiStyle)
            design.imguiStyle(t, st);
        else
            applySchemeStyle(t, st);
        break;
    }

    // High contrast: a raw ImGui window or popup is told from what is under it by its border, not by a shade.
    if (t.contrast) {
        st.WindowBorderSize = std::max(st.WindowBorderSize, 1.0f);
        st.PopupBorderSize = std::max(st.PopupBorderSize, 1.0f);
    }

    // The design's style overrides, then the theme's own (its raw ImGui colors are the theme's starting values, made
    // with the theme: themeFor(), the Lua theme table).
    for (const auto& o : designFor(t.design).style)
        if (styleValueProblem(o.name, o.value).empty()) setStyleField(st, o.name, o.value);
    for (const auto& o : t.style)
        setStyleField(st, o.name, o.value);
    for (const auto& [idx, col] : t.imguiColors)
        if (idx >= 0 && idx < ImGuiCol_COUNT) st.Colors[idx] = col.vec4();

    // Geometry quality, for every preset: smoother ImGui-drawn circles and roundings (child windows, cards,
    // scrollbars, popups) than the default 0.30px error, and anti-aliasing on (ImGuiStyle's default, made explicit).
    st.CircleTessellationMaxError = 0.10f;
    st.AntiAliasedLines = true;
    st.AntiAliasedFill = true;

    const float scale = dpiScale();
    // ScaleAllSizes truncates every size, line widths included: below a scale of 1 a 1px border became 0 and ImGui
    // drew none (under Fluent, which sets them from its strokeWidth token, every raw ImGui border vanished at zoom
    // 90%), and at 1.5 it became 1 where the skins draw round(dp(1)) = 2. A line that is there before the scale
    // stays at least a pixel wide after it, rounded the way the skins round theirs.
    std::array<float, lineWidthFields.size()> lineWidths{};
    for (std::size_t i = 0; i < lineWidthFields.size(); ++i)
        lineWidths[i] = st.*lineWidthFields[i];
    st.ScaleAllSizes(scale);
    for (std::size_t i = 0; i < lineWidthFields.size(); ++i)
        if (lineWidths[i] > 0.0f) st.*lineWidthFields[i] = std::max(1.0f, std::round(lineWidths[i] * scale));
    // ScaleAllSizes truncates: below a scale of 1 an accepted WindowMinSize of 1 becomes 0, and NewFrame asserts on
    // either of these below 1.
    st.WindowMinSize = {std::max(st.WindowMinSize.x, 1.0f), std::max(st.WindowMinSize.y, 1.0f)};
    st.WindowBorderHoverPadding = std::max(st.WindowBorderHoverPadding, 1.0f);
    // Menus and popups store ItemSpacing.x as an unsigned 16-bit width (ImGuiMenuColumns::Update): a negative one, or
    // one past 65535 (an accepted 10000 at a large zoom and monitor scale), would be undefined there.
    st.ItemSpacing.x = std::clamp(st.ItemSpacing.x, 0.0f, 65535.0f);
    st.FontSizeBase = 16.0f;
    st.FontScaleDpi = scale;
    st.FontScaleMain = t.fontScale;
}

} // namespace

const Theme& theme() { return currentTheme(); }

std::string_view defaultDesign() { return defaultDesignName(); }

void setDefaultDesign(std::string name) {
    // The theme in effect and a pending one may have been made before (a design registered, theme() read or a theme
    // set ahead of the registry): one that names the old default, before any theme was applied, or none, takes the
    // new one.
    const auto follow = [&](Theme& t) {
        if (t.design.empty() || (generation == 0 && t.design == defaultDesignName())) t.design = name;
    };
    follow(currentTheme());
    if (pendingTheme) follow(*pendingTheme);
    defaultDesignName() = std::move(name);
    if (const auto it = designs().find(defaultDesignName()); it != designs().end())
        setBuiltinFaces(it->second.fonts.regular, it->second.fonts.medium);
}

void registerDesign(std::string name, Design design) {
    // A skin's token can't take a shared token's name: the shared one would always win the lookup.
    if (design.skinTokens)
        for (const TokenSpec& spec : design.skinTokens->specs)
            if (findToken(spec.name))
                log::error("registerDesign('{}'): skin '{}' declares token '{}', a shared token's name; the shared "
                           "token wins",
                           name, design.skinTokens->skin, spec.name);
    const bool ofTheme = name == currentTheme().design;
    // No theme applied yet (the built-in designs, registered before main()): the default theme's design brings the
    // type scale text measures with until the first theme applies.
    if (ofTheme && generation == 0) useTypeScale(design.typeScale);
    // The default design's faces are the font library's built-in ones (what an unset face and a failing one draw with).
    if (name == defaultDesignName()) setBuiltinFaces(design.fonts.regular, design.fonts.medium);
    designs().insert_or_assign(std::move(name), std::move(design));
    // The theme in effect was applied with the design this one replaces: apply it again (unless another is pending).
    if (ofTheme && generation > 0 && !pendingTheme) pendingTheme = currentTheme();
}

bool unregisterDesign(std::string_view name) {
    const auto it = designs().find(name);
    if (it == designs().end()) return false;
    designs().erase(it);
    // The theme in effect drew with it: apply it again, with the default design's parts (unless another is pending).
    if (name == currentTheme().design && generation > 0 && !pendingTheme) pendingTheme = currentTheme();
    return true;
}

bool hasDesign(std::string_view name) { return designs().contains(name); }

const Design& designFor(std::string_view name) {
    auto& registered = designs();
    auto it = registered.find(name);
    if (it == registered.end()) it = registered.find(defaultDesign()); // there once registered: replaced, never removed
    return it != registered.end() ? it->second : neutralDesign();
}

SkinTokens designTokens(const Theme& t) {
    const Design& design = designFor(t.design);
    SkinTokens tokens = design.tokens ? design.tokens(t) : SkinTokens{};
    for (const DesignSection* section : {&design.both, t.dark ? &design.dark : &design.light})
        tokens = applyTokenOverrides(tokens, section->tokens, t.scheme, takesColorTokens(t));
    return applyTokenOverrides(tokens, t.tokens, t.scheme, takesColorTokens(t));
}

namespace {

/// The registered feature tokens (registerFeatureTokens()): function-local, as they are registered at static
/// initialization.
std::vector<FeatureTokens>& featureTokenTable() {
    static std::vector<FeatureTokens> table;
    return table;
}

/// Applies the overrides among `overrides` that name one of `specs` to `values` (in the specs' order), each resolved
/// against `t`'s scheme (a color only when `t` takes color tokens); a shared token, another's or one whose value doesn't resolve sets nothing. A color that is, at 8
/// bits a channel, the one it replaces keeps it: tokensOf() lists "#RRGGBBAA", and a default it lists, written back, is
/// the default exactly (a shadow's alpha of 0.12 isn't 0x1F's).
void applyDeclaredOverrides(std::span<const TokenSpec> specs, std::vector<TokenResolved>& values,
                            std::span<const TokenOverride> overrides, const Theme& t) {
    for (const TokenOverride& o : overrides) {
        if (findToken(o.name)) continue;
        const auto it = std::ranges::find(specs, o.name, &TokenSpec::name);
        if (it == specs.end() || (it->kind == TokenKind::Color && !takesColorTokens(t))) continue;
        const std::optional<TokenResolved> v = resolveToken(*it, o.value, t.scheme);
        if (!v) continue;
        TokenResolved& value = values[static_cast<std::size_t>(it - specs.begin())];
        if (it->kind != TokenKind::Color || tokenValueOf(*it, *v) != tokenValueOf(*it, value)) value = *v;
    }
}

} // namespace

void registerFeatureTokens(std::string_view feature, std::span<const TokenSpec> specs,
                           std::vector<TokenResolved> (*values)(const Theme&)) {
    std::vector<FeatureTokens>& table = featureTokenTable();
    const auto it = std::ranges::find(table, feature, &FeatureTokens::feature);
    if (it != table.end()) {
        it->specs = specs;
        it->values = values;
    } else {
        table.push_back({std::string{feature}, specs, values});
    }
}

const TokenSpec* findFeatureToken(std::string_view name) {
    const std::size_t dot = name.find('.');
    if (dot == std::string_view::npos) return nullptr;
    for (const FeatureTokens& f : featureTokenTable())
        if (f.feature == name.substr(0, dot)) return findToken(f.specs, name);
    return nullptr;
}

bool isUnlinkedFeatureToken(std::string_view name) {
    const std::size_t dot = name.find('.');
    if (dot == 0 || dot == std::string_view::npos || dot + 1 == name.size()) return false;
    return !std::ranges::contains(featureTokenTable(), name.substr(0, dot), &FeatureTokens::feature);
}

std::span<const FeatureTokens> featureTokens() { return featureTokenTable(); }

std::vector<TokenResolved> resolveFeatureTokens(std::span<const TokenSpec> specs, std::vector<TokenResolved> defaults,
                                                const Theme& t) {
    if (defaults.size() != specs.size()) return defaults;
    const Design& design = designFor(t.design);
    applyDeclaredOverrides(specs, defaults, design.both.tokens, t);
    applyDeclaredOverrides(specs, defaults, t.dark ? design.dark.tokens : design.light.tokens, t);
    applyDeclaredOverrides(specs, defaults, t.tokens, t);
    return defaults;
}

std::vector<TokenResolved> resolveSkinTokens(const Theme& t) {
    const Design& design = designFor(t.design);
    const TokenSchema* schema = design.skinTokens;
    if (!schema) return {};
    std::vector<TokenResolved> values = schema->defaults ? schema->defaults(t) : std::vector<TokenResolved>{};
    if (values.size() != schema->specs.size()) return {};
    // A shared token is designTokens()'s; one of another skin, or one whose value doesn't resolve, sets nothing.
    applyDeclaredOverrides(schema->specs, values, design.both.tokens, t);
    applyDeclaredOverrides(schema->specs, values, t.dark ? design.dark.tokens : design.light.tokens, t);
    applyDeclaredOverrides(schema->specs, values, t.tokens, t);
    return values;
}

SkinTokenValues skinTokenValues() {
    return {appliedSkinTokens.schema, appliedSkinTokens.values, appliedSkinTokens.generation};
}

const TokenSpec* findToken(const Design& design, std::string_view name) {
    if (const TokenSpec* shared = findToken(name)) return shared;
    if (const TokenSpec* feature = findFeatureToken(name)) return feature;
    return design.skinTokens ? findToken(design.skinTokens->specs, name) : nullptr;
}

std::string tokenProblem(const Design& design, std::string_view name, const TokenValue& value) {
    const TokenSpec* spec = findToken(design, name);
    return spec ? tokenValueProblem(*spec, value) : std::string{"unknown token"};
}

std::vector<const TokenSchema*> tokenSchemas() {
    std::vector<const TokenSchema*> out;
    for (const auto& [name, design] : designs())
        if (design.skinTokens && !std::ranges::contains(out, design.skinTokens)) out.push_back(design.skinTokens);
    return out;
}

Color keyColor(const Theme& t) {
    // generateScheme() caches its last few schemes: the theme's own was made from this seed already. A dynamic scheme
    // wasn't: its own primary is kept with it.
    const Color generated = t.dynamicPrimary ? *t.dynamicPrimary : generateScheme(t.seed, t.dark).primary;
    return t.scheme.primary != generated ? t.scheme.primary : t.seed;
}

std::uint64_t themeGeneration() { return generation; }

void setTheme(Theme t) {
    static const Theme defaults; // made once: a Theme generates its scheme
    const auto bounded = [](float& v, float lo, float hi, float fallback) {
        v = std::isfinite(v) ? std::clamp(v, lo, hi) : fallback;
    };
    bounded(t.fontScale, minFontScale, maxFontScale, defaults.fontScale);
    bounded(t.spacing, 0.0f, maxStyleValue, defaults.spacing);
    for (auto [radius, fallback] :
         {std::pair{&t.shape.extraSmall, defaults.shape.extraSmall}, std::pair{&t.shape.small, defaults.shape.small},
          std::pair{&t.shape.medium, defaults.shape.medium}, std::pair{&t.shape.large, defaults.shape.large},
          std::pair{&t.shape.extraLarge, defaults.shape.extraLarge}})
        bounded(*radius, 0.0f, maxStyleValue, fallback);
    std::erase_if(t.style, [](const Theme::StyleOverride& o) { return !styleValueProblem(o.name, o.value).empty(); });
    if (t.design.empty()) t.design = defaultDesign(); // no design: the default one, never ""
    const Design& design = designFor(t.design);
    std::erase_if(t.tokens, [&](const TokenOverride& o) { return !tokenProblem(design, o.name, o.value).empty(); });
    // Widgets and ImGui turn colors into bytes with IM_F32_TO_INT8_SAT, which casts NaN to int (undefined).
    t.seed = clampColor(t.seed);
    for (const auto& role : roles())
        t.scheme.*role.member = clampColor(t.scheme.*role.member);
    for (auto& entry : t.imguiColors)
        entry.second = clampColor(entry.second);
    pendingTheme = std::move(t);
}

FontSet designFonts(const Theme& t) {
    FontSet set = designFor(t.design).fonts;
    if (!t.fonts.regular.empty()) set.regular = t.fonts.regular;
    if (!t.fonts.medium.empty()) set.medium = t.fonts.medium;
    if (!t.fonts.fallback.empty()) set.fallback = t.fonts.fallback;
    for (const auto& [key, name] : t.fonts.named)
        set.named.insert_or_assign(key, name);
    return set;
}

bool applyPendingTheme() {
    if (!pendingTheme) return false;
    currentTheme() = std::move(*pendingTheme);
    pendingTheme.reset();
    if (currentTheme().design.empty()) currentTheme().design = defaultDesign();
    ++generation;
    // The skin's token values first: its ImGui style (applyNow()) draws with them too.
    appliedSkinTokens = {designFor(currentTheme().design).skinTokens, resolveSkinTokens(currentTheme()), generation};
    applyNow(currentTheme());
    const Design& design = designFor(currentTheme().design);
    useTypeScale(design.typeScale);
    useFontSet(designFonts(currentTheme()));
    useIconPack(design.iconPack);
    // The design's aliases, then the theme's: a later alias of the same name wins.
    std::vector<IconAlias> aliases = design.icons;
    aliases.insert(aliases.end(), currentTheme().icons.begin(), currentTheme().icons.end());
    useIconAliases(aliases);
    return true;
}

void reapplyTheme() { applyNow(currentTheme()); }

} // namespace imlui
