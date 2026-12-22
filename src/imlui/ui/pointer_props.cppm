// The common pointer props of an element (`hovered`, `onHoveredChanged`, `pressed`, `onPressedChanged`, a common
// `onClicked`): which element a press of the primary pointer button goes to, and the state each element asks for.
// The Renderer keeps one PointerProps and calls it right after an element's group ends (Renderer::renderElement), so
// "the last item" below is that group.
export module imlui.ui.pointer_props;

import std;

import lua;
import imgui;
import imlui.runtime.context_key;
import imlui.theme.dpi;
import imlui.skin.registry;
import imlui.widgets.focus;
import imlui.widgets.theme_access;
import imlui.lua.node;
import imlui.lua.value;
import imlui.runtime.frame_request;
import imlui.runtime.press_yield;
import imlui.ui.key_pane;
import imlui.ui.tracked_states;

export namespace imlui {

class PointerProps {
public:
    /// Keeps `hovered` (and calls `onHoveredChanged(self, hovered)`, at the end of the frame: deliver()) for the
    /// element whose group was just ended; `key` its elementId().
    void trackHover(const luaui::Node& node, std::uint64_t key);
    /// After the frame's tree and overlays: writes the `hovered` changes trackHover() saw, and the `pressed` falls of
    /// elements in two places trackPress() kept, and calls their handlers.
    void deliver(lua::State* state);
    /// On a frame the primary pointer button went down: the element whose group was just ended takes the press when
    /// an item inside it was activated by it and no element inside took it first (the innermost one does).
    void notePress(std::uint64_t key);
    /// The pointer props of the element whose group was just ended: its press item (over its rect, after its
    /// children: an item inside that is hovered or active keeps the pointer), `pressed` and `onPressedChanged`
    /// when `pressed` (asked for), and a common `onClicked(self, x, y)` when `clicks`. Returns the press item when it
    /// has the keyboard focus with the focus ring shown (the element's tooltip shows then), else 0.
    ImGuiID trackPress(const luaui::Node& node, std::uint64_t key, bool pressed, bool clicks);
    /// At the root's render: an element left `pressed` that wasn't rendered on the last frame (hidden, removed) is
    /// released, `pressed = false` and `onPressedChanged(self, false)`, as no render will release it. (One in two
    /// places released on the last frame is false already: forgotten.)
    void releaseUnseenPress(lua::State* state);
    /// Forgets the held element without writing anything (unrefs its table when it belongs to `state`).
    void dropHeld(lua::State* state);
    /// The element (elementId()) whose `pressed` trackPress() last set true, until it is forgotten (Held); 0: none.
    [[nodiscard]] std::uint64_t heldKey() const { return m_held.key; }

    /// Whether the press that is under way went to element `key` and still holds: the button is down, and the item that
    /// took it is active from the pointer (a touch drag a scroll view takes ends that).
    [[nodiscard]] bool holds(std::uint64_t key) const;

    /// The tracked states' size, for the cache registry (the Renderer's "renderer.tracked").
    [[nodiscard]] TrackedStates::Size trackedSize() const { return m_hover.size() + m_pressed.size(); }

private:
    /// The element the last press of the primary pointer button went to (notePress, trackPress), and the ImGui item
    /// that holds it: the element is pressed while that item is active from the pointer and the button is down.
    struct Press {
        std::uint64_t context = 0; ///< the ImGui context's key (contextKey())
        int frame = -1;            ///< the frame the button went down on
        std::uint64_t key = 0;     ///< the element (elementId()), 0: none
        ImGuiID item = 0;
    };

    /// The element whose `pressed` trackPress() last set true, until it sets it false (one in two places: until
    /// releaseUnseenPress() on the next frame): a registry reference to its table in `state`, and the last frame it
    /// was pressed on (releaseUnseenPress()).
    struct Held {
        lua::State* state = nullptr;
        int ref = 0;
        std::uint64_t key = 0; ///< 0: none
        int seen = -1;
    };

    TrackedStates m_hover;
    TrackedStates m_pressed;
    Press m_press;
    Held m_held;
};

} // namespace imlui

module :private;

namespace imlui {

using luaui::Node;

namespace {

/// Whether the pointer is over the current window, or over a child window of it that began this frame, so before
/// this point: one the element just ended rendered (a Card's, a ScrollView's). A child window that begins later in
/// the frame (a later Box layer) is drawn over this one and keeps the pointer. Not under a popup; also while an item
/// is active.
bool pointerOverOwnWindows(ImGuiWindow* window) {
    constexpr ImGuiHoveredFlags flags = ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_NoPopupHierarchy |
                                        ImGuiHoveredFlags_AllowWhenBlockedByActiveItem;
    if (!ImGui::IsWindowHovered(flags)) return false;
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    for (const ImGuiWindow* w = g.HoveredWindow; w && w != window; w = w->ParentWindow)
        if (w->ParentWindow == window) return w->LastFrameActive == g.FrameCount;
    return true;
}

} // namespace

void PointerProps::trackHover(const Node& n, std::uint64_t key) {
    // The mouse over the element's rect, in its window or a child window of it (a Card, a Box layer: so a card and
    // the button inside it are both hovered), not under a popup, and also while an item inside is held down.
    // (A disabled element is hovered too: the rect test doesn't look at item flags.)
    constexpr ImGuiHoveredFlags windowFlags = ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_NoPopupHierarchy |
                                              ImGuiHoveredFlags_AllowWhenBlockedByActiveItem;
    // Not inside an exiting element (an inert scope): it is false from the frame its exit starts.
    const bool now = widgets::inertDepth() == 0 && ImGui::IsWindowHovered(windowFlags) &&
                     ImGui::IsMouseHoveringRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    // Written, and the handler called, at the end of the frame: the pointer can leave this element on the frame it
    // presses another one (a finger, a fast mouse), and a handler that moved the layout now would move that element
    // from under the pointer before it rendered.
    m_hover.writeLater(n, luaui::keys::hovered, "hovered", "onHoveredChanged", key, now);
}

void PointerProps::deliver(lua::State* state) {
    m_hover.deliver(state);
    m_pressed.deliver(state);
}

void PointerProps::notePress(std::uint64_t key) {
    const std::uint64_t context = contextKey();
    const int frame = ImGui::GetFrameCount();
    if (m_press.context == context && m_press.frame == frame) return; // an element inside took it
    // The group of the element just ended holds the item the press activated (EndGroup forwards it).
    if (!ImGui::IsItemActivated()) return;
    m_press = {context, frame, key, ImGui::GetActiveID()};
}

bool PointerProps::holds(std::uint64_t key) const {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    return m_press.key == key && m_press.item != 0 && g.ActiveId == m_press.item && m_press.context == contextKey() &&
           g.ActiveIdSource == ImGuiInputSource_Mouse && ImGui::IsMouseDown(ImGuiMouseButton_Left);
}

void PointerProps::dropHeld(lua::State* state) {
    if (m_held.state == state) lua::unref(state, m_held.ref); // another state (a hot reload): gone with its tables
    m_held = {};
}

void PointerProps::releaseUnseenPress(lua::State* state) {
    const int frame = ImGui::GetFrameCount();
    if (m_held.seen >= frame - 1) return; // tracked on the last frame (or on this one): its render releases it
    const Held held = std::exchange(m_held, Held{});
    if (held.state != state) return; // another Lua state (a hot reload): its tables are gone with it
    lua::checkstack(state, 2);
    if (lua::rawgeti(state, lua::registryIndex, held.ref) == lua::Type::Table) {
        const Node n{state, lua::gettop(state)};
        if (m_pressed.writeNow(n, luaui::keys::pressed, "pressed", held.key, false)) {
            n.emit("onPressedChanged", {luaui::Value{false}});
            requestFrame();
        }
    }
    lua::pop(state);
    lua::unref(state, held.ref);
}

ImGuiID PointerProps::trackPress(const Node& n, std::uint64_t key, bool pressed, bool clicks) {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    const ImRect rect{ImGui::GetItemRectMin(), ImGui::GetItemRectMax()};
    // The press item: an item over the element's rect that takes no layout space, submitted after everything inside.
    // ImGui gives the pointer to the first item hovered in a frame, and to none while another one is active, so an
    // item inside (a Button, a Slider, a TextField, a nested element's press item, a disabled control) keeps it, and
    // the element gets the press only where nothing inside takes it. Its hover test takes the child windows the
    // element rendered (a Card's) for its own window, like ImGuiButtonFlags_FlattenChildren but only for those.
    // An item hovered before it in this frame keeps the pointer also when it allows overlap (a Table row's
    // Selectable, which ImGui would let a later item take: the row would never be hovered again), and so does a field
    // that claims its container (a text field's padding and label).
    // `enabled = false` and an exit's inert scope set the disabled item flag: it takes no press then, and lets go of
    // one under way (ImGui releases a disabled item only where it is hovered). Navigable (Tab, then Space or Enter),
    // and focused by a click as a Button is, only for a common onClicked: a press of a `pressed`-only element doesn't
    // move the keyboard focus to an item Tab can't reach.
    const ImGuiID item = key_pane::pressItem();
    const bool disabled = (g.CurrentItemFlags & ImGuiItemFlags_Disabled) != 0;
    const auto lastItem = g.LastItemData; // the group stays the last item (its tooltip, its parent's layout)
    ImGuiWindow* hoveredWindow = g.HoveredWindow;
    // The press on selectable text inside it is this element's (imlui.runtime.press_yield), unless it can't take it.
    const ImGuiID yielded = press::yielded(g.ActiveId) && !disabled && ImGui::IsMouseHoveringRect(rect.Min, rect.Max) &&
                                    pointerOverOwnWindows(window)
                                ? g.ActiveId
                                : 0;
    ImGuiWindow* yieldedIn = g.ActiveIdWindow;
    if (yielded != 0) {
        ImGui::ClearActiveID();
        g.HoveredId = 0;
    }
    g.HoveredWindow = (g.HoveredId == 0 || g.HoveredId == item) && pointerOverOwnWindows(window) ? window : nullptr;
    bool clicked = false;
    if (ImGui::ItemAdd(rect, item, nullptr, clicks ? 0 : ImGuiItemFlags_NoNav)) {
        bool hovered = false, held = false;
        clicked = ImGui::ButtonBehavior(rect, item, &hovered, &held, clicks ? 0 : ImGuiButtonFlags_NoNavFocus);
    }
    if (yielded != 0 && g.ActiveId == 0) {
        ImGui::SetActiveID(yielded, yieldedIn);
        g.ActiveIdMouseButton = ImGuiMouseButton_Left;
        ImGui::SetHoveredID(yielded);
    }
    if (disabled && g.ActiveId == item) ImGui::ClearActiveID();
    g.HoveredWindow = hoveredWindow;
    g.LastItemData = lastItem;
    if (g.ActiveId == item && g.ActiveIdIsJustActivated && g.ActiveIdSource == ImGuiInputSource_Mouse)
        m_press = {contextKey(), ImGui::GetFrameCount(), key, item};
    // A key (Space, Enter on the focused element) clicks it at once, at its center.
    const bool byKey = clicked && g.ActiveId == item && g.ActiveIdSource != ImGuiInputSource_Mouse;
    const bool focused = clicks && g.NavId == item && g.NavCursorVisible && !widgets::itemDisabled();
    // A key pane shows its focus on its current row, and its keys aren't clicks.
    const bool takesKeys = clicks && n.has(luaui::keys::onKey);
    if (focused && !takesKeys) skin().focusRing(window->DrawList, rect.Min, rect.Max, dp(widgets::shape().medium));

    if (pressed) {
        // Held: the press went to this element (an item of its own, or its press item) and still holds. Not while
        // disabled or exiting, also outside its rect.
        const bool now = !disabled && holds(key);
        // Kept while it is pressed, so that it is released if it stops rendering first (releaseUnseenPress).
        if (now) {
            if (m_held.key != key) {
                if (m_held.key != 0 && m_held.state == n.state()) lua::unref(m_held.state, m_held.ref);
                lua::pushvalue(n.state(), n.index());
                m_held = {n.state(), lua::ref(n.state()), key, -1};
            }
            m_held.seen = ImGui::GetFrameCount();
        }
        // One element in two places is pressed while either copy is (a copy that is disabled isn't): its fall may
        // come at the end of the frame (TrackedStates::write()).
        if (m_pressed.write(n, luaui::keys::pressed, "pressed", "onPressedChanged", key, now)) {
            n.emit("onPressedChanged", {luaui::Value{now}});
            requestFrame();
        }
        // Let go: forgotten. In two places, another copy may still be pressed, and the held element is kept;
        // releaseUnseenPress() forgets it on the frame after the last one it was pressed on (`pressed` false by then,
        // nothing written).
        if (!now && m_held.key == key && !m_pressed.seenTwice(key)) dropHeld(n.state());
    }
    if (takesKeys) key_pane::sendKeys(n);
    if (clicks && clicked && !(takesKeys && byKey)) {
        const ImVec2 at =
            byKey ? ImVec2{(rect.Min.x + rect.Max.x) * 0.5f, (rect.Min.y + rect.Max.y) * 0.5f} : ImGui::GetMousePos();
        const float s = dpiScale();
        n.emit("onClicked", {luaui::Value{static_cast<double>((at.x - rect.Min.x) / s)},
                             luaui::Value{static_cast<double>((at.y - rect.Min.y) / s)}});
        requestFrame();
    }
    return focused ? item : 0;
}

} // namespace imlui
