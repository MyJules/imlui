// Fluent tooltip: Fluent 2's Tooltip. Its default (`normal`) appearance: neutralBackground1 with no visible border
// (Fluent's is transparent) and Tooltip's drop shadow (the `shadow8` values), the control radius (borderRadiusMedium),
// 12dp x 5dp padding (7dp below: Fluent's 11/4/6 plus its 1dp border; and half caption1's leading), caption text
// (bodySmall, Fluent's caption1, 12dp) in neutralForeground1, wrapping at Tooltip's 240dp maximum width. The
// `inverted` appearance is the same tooltip in neutralBackgroundStatic (dark in both themes) with
// neutralForegroundStaticInverted (white) text. When it shows is md::tooltip's: on hover after ImGui's tooltip delay,
// also over a disabled item, never inside an inert scope (an exiting element).
export module imlui.skin.fluent.tooltip;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.theme.fluent_colors;
import imlui.theme.font_scope;
import imlui.theme.typography;
import imlui.runtime.frame_request;
import imlui.widgets.theme_access;

export namespace imlui::fluent {

/// A tooltip for the last item (md::tooltip's parameters), in `appearance`.
void tooltip(const Look& look, std::string_view s, TooltipAppearance appearance);

/// The tooltip's fill and text colors in `appearance`.
struct TooltipColors {
    Color fill, text;
};
[[nodiscard]] TooltipColors tooltipColors(const Colors& c, TooltipAppearance appearance);

/// Tooltip's maximum width, dp (its text wraps inside it).
inline constexpr float tooltipMaxWidth = 240.0f;
/// Tooltip's padding with its border, dp: at the sides, above and below the text. Above and below, Fluent's 5dp and
/// 7dp plus half of caption1's leading (a 16dp line of 12dp text; ImGui's lines are the font size high).
inline constexpr float tooltipPaddingX = 12.0f, tooltipPaddingTop = 7.0f, tooltipPaddingBottom = 9.0f;
/// The tooltip's text style (Fluent's caption1).
inline constexpr TextStyle tooltipStyle = TextStyle::BodySmall;

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

TooltipColors tooltipColors(const Colors& c, TooltipAppearance appearance) {
    if (appearance == TooltipAppearance::Inverted)
        return {c.neutralBackgroundStatic, c.neutralForegroundStaticInverted};
    return {c.neutralBackground1, c.neutralForeground1};
}

void tooltip(const Look& look, std::string_view s, TooltipAppearance appearance) {
    if (md::inertDepth() != 0) return; // inside an exiting element (see md::tooltip)
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) {
        // Hovered but the tooltip delay hasn't passed: keep frames coming until it shows.
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) requestFrameAfter(0.1);
        return;
    }
    const Colors& c = look.colors;
    const TooltipColors colors = tooltipColors(c, appearance);
    const float padX = dp(tooltipPaddingX), top = dp(tooltipPaddingTop), bottom = dp(tooltipPaddingBottom);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, colors.fill.vec4());
    ImGui::PushStyleColor(ImGuiCol_Border, c.transparentStroke.vec4());
    ImGui::PushStyleColor(ImGuiCol_Text, colors.text.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {padX, top});
    // A tooltip window takes the window rounding, but the popup border size.
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, controlRadius(look));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
    {
        // At the element, not the mouse: centered 4dp above it (below without room), Fluent's default positioning
        // ("above", offset 4). Its size: the wrapped text, the padding at the sides, `top` above and `bottom` below.
        const FontScope fs{tooltipStyle};
        const float wrap = dp(tooltipMaxWidth) - 2.0f * padX;
        const ImVec2 text = ImGui::CalcTextSize(s.data(), s.data() + s.size(), false, wrap);
        md::placeTooltip({text.x + 2.0f * padX, text.y + top + bottom}, true, dp(4));
    }
    ImGui::BeginTooltip();
    drawWindowShadow(c.shadow8, controlRadius(look));
    {
        const FontScope fs{tooltipStyle};
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {ImGui::GetStyle().ItemSpacing.x, 0.0f});
        ImGui::PushTextWrapPos(dp(tooltipMaxWidth) - padX); // window-local: the padding is on both sides
        ImGui::TextUnformatted(s.data(), s.data() + s.size());
        ImGui::PopTextWrapPos();
        // The padding below is larger than above: the window padding is the top's.
        ImGui::Dummy({0.0f, std::max(0.0f, bottom - top)});
        ImGui::PopStyleVar();
    }
    ImGui::EndTooltip();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(3);
}

} // namespace imlui::fluent
