// The colors a terminal can show: how many it has, and the nearest of them to the one a cell asks for.
export module imlui.features.terminal.colors;

import std;
import imlui.features.terminal.cells;

export namespace imlui::terminal {

enum class ColorDepth {
    Basic,     ///< the 16 ANSI colors, whose exact shades are the user's
    Indexed,   ///< xterm's 256
    TrueColor, ///< any
};

/// The value of an environment variable, empty when it isn't set.
using Environment = std::function<std::string(const char* name)>;

/// What the terminal says it has: IMLUI_TERMINAL_COLORS (`16`, `256` or `true`) decides, else COLORTERM, TERM_PROGRAM
/// and TERM do. The Windows console has every color and sets none of them. One that says nothing gets what every
/// terminal has.
[[nodiscard]] ColorDepth colorDepth(const Environment& environment);
/// The same, of this process's environment.
[[nodiscard]] ColorDepth colorDepth();

/// The number of the color nearest to `c` among the depth's (Basic: 0 to 15, Indexed: 16 to 255, as the first 16 have
/// no fixed shade). Not for TrueColor.
[[nodiscard]] int nearestColor(Rgb c, ColorDepth depth);

/// The parameters of the escape sequence (SGR) that draws characters in `fg`, or backgrounds in `bg`.
[[nodiscard]] std::string foregroundCode(Rgb fg, ColorDepth depth);
[[nodiscard]] std::string backgroundCode(Rgb bg, ColorDepth depth);

/// `fg` as `depth` can show it on `bg`: where both would come out as one color, black or white, whichever is further
/// from the background, so the character stays readable.
[[nodiscard]] Rgb readableOn(Rgb fg, Rgb bg, ColorDepth depth);

} // namespace imlui::terminal

module :private;

namespace imlui::terminal {

namespace {

/// xterm's shades of the 16 colors. What the user's terminal makes of them is close enough to pick by.
constexpr std::array<Rgb, 16> basicColors = {{{0, 0, 0},
                                              {205, 0, 0},
                                              {0, 205, 0},
                                              {205, 205, 0},
                                              {0, 0, 238},
                                              {205, 0, 205},
                                              {0, 205, 205},
                                              {229, 229, 229},
                                              {127, 127, 127},
                                              {255, 0, 0},
                                              {0, 255, 0},
                                              {255, 255, 0},
                                              {92, 92, 255},
                                              {255, 0, 255},
                                              {0, 255, 255},
                                              {255, 255, 255}}};

/// How different two colors look ("redmean": RGB weighted by how well the eye tells each channel apart).
int colorDistance(Rgb a, Rgb b) {
    const int mean = (a.r + b.r) / 2;
    const int dr = a.r - b.r, dg = a.g - b.g, db = a.b - b.b;
    return (((512 + mean) * dr * dr) >> 8) + 4 * dg * dg + (((767 - mean) * db * db) >> 8);
}

int nearestBasic(Rgb c) {
    const auto nearest = std::ranges::min_element(basicColors, {}, [&](Rgb b) { return colorDistance(b, c); });
    return static_cast<int>(nearest - basicColors.begin());
}

/// xterm's colors 16 to 255: a 6 x 6 x 6 cube, then 24 grays.
int nearestIndexed(Rgb c) {
    constexpr std::array<int, 6> steps = {0, 95, 135, 175, 215, 255};
    const auto step = [&](int v) { return v < 48 ? 0 : v < 115 ? 1 : (v - 35) / 40; };
    const int r = step(c.r), g = step(c.g), b = step(c.b);
    const auto level = [&](int i) { return static_cast<std::uint8_t>(steps[static_cast<std::size_t>(i)]); };
    const int gray = std::clamp(((c.r + c.g + c.b) / 3 - 3) / 10, 0, 23);
    const auto shade = static_cast<std::uint8_t>(8 + 10 * gray);
    return colorDistance({shade, shade, shade}, c) < colorDistance({level(r), level(g), level(b)}, c)
               ? 232 + gray
               : 16 + 36 * r + 6 * g + b;
}

/// `base`: 30 for the characters, 40 for the background.
std::string colorCode(int base, Rgb c, ColorDepth depth) {
    if (depth == ColorDepth::TrueColor) return std::format("{};2;{};{};{}", base + 8, c.r, c.g, c.b);
    const int index = nearestColor(c, depth);
    if (depth == ColorDepth::Indexed) return std::format("{};5;{}", base + 8, index);
    return std::to_string(index < 8 ? base + index : base + 60 + index - 8);
}

std::string environmentVariable(const char* name) {
#if defined(_WIN32)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations" // MSVC's CRT prefers _dupenv_s; nothing sets them meanwhile
#endif
    const char* value = std::getenv(name);
#if defined(_WIN32)
#pragma clang diagnostic pop
#endif
    return value ? value : "";
}

} // namespace

ColorDepth colorDepth(const Environment& environment) {
    const std::string wanted = environment("IMLUI_TERMINAL_COLORS");
    if (wanted == "16") return ColorDepth::Basic;
    if (wanted == "256") return ColorDepth::Indexed;
    if (wanted == "true") return ColorDepth::TrueColor;

    const std::string color = environment("COLORTERM"), program = environment("TERM_PROGRAM"),
                      term = environment("TERM");
    if (color == "truecolor" || color == "24bit") return ColorDepth::TrueColor;
    if (program == "Apple_Terminal") return ColorDepth::Indexed;
    // Those that have every color but may not say so, through ssh for one, which passes only TERM on.
    for (const std::string_view known : {"direct", "kitty", "alacritty", "ghostty", "foot", "wezterm"})
        if (term.contains(known)) return ColorDepth::TrueColor;
    if (term.contains("256color")) return ColorDepth::Indexed;
#if defined(_WIN32)
    return ColorDepth::TrueColor;
#else
    return ColorDepth::Basic;
#endif
}

ColorDepth colorDepth() { return colorDepth(environmentVariable); }

int nearestColor(Rgb c, ColorDepth depth) {
    return depth == ColorDepth::Basic ? nearestBasic(c) : nearestIndexed(c);
}

std::string foregroundCode(Rgb fg, ColorDepth depth) { return colorCode(30, fg, depth); }
std::string backgroundCode(Rgb bg, ColorDepth depth) { return colorCode(40, bg, depth); }

Rgb readableOn(Rgb fg, Rgb bg, ColorDepth depth) {
    if (depth == ColorDepth::TrueColor || fg == bg || nearestColor(fg, depth) != nearestColor(bg, depth)) return fg;
    constexpr Rgb black{0, 0, 0}, white{255, 255, 255};
    return colorDistance(bg, black) > colorDistance(bg, white) ? black : white;
}

} // namespace imlui::terminal
