// System colors: what the OS says about the app's look, for a theme that follows it: its light or dark mode (theme {
// dark = "system" }), Android 12's dynamic color (Material You, `dynamicColor = true`: the five tonal palettes the system
// derives from the wallpaper), high contrast and reduced motion (followed unless the theme says otherwise).
//
// The platform reads them (imlui.platform.system_appearance) and the Engine sets them here when the app starts, when
// SDL reports a change of the system theme, and when the app comes back to the foreground; a test sets them itself
// (native.injectSystemColors). Main thread only.
export module imlui.theme.system_colors;

import std;

import imlui.color;
import imlui.color.oklch;

export namespace imlui {

/// One of Android's system tonal palettes (android.R.color.system_accent1_0 .. _1000 and the like): its 13 stops,
/// Android's 0, 10, 50, 100, 200, ..., 900, 1000, which are the Material tones in stopTones.
struct SystemPalette {
    /// The Material tone (CIE L*) of each stop, in Android's order: stop 0 is tone 100 (white), stop 1000 tone 0.
    static constexpr std::array<float, 13> stopTones{100, 99, 95, 90, 80, 70, 60, 50, 40, 30, 20, 10, 0};
    /// Android's names of the stops, in the same order (system_accent1_<name>).
    static constexpr std::array<int, 13> stopNames{0, 10, 50, 100, 200, 300, 400, 500, 600, 700, 800, 900, 1000};

    std::array<Color, 13> stops{};

    /// The color at Material tone `t` (0..100): the stop itself at a stop's tone; between two stops the lightness of
    /// tone `t` with the hue and chroma interpolated between theirs (OKLab a and b; next to black or white, the other
    /// stop's), as Material's own components take a tone Android has no stop for (lStar over a system color).
    [[nodiscard]] Color tone(float t) const;
    friend bool operator==(const SystemPalette&, const SystemPalette&) = default;
};

/// Android's five system palettes: accent1 (primary), accent2 (secondary), accent3 (tertiary), neutral1 (neutral),
/// neutral2 (neutral variant).
struct SystemPalettes {
    SystemPalette accent1, accent2, accent3, neutral1, neutral2;
    friend bool operator==(const SystemPalettes&, const SystemPalettes&) = default;
};

/// Number of colors systemPalettesFrom() takes: 5 palettes of 13 stops.
inline constexpr std::size_t systemPaletteColors = 65;

/// The palettes from `argb`: systemPaletteColors 0xAARRGGBB values, the palettes in SystemPalettes' order and each
/// palette's stops in stopNames' order (what ImluiActivity.getSystemPalettes() returns). Nothing for another count.
[[nodiscard]] std::optional<SystemPalettes> systemPalettesFrom(std::span<const std::uint32_t> argb);

/// The few colors a high-contrast theme is made of (schemeFromContrast(), imlui.theme.scheme): a Windows contrast
/// theme's, or contrastColors()'s.
struct ContrastColors {
    Color window, text;             ///< the background of everything, and what is on it
    Color highlight, highlightText; ///< what is selected, focused or the main action, and text on it
    Color link, disabledText;
    friend bool operator==(const ContrastColors&, const ContrastColors&) = default;
};

/// imlui's own contrast colors, where the OS has none: Windows 11's "Night sky" in dark mode, "Desert" in light.
[[nodiscard]] ContrastColors contrastColors(bool dark);

/// What the OS says about the app's look.
struct SystemColors {
    /// The OS is in dark mode (Android's dark theme, Windows' app mode, macOS's appearance); nothing when it doesn't
    /// say (SDL_SYSTEM_THEME_UNKNOWN).
    std::optional<bool> dark{};
    /// Android 12 (API 31) and later: the dynamic color palettes. Nothing elsewhere.
    std::optional<SystemPalettes> palettes{};
    /// The user wants high contrast; nothing when the OS doesn't say (macOS and Linux: not read yet).
    std::optional<bool> highContrast{};
    /// With highContrast, the OS's contrast theme's colors, where it has them (Windows).
    std::optional<ContrastColors> contrast{};
    /// The user turned animations off; nothing when the OS doesn't say.
    std::optional<bool> reducedMotion{};
    friend bool operator==(const SystemColors&, const SystemColors&) = default;
};

/// The system colors last set (none at all before the first setSystemColors()).
[[nodiscard]] const SystemColors& systemColors();
/// Sets the system colors; true when they changed (systemColorsGeneration() then moves).
bool setSystemColors(SystemColors colors);
/// A count that moves every time setSystemColors() changes them.
[[nodiscard]] std::uint64_t systemColorsGeneration();

} // namespace imlui

module :private;

namespace imlui {

namespace {

SystemColors currentColors;
std::uint64_t colorsGeneration = 0;

constexpr float degrees = 180.0f / 3.14159265358979f;

} // namespace

Color SystemPalette::tone(float t) const {
    if (!std::isfinite(t)) t = 0.0f;
    t = std::clamp(t, 0.0f, 100.0f);
    // stopTones falls from 100 to 0: the first stop at or below t, and the one before it (above t).
    std::size_t below = 0;
    while (below + 1 < stopTones.size() && stopTones[below] > t)
        ++below;
    if (stopTones[below] == t || below == 0) return stops[below];
    const std::size_t above = below - 1;
    const float f = (t - stopTones[below]) / (stopTones[above] - stopTones[below]);
    Oklch lo = toOklch(stops[below]), hi = toOklch(stops[above]);
    // Black and white (tones 0 and 100) have no chroma for any hue: next to them the other stop's hue and chroma
    // hold (a tone 4 is stop 900's color made darker, not half grey), and the gamut takes what doesn't fit.
    if (below == stopTones.size() - 1) lo = hi;
    if (above == 0) hi = lo;
    // Hue and chroma through a and b, so a hue doesn't swing the long way round between two stops.
    const float a = std::lerp(lo.c * std::cos(lo.h / degrees), hi.c * std::cos(hi.h / degrees), f);
    const float b = std::lerp(lo.c * std::sin(lo.h / degrees), hi.c * std::sin(hi.h / degrees), f);
    float h = std::atan2(b, a) * degrees;
    if (h < 0.0f) h += 360.0f;
    return fromOklch({toneToOkL(t), std::hypot(a, b), h});
}

std::optional<SystemPalettes> systemPalettesFrom(std::span<const std::uint32_t> argb) {
    if (argb.size() != systemPaletteColors) return std::nullopt;
    SystemPalettes p;
    const std::array<SystemPalette*, 5> order{&p.accent1, &p.accent2, &p.accent3, &p.neutral1, &p.neutral2};
    std::size_t i = 0;
    for (SystemPalette* palette : order)
        for (Color& stop : palette->stops) {
            const std::uint32_t c = argb[i++];
            const auto channel = [c](int shift) { return static_cast<float>((c >> shift) & 0xFFu) / 255.0f; };
            // The system's colors are opaque; an alpha other than 255 would only make the scheme see-through.
            stop = {channel(16), channel(8), channel(0), 1.0f};
        }
    return p;
}

ContrastColors contrastColors(bool dark) {
    if (dark)
        return {.window = colorFromRgb(0x000000), .text = colorFromRgb(0xFFFFFF), .highlight = colorFromRgb(0x8EE3F0),
                .highlightText = colorFromRgb(0x263B50), .link = colorFromRgb(0x75E9FC), .disabledText = colorFromRgb(0xA6A6A6)};
    return {.window = colorFromRgb(0xFFFAEF), .text = colorFromRgb(0x202020), .highlight = colorFromRgb(0x903909),
            .highlightText = colorFromRgb(0xFFF5E3), .link = colorFromRgb(0x00009F), .disabledText = colorFromRgb(0x676767)};
}

const SystemColors& systemColors() { return currentColors; }

bool setSystemColors(SystemColors colors) {
    if (colors == currentColors) return false;
    currentColors = std::move(colors);
    ++colorsGeneration;
    return true;
}

std::uint64_t systemColorsGeneration() { return colorsGeneration; }

} // namespace imlui
