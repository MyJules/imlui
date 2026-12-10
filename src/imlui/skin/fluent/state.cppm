// A Fluent control's item state (hover, pressed, disabled, keyboard focus) and the nav-enabled button it is made of.
export module imlui.skin.fluent.state;

import std;

import imgui;
import imlui.widgets.focus;
import imlui.widgets.theme_access;

export namespace imlui::fluent {

/// A control's visual state, in the order Fluent resolves it: disabled wins, then pressed, then hover.
enum class State { Rest, Hover, Pressed, Disabled };

/// The last submitted item's state.
struct ItemState {
    ImGuiID id = 0;
    bool hovered = false;
    bool pressed = false;  ///< held (ImGui::IsItemActive)
    bool disabled = false; ///< inside BeginDisabled (widgets::itemDisabled)
    bool focused = false;  ///< keyboard focus with the focus rectangle showing (focusVisible())
};

/// The last item's state (call right after its InvisibleButton).
[[nodiscard]] ItemState itemState();
/// Disabled, else pressed, else hover, else rest.
[[nodiscard]] State stateOf(const ItemState& item);
/// Whether the last item has the keyboard nav focus and ImGui shows the nav cursor (after a key press, not after a
/// click): Fluent shows the focus rectangle for keyboard focus only.
[[nodiscard]] bool focusVisible();
/// ImGui::InvisibleButton that takes part in keyboard navigation (Tab, arrows, Space/Enter activate it), without
/// ImGui's own nav rectangle: draw drawFocusRect() when itemState().focused.
bool invisibleButton(const char* id, ImVec2 size);

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

ItemState itemState() {
    return {.id = ImGui::GetItemID(),
            .hovered = ImGui::IsItemHovered(),
            .pressed = ImGui::IsItemActive(),
            .disabled = widgets::itemDisabled(),
            .focused = focusVisible()};
}

State stateOf(const ItemState& item) {
    if (item.disabled) return State::Disabled;
    if (item.pressed) return State::Pressed;
    if (item.hovered) return State::Hover;
    return State::Rest;
}

bool focusVisible() { return widgets::focusVisible(); }

bool invisibleButton(const char* id, ImVec2 size) { return widgets::navButton(id, size); }

} // namespace imlui::fluent
