// Fluent colors: Fluent 2's alias color tokens (Fluent UI React v9, the web flavour that Teams and Office use on the
// web and on macOS) for light and dark, from Fluent's neutral grey ramp and a 16-step brand ramp.
//
// The values are Fluent's own: packages/tokens/src (alias/lightColor.ts, alias/darkColor.ts, global/colors.ts,
// global/brandColors.ts, alias/*ColorPalette.ts, utils/shadows.ts) of https://github.com/microsoft/fluentui (MIT) at
// commit 8382188946052f341180ac87c0ad8884322b00c8. Each token below names the grey or brand slot it takes there.
//
// The neutrals are Fluent's greys, the same whatever the theme's seed. The brand ramp (BrandRamp, slots 10..160) is
// made from one key color by brandRamp(): it carries the lightness, chroma and hue profile of Fluent's web brand ramp
// (`brandWeb`, key #0F6CBD at slot 80) over to the key's hue and chroma, in OKLCH, so the key #0F6CBD gives brandWeb
// back and webLightTheme / webDarkTheme's brand tokens with it.
//
// With the Fluent skin, which draws with them; the Fluent design (imlui.skin.fluent.design) maps them onto ImGuiStyle.
export module imlui.skin.fluent.colors;

import std;

import imlui.color;
import imlui.color.oklch;
import imlui.theme.scheme;
import imlui.theme.system_colors;

export namespace imlui::fluent {

/// Fluent 2's web brand color (`brandWeb[80]`, #0F6CBD): the seed of a Lua theme with design "fluent" and no `seed`
/// (the Fluent design's Design::seed).
inline constexpr Color webBrandKey{0x0F / 255.0f, 0x6C / 255.0f, 0xBD / 255.0f, 1.0f};

/// A brand ramp: Fluent's BrandVariants, slots 10, 20, ..., 160 (dark to light) at indices 0..15.
using BrandRamp = std::array<Color, 16>;

/// Fluent's web brand ramp (`brandWeb` in global/brandColors.ts).
[[nodiscard]] const BrandRamp& webBrandRamp();
/// The ramp of brand color `key`: webBrandRamp()'s OKLCH lightness at every slot, its chroma scaled by the key's
/// chroma over #0F6CBD's and its hue turned by the key's hue minus #0F6CBD's (kept in the sRGB gamut by lowering the
/// chroma). brandRamp(webBrandKey) is webBrandRamp(); a grey key gives a grey ramp.
[[nodiscard]] BrandRamp brandRamp(Color key);
/// Slot `slot` (10, 20, ..., 160) of `ramp`.
[[nodiscard]] constexpr Color brandSlot(const BrandRamp& ramp, int slot) {
    return ramp[static_cast<std::size_t>(std::clamp(slot / 10, 1, 16) - 1)];
}

/// Fluent's grey `n` (global/colors.ts `grey[n]`, n in 0..100): the sRGB grey of n percent, rounded half up.
[[nodiscard]] constexpr Color grey(int n) {
    const auto v = static_cast<float>((std::clamp(n, 0, 100) * 255 + 50) / 100) / 255.0f;
    return {v, v, v, 1.0f};
}

/// A Fluent shadow (`shadowN`: two CSS box shadows, `0 0 <ambientBlur> <ambient>, 0 <keyY> <keyBlur> <key>`), in dp.
struct Shadow {
    Color ambient;
    float ambientBlur = 0;
    Color key;
    float keyY = 0;
    float keyBlur = 0;

    friend bool operator==(const Shadow&, const Shadow&) = default;
};

/// One status color's tokens (`colorStatus<Name>*`): danger (cranberry), success (green), warning (orange).
struct StatusColors {
    Color background1, background3;
    Color foreground1, foreground3;
    Color border1, border2;

    friend bool operator==(const StatusColors&, const StatusColors&) = default;
};

/// Fluent 2's alias color tokens for one theme (`tokens.color*` without the `color` prefix). The comments name the
/// slots in light / dark (`g` a grey, `b` a brand slot).
struct Colors {
    // Neutral foregrounds: text and icons.
    Color neutralForeground1;              ///< g14 / white: primary text
    Color neutralForeground2;              ///< g26 / g84: secondary text, a subtle button's label
    Color neutralForeground2Hover;         ///< g14 / white
    Color neutralForeground2Pressed;       ///< g14 / white
    Color neutralForeground2BrandHover;    ///< b80 / b100: a subtle button's icon on hover
    Color neutralForeground2BrandPressed;  ///< b70 / b90
    Color neutralForeground2BrandSelected; ///< b80 / b100
    Color neutralForeground3;              ///< g38 / g68: tertiary text, placeholders
    Color neutralForeground3Hover;         ///< g26 / g84
    Color neutralForeground3Pressed;       ///< g26 / g84
    Color neutralForeground4;              ///< g44 / g60
    Color neutralForegroundDisabled;       ///< g74 / g36
    Color neutralForegroundOnBrand;        ///< white: text on a brand fill
    Color neutralForegroundInverted;       ///< white / g14: text on neutralBackgroundInverted
    Color neutralForeground1Static;        ///< g14 / g14: text on a brandBackgroundInverted fill
    Color neutralForegroundStaticInverted; ///< white / white: text on neutralBackgroundStatic (an inverted tooltip)
    // Brand foregrounds.
    Color brandForeground1;                ///< b80 / b100: brand text and icons, a checked radio's dot
    Color brandForeground2;                ///< b70 / b110
    Color brandForegroundLink;             ///< b70 / b100: links
    Color brandForegroundLinkHover;        ///< b60 / b110
    Color brandForegroundLinkPressed;      ///< b40 / b90
    Color brandForegroundOnLightHover;     ///< b70 / b70: on a brandBackgroundInverted fill
    Color brandForegroundOnLightPressed;   ///< b50 / b50
    Color compoundBrandForeground1;        ///< b80 / b100: a slider's thumb, a checked indicator's foreground
    Color compoundBrandForeground1Hover;   ///< b70 / b110
    Color compoundBrandForeground1Pressed; ///< b60 / b90

    // Neutral backgrounds: Background1 is the surface of controls, cards, menus and dialogs; 2..6 lie below it in light
    // (darker) and, in dark, are darker (2..5) or lighter (6).
    Color neutralBackground1;         ///< white / g16
    Color neutralBackground1Hover;    ///< g96 / g24
    Color neutralBackground1Pressed;  ///< g88 / g12
    Color neutralBackground1Selected; ///< g92 / g22
    Color neutralBackground2;         ///< g98 / g12: imlui's window background (the app canvas)
    Color neutralBackground2Hover;    ///< g94 / g20
    Color neutralBackground2Pressed;  ///< g86 / g8
    Color neutralBackground2Selected; ///< g90 / g18
    Color neutralBackground3;         ///< g96 / g8
    Color neutralBackground3Hover;    ///< g92 / g16
    Color neutralBackground3Pressed;  ///< g84 / g4
    Color neutralBackground3Selected; ///< g88 / g14
    Color neutralBackground4;         ///< g94 / g4
    Color neutralBackground5;         ///< g92 / black
    Color neutralBackground6;         ///< g90 / g20: a progress bar's track
    Color neutralBackgroundInverted;  ///< g16 / white: an inverted surface
    Color neutralBackgroundStatic;    ///< g20 / g24: dark in both themes (an inverted tooltip's fill)
    Color neutralBackgroundDisabled;  ///< g94 / g8: a disabled button or toggle fill
    Color subtleBackground;           ///< transparent: subtle buttons, list rows, menu items, tabs
    Color subtleBackgroundHover;      ///< g96 / g22
    Color subtleBackgroundPressed;    ///< g88 / g18
    Color subtleBackgroundSelected;   ///< g92 / g20
    Color transparentBackground;      ///< transparent
    Color backgroundOverlay;          ///< black 40% / 50%: the dim behind a modal
    // Brand backgrounds.
    Color brandBackground;                 ///< b80 / b70: a primary button, a checked checkbox or switch
    Color brandBackgroundHover;            ///< b70 / b80
    Color brandBackgroundPressed;          ///< b40 / b40
    Color brandBackgroundSelected;         ///< b60 / b60
    Color compoundBrandBackground;         ///< b80 / b100: a slider's or progress bar's value
    Color compoundBrandBackgroundHover;    ///< b70 / b110
    Color compoundBrandBackgroundPressed;  ///< b60 / b90
    Color brandBackground2;                ///< b160 / b20: a tinted surface
    Color brandBackground2Hover;           ///< b150 / b40
    Color brandBackground2Pressed;         ///< b130 / b10
    Color brandBackgroundInvertedHover;    ///< b160 / b160: light in both themes (a calendar's day)
    Color brandBackgroundInvertedPressed;  ///< b140 / b140
    Color brandBackgroundInvertedSelected; ///< b150 / b150

    // Strokes.
    Color neutralStrokeAccessible;         ///< g38 / g68: an input's bottom edge, an unchecked checkbox's outline
    Color neutralStrokeAccessibleHover;    ///< g34 / g74
    Color neutralStrokeAccessiblePressed;  ///< g30 / g70
    Color neutralStrokeAccessibleSelected; ///< b80 / b100
    Color neutralStroke1;                  ///< g82 / g40: a control's border
    Color neutralStroke1Hover;             ///< g78 / g46
    Color neutralStroke1Pressed;           ///< g70 / g42
    Color neutralStroke1Selected;          ///< g74 / g44
    Color neutralStroke2;                  ///< g88 / g32: dividers
    Color neutralStroke3;                  ///< g94 / g24
    Color neutralStrokeSubtle;             ///< g88 / g4
    Color neutralStrokeOnBrand;            ///< white / g16
    Color neutralStrokeOnBrand2;           ///< white
    Color neutralStrokeDisabled;           ///< g88 / g26
    Color brandStroke1;                    ///< b80 / b100
    Color brandStroke2;                    ///< b140 / b50
    Color compoundBrandStroke;             ///< b80 / b100: an input's focused underline, a checked outline
    Color compoundBrandStrokeHover;        ///< b70 / b110
    Color compoundBrandStrokePressed;      ///< b60 / b90
    Color transparentStroke;               ///< transparent (a border only high contrast shows)
    Color strokeFocus1;                    ///< white / black: the focus indicator's inner stroke
    Color strokeFocus2;                    ///< black / white: the focus indicator

    // Status: danger (cranberry), success (green), warning (orange), Fluent's shared colors.
    StatusColors statusDanger, statusSuccess, statusWarning;
    /// colorPaletteRedForeground3 (red primary #D13438 / red tint30 #E37D80): a required field's asterisk.
    Color paletteRedForeground3;

    // Shadows: every shadowN takes the two shadow colors (withShadowColors() makes them again from these).
    Color neutralShadowAmbient; ///< black 12% / 24%: a shadow's ambient blur
    Color neutralShadowKey;     ///< black 14% / 28%: a shadow's key (offset) blur
    Shadow shadow2, shadow4, shadow8, shadow16, shadow28, shadow64;

    friend bool operator==(const Colors&, const Colors&) = default;
};

/// Fluent 2's colors with brand ramp `brand`: webLightTheme's (`dark` false) or webDarkTheme's tokens when `brand` is
/// webBrandRamp().
[[nodiscard]] Colors colorsFor(const BrandRamp& brand, bool dark);
/// colorsFor(brandRamp(brandKey), dark).
[[nodiscard]] Colors colorsFor(Color brandKey, bool dark);
/// Fluent 2's colors in high contrast, as its high-contrast theme assigns them: `contrast`'s window, text and highlight,
/// every border drawn (transparentStroke too), and `error`, the scheme's, for the danger colors. A hovered row keeps the
/// text's color over a tint, where v9 turns the whole row to the highlight.
[[nodiscard]] Colors colorsFor(const ContrastColors& contrast, Color error);
/// Makes `c`'s shadows (shadow2 .. shadow64) again from its neutralShadowAmbient and neutralShadowKey, after they
/// changed (a design's tokens).
void withShadowColors(Colors& c);

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

constexpr Color hex(std::uint32_t rgb) {
    return {static_cast<float>((rgb >> 16) & 0xFF) / 255.0f, static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
            static_cast<float>(rgb & 0xFF) / 255.0f, 1.0f};
}

constexpr Color white{1, 1, 1, 1};
constexpr Color black{0, 0, 0, 1};
constexpr Color colorsClear{0, 0, 0, 0};

/// global/brandColors.ts `brandWeb`.
constexpr BrandRamp webBrand{
    hex(0x061724), hex(0x082338), hex(0x0A2E4A), hex(0x0C3B5E), hex(0x0E4775), hex(0x0F548C),
    hex(0x115EA3), hex(0x0F6CBD), hex(0x2886DE), hex(0x479EF5), hex(0x62ABF5), hex(0x77B7F7),
    hex(0x96C6FA), hex(0xB4D6FA), hex(0xCFE4FA), hex(0xEBF3FC),
};

/// A shared color's shades and tints (global/colors.ts): shade50..shade10, primary, tint10..tint60.
struct SharedColor {
    Color shade40, shade30, shade20, shade10, primary, tint10, tint20, tint30, tint40, tint60;
};

constexpr SharedColor cranberry{hex(0x3B0509), hex(0x6E0811), hex(0x960B18), hex(0xB10E1C), hex(0xC50F1F),
                                hex(0xCC2635), hex(0xD33F4C), hex(0xDC626D), hex(0xEEACB2), hex(0xFDF3F4)};
constexpr SharedColor green{hex(0x052505), hex(0x094509), hex(0x0C5E0C), hex(0x0E700E), hex(0x107C10),
                            hex(0x218C21), hex(0x359B35), hex(0x54B054), hex(0x9FD89F), hex(0xF1FAF1)};
constexpr SharedColor orange{hex(0x4A1E04), hex(0x8A3707), hex(0xBC4B09), hex(0xDE590B), hex(0xF7630C),
                             hex(0xF87528), hex(0xF98845), hex(0xFAA06B), hex(0xFDCFB4), hex(0xFFF9F5)};

/// alias/lightColorPalette.ts colorStatusTokens (with its one-off patches): background1 tint60, background3 primary,
/// foreground1 shade10, foreground3 primary, border1 tint40, border2 primary.
StatusColors lightStatus(const SharedColor& s) {
    return {s.tint60, s.primary, s.shade10, s.primary, s.tint40, s.primary};
}
/// alias/darkColorPalette.ts: background1 shade40, background3 primary, foreground1 tint30, foreground3 tint20,
/// border1 primary, border2 tint20.
StatusColors darkStatus(const SharedColor& s) {
    return {s.shade40, s.primary, s.tint30, s.tint20, s.primary, s.tint20};
}

/// utils/shadows.ts createShadowTokens.
void setShadows(Colors& c, Color ambient, Color key) {
    c.neutralShadowAmbient = ambient;
    c.neutralShadowKey = key;
    c.shadow2 = {ambient, 2, key, 1, 2};
    c.shadow4 = {ambient, 2, key, 2, 4};
    c.shadow8 = {ambient, 2, key, 4, 8};
    c.shadow16 = {ambient, 2, key, 8, 16};
    c.shadow28 = {ambient, 8, key, 14, 28};
    c.shadow64 = {ambient, 8, key, 32, 64};
}

/// alias/lightColor.ts generateColorTokens.
Colors lightColors(const BrandRamp& brand) {
    const auto b = [&](int slot) { return brandSlot(brand, slot); };
    Colors c;
    c.neutralForeground1 = grey(14);
    c.neutralForeground2 = grey(26);
    c.neutralForeground2Hover = grey(14);
    c.neutralForeground2Pressed = grey(14);
    c.neutralForeground2BrandHover = b(80);
    c.neutralForeground2BrandPressed = b(70);
    c.neutralForeground2BrandSelected = b(80);
    c.neutralForeground3 = grey(38);
    c.neutralForeground3Hover = grey(26);
    c.neutralForeground3Pressed = grey(26);
    c.neutralForeground4 = grey(44);
    c.neutralForegroundDisabled = grey(74);
    c.neutralForegroundOnBrand = white;
    c.neutralForegroundInverted = white;
    c.neutralForeground1Static = grey(14);
    c.brandForegroundOnLightHover = b(70);
    c.brandForegroundOnLightPressed = b(50);
    c.brandBackgroundInvertedHover = b(160);
    c.brandBackgroundInvertedPressed = b(140);
    c.brandBackgroundInvertedSelected = b(150);
    c.neutralForegroundStaticInverted = white;
    c.brandForeground1 = b(80);
    c.brandForeground2 = b(70);
    c.brandForegroundLink = b(70);
    c.brandForegroundLinkHover = b(60);
    c.brandForegroundLinkPressed = b(40);
    c.compoundBrandForeground1 = b(80);
    c.compoundBrandForeground1Hover = b(70);
    c.compoundBrandForeground1Pressed = b(60);

    c.neutralBackground1 = white;
    c.neutralBackground1Hover = grey(96);
    c.neutralBackground1Pressed = grey(88);
    c.neutralBackground1Selected = grey(92);
    c.neutralBackground2 = grey(98);
    c.neutralBackground2Hover = grey(94);
    c.neutralBackground2Pressed = grey(86);
    c.neutralBackground2Selected = grey(90);
    c.neutralBackground3 = grey(96);
    c.neutralBackground3Hover = grey(92);
    c.neutralBackground3Pressed = grey(84);
    c.neutralBackground3Selected = grey(88);
    c.neutralBackground4 = grey(94);
    c.neutralBackground5 = grey(92);
    c.neutralBackground6 = grey(90);
    c.neutralBackgroundInverted = grey(16);
    c.neutralBackgroundStatic = grey(20);
    c.neutralBackgroundDisabled = grey(94);
    c.subtleBackground = colorsClear;
    c.subtleBackgroundHover = grey(96);
    c.subtleBackgroundPressed = grey(88);
    c.subtleBackgroundSelected = grey(92);
    c.transparentBackground = colorsClear;
    c.backgroundOverlay = black.withAlpha(0.4f);
    c.brandBackground = b(80);
    c.brandBackgroundHover = b(70);
    c.brandBackgroundPressed = b(40);
    c.brandBackgroundSelected = b(60);
    c.compoundBrandBackground = b(80);
    c.compoundBrandBackgroundHover = b(70);
    c.compoundBrandBackgroundPressed = b(60);
    c.brandBackground2 = b(160);
    c.brandBackground2Hover = b(150);
    c.brandBackground2Pressed = b(130);

    c.neutralStrokeAccessible = grey(38);
    c.neutralStrokeAccessibleHover = grey(34);
    c.neutralStrokeAccessiblePressed = grey(30);
    c.neutralStrokeAccessibleSelected = b(80);
    c.neutralStroke1 = grey(82);
    c.neutralStroke1Hover = grey(78);
    c.neutralStroke1Pressed = grey(70);
    c.neutralStroke1Selected = grey(74);
    c.neutralStroke2 = grey(88);
    c.neutralStroke3 = grey(94);
    c.neutralStrokeSubtle = grey(88);
    c.neutralStrokeOnBrand = white;
    c.neutralStrokeOnBrand2 = white;
    c.neutralStrokeDisabled = grey(88);
    c.brandStroke1 = b(80);
    c.brandStroke2 = b(140);
    c.compoundBrandStroke = b(80);
    c.compoundBrandStrokeHover = b(70);
    c.compoundBrandStrokePressed = b(60);
    c.transparentStroke = colorsClear;
    c.strokeFocus1 = white;
    c.strokeFocus2 = black;

    c.statusDanger = lightStatus(cranberry);
    c.paletteRedForeground3 = hex(0xD13438); // global/colors.ts red.primary (lightColorPalette.ts)
    c.statusSuccess = lightStatus(green);
    c.statusWarning = lightStatus(orange);
    // The warning one-offs: foreground1, foreground3 and border2 are shade20.
    c.statusWarning.foreground1 = orange.shade20;
    c.statusWarning.foreground3 = orange.shade20;
    c.statusWarning.border2 = orange.shade20;

    setShadows(c, black.withAlpha(0.12f), black.withAlpha(0.14f));
    return c;
}

/// alias/darkColor.ts generateColorTokens.
Colors darkColors(const BrandRamp& brand) {
    const auto b = [&](int slot) { return brandSlot(brand, slot); };
    Colors c;
    c.neutralForeground1 = white;
    c.neutralForeground2 = grey(84);
    c.neutralForeground2Hover = white;
    c.neutralForeground2Pressed = white;
    c.neutralForeground2BrandHover = b(100);
    c.neutralForeground2BrandPressed = b(90);
    c.neutralForeground2BrandSelected = b(100);
    c.neutralForeground3 = grey(68);
    c.neutralForeground3Hover = grey(84);
    c.neutralForeground3Pressed = grey(84);
    c.neutralForeground4 = grey(60);
    c.neutralForegroundDisabled = grey(36);
    c.neutralForegroundOnBrand = white;
    c.neutralForegroundInverted = grey(14);
    c.neutralForeground1Static = grey(14);
    c.brandForegroundOnLightHover = b(70);
    c.brandForegroundOnLightPressed = b(50);
    c.brandBackgroundInvertedHover = b(160);
    c.brandBackgroundInvertedPressed = b(140);
    c.brandBackgroundInvertedSelected = b(150);
    c.neutralForegroundStaticInverted = white;
    c.brandForeground1 = b(100);
    c.brandForeground2 = b(110);
    c.brandForegroundLink = b(100);
    c.brandForegroundLinkHover = b(110);
    c.brandForegroundLinkPressed = b(90);
    c.compoundBrandForeground1 = b(100);
    c.compoundBrandForeground1Hover = b(110);
    c.compoundBrandForeground1Pressed = b(90);

    c.neutralBackground1 = grey(16);
    c.neutralBackground1Hover = grey(24);
    c.neutralBackground1Pressed = grey(12);
    c.neutralBackground1Selected = grey(22);
    c.neutralBackground2 = grey(12);
    c.neutralBackground2Hover = grey(20);
    c.neutralBackground2Pressed = grey(8);
    c.neutralBackground2Selected = grey(18);
    c.neutralBackground3 = grey(8);
    c.neutralBackground3Hover = grey(16);
    c.neutralBackground3Pressed = grey(4);
    c.neutralBackground3Selected = grey(14);
    c.neutralBackground4 = grey(4);
    c.neutralBackground5 = black;
    c.neutralBackground6 = grey(20);
    c.neutralBackgroundInverted = white;
    c.neutralBackgroundStatic = grey(24);
    c.neutralBackgroundDisabled = grey(8);
    c.subtleBackground = colorsClear;
    c.subtleBackgroundHover = grey(22);
    c.subtleBackgroundPressed = grey(18);
    c.subtleBackgroundSelected = grey(20);
    c.transparentBackground = colorsClear;
    c.backgroundOverlay = black.withAlpha(0.5f);
    c.brandBackground = b(70);
    c.brandBackgroundHover = b(80);
    c.brandBackgroundPressed = b(40);
    c.brandBackgroundSelected = b(60);
    c.compoundBrandBackground = b(100);
    c.compoundBrandBackgroundHover = b(110);
    c.compoundBrandBackgroundPressed = b(90);
    c.brandBackground2 = b(20);
    c.brandBackground2Hover = b(40);
    c.brandBackground2Pressed = b(10);

    c.neutralStrokeAccessible = grey(68);
    c.neutralStrokeAccessibleHover = grey(74);
    c.neutralStrokeAccessiblePressed = grey(70);
    c.neutralStrokeAccessibleSelected = b(100);
    c.neutralStroke1 = grey(40);
    c.neutralStroke1Hover = grey(46);
    c.neutralStroke1Pressed = grey(42);
    c.neutralStroke1Selected = grey(44);
    c.neutralStroke2 = grey(32);
    c.neutralStroke3 = grey(24);
    c.neutralStrokeSubtle = grey(4);
    c.neutralStrokeOnBrand = grey(16);
    c.neutralStrokeOnBrand2 = white;
    c.neutralStrokeDisabled = grey(26);
    c.brandStroke1 = b(100);
    c.brandStroke2 = b(50);
    c.compoundBrandStroke = b(100);
    c.compoundBrandStrokeHover = b(110);
    c.compoundBrandStrokePressed = b(90);
    c.transparentStroke = colorsClear;
    c.strokeFocus1 = black;
    c.strokeFocus2 = white;

    c.statusDanger = darkStatus(cranberry);
    c.paletteRedForeground3 = hex(0xE37D80); // red.tint30 (darkColorPalette.ts's one-off patch)
    c.statusSuccess = darkStatus(green);
    c.statusWarning = darkStatus(orange);
    // The dark one-offs.
    c.statusDanger.foreground3 = cranberry.tint40;
    c.statusDanger.border2 = cranberry.tint30;
    c.statusSuccess.foreground3 = green.tint40;
    c.statusSuccess.border2 = green.tint40;

    setShadows(c, black.withAlpha(0.24f), black.withAlpha(0.28f));
    return c;
}

} // namespace

const BrandRamp& webBrandRamp() { return webBrand; }

BrandRamp brandRamp(Color key) {
    static const std::array<Oklch, 16> profile = [] {
        std::array<Oklch, 16> p{};
        for (std::size_t i = 0; i < p.size(); ++i)
            p[i] = toOklch(webBrand[i]);
        return p;
    }();
    if (key.withAlpha(1.0f) == webBrandKey) return webBrand;
    const Oklch k = toOklch(key);
    const Oklch ref = profile[7]; // slot 80, the web key
    const float chroma = ref.c > 0 ? k.c / ref.c : 0.0f;
    BrandRamp ramp{};
    for (std::size_t i = 0; i < ramp.size(); ++i)
        ramp[i] = fromOklch({profile[i].l, profile[i].c * chroma, profile[i].h + (k.h - ref.h)});
    return ramp;
}

Colors colorsFor(const BrandRamp& brand, bool dark) { return dark ? darkColors(brand) : lightColors(brand); }

Colors colorsFor(Color brandKey, bool dark) { return colorsFor(brandRamp(brandKey), dark); }

Colors colorsFor(const ContrastColors& contrast, Color error) {
    const Color canvas = contrast.window, text = contrast.text, gray = contrast.disabledText;
    // The scheme's accent: the highlight, or the text where that is too close to the window.
    const Scheme scheme = schemeFromContrast(contrast);
    const Color accent = scheme.primary, onAccent = scheme.onPrimary;
    const Color hover = mix(canvas, text, 0.15f);
    Colors c = colorsFor(accent, isDarkContrast(contrast));
    for (Color Colors::* m :
         {&Colors::neutralForeground1, &Colors::neutralForeground2, &Colors::neutralForeground2Hover,
          &Colors::neutralForeground2Pressed, &Colors::neutralForeground3, &Colors::neutralForeground3Hover,
          &Colors::neutralForeground3Pressed, &Colors::neutralForeground4, &Colors::neutralBackgroundInverted,
          &Colors::neutralBackgroundStatic, &Colors::neutralBackground6, // (a progress track)
          &Colors::neutralStroke1, &Colors::neutralStroke2, &Colors::neutralStroke3,
          &Colors::neutralStrokeSubtle, &Colors::neutralStrokeAccessible, &Colors::transparentStroke,
          &Colors::strokeFocus2})
        c.*m = text;
    for (Color Colors::* m :
         {&Colors::neutralForegroundInverted, &Colors::neutralForegroundStaticInverted, &Colors::neutralBackground1,
          &Colors::neutralBackground2, &Colors::neutralBackground3, &Colors::neutralBackground4,
          &Colors::neutralBackground5, &Colors::neutralBackgroundDisabled,
          &Colors::brandBackground2, &Colors::strokeFocus1})
        c.*m = canvas;
    for (Color Colors::* m :
         {&Colors::neutralBackground1Hover, &Colors::neutralBackground1Pressed, &Colors::neutralBackground1Selected,
          &Colors::neutralBackground2Hover, &Colors::neutralBackground2Pressed, &Colors::neutralBackground2Selected,
          &Colors::neutralBackground3Hover, &Colors::neutralBackground3Pressed, &Colors::neutralBackground3Selected,
          &Colors::subtleBackgroundHover, &Colors::subtleBackgroundPressed, &Colors::subtleBackgroundSelected,
          &Colors::brandBackground2Hover, &Colors::brandBackground2Pressed})
        c.*m = hover;
    for (Color Colors::* m :
         {&Colors::neutralForeground2BrandHover, &Colors::neutralForeground2BrandPressed,
          &Colors::neutralForeground2BrandSelected, &Colors::brandForeground1, &Colors::brandForeground2,
          &Colors::compoundBrandForeground1, &Colors::compoundBrandForeground1Hover,
          &Colors::compoundBrandForeground1Pressed, &Colors::brandBackground, &Colors::brandBackgroundHover,
          &Colors::brandBackgroundPressed, &Colors::brandBackgroundSelected, &Colors::compoundBrandBackground,
          &Colors::compoundBrandBackgroundHover, &Colors::compoundBrandBackgroundPressed,
          &Colors::brandBackgroundInvertedHover, &Colors::brandBackgroundInvertedPressed,
          &Colors::brandBackgroundInvertedSelected, &Colors::neutralStrokeAccessibleHover,
          &Colors::neutralStrokeAccessiblePressed, &Colors::neutralStrokeAccessibleSelected,
          &Colors::neutralStroke1Hover, &Colors::neutralStroke1Pressed, &Colors::neutralStroke1Selected,
          &Colors::brandStroke1, &Colors::brandStroke2, &Colors::compoundBrandStroke,
          &Colors::compoundBrandStrokeHover, &Colors::compoundBrandStrokePressed})
        c.*m = accent;
    for (Color Colors::* m : {&Colors::neutralForegroundOnBrand, &Colors::neutralForeground1Static,
                              &Colors::brandForegroundOnLightHover, &Colors::brandForegroundOnLightPressed,
                              &Colors::neutralStrokeOnBrand, &Colors::neutralStrokeOnBrand2})
        c.*m = onAccent;
    c.neutralForegroundDisabled = c.neutralStrokeDisabled = gray;
    const Color link = contrastRatio(contrast.link, canvas) >= 4.5f ? contrast.link : text;
    c.brandForegroundLink = c.brandForegroundLinkHover = c.brandForegroundLinkPressed = link;
    c.statusDanger = {canvas, error, error, error, error, error};
    c.statusSuccess = c.statusWarning = {canvas, text, text, text, text, text};
    c.paletteRedForeground3 = error;
    return c;
}

void withShadowColors(Colors& c) { setShadows(c, c.neutralShadowAmbient, c.neutralShadowKey); }

} // namespace imlui::fluent
