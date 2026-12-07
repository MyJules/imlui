// The Material design: what the theme layer draws with under `theme { design = "material" }` (an imlui::Design), next
// to the skin that draws its controls (MaterialSkin). Material 3's tokens, #6750A4 as the default seed, Material 3's
// type scale, the font library's built-in Roboto faces, Material Icons (the base icon font, imlui's icon names) and
// the ImGui style the scheme and the tokens make. imlui.skin.registry registers it with MaterialSkin, through
// registerSkin(name, design, factory) as it registers Fluent's and an app registers its own.
//
// Material is a design like Fluent: the theme layer holds none of its data, only its name as the fallback design.
// What stays Material outside this folder is the controls: the Skin base class's bodies are the md:: widgets
// (src/imlui/widgets/), the controls any skin falls back to, and those widgets read tokens() from here when called
// outside a skin (imlui.widgets.tokens; the widgets and the skins are one layer).
export module imlui.skin.material.design;

import std;

import imgui;
import imlui.color;
import imlui.theme.font_library;
import imlui.theme.icons;
import imlui.theme.skin_tokens;
import imlui.theme.theme;
import imlui.theme.typography;

export namespace imlui::material {

/// The design name the Material skin is registered under (`theme { design = "material" }`, Theme::design's default).
inline constexpr std::string_view designName = "material";

/// The seed of a Lua theme with the Material design and no `seed` of its own: Material 3's baseline purple, #6750A4.
inline constexpr Color seed{0x67 / 255.0f, 0x50 / 255.0f, 0xA4 / 255.0f, 1.0f};

/// The faces the Material design draws with: Roboto Regular and Medium, the font library's built-in faces
/// (builtinRegularFont, builtinMediumFont). The design leaves Design::regularFont and mediumFont empty, which is the
/// built-in face: a Roboto that fails to load is then the library's failure (logged), not the theme's (a
/// `theme.fonts` error), as it always was. A face a theme sets in `fonts` wins.
inline constexpr std::string_view regularFont = builtinRegularFont;
inline constexpr std::string_view mediumFont = builtinMediumFont;

/// Material 3's metrics, the Material skin's defaults: 40dp buttons with full pill corners (radius 20), 28dp dialog
/// corners, 24dp button padding, 18dp icons, a 3dp focus ring 2dp out (md::tokens() explains how the widgets map them).
[[nodiscard]] SkinTokens tokens();
/// The tokens MaterialSkin draws with under `t`: tokens() with the overlay radius of `t.shape.extraLarge`, then
/// `t.tokens` applied (designTokens(t) under the Material design).
[[nodiscard]] SkinTokens tokensFor(const Theme& t);

/// Material 3's type scale (Roboto: Regular for display, headline and body, Medium for titles and labels).
[[nodiscard]] const TypeScale& typeScale();

/// Material Icons: the base icon font draws every name (imlui's icon names are Material Icons'), so Material's
/// Design::icons is no set (null).
[[nodiscard]] std::shared_ptr<const IconSet> iconSet();

/// Material's ImGui style (Design::imguiStyle): applySchemeStyle(), then designTokens(t) over its geometry. A design
/// building on Material's raw ImGui look (the test skin "flat") calls it from its own.
void applyImGuiStyle(const Theme& t, ImGuiStyle& st);

/// The whole design, as registerSkin() / registerDesign() take it.
[[nodiscard]] Design design();

} // namespace imlui::material

module :private;

namespace imlui::material {

namespace {

/// Material 3 type scale (Roboto: Regular for display/headline/body, Medium for titles/labels), with its line heights.
constexpr TypeScale textStyles = {{
    {"displayLarge", 57, Weight::Regular, 64},
    {"displayMedium", 45, Weight::Regular, 52},
    {"displaySmall", 36, Weight::Regular, 44},
    {"headlineLarge", 32, Weight::Regular, 40},
    {"headlineMedium", 28, Weight::Regular, 36},
    {"headlineSmall", 24, Weight::Regular, 32},
    {"titleLarge", 22, Weight::Regular, 28},
    {"titleMedium", 16, Weight::Medium, 24},
    {"titleSmall", 14, Weight::Medium, 20},
    {"bodyLarge", 16, Weight::Regular, 24},
    {"bodyMedium", 14, Weight::Regular, 20},
    {"bodySmall", 12, Weight::Regular, 16},
    {"labelLarge", 14, Weight::Medium, 20},
    {"labelMedium", 12, Weight::Medium, 16},
    {"labelSmall", 11, Weight::Medium, 16},
}};

/// The design's tokens under `t`, before its `tokens` overrides: Material's, with the overlay radius of the theme's
/// `shape.extraLarge`.
SkinTokens underTheme(const Theme& t) {
    SkinTokens base = tokens();
    base.overlayRadius = t.shape.extraLarge;
    return base;
}

} // namespace

SkinTokens tokens() {
    SkinTokens t;
    t.controlHeight = 40.0f;
    t.compactHeight = 32.0f;
    t.controlRadius = 20.0f;
    t.overlayRadius = 28.0f;
    t.strokeWidth = 1.0f;
    t.focusStrokeWidth = 3.0f;
    t.focusOffset = 2.0f;
    t.inputUnderline = true;
    t.inputUnderlineWidth = 2.0f;
    t.buttonFill = ButtonFill::Filled;
    t.paddingX = 24.0f;
    t.gap = 8.0f;
    t.iconSize = 18.0f;
    t.density = 1.0f;
    return t;
}

SkinTokens tokensFor(const Theme& t) { return applyTokenOverrides(underTheme(t), t.tokens); }

const TypeScale& typeScale() { return textStyles; }

std::shared_ptr<const IconSet> iconSet() { return nullptr; }

// The tokens the skin draws with (designTokens(), Skin::tokens()'s default) over applySchemeStyle()'s geometry. Each
// value is Material's relative to its token, as the md:: widgets' metrics are (a padding scales with paddingX,
// Material's 24dp being 1; a height moves with controlHeight), so with Material's tokens and no overrides the style is
// applySchemeStyle()'s exactly. The theme's `spacing` and `shape` still set the rest.
void applyImGuiStyle(const Theme& t, ImGuiStyle& st) {
    applySchemeStyle(t, st);
    const SkinTokens k = designTokens(t);
    const SkinTokens m = tokens();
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

Design design() {
    Design d;
    d.seed = seed;
    d.tokens = underTheme;
    d.typeScale = typeScale();
    // regularFont, mediumFont: empty, the built-in Roboto faces (see regularFont above).
    d.icons = iconSet();
    d.imguiStyle = applyImGuiStyle;
    return d;
}

} // namespace imlui::material
