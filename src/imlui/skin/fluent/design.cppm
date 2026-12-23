// The Fluent design: what the theme layer draws with under `theme { design = "fluent" }` (an imlui::Design), next to
// the skin that draws its controls (FluentSkin). Fluent 2's medium tokens, the web brand as the default seed, Fluent
// 2's type ramp on the text styles, the bundled Selawik faces, the icon pack "fluent" (Fluent UI System Icons, by their
// own names), and the ImGui style its colors and tokens make.
// imlui.skin.registry registers it with FluentSkin, through registerSkin(name, design, factory) as an app registers its
// own.
export module imlui.skin.fluent.design;

import std;

import imgui;
import imlui.color;
import imlui.skin.fluent.colors;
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
/// What they draw the letters with that Selawik, Latin alone, lacks: Cyrillic, Greek, Vietnamese and the rest of Latin,
/// from Noto Sans at the same weights (setFaceCompanions(); tools/fonts/subset_noto_sans.py makes the files).
inline constexpr std::string_view regularLetters = "imlui:/fonts/NotoSans-Regular.ttf";
inline constexpr std::string_view mediumLetters = "imlui:/fonts/NotoSans-Semibold.ttf";
/// And the arrows (←, →, ↑, ↓, ↔, ↵ and so on), from Inter (tools/fonts/subset_inter_arrows.py).
inline constexpr std::string_view regularArrows = "imlui:/fonts/Inter-Arrows-Selawik-Regular.ttf";
inline constexpr std::string_view mediumArrows = "imlui:/fonts/Inter-Arrows-Selawik-Semibold.ttf";

/// Fluent 2's medium metrics (Fluent UI React v9): 32dp controls (24 small), borderRadiusMedium 4dp corners,
/// borderRadiusXLarge 8dp overlays, strokeWidthThin 1dp strokes, a strokeWidthThick 2dp focus stroke at the control's
/// edge, spacingHorizontalM 12dp padding, 20dp icons.
[[nodiscard]] SkinTokens tokens();
/// tokens() with `t.tokens` applied: what FluentSkin draws with under the design "fluent" itself (it draws with
/// designTokens(t), so a design built on Fluent's draws with that design's tokens).
[[nodiscard]] SkinTokens tokensFor(const Theme& t);
/// tokens() with the selection, hover and pressed fills of `t`'s colors (colorsFor(t): subtleBackgroundSelected,
/// neutralForeground1, subtleBackgroundHover, subtleBackgroundPressed): the design's Design::tokens.
[[nodiscard]] SkinTokens tokensUnder(const Theme& t);
/// The colors FluentSkin draws with under `t`: Fluent 2's alias colors over the brand ramp of keyColor(t)
/// (colorsFor(keyColor(t), t.dark); in high contrast its contrast colors'), with the design's and the theme's color tokens over them (resolveSkinTokens(t):
/// the theme in effect's, made when it was applied, skinTokenValues()).
[[nodiscard]] Colors colorsFor(const Theme& t);

/// The tokens the Fluent skin declares beyond the shared ones: every alias color of Colors, by Fluent's name
/// (`neutralBackground1`; a status color's flattened, `statusDangerForeground1`; the shadows' two colors), its default
/// the palette's color under the theme. The brand ramp itself stays the seed's (or `primary`'s). Design::skinTokens of
/// the Fluent design, and of every design built on it.
[[nodiscard]] const TokenSchema& tokenSchema();

/// Fluent 2's type ramp on the text styles (Medium is the Semibold face under Fluent).
[[nodiscard]] const TypeScale& typeScale();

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

/// Why a color token isn't held to changing what Fluent draws (the skin test kit's DeclaredTokens).
constexpr std::string_view notDrawn = "Fluent 2 declares it; no Fluent control draws with it yet";
constexpr std::string_view calendarPress = "drawn only for a calendar's header part or link pressed, which the kit "
                                           "doesn't press (it presses a control's middle)";
constexpr std::string_view focusInner =
    "drawn only with a focusOffset wider than focusStrokeWidth, which Fluent's defaults aren't";

template <auto... Member>
consteval TokenField<Colors> colorTokenField(std::string_view name, std::string_view doc,
                                             std::string_view unchecked = {}) {
    return tokenField<Member...>({.name = name, .kind = TokenKind::Color, .doc = doc, .unchecked = unchecked});
}
/// A color token only the calendar feature's Fluent look draws with (features/calendar/looks/fluent.cppm).
template <auto... Member>
consteval TokenField<Colors> calendarColorTokenField(std::string_view name, std::string_view doc) {
    return tokenField<Member...>({.name = name, .kind = TokenKind::Color, .doc = doc, .feature = "calendar"});
}

constexpr std::array<TokenField<Colors>, 106> fluentColorFields{
    colorTokenField<&Colors::neutralForeground1>("neutralForeground1", "Primary text. Light / dark: g14 / white."),
    colorTokenField<&Colors::neutralForeground2>("neutralForeground2",
                                                 "Secondary text, a subtle button's label. Light / dark: g26 / g84."),
    colorTokenField<&Colors::neutralForeground2Hover>("neutralForeground2Hover", "Light / dark: g14 / white."),
    colorTokenField<&Colors::neutralForeground2Pressed>("neutralForeground2Pressed", "Light / dark: g14 / white."),
    colorTokenField<&Colors::neutralForeground2BrandHover>(
        "neutralForeground2BrandHover", "A subtle button's icon on hover. Light / dark: b80 / b100."),
    colorTokenField<&Colors::neutralForeground2BrandPressed>("neutralForeground2BrandPressed",
                                                             "Light / dark: b70 / b90."),
    colorTokenField<&Colors::neutralForeground2BrandSelected>("neutralForeground2BrandSelected",
                                                              "Light / dark: b80 / b100."),
    colorTokenField<&Colors::neutralForeground3>("neutralForeground3",
                                                 "Tertiary text, placeholders. Light / dark: g38 / g68."),
    colorTokenField<&Colors::neutralForeground3Hover>("neutralForeground3Hover", "Light / dark: g26 / g84."),
    colorTokenField<&Colors::neutralForeground3Pressed>("neutralForeground3Pressed", "Light / dark: g26 / g84."),
    calendarColorTokenField<&Colors::neutralForeground4>("neutralForeground4", "Light / dark: g44 / g60."),
    colorTokenField<&Colors::neutralForegroundDisabled>("neutralForegroundDisabled", "Light / dark: g74 / g36."),
    colorTokenField<&Colors::neutralForegroundOnBrand>("neutralForegroundOnBrand",
                                                       "Text on a brand fill. Light / dark: white."),
    colorTokenField<&Colors::neutralForegroundInverted>(
        "neutralForegroundInverted", "Text on neutralBackgroundInverted. Light / dark: white / g14."),
    calendarColorTokenField<&Colors::neutralForeground1Static>(
        "neutralForeground1Static", "Text on a brandBackgroundInverted fill. Light / dark: g14 / g14."),
    colorTokenField<&Colors::neutralForegroundStaticInverted>(
        "neutralForegroundStaticInverted",
        "Text on neutralBackgroundStatic (an inverted tooltip). Light / dark: white / white."),
    colorTokenField<&Colors::brandForeground1>(
        "brandForeground1", "Brand text and icons, a checked radio's dot. Light / dark: b80 / b100."),
    colorTokenField<&Colors::brandForeground2>("brandForeground2", "Light / dark: b70 / b110.", calendarPress),
    colorTokenField<&Colors::brandForegroundLink>("brandForegroundLink", "Links. Light / dark: b70 / b100."),
    colorTokenField<&Colors::brandForegroundLinkHover>("brandForegroundLinkHover", "Light / dark: b60 / b110."),
    colorTokenField<&Colors::brandForegroundLinkPressed>("brandForegroundLinkPressed", "Light / dark: b40 / b90."),
    calendarColorTokenField<&Colors::brandForegroundOnLightHover>(
        "brandForegroundOnLightHover", "On a brandBackgroundInverted fill. Light / dark: b70 / b70."),
    colorTokenField<&Colors::brandForegroundOnLightPressed>("brandForegroundOnLightPressed", "Light / dark: b50 / b50.",
                                                            calendarPress),
    colorTokenField<&Colors::compoundBrandForeground1>(
        "compoundBrandForeground1", "A slider's thumb, a checked indicator's foreground. Light / dark: b80 / b100."),
    colorTokenField<&Colors::compoundBrandForeground1Hover>("compoundBrandForeground1Hover",
                                                            "Light / dark: b70 / b110."),
    colorTokenField<&Colors::compoundBrandForeground1Pressed>("compoundBrandForeground1Pressed",
                                                              "Light / dark: b60 / b90."),
    colorTokenField<&Colors::neutralBackground1>("neutralBackground1", "Light / dark: white / g16."),
    colorTokenField<&Colors::neutralBackground1Hover>("neutralBackground1Hover", "Light / dark: g96 / g24."),
    colorTokenField<&Colors::neutralBackground1Pressed>("neutralBackground1Pressed", "Light / dark: g88 / g12."),
    colorTokenField<&Colors::neutralBackground1Selected>("neutralBackground1Selected", "Light / dark: g92 / g22."),
    colorTokenField<&Colors::neutralBackground2>(
        "neutralBackground2", "Imlui's window background (the app canvas). Light / dark: g98 / g12."),
    colorTokenField<&Colors::neutralBackground2Hover>("neutralBackground2Hover", "Light / dark: g94 / g20.", notDrawn),
    colorTokenField<&Colors::neutralBackground2Pressed>("neutralBackground2Pressed", "Light / dark: g86 / g8.",
                                                        notDrawn),
    colorTokenField<&Colors::neutralBackground2Selected>("neutralBackground2Selected", "Light / dark: g90 / g18.",
                                                         notDrawn),
    colorTokenField<&Colors::neutralBackground3>("neutralBackground3", "Light / dark: g96 / g8."),
    colorTokenField<&Colors::neutralBackground3Hover>("neutralBackground3Hover", "Light / dark: g92 / g16."),
    colorTokenField<&Colors::neutralBackground3Pressed>("neutralBackground3Pressed", "Light / dark: g84 / g4."),
    colorTokenField<&Colors::neutralBackground3Selected>("neutralBackground3Selected", "Light / dark: g88 / g14.",
                                                         notDrawn),
    colorTokenField<&Colors::neutralBackground4>("neutralBackground4", "Light / dark: g94 / g4."),
    colorTokenField<&Colors::neutralBackground5>("neutralBackground5", "Light / dark: g92 / black.", notDrawn),
    colorTokenField<&Colors::neutralBackground6>("neutralBackground6",
                                                 "A progress bar's track. Light / dark: g90 / g20."),
    colorTokenField<&Colors::neutralBackgroundInverted>("neutralBackgroundInverted",
                                                        "An inverted surface. Light / dark: g16 / white.", notDrawn),
    colorTokenField<&Colors::neutralBackgroundStatic>(
        "neutralBackgroundStatic", "Dark in both themes (an inverted tooltip's fill). Light / dark: g20 / g24."),
    colorTokenField<&Colors::neutralBackgroundDisabled>("neutralBackgroundDisabled",
                                                        "A disabled button or toggle fill. Light / dark: g94 / g8."),
    colorTokenField<&Colors::subtleBackground>(
        "subtleBackground", "Subtle buttons, list rows, menu items, tabs. Light / dark: transparent."),
    colorTokenField<&Colors::subtleBackgroundHover>("subtleBackgroundHover", "Light / dark: g96 / g22."),
    colorTokenField<&Colors::subtleBackgroundPressed>("subtleBackgroundPressed", "Light / dark: g88 / g18."),
    colorTokenField<&Colors::subtleBackgroundSelected>("subtleBackgroundSelected", "Light / dark: g92 / g20."),
    colorTokenField<&Colors::transparentBackground>("transparentBackground", "Light / dark: transparent."),
    colorTokenField<&Colors::backgroundOverlay>("backgroundOverlay",
                                                "The dim behind a modal. Light / dark: black 40% / 50%."),
    colorTokenField<&Colors::brandBackground>(
        "brandBackground", "A primary button, a checked checkbox or switch. Light / dark: b80 / b70."),
    colorTokenField<&Colors::brandBackgroundHover>("brandBackgroundHover", "Light / dark: b70 / b80."),
    colorTokenField<&Colors::brandBackgroundPressed>("brandBackgroundPressed", "Light / dark: b40 / b40."),
    colorTokenField<&Colors::brandBackgroundSelected>("brandBackgroundSelected", "Light / dark: b60 / b60."),
    colorTokenField<&Colors::compoundBrandBackground>("compoundBrandBackground",
                                                      "A slider's or progress bar's value. Light / dark: b80 / b100."),
    colorTokenField<&Colors::compoundBrandBackgroundHover>("compoundBrandBackgroundHover", "Light / dark: b70 / b110."),
    colorTokenField<&Colors::compoundBrandBackgroundPressed>("compoundBrandBackgroundPressed",
                                                             "Light / dark: b60 / b90."),
    colorTokenField<&Colors::brandBackground2>("brandBackground2", "A tinted surface. Light / dark: b160 / b20.",
                                               notDrawn),
    colorTokenField<&Colors::brandBackground2Hover>("brandBackground2Hover", "Light / dark: b150 / b40.", notDrawn),
    colorTokenField<&Colors::brandBackground2Pressed>("brandBackground2Pressed", "Light / dark: b130 / b10.", notDrawn),
    calendarColorTokenField<&Colors::brandBackgroundInvertedHover>(
        "brandBackgroundInvertedHover", "Light in both themes (a calendar's day). Light / dark: b160 / b160."),
    calendarColorTokenField<&Colors::brandBackgroundInvertedPressed>("brandBackgroundInvertedPressed",
                                                                     "Light / dark: b140 / b140."),
    calendarColorTokenField<&Colors::brandBackgroundInvertedSelected>("brandBackgroundInvertedSelected",
                                                                      "Light / dark: b150 / b150."),
    colorTokenField<&Colors::neutralStrokeAccessible>(
        "neutralStrokeAccessible", "An input's bottom edge, an unchecked checkbox's outline. Light / dark: g38 / g68."),
    colorTokenField<&Colors::neutralStrokeAccessibleHover>("neutralStrokeAccessibleHover", "Light / dark: g34 / g74."),
    colorTokenField<&Colors::neutralStrokeAccessiblePressed>("neutralStrokeAccessiblePressed",
                                                             "Light / dark: g30 / g70."),
    colorTokenField<&Colors::neutralStrokeAccessibleSelected>("neutralStrokeAccessibleSelected",
                                                              "Light / dark: b80 / b100.", notDrawn),
    colorTokenField<&Colors::neutralStroke1>("neutralStroke1", "A control's border. Light / dark: g82 / g40."),
    colorTokenField<&Colors::neutralStroke1Hover>("neutralStroke1Hover", "Light / dark: g78 / g46."),
    colorTokenField<&Colors::neutralStroke1Pressed>("neutralStroke1Pressed", "Light / dark: g70 / g42."),
    colorTokenField<&Colors::neutralStroke1Selected>("neutralStroke1Selected", "Light / dark: g74 / g44.", notDrawn),
    colorTokenField<&Colors::neutralStroke2>("neutralStroke2", "Dividers. Light / dark: g88 / g32."),
    colorTokenField<&Colors::neutralStroke3>("neutralStroke3", "Light / dark: g94 / g24.", notDrawn),
    colorTokenField<&Colors::neutralStrokeSubtle>("neutralStrokeSubtle", "Light / dark: g88 / g4.", notDrawn),
    colorTokenField<&Colors::neutralStrokeOnBrand>("neutralStrokeOnBrand", "Light / dark: white / g16.", notDrawn),
    colorTokenField<&Colors::neutralStrokeOnBrand2>("neutralStrokeOnBrand2", "Light / dark: white."),
    colorTokenField<&Colors::neutralStrokeDisabled>("neutralStrokeDisabled", "Light / dark: g88 / g26."),
    colorTokenField<&Colors::brandStroke1>("brandStroke1", "Light / dark: b80 / b100."),
    colorTokenField<&Colors::brandStroke2>("brandStroke2", "Light / dark: b140 / b50."),
    colorTokenField<&Colors::compoundBrandStroke>(
        "compoundBrandStroke", "An input's focused underline, a checked outline. Light / dark: b80 / b100."),
    colorTokenField<&Colors::compoundBrandStrokeHover>("compoundBrandStrokeHover", "Light / dark: b70 / b110."),
    colorTokenField<&Colors::compoundBrandStrokePressed>("compoundBrandStrokePressed", "Light / dark: b60 / b90."),
    colorTokenField<&Colors::transparentStroke>("transparentStroke",
                                                "Light / dark: transparent (a border only high contrast shows)."),
    colorTokenField<&Colors::strokeFocus1>(
        "strokeFocus1", "The focus indicator's inner stroke. Light / dark: white / black.", focusInner),
    colorTokenField<&Colors::strokeFocus2>("strokeFocus2", "The focus indicator. Light / dark: black / white."),
    colorTokenField<&Colors::statusDanger, &StatusColors::background1>(
        "statusDangerBackground1", "The danger (cranberry) status color's background1: a light fill.", notDrawn),
    colorTokenField<&Colors::statusDanger, &StatusColors::background3>(
        "statusDangerBackground3", "The danger (cranberry) status color's background3: a strong fill.", notDrawn),
    colorTokenField<&Colors::statusDanger, &StatusColors::foreground1>(
        "statusDangerForeground1", "The danger (cranberry) status color's foreground1: text and icons."),
    colorTokenField<&Colors::statusDanger, &StatusColors::foreground3>(
        "statusDangerForeground3", "The danger (cranberry) status color's foreground3: a secondary foreground.",
        notDrawn),
    colorTokenField<&Colors::statusDanger, &StatusColors::border1>(
        "statusDangerBorder1", "The danger (cranberry) status color's border1: a light border.", notDrawn),
    colorTokenField<&Colors::statusDanger, &StatusColors::border2>(
        "statusDangerBorder2", "The danger (cranberry) status color's border2: a strong border."),
    colorTokenField<&Colors::statusSuccess, &StatusColors::background1>(
        "statusSuccessBackground1", "The success (green) status color's background1: a light fill.", notDrawn),
    colorTokenField<&Colors::statusSuccess, &StatusColors::background3>(
        "statusSuccessBackground3", "The success (green) status color's background3: a strong fill.", notDrawn),
    colorTokenField<&Colors::statusSuccess, &StatusColors::foreground1>(
        "statusSuccessForeground1", "The success (green) status color's foreground1: text and icons."),
    colorTokenField<&Colors::statusSuccess, &StatusColors::foreground3>(
        "statusSuccessForeground3", "The success (green) status color's foreground3: a secondary foreground.",
        notDrawn),
    colorTokenField<&Colors::statusSuccess, &StatusColors::border1>(
        "statusSuccessBorder1", "The success (green) status color's border1: a light border.", notDrawn),
    colorTokenField<&Colors::statusSuccess, &StatusColors::border2>(
        "statusSuccessBorder2", "The success (green) status color's border2: a strong border.", notDrawn),
    colorTokenField<&Colors::statusWarning, &StatusColors::background1>(
        "statusWarningBackground1", "The warning (orange) status color's background1: a light fill.", notDrawn),
    colorTokenField<&Colors::statusWarning, &StatusColors::background3>(
        "statusWarningBackground3", "The warning (orange) status color's background3: a strong fill.", notDrawn),
    colorTokenField<&Colors::statusWarning, &StatusColors::foreground1>(
        "statusWarningForeground1", "The warning (orange) status color's foreground1: text and icons."),
    colorTokenField<&Colors::statusWarning, &StatusColors::foreground3>(
        "statusWarningForeground3", "The warning (orange) status color's foreground3: a secondary foreground.",
        notDrawn),
    colorTokenField<&Colors::statusWarning, &StatusColors::border1>(
        "statusWarningBorder1", "The warning (orange) status color's border1: a light border.", notDrawn),
    colorTokenField<&Colors::statusWarning, &StatusColors::border2>(
        "statusWarningBorder2", "The warning (orange) status color's border2: a strong border.", notDrawn),
    colorTokenField<&Colors::paletteRedForeground3>(
        "paletteRedForeground3",
        "A required field's asterisk. Light / dark: red primary #D13438 / red tint30 #E37D80."),
    colorTokenField<&Colors::neutralShadowAmbient>("neutralShadowAmbient",
                                                   "A shadow's ambient blur. Light / dark: black 12% / 24%."),
    colorTokenField<&Colors::neutralShadowKey>("neutralShadowKey",
                                               "A shadow's key (offset) blur. Light / dark: black 14% / 28%."),
};

constexpr std::array<TokenSpec, fluentColorFields.size()> fluentColorSpecs = tokenSpecs(fluentColorFields);

/// The colors `t` starts from, before any token override.
Colors baseColors(const Theme& t) {
    return t.contrast ? colorsFor(*t.contrast, t.scheme.error) : colorsFor(keyColor(t), t.dark);
}

const TokenSchema fluentTokenSchema{
    .skin = designName,
    .specs = fluentColorSpecs,
    .defaults =
        [](const Theme& t) { return readTokenValues<Colors>(baseColors(t), fluentColorFields); },
};

} // namespace

SkinTokens tokens() { return SkinTokens{}; }
SkinTokens tokensUnder(const Theme& t) {
    SkinTokens k = tokens();
    const Colors c = colorsFor(t);
    k.selectedFill = c.subtleBackgroundSelected;
    k.selectedContent = c.neutralForeground1;
    k.hoverFill = c.subtleBackgroundHover;
    k.pressedFill = c.subtleBackgroundPressed;
    return k;
}
SkinTokens tokensFor(const Theme& t) { return applyTokenOverrides(tokensUnder(t), t.tokens, t.scheme, takesColorTokens(t)); }

Colors colorsFor(const Theme& t) {
    Colors c = baseColors(t);
    if (designFor(t.design).skinTokens != &fluentTokenSchema) return c;
    // The theme in effect's values were resolved when it was applied; another theme's are resolved now.
    const SkinTokenValues applied = skinTokenValues();
    const bool current =
        &t == &theme() && applied.generation == themeGeneration() && applied.schema == &fluentTokenSchema;
    const std::vector<TokenResolved> values = current ? std::vector<TokenResolved>{} : resolveSkinTokens(t);
    applyResolved<Colors>(c, fluentColorFields, current ? applied.values : std::span<const TokenResolved>{values});
    withShadowColors(c);
    return c;
}

const TokenSchema& tokenSchema() { return fluentTokenSchema; }

const TypeScale& typeScale() { return ramp; }

void applyImGuiStyle(const Theme& t, ImGuiStyle& st) {
    applySchemeStyle(t, st);
    const SkinTokens k = designTokens(t);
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
    d.label = "Fluent";
    d.both.seed = toHex(webBrandKey);
    // The error, success and warning roles are Fluent's status colors (danger's cranberry, green, orange; the same
    // whatever the brand): the foreground1 a status text and icon take, with a neutral text on it, and the background1
    // tint a message bar has. High contrast has its own scheme (the OS's colors), which these don't reach. Dark
    // onError is black (6.0:1 on danger's foreground1, #DC626D): the neutral text (#242424) is 4.44:1 on it.
    for (const bool dark : {false, true}) {
        const Colors c = colorsFor(webBrandKey, dark);
        const std::string on = toHex(dark ? c.neutralForegroundInverted : c.neutralForegroundOnBrand);
        (dark ? d.dark : d.light).roles = {
            {"error", toHex(c.statusDanger.foreground1)},
            {"onError", dark ? std::string{"#000000"} : on},
            {"errorContainer", toHex(c.statusDanger.background1)},
            {"onErrorContainer", toHex(c.statusDanger.foreground1)},
            {"success", toHex(c.statusSuccess.foreground1)},
            {"onSuccess", on},
            {"successContainer", toHex(c.statusSuccess.background1)},
            {"onSuccessContainer", toHex(c.statusSuccess.foreground1)},
            {"warning", toHex(c.statusWarning.foreground1)},
            {"onWarning", on},
            {"warningContainer", toHex(c.statusWarning.background1)},
            {"onWarningContainer", toHex(c.statusWarning.foreground1)},
        };
    }
    d.tokens = tokensUnder;
    d.skinTokens = &fluentTokenSchema;
    d.typeScale = typeScale();
    d.fonts.regular = regularFont;
    d.fonts.medium = mediumFont;
    // Fluent UI System Icons: the pack imlui_icons_fluent (src/imlui/icons/fluent/), which a program that chooses
    // this skin links with it (imlui_add_skin's ICONS).
    d.iconPack = "fluent";
    d.imguiStyle = applyImGuiStyle;
    return d;
}

} // namespace imlui::fluent
