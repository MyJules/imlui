// Whether a popup is open over the current window, kept across a frame: one Escape press closes one popup.
export module imlui.widgets.popup_over;

import std;

import imgui;
import imlui.runtime.owned_windows;

export namespace imlui::widgets {

/// Whether a popup is open over the current window now, or was at the end of the last frame (notePopupOver()).
/// ImGui's keyboard nav closes the top popup on Escape in NewFrame, before the window under it sees the key: a
/// window that closes on Escape (a Dialog, a drawer) checks this, so one press closes one popup. `flags` are
/// ImGui::IsPopupOpen("", flags)'s.
[[nodiscard]] bool popupOver(ImGuiPopupFlags flags);
/// Records whether a popup is open over the current window, for popupOver() on the next frame. Call it after the
/// window's contents, so a menu they opened this frame counts.
void notePopupOver(ImGuiPopupFlags flags);

} // namespace imlui::widgets

module :private;

namespace imlui::widgets {

bool popupOver(ImGuiPopupFlags flags) {
    return ImGui::IsPopupOpen("", flags) || ImGui::GetStateStorage()->GetBool(ImGui::GetID("##popupOver"));
}

void notePopupOver(ImGuiPopupFlags flags) {
    const ImGuiID key = ImGui::GetID("##popupOver");
    ImGui::GetStateStorage()->SetBool(key, ImGui::IsPopupOpen("", flags));
    windows::noteStorage(key);
}

} // namespace imlui::widgets
