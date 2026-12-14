// An element that takes the keys itself: a list whose script keeps the current row, so that one of 50,000 rows is as
// easy to reach as the next one, and the whole list is one Tab stop. Internal, for the DSL's own parts (the file picker
// of the filedialogs feature): a visual element with a common `onClicked` and `__onKey = function(self, key) ... end`.
//
// While it has the keyboard focus (focus(), Tab, a click on it), `key` is "Up", "Down", "Left", "Right", "PageUp",
// "PageDown", "Home", "End", "Enter", "Space", "Backspace", "Delete" or "Insert", again as it repeats, or a character
// typed. The keyboard navigation doesn't see those keys; Tab and Escape stay its own. What is inside can't be focused,
// and a `selected` ListItem inside looks focused while the element is. Characters come in a terminal only: a window
// sends them while a text field is edited.
export module imlui.ui.key_pane;

import std;

import imgui;
import imlui.lua.node;
import imlui.lua.value;
import imlui.runtime.frame_request;
import imlui.widgets.focus;

export namespace imlui::key_pane {

/// Around the render of such an element (Renderer::renderElement), inside its ID scope.
class Scope {
public:
    Scope();
    ~Scope();
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
    Scope(Scope&&) = delete;
    Scope& operator=(Scope&&) = delete;

private:
    bool m_outer;
};

/// Around a ListItem: a `selected` one in a focused pane looks focused (widgets::focusVisible()).
class RowScope {
public:
    explicit RowScope(bool selected);
    ~RowScope();
    RowScope(const RowScope&) = delete;
    RowScope& operator=(const RowScope&) = delete;
    RowScope(RowScope&&) = delete;
    RowScope& operator=(RowScope&&) = delete;
};

/// The ID of an element's press item (PointerProps::trackPress), in the element's ID scope.
[[nodiscard]] ImGuiID pressItem();

/// After the press item: gives the keys to `__onKey` while the item has the focus.
void sendKeys(const luaui::Node& node);

} // namespace imlui::key_pane

module :private;

namespace imlui::key_pane {

namespace {

bool paneFocused = false; ///< in the innermost Scope

constexpr std::array<std::pair<ImGuiKey, std::string_view>, 14> paneKeys{{{ImGuiKey_UpArrow, "Up"},
                                                                          {ImGuiKey_DownArrow, "Down"},
                                                                          {ImGuiKey_LeftArrow, "Left"},
                                                                          {ImGuiKey_RightArrow, "Right"},
                                                                          {ImGuiKey_PageUp, "PageUp"},
                                                                          {ImGuiKey_PageDown, "PageDown"},
                                                                          {ImGuiKey_Home, "Home"},
                                                                          {ImGuiKey_End, "End"},
                                                                          {ImGuiKey_Enter, "Enter"},
                                                                          {ImGuiKey_KeypadEnter, "Enter"},
                                                                          {ImGuiKey_Space, "Space"},
                                                                          {ImGuiKey_Backspace, "Backspace"},
                                                                          {ImGuiKey_Delete, "Delete"},
                                                                          {ImGuiKey_Insert, "Insert"}}};

bool hasFocus(ImGuiID item) {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    return g.NavId == item && g.NavWindow == g.CurrentWindow;
}

} // namespace

ImGuiID pressItem() { return ImGui::GetID("##imlui.press"); }

Scope::Scope() : m_outer{std::exchange(paneFocused, hasFocus(pressItem()))} {
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
}
Scope::~Scope() {
    ImGui::PopItemFlag();
    paneFocused = m_outer;
}

RowScope::RowScope(bool selected) { widgets::setFocusShown(selected && paneFocused); }
RowScope::~RowScope() { widgets::setFocusShown(false); }

void sendKeys(const luaui::Node& node) {
    const ImGuiID item = pressItem();
    ImGuiContext& g = *ImGui::GetCurrentContext();
    if (!hasFocus(item) || (g.CurrentItemFlags & ImGuiItemFlags_Disabled) != 0) return;
    // On the frame the focus came with the press, the keyboard navigation had the key first, and would leave with it.
    if (g.NavMoveSubmitted && (g.NavMoveFlags & ImGuiNavMoveFlags_IsTabbing) == 0) ImGui::NavMoveRequestCancel();
    const ImGuiIO& io = ImGui::GetIO();
    std::vector<std::string> keys;
    for (const auto& [key, name] : paneKeys) {
        ImGui::SetKeyOwner(key, item); // from the next frame on it isn't keyboard navigation's
        if (!io.KeyCtrl && !io.KeyAlt && !io.KeySuper && ImGui::IsKeyPressed(key, ImGuiInputFlags_Repeat, item))
            keys.emplace_back(name);
    }
    if (!io.KeyCtrl && !io.KeySuper) {
        for (const ImWchar c : io.InputQueueCharacters) {
            if (c <= ' ' || c == 0x7f) continue; // a space is the key Space
            std::array<char, 5> utf8{};
            ImTextCharToUtf8(utf8.data(), c);
            keys.emplace_back(utf8.data());
        }
    }
    for (const std::string& key : keys)
        node.emit("__onKey", {luaui::Value{key}});
    if (!keys.empty()) requestFrame();
}

} // namespace imlui::key_pane
