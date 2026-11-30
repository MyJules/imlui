// Flyouts: Fluent's floating surfaces (menus, a combo box's list, a color field's picker, a toast, a readout): their
// background, their popup style and their placement next to an anchor.
//
// Fluent 2's popover surfaces (MenuPopover, the Listbox of a Combobox, PopoverSurface) are neutralBackground1 with
// borderRadiusMedium corners (controlRadius) and a 1px transparentStroke border, so no visible edge: a shadow lifts
// them (shadow16 for a menu or a list, shadow8 for a small surface like a tooltip or a toast). The popups draw their
// shadow from inside their own window (drawWindowShadow), the current frame's rect.
export module imlui.skin.fluent.flyout;

import std;

import imgui;
import imlui.skin.fluent.look;
import imlui.skin.fluent.shadow;
import imlui.theme.fluent_colors;
import imlui.widgets.anchored_popup;
import imlui.widgets.draw;

export namespace imlui::fluent {

/// Draws a small floating surface in [a, b] (one drawn in a window of its own, or over everything: a toast, a chart's
/// readout, a slider's value): `shadow8` and the opaque neutralBackground1 fill, no border. `radius` in pixels.
void drawFlyout(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, const Look& look);

/// A list flyout's padding above its first row and below its last, dp (a combo box's list).
inline constexpr float flyoutPaddingY = 2.0f;

/// Pushes the style a flyout popup is begun with (before ImGui::BeginPopup or ImGui::BeginMenu): the
/// neutralBackground1 fill (PopupBg), no border (Fluent's is transparent), the control radius (borderRadiusMedium),
/// `padding` (pixels) as the window padding. Two colors and three style vars; popFlyoutStyle() right after the Begin
/// call, then drawFlyoutShadow() inside the popup.
void pushFlyoutStyle(const Look& look, ImVec2 padding);
void popFlyoutStyle();
/// Draws a flyout popup's shadow (`shadow16`) around the current window, from inside it (call right after the
/// popup began).
void drawFlyoutShadow(const Look& look);
/// Positions the next window next to the anchor [a, b] (call right before ImGui::BeginPopup(popupId), in the anchor's
/// window): md::placeAnchoredPopup's placement (below, `gap` pixels away, kept inside the main viewport) and its
/// stored size, without md's shadow (the popup draws its own). Pass the result to md::trackAnchoredPopup() after
/// BeginPopup.
md::AnchoredPopup placeFlyout(const Look& look, const char* popupId, ImVec2 a, ImVec2 b, float minWidth, float gap);
/// Begins a flyout popup anchored to [a, b]: placeFlyout(), at least `minWidth` wide and at most `maxHeight` high, the
/// flyout style with `padding`, ImGui::BeginPopup(popupId, NoMove), md::trackAnchoredPopup(), its shadow. Returns true
/// while open; then ImGui::EndPopup().
bool beginFlyout(const Look& look, const char* popupId, ImVec2 a, ImVec2 b, float minWidth, float gap, ImVec2 padding,
                 float maxHeight);

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

void drawFlyout(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, const Look& look) {
    drawShadow(dl, a, b, radius, look.colors.shadow8);
    md::fillRoundRect(dl, a, b, radius, look.colors.neutralBackground1);
}

void pushFlyoutStyle(const Look& look, ImVec2 padding) {
    ImGui::PushStyleColor(ImGuiCol_PopupBg, look.colors.neutralBackground1.vec4());
    ImGui::PushStyleColor(ImGuiCol_Border, look.colors.transparentStroke.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, padding);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, controlRadius(look));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
}

void popFlyoutStyle() {
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

void drawFlyoutShadow(const Look& look) { drawWindowShadow(look.colors.shadow16, controlRadius(look)); }

md::AnchoredPopup placeFlyout(const Look&, const char* popupId, ImVec2 a, ImVec2 b, float minWidth, float gap) {
    return md::placeAnchoredPopup(popupId, a, b, minWidth, gap, md::noPopupShadow);
}

bool beginFlyout(const Look& look, const char* popupId, ImVec2 a, ImVec2 b, float minWidth, float gap, ImVec2 padding,
                 float maxHeight) {
    const md::AnchoredPopup placed = placeFlyout(look, popupId, a, b, minWidth, gap);
    ImGui::SetNextWindowSizeConstraints({minWidth, 0}, {md::hugeExtent, maxHeight});
    pushFlyoutStyle(look, padding);
    const bool open = ImGui::BeginPopup(popupId, ImGuiWindowFlags_NoMove);
    popFlyoutStyle();
    md::trackAnchoredPopup(placed, open);
    if (open) drawFlyoutShadow(look);
    return open;
}

} // namespace imlui::fluent
