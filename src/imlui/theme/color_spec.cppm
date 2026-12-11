// Color specs: the strings scripts name a color with. A role of the theme's scheme ("primary"), a hex color
// ("#ff0000", the '#' required) or a role with an alpha ("onSurface/0.6"). resolveColor(spec) resolves one against the
// theme in effect; the scheme-given forms (resolveColor(spec, scheme), colorSpecProblem) are
// imlui.theme.scheme_color's, re-exported here, which the theme layer below this module uses itself.
export module imlui.theme.color_spec;

import std;

export import imlui.theme.scheme_color;
import imlui.color;
import imlui.theme.theme;

export namespace imlui {

/// resolveColor(spec, scheme) with the roles of the theme in effect.
[[nodiscard]] std::optional<Color> resolveColor(std::string_view spec);

} // namespace imlui

module :private;

namespace imlui {

std::optional<Color> resolveColor(std::string_view spec) { return resolveColor(spec, theme().scheme); }

} // namespace imlui
