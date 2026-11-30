// Flyouts: Fluent's floating surfaces (menus, a combo box's list, a color field's picker, an InfoBar, a readout):
// their background, their popup style and their placement next to an anchor.
export module imlui.skin.fluent.flyout;

import std;

import imgui;
import imlui.skin.fluent.draw;
import imlui.skin.fluent.look;
import imlui.widgets.anchored_popup;
import imlui.widgets.draw;

export namespace imlui::fluent {

/// Draws a flyout's background in [a, b] (a floating surface drawn in a window of its own: a snackbar's InfoBar, a
/// chart's readout): the opaque `flyout` fill and a `flyoutStroke` border of the stroke width. `radius` in pixels.
void drawFlyout(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, const Look& look);

/// A list flyout's padding above its first row and below its last, dp (a menu, a combo box's list).
inline constexpr float flyoutPaddingY = 2.0f;

/// Pushes the style a flyout popup is begun with (before ImGui::BeginPopup or ImGui::BeginMenu): the `flyout` fill
/// (PopupBg), a `flyoutStroke` border (Border) of the stroke width, the overlay radius, `padding` (pixels) as the
/// window padding. Two colors and three style vars; popFlyoutStyle() right after the Begin call.
void pushFlyoutStyle(const Look& look, ImVec2 padding);
void popFlyoutStyle();
/// Positions the next window next to the anchor [a, b] (call right before ImGui::BeginPopup(popupId), in the anchor's
/// window): md::placeAnchoredPopup's placement (below, `gap` pixels away, kept inside the main viewport) and its
/// stored size, the shadow with the overlay radius. Pass the result to md::trackAnchoredPopup() after BeginPopup.
md::AnchoredPopup placeFlyout(const Look& look, const char* popupId, ImVec2 a, ImVec2 b, float minWidth, float gap);
/// Begins a flyout popup anchored to [a, b]: placeFlyout(), at least `minWidth` wide and at most `maxHeight` high, the
/// flyout style with `padding`, ImGui::BeginPopup(popupId, NoMove), md::trackAnchoredPopup(). Returns true while
/// open; then ImGui::EndPopup().
bool beginFlyout(const Look& look, const char* popupId, ImVec2 a, ImVec2 b, float minWidth, float gap, ImVec2 padding,
                 float maxHeight);

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

void drawFlyout(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, const Look& look) {
    const auto& c = look.colors;
    drawControl(dl, a, b, radius, {c.neutralBackground1, c.neutralStroke2, c.neutralStroke2, {}}, strokeWidth(look));
}

void pushFlyoutStyle(const Look& look, ImVec2 padding) {
    ImGui::PushStyleColor(ImGuiCol_PopupBg, look.colors.neutralBackground1.vec4());
    ImGui::PushStyleColor(ImGuiCol_Border, look.colors.neutralStroke2.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, padding);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, overlayRadius(look));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, strokeWidth(look));
}

void popFlyoutStyle() {
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

md::AnchoredPopup placeFlyout(const Look& look, const char* popupId, ImVec2 a, ImVec2 b, float minWidth, float gap) {
    return md::placeAnchoredPopup(popupId, a, b, minWidth, gap, overlayRadius(look));
}

bool beginFlyout(const Look& look, const char* popupId, ImVec2 a, ImVec2 b, float minWidth, float gap, ImVec2 padding,
                 float maxHeight) {
    const md::AnchoredPopup placed = placeFlyout(look, popupId, a, b, minWidth, gap);
    ImGui::SetNextWindowSizeConstraints({minWidth, 0}, {md::hugeExtent, maxHeight});
    pushFlyoutStyle(look, padding);
    const bool open = ImGui::BeginPopup(popupId, ImGuiWindowFlags_NoMove);
    popFlyoutStyle();
    md::trackAnchoredPopup(placed, open);
    return open;
}

} // namespace imlui::fluent
