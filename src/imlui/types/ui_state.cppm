// UiState: what an element keeps of its UI state over a hot reload when it has an `id` (and `keepUiState`, on by
// default for the built-in types that save one): a ScrollView's scroll position, a ListView's first item in view, a TreeNode's open state, a TabBar's
// selected tab. Plain values, copied from the old element (Element::saveUiState) to the new one (restoreUiState):
// nothing ImGui made for the old element (its windows, its state storage, its layout cache sizes) is handed over,
// so the elements' ImGui IDs, and what owns what they made, stay as they are (imlui.types.carried_ui_states).
export module imlui.types.ui_state;

import std;

import imgui;

export namespace imlui {

struct UiState {
    /// A ScrollView's scroll offset (pixels), when it rendered, and its content's size then: the new view's window
    /// takes it for its first frame, so ImGui doesn't clamp the scroll to the empty content a new window has.
    std::optional<ImVec2> scroll;
    ImVec2 contentSize{0.0f, 0.0f};
    /// A ListView's first item in view (1-based; 0: none, the view shows its own children), and whether it was at the
    /// end of its content (followBottom keeps it there).
    std::int64_t firstVisible = 0;
    float firstVisibleOffset = 0.0f; ///< how far the view's top was past that item's (pixels)
    bool atEnd = false;
    /// A TreeNode's open state, when it rendered.
    std::optional<bool> open;
    /// A TabBar's selected tab (1-based), and its tabs' titles then: another set of tabs drops it.
    std::optional<int> tab;
    std::vector<std::string> tabTitles;
};

} // namespace imlui
