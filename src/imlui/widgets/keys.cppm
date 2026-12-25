// Keys the controls share.
export module imlui.widgets.keys;

import std;

import imgui;
import imlui.runtime.focus_keys;
import imlui.widgets.theme_access;

export namespace imlui::widgets {

/// Whether Delete or Backspace was pressed on the last item while it has the keyboard focus: a dismissible chip's
/// keys (every skin's), its own as imlui.runtime.focus_keys says.
[[nodiscard]] bool dismissKeyPressed();

} // namespace imlui::widgets

module :private;

namespace imlui::widgets {

bool dismissKeyPressed() {
    if (!ImGui::IsItemFocused() || itemDisabled()) return false;
    const bool del = focus_keys::take(ImGuiKey_Delete), backspace = focus_keys::take(ImGuiKey_Backspace);
    return (del && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) ||
           (backspace && ImGui::IsKeyPressed(ImGuiKey_Backspace, false));
}

} // namespace imlui::widgets
