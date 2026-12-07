// Presses an item leaves to an element around it. Selectable text takes the press on it (to select from there, and so
// that ImGui doesn't move the window), but a click on the text of a clickable Card means the card: the text yields the
// press on its frame, and the innermost element around it that asks for presses (a common `onClicked`, `pressed`:
// imlui.ui.pointer_props) takes it. The text then watches, and takes it back once the pointer is dragged,
// unless the element is dragged itself (`dragValue`: imlui.ui.drag_drop), which keeps it.
// Main thread only.
export module imlui.runtime.press_yield;

import std;

import imgui;
import imlui.runtime.context_key;

export namespace imlui::press {

/// `item` took the press that started on this frame and leaves it to an element around it.
void yield(ImGuiID item);
/// Whether `item` (not 0) yielded a press on this frame.
[[nodiscard]] bool yielded(ImGuiID item);
/// The press yielded on this frame, if one was, isn't given back.
void keep();
/// Whether the last press `item` yielded isn't given back.
[[nodiscard]] bool kept(ImGuiID item);

} // namespace imlui::press

module :private;

namespace imlui::press {

namespace {

struct Yield {
    std::uint64_t context = 0;
    int frame = -1;
    ImGuiID item = 0;
    bool kept = false;
};
Yield last;

} // namespace

void yield(ImGuiID item) { last = {contextKey(), ImGui::GetFrameCount(), item, false}; }

bool yielded(ImGuiID item) {
    return item != 0 && last.item == item && last.frame == ImGui::GetFrameCount() && last.context == contextKey();
}

void keep() {
    if (yielded(last.item)) last.kept = true;
}

bool kept(ImGuiID item) { return last.kept && last.item == item && last.context == contextKey(); }

} // namespace imlui::press
