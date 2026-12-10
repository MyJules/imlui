// Keys the controls share.
export module imlui.widgets.keys;

import std;

import imgui;
import imlui.widgets.theme_access;

export namespace imlui::widgets {

/// Whether Delete or Backspace was pressed on the last item while it has the keyboard focus: a dismissible chip's
/// keys (every skin's).
[[nodiscard]] bool dismissKeyPressed();

} // namespace imlui::widgets

module :private;

namespace imlui::widgets {

bool dismissKeyPressed() {
    return ImGui::IsItemFocused() && !itemDisabled() &&
           (ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false));
}

} // namespace imlui::widgets
