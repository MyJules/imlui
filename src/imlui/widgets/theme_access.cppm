// The current theme as the Material widgets read it: its scheme and shape scale, colors converted for the draw
// list, and the disabled colors.
//
// Disabled state: widgets detect ImGui::BeginDisabled() through the item
// flags and switch to Material's disabled colors (onSurface @ 12% container,
// @ 38% content) instead of ImGui's global alpha.
export module imlui.widgets.theme_access;

import std;

import imgui;
import imlui.color;
import imlui.theme.scheme;
import imlui.theme.theme;

export namespace imlui::md {

/// Color scheme of the current theme.
[[nodiscard]] const Scheme& scheme();
/// Shape scale of the current theme.
[[nodiscard]] const Theme::Shape& shape();

/// Converts without ImGui's style alpha: disabled colors are explicit.
[[nodiscard]] ImU32 col(Color c);

/// True when the last submitted item is disabled.
[[nodiscard]] bool itemDisabled();
[[nodiscard]] Color disabledContent();
[[nodiscard]] Color disabledContainer();

} // namespace imlui::md

module :private;

namespace imlui::md {

const Scheme& scheme() { return theme().scheme; }
const Theme::Shape& shape() { return theme().shape; }

ImU32 col(Color c) { return ImGui::ColorConvertFloat4ToU32(c.vec4()); }

bool itemDisabled() { return (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) != 0; }
Color disabledContent() { return scheme().onSurface.withAlpha(0.38f); }
Color disabledContainer() { return scheme().onSurface.withAlpha(0.12f); }

} // namespace imlui::md
