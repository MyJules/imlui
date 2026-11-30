// Keyboard navigation for the widgets: the nav-enabled InvisibleButton every clickable control is made of, whether
// its focus indicator shows, and Material's focus ring.
export module imlui.widgets.focus;

import std;

import imgui;
import imlui.widgets.draw;
import imlui.widgets.theme_access;
import imlui.widgets.tokens;

export namespace imlui::md {

/// ImGui::InvisibleButton that takes part in keyboard navigation (Tab and the arrows reach it, Space or Enter
/// activates it), without ImGui's own nav rectangle: the control draws its focus indicator itself when focusVisible()
/// (Material: focusRing()). Every skin's clickable controls are made of these.
bool navButton(const char* id, ImVec2 size);
/// Whether the last item has the keyboard nav focus and ImGui shows the nav cursor (after a key press, not after a
/// click), and isn't disabled: a focus indicator shows for keyboard focus only.
[[nodiscard]] bool focusVisible();
/// Material 3's focus indicator around the control [a, b] whose corner radius is `radius` (pixels): a ring in
/// `secondary`, focusRingWidth() wide (3dp), focusRingOffset() outside the control (2dp); none when the width is 0.
/// `corners`: the rounded ones (a segment of a segmented button).
void focusRing(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, ImDrawFlags corners = ImDrawFlags_RoundCornersAll);

} // namespace imlui::md

module :private;

namespace imlui::md {

bool navButton(const char* id, ImVec2 size) {
    ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4{0, 0, 0, 0});
    const bool clicked = ImGui::InvisibleButton(id, size, ImGuiButtonFlags_EnableNav);
    ImGui::PopStyleColor();
    return clicked;
}

bool focusVisible() {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    return g.NavCursorVisible && g.NavId != 0 && g.NavId == ImGui::GetItemID() && !itemDisabled();
}

void focusRing(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, ImDrawFlags corners) {
    const float thickness = focusRingWidth(), off = focusRingOffset();
    if (thickness <= 0.0f) return;
    const float out = off + thickness;
    strokeRoundRect(dl, {a.x - out, a.y - out}, {b.x + out, b.y + out}, radius + out, scheme().secondary, thickness,
                    corners);
}

} // namespace imlui::md
