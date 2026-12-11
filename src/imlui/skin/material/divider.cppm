// Material's plain tooltip and divider (horizontal and vertical).
export module imlui.skin.material.divider;

import std;

import imgui;
import imlui.color;
import imlui.runtime.context_key;
import imlui.runtime.frame_request;
import imlui.runtime.layout_box;
import imlui.text.text;
import imlui.theme.dpi;
import imlui.theme.font_scope;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.skin.material.common;
import imlui.text.text_overhang;

export namespace imlui::md {

/// Plain tooltip (inverseSurface) for the last item. None for an empty text, or inside an inert scope
/// (widgets::beginInert: an exiting element).
void tooltip(std::string_view s);
/// 1dp outlineVariant line across `width` (0: the available width).
void divider(float insetStart = 0.0f, float insetEnd = 0.0f, float width = 0.0f);
/// The size of divider() `width` wide.
[[nodiscard]] ImVec2 dividerSize(float width);
/// 1dp outlineVariant line down `height`, inset from the top and the bottom (dp).
void verticalDivider(float insetTop, float insetBottom, float height);
/// The size of verticalDivider() `height` high: 1dp wide.
[[nodiscard]] ImVec2 verticalDividerSize(float height);

} // namespace imlui::md

module :private;

namespace imlui::md {

void tooltip(std::string_view s) {
    // Not inside an inert scope: an exiting element (or one inside it) is going, and its disabled item flag would not
    // stop the hover test, which allows disabled items.
    if (widgets::inertDepth() != 0 || s.empty()) return;
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) {
        // Hovered but the tooltip delay hasn't passed: keep frames coming until it shows.
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) requestFrameAfter(0.1);
        return;
    }
    ImGui::PushStyleColor(ImGuiCol_PopupBg, widgets::scheme().inverseSurface.vec4());
    ImGui::PushStyleColor(ImGuiCol_Text, widgets::scheme().inverseOnSurface.vec4());
    const ImVec2 pad{dp(8), dp(4)};
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, pad);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, dp(widgets::shape().extraSmall));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
    {
        // At the element, not the mouse: centered 4dp above it (below without room), as Material's plain tooltip.
        const ImVec2 text = text::textBlockSize(s, TextStyle::BodySmall);
        widgets::placeTooltip({text.x + 2.0f * pad.x, text.y + 2.0f * pad.y}, true, dp(4));
    }
    ImGui::BeginTooltip();
    text::textBlock(s, TextStyle::BodySmall);
    ImGui::EndTooltip();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

ImVec2 dividerSize(float width) { return {width, dp(1)}; }

void divider(float insetStart, float insetEnd, float width) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = width > 0.0f ? width : layout::availableWidth();
    ImGui::Dummy(dividerSize(w));
    draw::hLine(ImGui::GetWindowDrawList(), p.x + dp(insetStart), p.x + w - dp(insetEnd), p.y,
                widgets::scheme().outlineVariant, dp(1));
}

ImVec2 verticalDividerSize(float height) { return {dp(1), std::max(0.0f, height)}; }

void verticalDivider(float insetTop, float insetBottom, float height) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 size = verticalDividerSize(height);
    ImGui::Dummy(size);
    draw::vLine(ImGui::GetWindowDrawList(), p.x, p.y + dp(insetTop), p.y + size.y - dp(insetBottom),
                widgets::scheme().outlineVariant, dp(1));
}

} // namespace imlui::md
