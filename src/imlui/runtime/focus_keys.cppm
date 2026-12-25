// Who a key goes to: the focused control, or a Shortcut element on it (imlui.ui.shortcuts). While its focus ring shows
// (after Tab, the arrow keys or focus()), a control keeps the keys it uses itself: Space and Enter, which ImGui's nav
// presses it with, and the ones it takes with take() (a slider's arrows, a dismissible chip's Delete). After a click it
// has the focus without a ring, and a Shortcut on such a key comes first; without one the key is the control's as well.
// A key with modifiers (a table's Ctrl+A) is asked for with takeChord(): the key alone and with others stays free.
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
/// For `item`, a control with the keyboard focus that isn't disabled: takes `chord` when it is its own (see above),
/// from the next frame on. Returns whether a press on this frame is the item's; then ask ImGui::IsKeyChordPressed()
/// with it.
bool takeChord(ImGuiKeyChord chord, ImGuiID item);
/// Whether a Shortcut element has `chord` (these modifiers, none for a key alone) on this frame.
[[nodiscard]] bool shortcutHas(ImGuiKeyChord chord);
/// The last item does nothing with Space and Enter (a slider): while it has the focus they are the Shortcuts'.
void leaveActivation();
/// The last item reads the modifiers `mods` when Space or Enter presses it (a table's row, as a click): while it has
/// the focus those keys with them are its own too.
void activateWith(ImGuiKeyChord mods);
/// After the tree: whether `chord` presses the focused control on the next frame (Space or Enter, its ring shown), so
/// no Shortcut has it.
[[nodiscard]] bool activates(ImGuiKeyChord chord);
/// After the tree, once the Shortcuts' routes are asked for: whether something else has `chord` on the next frame (a
/// focused control, a text field being typed in), so no Shortcut gets it.
[[nodiscard]] bool takenFromShortcuts(ImGuiKeyChord chord);
/// Who the Shortcuts' routes are asked of ImGui for: one owner, whatever window is current where they are asked.
[[nodiscard]] ImGuiID shortcutOwner();

} // namespace imlui::focus_keys

module :private;

namespace imlui::focus_keys {

namespace {

/// What the focused item said last of Space and Enter: leaveActivation() or activateWith().
struct Activation {
    std::uint64_t context = 0;
    int frame = -1;
    ImGuiID item = 0;
    bool leaves = false;
    ImGuiKeyChord mods = 0;
};
Activation activation;

} // namespace

ImGuiID shortcutOwner() {
    static const ImGuiID owner = ImHashStr("##imlui.shortcuts");
    return owner;
}

bool shortcutHas(ImGuiKeyChord chord) { return ImGui::TestShortcutRouting(chord, shortcutOwner()); }

bool take(ImGuiKey key) {
    const ImGuiID item = ImGui::GetItemID(), owner = ImGui::GetKeyOwner(key);
    const bool own = ImGui::GetCurrentContext()->NavCursorVisible || !shortcutHas(key);
    if (own) ImGui::SetKeyOwner(key, item);
    // One a Shortcut had at the start of the frame, as the ring came with it, stays that one's press.
    return owner == item || (own && owner == imgui::noKeyOwner);
}

bool takeChord(ImGuiKeyChord chord, ImGuiID item) {
    // Before the Shortcuts' route, which is a global one.
    if (ImGui::GetCurrentContext()->NavCursorVisible)
        ImGui::SetShortcutRouting(chord, ImGuiInputFlags_RouteGlobal | ImGuiInputFlags_RouteOverFocused, item);
    return !shortcutHas(chord); // one a Shortcut has on this frame, as the ring came with it, stays that one's press
}

void leaveActivation() {
    if (ImGui::IsItemFocused())
        activation = {
            .context = contextKey(), .frame = ImGui::GetFrameCount(), .item = ImGui::GetItemID(), .leaves = true};
}

void activateWith(ImGuiKeyChord mods) {
    if (ImGui::IsItemFocused())
        activation = {
            .context = contextKey(), .frame = ImGui::GetFrameCount(), .item = ImGui::GetItemID(), .mods = mods};
}

bool activates(ImGuiKeyChord chord) {
    const ImGuiKeyChord mods = chord & ImGuiMod_Mask_, key = chord & ~ImGuiMod_Mask_;
    if (key != ImGuiKey_Space && key != ImGuiKey_Enter && key != ImGuiKey_KeypadEnter) return false;
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    if (g.NavId == 0 || !g.NavCursorVisible || !g.NavIdIsAlive || (g.NavIdItemFlags & ImGuiItemFlags_Disabled) != 0)
        return false;
    const bool said =
        activation.item == g.NavId && activation.frame == g.FrameCount && activation.context == contextKey();
    if (said ? activation.leaves || (mods & ~activation.mods) != 0 : mods != 0) return false;
    // A scrolling view without a control inside is a stop of ImGui's nav too: no control, and it shows no ring.
    return std::ranges::none_of(g.Windows, [&](const ImGuiWindow* w) { return w->ChildId == g.NavId; });
}

bool takenFromShortcuts(ImGuiKeyChord chord) {
    const auto others = [](ImGuiID owner) { return owner != imgui::noKeyOwner && owner != shortcutOwner(); };
    const auto key = static_cast<ImGuiKey>(chord & ~ImGuiMod_Mask_);
    return others(ImGui::GetShortcutRoutingData(chord)->RoutingNext) ||
           others(ImGui::GetKeyOwnerData(ImGui::GetCurrentContext(), key)->OwnerNext);
}

} // namespace imlui::focus_keys
