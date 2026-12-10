// Keyboard navigation for the widgets: the nav-enabled InvisibleButton every clickable control is made of, whether
// its focus indicator shows (each skin draws its own: Skin::focusRing).
export module imlui.widgets.focus;

import std;

import imgui;
import imlui.draw.primitives;
import imlui.widgets.theme_access;

export namespace imlui::widgets {

/// ImGui::InvisibleButton that takes part in keyboard navigation (Tab and the arrows reach it, Space or Enter
/// activates it), without ImGui's own nav rectangle: the control draws its focus indicator itself when focusVisible()
/// (Material: focusRing()). Every skin's clickable controls are made of these.
bool navButton(const char* id, ImVec2 size);
/// Whether the last item has the keyboard nav focus and ImGui shows the nav cursor (after a key press, not after a
/// click), and isn't disabled: a focus indicator shows for keyboard focus only.
[[nodiscard]] bool focusVisible();

} // namespace imlui::widgets

module :private;

namespace imlui::widgets {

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

} // namespace imlui::widgets
