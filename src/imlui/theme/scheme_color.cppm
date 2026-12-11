// Color specs against a given scheme: the strings scripts name a color with (a role of the scheme, "primary"; a hex
// color, "#ff0000", the '#' required; a role with an alpha, "onSurface/0.6"), resolved against the scheme the caller
// passes. Apart from imlui.theme.color_spec, which resolves against the theme in effect and so imports the theme: the
// theme layer itself (imlui.theme.theme: a design's color tokens, checked and resolved when a theme is applied) and
// imlui.theme.skin_tokens use these.
export module imlui.theme.scheme_color;

import std;

import imlui.color;
import imlui.theme.scheme;

export namespace imlui {

/// Resolves a color spec against `scheme`: a role name ("primary"), a hex string ("#ff0000", the '#' required) or a
/// role with alpha ("onSurface/0.6", the alpha a number in 0..1). nullopt when the spec is none of these (an unknown
/// role, bad hex, an alpha that isn't a number in 0..1). A spec without '#' is always a role: "face" is an unknown
/// role, not a color.
[[nodiscard]] std::optional<Color> resolveColor(std::string_view spec, const Scheme& scheme);

/// Why a spec has no color, for an error message: "unknown role 'pirmary'", "bad hex color '#12'", "bad alpha in
/// 'primary/2' (a number in 0..1)", ... A word made of hex digits gets a hint ("unknown role 'face' (a hex color needs
/// its '#': '#face')"). Empty when the spec is a color.
[[nodiscard]] std::string colorSpecProblem(std::string_view spec);

} // namespace imlui

module :private;

namespace imlui {

std::optional<Color> resolveColor(std::string_view spec, const Scheme& scheme) {
    if (spec.empty()) return std::nullopt;
    if (spec.front() == '#') return parseHex(spec);
    if (auto slash = spec.find('/'); slash != std::string_view::npos) {
        // "role/alpha": the whole rest must be a number in 0..1 ("onSurface/O.6" or "primary/2" is no color).
        const std::string_view text = spec.substr(slash + 1);
        float alpha = 0.0f;
        const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), alpha);
        if (ec != std::errc{} || end != text.data() + text.size() || !(alpha >= 0.0f && alpha <= 1.0f))
            return std::nullopt;
        const Color* c = findRole(scheme, spec.substr(0, slash));
        return c ? std::optional{c->withAlpha(alpha)} : std::nullopt;
    }
    if (const Color* c = findRole(scheme, spec)) return *c;
    return std::nullopt; // an unknown role (hex needs its '#')
}

std::string colorSpecProblem(std::string_view spec) {
    if (resolveColor(spec, Scheme{})) return {};
    if (spec.empty()) return "an empty color spec";
    const std::string quoted = "'" + std::string{spec} + "'";
    if (spec.front() == '#') return "bad hex color " + quoted + " (#RGB, #RGBA, #RRGGBB or #RRGGBBAA)";
    const std::string_view role = spec.substr(0, spec.find('/'));
    if (!findRole(Scheme{}, role)) {
        std::string problem = "unknown role '" + std::string{role} + "'";
        if (role.size() == spec.size() && parseHex("#" + std::string{spec}))
            problem += " (a hex color needs its '#': '#" + std::string{spec} + "')";
        return problem;
    }
    return "bad alpha in " + quoted + " (a number in 0..1)";
}

} // namespace imlui
