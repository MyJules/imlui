// Who a key goes to: the focused control, or a Shortcut element on it (imlui.ui.shortcuts). While its focus ring shows
// (after Tab, the arrow keys or focus()), a control keeps the keys it uses itself: Space and Enter, which ImGui's nav
// presses it with, and the ones it takes with take() (a slider's arrows, a dismissible chip's Delete). After a click it
// has the focus without a ring, and a Shortcut on such a key comes first; without one the key is the control's as well.
// Main thread only.
export module imlui.runtime.focus_keys;

import std;

import imgui;
import imlui.runtime.context_key;

export namespace imlui::focus_keys {

/// For the last item, while it has the keyboard focus and isn't disabled: takes `key` when it is its own (see above),
/// from the next frame on also before ImGui's nav. Returns whether a press on this frame is the item's; then ask
/// ImGui::IsKeyPressed().
bool take(ImGuiKey key);
/// Whether a Shortcut element has `key`, without modifiers, on this frame.
[[nodiscard]] bool shortcutHas(ImGuiKey key);
/// The last item does nothing with Space and Enter (a slider): while it has the focus they are the Shortcuts'.
void leaveActivation();
/// After the tree: whether `chord` presses the focused control on the next frame (Space or Enter, its ring shown), so
/// no Shortcut has it.
[[nodiscard]] bool activates(ImGuiKeyChord chord);
/// Who the Shortcuts' routes are asked of ImGui for: one owner, whatever window is current where they are asked.
[[nodiscard]] ImGuiID shortcutOwner();

} // namespace imlui::focus_keys

module :private;

namespace imlui::focus_keys {

namespace {

/// The item that called leaveActivation() last.
struct LeftActivation {
    std::uint64_t context = 0;
    int frame = -1;
    ImGuiID item = 0;
};
LeftActivation leftActivation;

} // namespace

ImGuiID shortcutOwner() {
    static const ImGuiID owner = ImHashStr("##imlui.shortcuts");
    return owner;
}

bool shortcutHas(ImGuiKey key) { return ImGui::TestShortcutRouting(key, shortcutOwner()); }

bool take(ImGuiKey key) {
    const ImGuiID item = ImGui::GetItemID(), owner = ImGui::GetKeyOwner(key);
    const bool own = ImGui::GetCurrentContext()->NavCursorVisible || !shortcutHas(key);
    if (own) ImGui::SetKeyOwner(key, item);
    // One a Shortcut had at the start of the frame, as the ring came with it, stays that one's press.
    return owner == item || (own && owner == imgui::noKeyOwner);
}

void leaveActivation() {
    if (ImGui::IsItemFocused()) leftActivation = {contextKey(), ImGui::GetFrameCount(), ImGui::GetItemID()};
}

bool activates(ImGuiKeyChord chord) {
    if (chord != ImGuiKey_Space && chord != ImGuiKey_Enter && chord != ImGuiKey_KeypadEnter) return false;
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    if (g.NavId == 0 || !g.NavCursorVisible || !g.NavIdIsAlive || (g.NavIdItemFlags & ImGuiItemFlags_Disabled) != 0)
        return false;
    if (leftActivation.item == g.NavId && leftActivation.frame == g.FrameCount &&
        leftActivation.context == contextKey())
        return false;
    // A scrolling view without a control inside is a stop of ImGui's nav too: no control, and it shows no ring.
    return std::ranges::none_of(g.Windows, [&](const ImGuiWindow* w) { return w->ChildId == g.NavId; });
}

} // namespace imlui::focus_keys
