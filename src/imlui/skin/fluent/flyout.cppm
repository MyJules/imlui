// Flyouts: Fluent's floating surfaces (menus, a combo box's list, a color field's picker, a toast, a readout): their
// background, their popup style and their placement next to an anchor.
//
// Fluent 2's popover surfaces (MenuPopover, the Listbox of a Combobox, PopoverSurface) are neutralBackground1 with
// borderRadiusMedium corners (controlRadius) and a 1px transparentStroke border, so no visible edge: a shadow lifts
// them (shadow16 for a menu or a list, shadow8 for a small surface like a tooltip or a toast). The popups draw their
// shadow from inside their own window (drawWindowShadow), the current frame's rect. A popup enters as v9's
// MenuSurfaceMotion / PopoverSurfaceMotion: a fade and a 10px slide from its anchor's side over durationSlower along
// curveDecelerateMid (imlui.skin.fluent.motion); it closes at once.
export module imlui.skin.fluent.flyout;

import std;

import imgui;
import imlui.runtime.owned_windows;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.look;
import imlui.skin.fluent.motion;
import imlui.skin.fluent.shadow;
import imlui.theme.dpi;
import imlui.widgets.anchored_popup;
import imlui.draw.primitives;

export namespace imlui::fluent {

/// Draws a small floating surface in [a, b] (one drawn in a window of its own, or over everything: a toast, a chart's
/// readout, a slider's value): `shadow8` and the opaque neutralBackground1 fill, no border. `radius` in pixels.
void drawFlyout(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, const Look& look);

/// A list flyout's padding above its first row and below its last, dp (a combo box's list).
inline constexpr float flyoutPaddingY = 2.0f;

/// Pushes the style a flyout popup is begun with (before ImGui::BeginPopup or ImGui::BeginMenu): the
/// neutralBackground1 fill (PopupBg), no border (Fluent's is transparent), the control radius (borderRadiusMedium),
/// `padding` (pixels) as the window padding. Two colors and three style vars; popFlyoutStyle() right after the Begin
/// call, then beginFlyoutSurface() inside the popup.
void pushFlyoutStyle(const Look& look, ImVec2 padding);
void popFlyoutStyle();
/// Begins a flyout popup's surface (call right after the popup began, before its content): its shadow (`shadow16`)
/// around the current window, from inside it, and its enter motion (beginSurfaceMotion(): a fade and a slide from the
/// side of its anchor [a, b]). endFlyoutSurface() before the popup ends.
void beginFlyoutSurface(const Look& look, ImVec2 a, ImVec2 b);
void endFlyoutSurface();
/// Positions the next window next to the anchor [a, b] (call right before ImGui::BeginPopup(popupId), in the anchor's
/// window): widgets::placeAnchoredPopup's placement (below, `gap` pixels away, kept inside the main viewport) and its
/// stored size, without md's shadow (the popup draws its own). Pass the result to widgets::trackAnchoredPopup() after
/// BeginPopup.
widgets::AnchoredPopup placeFlyout(const Look& look, const char* popupId, ImVec2 a, ImVec2 b, float minWidth,
                                   float gap);
/// Begins a flyout popup anchored to [a, b]: placeFlyout(), at least `minWidth` wide and at most `maxHeight` high, the
/// flyout style with `padding`, ImGui::BeginPopup(popupId, NoMove), widgets::trackAnchoredPopup(),
/// beginFlyoutSurface(). Returns true while open; then endFlyout().
bool beginFlyout(const Look& look, const char* popupId, ImVec2 a, ImVec2 b, float minWidth, float gap, ImVec2 padding,
                 float maxHeight);
/// Ends a flyout begun by beginFlyout(): endFlyoutSurface(), ImGui::EndPopup().
void endFlyout();

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

void drawFlyout(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, const Look& look) {
    drawShadow(dl, a, b, radius, look.colors.shadow8);
    draw::fillRoundRect(dl, a, b, radius, look.colors.neutralBackground1);
    draw::strokeRoundRect(dl, a, b, radius, look.colors.transparentStroke, surfaceOutline(look));
}

void pushFlyoutStyle(const Look& look, ImVec2 padding) {
    ImGui::PushStyleColor(ImGuiCol_PopupBg, look.colors.neutralBackground1.vec4());
    ImGui::PushStyleColor(ImGuiCol_Border, look.colors.transparentStroke.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, padding);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, controlRadius(look));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, surfaceOutline(look));
}

void popFlyoutStyle() {
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

void beginFlyoutSurface(const Look& look, ImVec2 a, ImVec2 b) {
    const ImVec2 min = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    beginSurfaceMotion(
        {.seconds = motion::durationSlower,
         .curve = motion::curveDecelerateMid,
         .offset = flyoutSlideOffset(min, {min.x + size.x, min.y + size.y}, a, b, dp(motion::flyoutSlide)),
         .scale = 1.0f});
    drawWindowShadow(look.colors.shadow16, controlRadius(look));
}

void endFlyoutSurface() { endSurfaceMotion(); }

widgets::AnchoredPopup placeFlyout(const Look&, const char* popupId, ImVec2 a, ImVec2 b, float minWidth, float gap) {
    return widgets::placeAnchoredPopup(popupId, a, b, minWidth, gap, widgets::noPopupShadow);
}

bool beginFlyout(const Look& look, const char* popupId, ImVec2 a, ImVec2 b, float minWidth, float gap, ImVec2 padding,
                 float maxHeight) {
    const widgets::AnchoredPopup placed = placeFlyout(look, popupId, a, b, minWidth, gap);
    ImGui::SetNextWindowSizeConstraints({minWidth, 0}, {draw::hugeExtent, maxHeight});
    pushFlyoutStyle(look, padding);
    const bool open = ImGui::BeginPopup(popupId, ImGuiWindowFlags_NoMove);
    if (open) windows::note(); // the popup's window, the element's
    popFlyoutStyle();
    widgets::trackAnchoredPopup(placed, open);
    if (open) beginFlyoutSurface(look, a, b);
    return open;
}

void endFlyout() {
    endFlyoutSurface();
    ImGui::EndPopup();
}

} // namespace imlui::fluent
