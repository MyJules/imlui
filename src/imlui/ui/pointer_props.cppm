// The common pointer props of an element (`hovered`, `onHoverChanged`, `pressed`, `onPressedChanged`, a common
// `onClicked`): which element a press of the primary pointer button goes to, and the state each element asks for.
// The Renderer keeps one PointerProps and calls it right after an element's group ends (Renderer::renderElement), so
// "the last item" below is that group.
export module imlui.ui.pointer_props;

import std;

import lua;
import imgui;
import imlui.runtime.context_key;
import imlui.theme.dpi;
import imlui.widgets.focus;
import imlui.widgets.theme_access;
import imlui.lua.node;
import imlui.lua.value;
import imlui.diag.cache_registry;
import imlui.runtime.frame_request;
import imlui.runtime.id_map;
import imlui.runtime.layout_cache;
import imlui.runtime.press_yield;

export namespace imlui {

class PointerProps {
public:
    /// Keeps `hovered` (and calls `onHoverChanged(self, hovered)`) for the element whose group was just ended; `key`
    /// its elementId().
    void trackHover(const luaui::Node& node, std::uint64_t key);
    /// On a frame the primary pointer button went down: the element whose group was just ended takes the press when
    /// an item inside it was activated by it and no element inside took it first (the innermost one does).
    void notePress(std::uint64_t key);
    /// The pointer props of the element whose group was just ended: its press item (over its rect, after its
    /// children: an item inside that is hovered or active keeps the pointer), `pressed` and `onPressedChanged`
    /// when `pressed` (asked for), and a common `onClicked(self, x, y)` when `clicks`. Returns the press item when it
    /// has the keyboard focus with the focus ring shown (the element's tooltip shows then), else 0.
    ImGuiID trackPress(const luaui::Node& node, std::uint64_t key, bool pressed, bool clicks);
    /// At the root's render: an element left `pressed` that wasn't rendered on the last frame (hidden, removed) is
    /// released, `pressed = false` and `onPressedChanged(self, false)`, as no render will release it.
    void releaseUnseenPress(lua::State* state);
    /// Forgets the held element without writing anything (unrefs its table when it belongs to `state`).
    void dropHeld(lua::State* state);
    /// The element (elementId()) whose `pressed` trackPress() last set true, until it sets it false; 0: none.
    [[nodiscard]] std::uint64_t heldKey() const { return m_held.key; }

    /// The tracked states' size, for the cache registry (the Renderer's "renderer.tracked").
    [[nodiscard]] diag::CacheSize trackedSize() const;

private:
    /// The state trackHover() or trackPress() last gave an element whose `hovered` or `pressed` is a function
    /// binding, by elementId(): a change is measured against it, not against a read of the binding, which answers
    /// with its own value whatever was written (a change would be seen, and its handler called, on every frame). An
    /// element that isn't rendered for a while (hidden, gone) loses its entry; it compares with the read again when
    /// it next renders.
    struct TrackedState {
        bool value = false;
        int frame = -1; ///< the last frame it was tracked on
    };
    struct TrackedStates {
        std::uint64_t context = 0; ///< the key of the ImGui context they are of (contextKey())
        int swept = 0;
        IdMap<TrackedState> byId;
    };
    /// Whether the two-way bool `field` (`hovered`, `pressed`; `name` its name) of element `key` changes to `now`,
    /// measured as above; then it is written (a bind() writes its source; a function binding keeps its own value).
    static bool writeTracked(TrackedStates& states, const luaui::Node& node, const lua::Key& field, const char* name,
                             std::uint64_t key, bool now);

    /// The element the last press of the primary pointer button went to (notePress, trackPress), and the ImGui item
    /// that holds it: the element is pressed while that item is active from the pointer and the button is down.
    struct Press {
        std::uint64_t context = 0; ///< the ImGui context's key (contextKey())
        int frame = -1;        ///< the frame the button went down on
        std::uint64_t key = 0; ///< the element (elementId()), 0: none
        ImGuiID item = 0;
    };

    /// The element whose `pressed` trackPress() last set true, until it sets it false: a registry reference to its
    /// table in `state`, and the last frame it was tracked on (releaseUnseenPress()).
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

diag::CacheSize PointerProps::trackedSize() const {
    return diag::CacheSize{.entries = m_hover.byId.size() + m_pressed.byId.size(),
                           .bytes = m_hover.byId.bytes() + m_pressed.byId.bytes()};
}

void PointerProps::trackHover(const Node& n, std::uint64_t key) {
    // The mouse over the element's rect, in its window or a child window of it (a Card, a Box layer: so a card and
    // the button inside it are both hovered), not under a popup, and also while an item inside is held down.
    // (A disabled element is hovered too: the rect test doesn't look at item flags.)
    constexpr ImGuiHoveredFlags windowFlags = ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_NoPopupHierarchy |
                                              ImGuiHoveredFlags_AllowWhenBlockedByActiveItem;
    // Not inside an exiting element (an inert scope): it is false from the frame its exit starts.
    const bool now = md::inertDepth() == 0 && ImGui::IsWindowHovered(windowFlags) &&
                     ImGui::IsMouseHoveringRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    if (!writeTracked(m_hover, n, luaui::keys::hovered, "hovered", key, now)) return;
    // The handler, after the write; the frame that shows the new state is asked for, as the bindings of this one have
    // run.
    n.emit("onHoverChanged", {luaui::Value{now}});
    requestFrame();
}

bool PointerProps::writeTracked(TrackedStates& states, const Node& n, const lua::Key& field, const char* name,
                                std::uint64_t key, bool now) {
    const std::uint64_t context = contextKey();
    const int frame = ImGui::GetFrameCount();
    if (states.context != context) {
        states.byId.clear();
        states.context = context;
        states.swept = frame;
    }
    if (frame - states.swept >= layout::ageSweepFrames || frame < states.swept) {
        states.swept = frame;
        states.byId.eraseIf([&](std::uint64_t, const TrackedState& t) {
            return frame - t.frame >= layout::keepFrames || t.frame > frame;
        });
    }
    // A value or a bind() holds what was written: compared with its read, so a script's write is corrected too. A
    // function binding answers with its own value whatever was written, so it is compared with what was last given
    // (first, or again after a while, with its read).
    lua::State* state = n.state();
    const bool function = n.pushRaw(field) == lua::Type::Function;
    lua::pop(state);
    bool was = false;
    if (function) {
        const TrackedState* last = states.byId.find(key);
        was = last ? last->value : n.boolean(field, false);
        states.byId[key] = {now, frame};
    } else {
        was = n.boolean(field, false);
    }
    if (now == was) return false;
    // Written like a widget's write-back: a bind() writes its source; a function binding keeps its own value.
    n.set(name, luaui::Value{now});
    return true;
}

void PointerProps::notePress(std::uint64_t key) {
    const std::uint64_t context = contextKey();
    const int frame = ImGui::GetFrameCount();
    if (m_press.context == context && m_press.frame == frame) return; // an element inside took it
    // The group of the element just ended holds the item the press activated (EndGroup forwards it).
    if (!ImGui::IsItemActivated()) return;
    m_press = {context, frame, key, ImGui::GetActiveID()};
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
        if (writeTracked(m_pressed, n, luaui::keys::pressed, "pressed", held.key, false)) {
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
    // that claims its container (md::textField's padding and label).
    // `enabled = false` and an exit's inert scope set the disabled item flag: it takes no press then, and lets go of
    // one under way (ImGui releases a disabled item only where it is hovered). Navigable (Tab, then Space or Enter),
    // and focused by a click as a Button is, only for a common onClicked: a press of a `pressed`-only element doesn't
    // move the keyboard focus to an item Tab can't reach.
    const ImGuiID item = ImGui::GetID("##imlui.press");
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
    const bool focused = clicks && g.NavId == item && g.NavCursorVisible && !md::itemDisabled();
    if (focused) md::focusRing(window->DrawList, rect.Min, rect.Max, dp(md::shape().medium));

    if (pressed) {
        // Held: the press went to this element (an item of its own, or its press item), that item still holds it
        // from the pointer (a touch drag a scroll view takes clears it), and the button is down.
        // Not while disabled or exiting, also outside its rect.
        const bool now = !disabled && m_press.context == contextKey() && m_press.key == key && m_press.item != 0 &&
                         g.ActiveId == m_press.item && g.ActiveIdSource == ImGuiInputSource_Mouse &&
                         ImGui::IsMouseDown(ImGuiMouseButton_Left);
        // Kept while it is pressed, so that it is released if it stops rendering first (releaseUnseenPress).
        if (now) {
            if (m_held.key != key) {
                if (m_held.key != 0 && m_held.state == n.state()) lua::unref(m_held.state, m_held.ref);
                lua::pushvalue(n.state(), n.index());
                m_held = {n.state(), lua::ref(n.state()), key, -1};
            }
            m_held.seen = ImGui::GetFrameCount();
        } else if (m_held.key == key) {
            dropHeld(n.state());
        }
        if (writeTracked(m_pressed, n, luaui::keys::pressed, "pressed", key, now)) {
            n.emit("onPressedChanged", {luaui::Value{now}});
            requestFrame();
        }
    }
    if (clicks && clicked) {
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
