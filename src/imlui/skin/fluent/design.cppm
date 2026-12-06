// The Fluent design: what the theme layer draws with under `theme { design = "fluent" }` (an imlui::Design), next to
// the skin that draws its controls (FluentSkin). Fluent 2's medium tokens, the web brand as the default seed, Fluent
// 2's type ramp on the text styles, the bundled Selawik faces, Fluent UI System Icons for the Material names it maps
// (imlui.skin.fluent.icon_names), and the ImGui style its colors and tokens make. imlui.skin.registry registers it with
// FluentSkin, through registerSkin(name, design, factory) as an app registers its own.
export module imlui.skin.fluent.design;

import std;

import imgui;
import imlui.color;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.icon_names;
import imlui.theme.icons;
import imlui.theme.skin_tokens;
import imlui.theme.theme;
import imlui.theme.typography;

export namespace imlui::fluent {

/// The design name the Fluent skin is registered under (`theme { design = "fluent" }`).
inline constexpr std::string_view designName = "fluent";

/// The faces the Fluent design draws with: Selawik Regular and Semibold (Microsoft's open-source, SIL OFL 1.1 stand-in
/// for Segoe UI, with its metrics), for Fluent 2's Regular and Semibold weights, bundled (external/fonts,
/// imlui:/fonts/) so Fluent looks the same on every OS. A face a theme sets in `fonts` wins.
inline constexpr std::string_view regularFont = "imlui:/fonts/Selawik-Regular.ttf";
inline constexpr std::string_view mediumFont = "imlui:/fonts/Selawik-Semibold.ttf";

/// Fluent 2's medium metrics (Fluent UI React v9): 32dp controls (24 small), borderRadiusMedium 4dp corners,
/// borderRadiusXLarge 8dp overlays, strokeWidthThin 1dp strokes, a strokeWidthThick 2dp focus stroke at the control's
/// edge, spacingHorizontalM 12dp padding, 20dp icons.
[[nodiscard]] SkinTokens tokens();
/// The tokens FluentSkin draws with under `t`: tokens() with `t.tokens` applied.
[[nodiscard]] SkinTokens tokensFor(const Theme& t);
/// The colors FluentSkin draws with under `t`: colorsFor(keyColor(t), t.dark).
[[nodiscard]] Colors colorsFor(const Theme& t);

/// Fluent 2's type ramp on the text styles (Medium is the Semibold face under Fluent).
[[nodiscard]] const TypeScale& typeScale();

/// Fluent UI System Icons (bundled, a subset of Microsoft's MIT-licensed icon font at 16, 20 and 24px) for the
/// Material names iconNames() maps.
[[nodiscard]] std::shared_ptr<const IconSet> iconSet();

/// The Fluent ImGui style (Design::imguiStyle): the Material mapping, then the Fluent colors and the tokens' geometry
/// over it, so raw ImGui (scrollbars, popups, InputText, trees, menu bars) matches the Fluent controls.
void applyImGuiStyle(const Theme& t, ImGuiStyle& st);

/// The whole design, as registerSkin() / registerDesign() take it.
[[nodiscard]] Design design();

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

/// Fluent 2's type ramp (packages/tokens/src/global/typographyStyles.ts of microsoft/fluentui, Regular and Semibold;
/// Medium is the Semibold face under Fluent) on the same styles: display = display 68 / largeTitle 40 / title1 32,
/// headline = title2 28 / title3 24 / subtitle1 20, title = subtitle1 20 / subtitle2 16 / body1Strong 14, body =
/// body2 16 / body1 14 / caption1 12, label = body1Strong 14 / caption1Strong 12 / caption2Strong 10.
constexpr TypeScale ramp = {{
    {"displayLarge", 68, Weight::Medium, 92},
    {"displayMedium", 40, Weight::Medium, 52},
    {"displaySmall", 32, Weight::Medium, 40},
    {"headlineLarge", 28, Weight::Medium, 36},
    {"headlineMedium", 24, Weight::Medium, 32},
    {"headlineSmall", 20, Weight::Medium, 28},
    {"titleLarge", 20, Weight::Medium, 28},
    {"titleMedium", 16, Weight::Medium, 22},
    {"titleSmall", 14, Weight::Medium, 20},
    {"bodyLarge", 16, Weight::Regular, 22},
    {"bodyMedium", 14, Weight::Regular, 20},
    {"bodySmall", 12, Weight::Regular, 16},
    {"labelLarge", 14, Weight::Medium, 20},
    {"labelMedium", 12, Weight::Medium, 16},
    {"labelSmall", 10, Weight::Medium, 14},
}};

} // namespace

SkinTokens tokens() { return SkinTokens{}; }
SkinTokens tokensFor(const Theme& t) { return applyTokenOverrides(tokens(), t.tokens); }
Colors colorsFor(const Theme& t) { return colorsFor(keyColor(t), t.dark); }

const TypeScale& typeScale() { return ramp; }

std::shared_ptr<const IconSet> iconSet() {
    static const std::shared_ptr<const IconSet> set = [] {
        auto s = std::make_shared<IconSet>();
        s->font = "imlui:/fonts/FluentSystemIcons-Regular.ttf";
        s->codepoints = "imlui:/fonts/FluentSystemIcons-Regular.codepoints";
        for (const auto& [material, fluent] : iconNames())
            s->names.emplace_back(material, fluent);
        // 20 first: at 18 and 22px, halfway between two sizes, the 20px design.
        s->sizes = {20, 16, 24};
        return s;
    }();
    return set;
}

void applyImGuiStyle(const Theme& t, ImGuiStyle& st) {
    applySchemeStyle(t, st);
    const SkinTokens k = tokensFor(t);
    const Colors c = colorsFor(t);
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

Design design() {
    Design d;
    d.seed = webBrandKey;
    d.tokens = [](const Theme&) { return tokens(); };
    d.typeScale = typeScale();
    d.regularFont = regularFont;
    d.mediumFont = mediumFont;
    d.icons = iconSet();
    d.imguiStyle = applyImGuiStyle;
    return d;
}

} // namespace imlui::fluent
