// Theme: color scheme, shape scale and spacing, and the mapping of all of it
// onto ImGuiStyle.
//
// A Theme is plain data. Lua builds one (see imlui.lua.theme_table and
// src/resources/imlui/_dsl/scripts.lua `ui.theme{}`), can override any color role, any raw ImGui
// color and any ImGuiStyle field, or pick a non-material preset entirely.
export module imlui.theme.theme;

import std;

import imgui;
import imlui.color;
import imlui.theme.dpi;
import imlui.theme.fluent_colors;
import imlui.theme.fluent_fonts;
import imlui.theme.font_library;
import imlui.theme.icons;
import imlui.theme.scheme;
import imlui.theme.skin_tokens;
import imlui.theme.style_fields;
import imlui.theme.typography;

export namespace imlui {

/// How ImGui's own style is set: from the scheme (Material, or the Fluent colors under design "fluent"), or one of
/// ImGui's stock styles. Its Lua names ("material", "imgui-dark", ...) are in imlui.ui.enum_names.
enum class ThemePreset { Material, ImguiDark, ImguiLight, ImguiClassic };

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
    /// resolves it (skin(), after the theme changed). An unknown name draws Material.
    std::string design = "material";
    /// Overrides of the design's SkinTokens, by name, applied in order over its defaults (the skin's tokens():
    /// materialTokensFor() or fluentTokensFor()). Each must pass tokenProblem(); setTheme() drops one that doesn't.
    std::vector<TokenOverride> tokens;
    /// Under Material, ImGuiStyle maps the scheme and the Material tokens (materialTokensFor()); design "fluent" maps
    /// the Fluent colors and its tokens instead.
    ThemePreset preset = ThemePreset::Material;
    Color seed = *parseHex("#6750A4");
    bool dark = true;
    /// `dark` follows the OS's light or dark mode (theme { dark = "system" }): systemColors().dark when the theme was
    /// made, else dark. The Lua theme is made again when the OS's mode changes.
    bool systemDark = false;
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
};

/// The range of Theme::fontScale. A larger scale would make glyphs that outgrow ImGui's font atlas (font_check's
/// maxGlyphExtent() assumes sizes this side of it).
inline constexpr float minFontScale = 0.25f;
inline constexpr float maxFontScale = 4.0f;

/// The theme currently in effect.
[[nodiscard]] const Theme& theme();

/// A count that moves every time the theme in effect changes (applyPendingTheme()). What depends on the theme beyond
/// the frame it was computed on (a color role resolved by a property sync, the active skin) compares it.
[[nodiscard]] std::uint64_t themeGeneration();

/// The tokens design "fluent" draws with under `t`: fluentTokens() with `t.tokens` applied.
[[nodiscard]] SkinTokens fluentTokensFor(const Theme& t);
/// The key color of the Fluent brand ramp under `t`: the scheme's `primary` when the theme overrides it (`colors = {
/// primary = ... }`), else the seed (with dynamic color on Android 12+, the system's primary).
[[nodiscard]] Color fluentBrandKey(const Theme& t);
/// The Fluent colors design "fluent" draws with under `t`: fluent::colorsFor(fluentBrandKey(t), t.dark).
[[nodiscard]] fluent::Colors fluentColorsFor(const Theme& t);
/// The tokens the Material skin draws with under `t`: materialTokens() with the overlay radius of `t.shape`
/// (extraLarge, a dialog's corners), then `t.tokens` applied.
[[nodiscard]] SkinTokens materialTokensFor(const Theme& t);

/// The fonts `t` draws with (applyPendingTheme() uses them): its `fonts`, and under design "fluent" the bundled Selawik
/// faces (fluentRegularFont, fluentMediumFont) for the type-scale faces it leaves unset. Under any other design
/// `t.fonts` as they are (Roboto for the unset faces).
[[nodiscard]] FontSet designFonts(const Theme& t);

/// Schedules `t` to become the theme at the start of the next frame
/// (safe to call from inside a frame, e.g. from a Lua click handler). Values out of range are brought into it:
/// `fontScale` is clamped (not finite: 1), `spacing` and `shape` radii too (not finite: the default), colors (`seed`,
/// the scheme's roles, `imguiColors`) to 0..1 (clampColor: NaN is 0), and style overrides with a styleValueProblem()
/// are dropped, and so are token overrides with a tokenProblem(). imlui.lua.theme_table reports them to the script
/// first.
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

Theme currentTheme{};
std::optional<Theme> pendingTheme{};
std::uint64_t generation = 0; ///< themeGeneration()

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

void applyMaterial(const Theme& t, ImGuiStyle& st) {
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
    // Material's tabs are flat: no line along a tab's top (a dock area's tabs are the skin's, imlui.ui.dock_chrome).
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

/// Any design but "fluent" under the "material" preset: the tokens the Material skin draws with (materialTokensFor(),
/// Skin::tokens()'s default) over applyMaterial()'s geometry. Each value is Material's relative to its token, as the
/// md:: widgets' metrics are (a padding scales with paddingX, Material's 24dp being 1; a height moves with
/// controlHeight), so with no token overrides the style is applyMaterial()'s exactly. The theme's `spacing` and
/// `shape` still set the rest.
void applyMaterialTokens(const Theme& t, ImGuiStyle& st) {
    const SkinTokens k = materialTokensFor(t);
    const SkinTokens m = materialTokens();
    const float sp = t.spacing;
    const float d = k.density;
    const float padding = k.paddingX / m.paddingX * d;
    // ImGui's frame is as much taller or shorter than Material's as the control height is.
    st.FramePadding = {sp * 1.5f * padding, std::max(0.0f, sp + (k.controlHeight - m.controlHeight) * 0.5f) * d};
    st.CellPadding = {sp * padding, sp * 0.5f * d};
    st.ItemInnerSpacing.x = sp * (k.gap / m.gap) * d;
    // Full corners (controlRadius at least half of controlHeight, Material's 20 of 40, as md::controlRounding has it)
    // can't make a pill of every frame (a multi-line input, a list box): the frames, tabs and grabs keep the shape
    // scale's corners then. Below that they take controlRadius.
    if (k.controlRadius * 2.0f < k.controlHeight * d) {
        st.FrameRounding = k.controlRadius;
        st.TabRounding = k.controlRadius;
        st.GrabRounding = k.controlRadius;
    }
    // overlayRadius defaults to shape.extraLarge, the largest of the scale; below it, it caps the containers' corners.
    if (k.overlayRadius < t.shape.extraLarge) {
        st.WindowRounding = std::min(st.WindowRounding, k.overlayRadius);
        st.ChildRounding = std::min(st.ChildRounding, k.overlayRadius);
        st.PopupRounding = std::min(st.PopupRounding, k.overlayRadius);
    }
    // The lines Material draws (a child window's outline, the tab bar's and a SeparatorText's rule); the windows,
    // popups, frames and tabs it leaves without one stay without.
    st.ChildBorderSize = k.strokeWidth;
    st.TabBarBorderSize = k.strokeWidth;
    st.SeparatorTextBorderSize = k.strokeWidth;
}

/// Design "fluent" under the "material" preset: the Material mapping, then the Fluent colors and the tokens' geometry
/// over it, so raw ImGui (scrollbars, popups, InputText, trees, menu bars) matches the Fluent controls.
void applyFluent(const Theme& t, ImGuiStyle& st) {
    applyMaterial(t, st);
    const SkinTokens k = fluentTokensFor(t);
    const fluent::Colors c = fluentColorsFor(t);
    const float pad = k.paddingX * k.density;
    // ImGui's frame height is the font size (16dp base, times fontScale) plus twice FramePadding.y.
    const float frameY = std::max(0.0f, (k.controlHeight * k.density - 16.0f * t.fontScale) * 0.5f);
    st.FramePadding = {pad, frameY};
    st.ItemInnerSpacing = {k.gap * k.density, st.ItemInnerSpacing.y};
    // Fluent 2 rounds dialogs with borderRadiusXLarge (overlayRadius) and menus, popovers and cards with
    // borderRadiusMedium, a control's (controlRadius).
    st.WindowRounding = k.overlayRadius;
    st.ChildRounding = k.controlRadius;
    st.PopupRounding = k.controlRadius;
    st.FrameRounding = k.controlRadius;
    st.TabRounding = k.controlRadius;
    st.GrabRounding = k.controlRadius;
    st.WindowBorderSize = k.strokeWidth;
    st.PopupBorderSize = k.strokeWidth;
    st.FrameBorderSize = k.strokeWidth;
    st.ChildBorderSize = k.strokeWidth;
    st.TabBarOverlineSize = 0;

    ImVec4* col = st.Colors;
    auto set = [&](ImGuiCol idx, Color v) { col[idx] = v.vec4(); };
    const Color clear{0, 0, 0, 0};
    set(ImGuiCol_Text, c.neutralForeground1);
    set(ImGuiCol_TextDisabled, c.neutralForegroundDisabled);
    set(ImGuiCol_WindowBg, c.neutralBackground2);
    set(ImGuiCol_ChildBg, clear);
    set(ImGuiCol_PopupBg, c.neutralBackground1);
    set(ImGuiCol_InputTextCursor, c.neutralForeground1);
    set(ImGuiCol_Border, c.neutralStroke2);
    set(ImGuiCol_FrameBg, c.neutralBackground1);
    set(ImGuiCol_FrameBgHovered, c.neutralBackground1Hover);
    set(ImGuiCol_FrameBgActive, c.neutralBackground1);
    set(ImGuiCol_TitleBg, c.neutralBackground2);
    set(ImGuiCol_TitleBgActive, c.neutralBackground2);
    set(ImGuiCol_TitleBgCollapsed, c.neutralBackground2);
    set(ImGuiCol_MenuBarBg, c.neutralBackground2);
    set(ImGuiCol_ScrollbarBg, clear);
    set(ImGuiCol_ScrollbarGrab, c.neutralStrokeAccessible);
    set(ImGuiCol_ScrollbarGrabHovered, c.neutralStrokeAccessibleHover);
    set(ImGuiCol_ScrollbarGrabActive, c.neutralStrokeAccessiblePressed);
    set(ImGuiCol_CheckMark, c.compoundBrandForeground1);
    set(ImGuiCol_SliderGrab, c.compoundBrandBackground);
    set(ImGuiCol_SliderGrabActive, c.compoundBrandBackgroundPressed);
    set(ImGuiCol_Button, c.neutralBackground1);
    set(ImGuiCol_ButtonHovered, c.neutralBackground1Hover);
    set(ImGuiCol_ButtonActive, c.neutralBackground1Pressed);
    set(ImGuiCol_Header, c.subtleBackgroundSelected);
    set(ImGuiCol_HeaderHovered, c.subtleBackgroundHover);
    set(ImGuiCol_HeaderActive, c.subtleBackgroundPressed);
    set(ImGuiCol_Separator, c.neutralStroke2);
    set(ImGuiCol_SeparatorHovered, c.neutralStrokeAccessible);
    set(ImGuiCol_SeparatorActive, c.compoundBrandStroke);
    set(ImGuiCol_ResizeGrip, clear);
    set(ImGuiCol_ResizeGripHovered, c.neutralStrokeAccessible);
    set(ImGuiCol_ResizeGripActive, c.compoundBrandStroke);
    set(ImGuiCol_Tab, clear);
    set(ImGuiCol_TabHovered, c.subtleBackgroundHover);
    set(ImGuiCol_TabSelected, c.neutralBackground1);
    set(ImGuiCol_TabSelectedOverline, c.compoundBrandStroke);
    set(ImGuiCol_TabDimmed, clear);
    set(ImGuiCol_TabDimmedSelected, c.neutralBackground1);
    set(ImGuiCol_TabDimmedSelectedOverline, clear);
    set(ImGuiCol_PlotLines, c.brandBackground);
    set(ImGuiCol_PlotHistogram, c.brandBackground);
    set(ImGuiCol_TableHeaderBg, c.neutralBackground1Hover);
    set(ImGuiCol_TableBorderStrong, c.neutralStroke2);
    set(ImGuiCol_TableBorderLight, c.neutralStroke2);
    set(ImGuiCol_TableRowBg, clear);
    set(ImGuiCol_TableRowBgAlt, c.neutralBackground1Hover);
    set(ImGuiCol_TextLink, c.brandForegroundLink);
    set(ImGuiCol_TextSelectedBg, c.brandBackground.withAlpha(0.4f));
    set(ImGuiCol_NavCursor, c.strokeFocus2);
    set(ImGuiCol_NavWindowingDimBg, c.backgroundOverlay);
    set(ImGuiCol_ModalWindowDimBg, c.backgroundOverlay);
    set(ImGuiCol_DockingPreview, c.brandBackground.withAlpha(0.3f));
    set(ImGuiCol_DockingEmptyBg, c.neutralBackground2);
}

void applyNow(const Theme& t) {
    ImGuiStyle& st = ImGui::GetStyle();
    st = ImGuiStyle{};
    switch (t.preset) {
    case ThemePreset::ImguiLight: ImGui::StyleColorsLight(&st); break;
    case ThemePreset::ImguiClassic: ImGui::StyleColorsClassic(&st); break;
    case ThemePreset::ImguiDark: ImGui::StyleColorsDark(&st); break;
    case ThemePreset::Material:
        if (t.design == fluent::designName)
            applyFluent(t, st);
        else {
            applyMaterial(t, st);
            applyMaterialTokens(t, st);
        }
        break;
    }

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

const Theme& theme() { return currentTheme; }
SkinTokens fluentTokensFor(const Theme& t) { return applyTokenOverrides(fluentTokens(), t.tokens); }

Color fluentBrandKey(const Theme& t) {
    // generateScheme() caches its last few schemes: the theme's own was made from this seed already. A dynamic scheme
    // wasn't: its own primary is kept with it.
    const Color generated = t.dynamicPrimary ? *t.dynamicPrimary : generateScheme(t.seed, t.dark).primary;
    return t.scheme.primary != generated ? t.scheme.primary : t.seed;
}

fluent::Colors fluentColorsFor(const Theme& t) { return fluent::colorsFor(fluentBrandKey(t), t.dark); }

SkinTokens materialTokensFor(const Theme& t) {
    SkinTokens base = materialTokens();
    base.overlayRadius = t.shape.extraLarge;
    return applyTokenOverrides(base, t.tokens);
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
    std::erase_if(t.tokens, [](const TokenOverride& o) { return !tokenProblem(o.name, o.value).empty(); });
    // Widgets and ImGui turn colors into bytes with IM_F32_TO_INT8_SAT, which casts NaN to int (undefined).
    t.seed = clampColor(t.seed);
    for (const auto& role : roles())
        t.scheme.*role.member = clampColor(t.scheme.*role.member);
    for (auto& entry : t.imguiColors)
        entry.second = clampColor(entry.second);
    pendingTheme = std::move(t);
}

FontSet designFonts(const Theme& t) {
    FontSet set = t.fonts;
    if (t.design != fluent::designName) return set;
    if (set.regular.empty()) set.regular = fluentRegularFont;
    if (set.medium.empty()) set.medium = fluentMediumFont;
    return set;
}

bool applyPendingTheme() {
    if (!pendingTheme) return false;
    currentTheme = std::move(*pendingTheme);
    pendingTheme.reset();
    ++generation;
    applyNow(currentTheme);
    const bool fluentDesign = currentTheme.design == fluent::designName;
    useTypeScale(fluentDesign ? TypeScale::Fluent : TypeScale::Material);
    useFontSet(designFonts(currentTheme));
    useFluentIcons(fluentDesign);
    return true;
}

void reapplyTheme() { applyNow(currentTheme); }

} // namespace imlui
