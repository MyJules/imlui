// Color: non-linear sRGB color type, blending and hex parsing/formatting.
export module imlui.color;

import std;

import imgui;

export namespace imlui {

/// Non-linear sRGB color, components in [0, 1].
struct Color {
    float r = 0, g = 0, b = 0, a = 1;

    [[nodiscard]] constexpr Color withAlpha(float alpha) const { return {r, g, b, alpha}; }
    [[nodiscard]] ImVec4 vec4() const;
    [[nodiscard]] ImU32 u32() const;
    static Color from(ImVec4 v);
    friend bool operator==(const Color&, const Color&) = default;
};

/// `x` clamped to [0, 1]; NaN reads as 0 (std::clamp would pass it through).
constexpr float clampUnit(float x) { return x >= 0.0f ? (x <= 1.0f ? x : 1.0f) : 0.0f; }

/// `c` with every component clamped to [0, 1] (clampUnit): what a color from outside (a script, an app) becomes
/// before it is used, so infinities and NaN never reach the color math or ImGui.
constexpr Color clampColor(Color c) { return {clampUnit(c.r), clampUnit(c.g), clampUnit(c.b), clampUnit(c.a)}; }

/// Linear interpolation in sRGB space (what Material "state layers" do).
constexpr Color mix(Color a, Color b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}

/// Paints `layer` over `base` at `opacity` (Material state layer).
constexpr Color overlay(Color base, Color layer, float opacity) {
    Color c = mix(base, layer, opacity);
    c.a = base.a;
    return c;
}

/// WCAG 2's relative luminance of an opaque sRGB color (its alpha ignored): 0 (black) to 1 (white).
[[nodiscard]] float relativeLuminance(Color c);
/// WCAG 2's contrast ratio of two opaque colors: 1 (the same luminance) to 21 (black and white).
[[nodiscard]] float contrastRatio(Color a, Color b);

/// Parses "#RGB", "#RGBA", "#RRGGBB" or "#RRGGBBAA". The '#' is required: "face" or "add" is a word (a role name in a
/// color spec), not a color.
std::optional<Color> parseHex(std::string_view s);

/// The opaque color 0xRRGGBB.
[[nodiscard]] constexpr Color colorFromRgb(std::uint32_t rgb) {
    const auto channel = [rgb](int shift) { return static_cast<float>((rgb >> shift) & 0xFFu) / 255.0f; };
    return {channel(16), channel(8), channel(0), 1.0f};
}

/// Formats as "#RRGGBB", or "#RRGGBBAA" when not opaque. Components are clamped to [0, 1] (clampUnit: NaN is 0).
std::string toHex(Color c);

} // namespace imlui

module :private;

namespace imlui {

namespace {

float linearChannel(float c) {
    c = std::clamp(c, 0.0f, 1.0f);
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

} // namespace

float relativeLuminance(Color c) {
    return 0.2126f * linearChannel(c.r) + 0.7152f * linearChannel(c.g) + 0.0722f * linearChannel(c.b);
}

float contrastRatio(Color a, Color b) {
    const float la = relativeLuminance(a), lb = relativeLuminance(b);
    return (std::max(la, lb) + 0.05f) / (std::min(la, lb) + 0.05f);
}

ImVec4 Color::vec4() const { return {r, g, b, a}; }
ImU32 Color::u32() const { return ImGui::ColorConvertFloat4ToU32(vec4()); }
Color Color::from(ImVec4 v) { return {v.x, v.y, v.z, v.w}; }

std::optional<Color> parseHex(std::string_view s) {
    if (s.empty() || s.front() != '#') return std::nullopt;
    s.remove_prefix(1);
    auto nib = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    std::uint32_t v[8]{};
    if (s.size() != 3 && s.size() != 4 && s.size() != 6 && s.size() != 8) return std::nullopt;
    for (std::size_t i = 0; i < s.size(); ++i) {
        int n = nib(s[i]);
        if (n < 0) return std::nullopt;
        v[i] = static_cast<std::uint32_t>(n);
    }
    auto f = [](std::uint32_t x) { return static_cast<float>(x) / 255.0f; };
    if (s.size() <= 4) {
        Color c{f(v[0] * 17), f(v[1] * 17), f(v[2] * 17), 1};
        if (s.size() == 4) c.a = f(v[3] * 17);
        return c;
    }
    Color c{f(v[0] * 16 + v[1]), f(v[2] * 16 + v[3]), f(v[4] * 16 + v[5]), 1};
    if (s.size() == 8) c.a = f(v[6] * 16 + v[7]);
    return c;
}

std::string toHex(Color c) {
    c = clampColor(c);
    auto b = [](float x) { return static_cast<int>(std::lround(x * 255.0f)); };
    char buf[16];
    if (c.a >= 0.999f) std::snprintf(buf, sizeof buf, "#%02X%02X%02X", b(c.r), b(c.g), b(c.b));
    else std::snprintf(buf, sizeof buf, "#%02X%02X%02X%02X", b(c.r), b(c.g), b(c.b), b(c.a));
    return buf;
}

} // namespace imlui
