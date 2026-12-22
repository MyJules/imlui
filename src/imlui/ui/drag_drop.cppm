// The common drag and drop props of an element: `dragValue` (with `dragPreview`, `dragging`, `onDraggingChanged`) makes
// it draggable inside the app, `onDropped` (with `onDragOver`, `dropHovered`, `onDropHoveredChanged`) a place to drop
// on, for those drags and for the files and text another program drags over the window (imlui.input.drop_input).
//
// The Renderer keeps one DragDrop. Elements that hold neither `dragValue` nor `onDropped` never reach it (VisualKeys);
// those that do call track() right after their group ends, so "the last item" below is that group.
//
// A drag starts in the source's track(), from the press that went to the source itself (PointerProps::holds): with a
// mouse or a pen once it moved a little; with a finger once it was held for a moment, or moved along an axis no scroll
// view around it takes (imlui.runtime.touch_scroll decides that first). From then on ImGui's active item is the drag's,
// so nothing else hovers or clicks and the source doesn't either, and it doesn't depend on the source any more: the
// source may be scrolled out of view, culled or removed.
//
// On each frame of a drag, beginFrame() finds where it is and which ImGui window is under it, and the elements then
// decide while they render: the children of an element end before it does, so the innermost target that accepts
// takes it. The frame the button is released on is the drop. finishFrame() draws the preview and, after a drop, ends
// the drag. Escape (kept from everything else meanwhile), Back and the app losing the focus cancel it.
export module imlui.ui.drag_drop;

import std;

import lua;
import lua.stack_guard;
import imgui;
import imlui.color;
import imlui.input.drop_input;
import imlui.lua.element_scope;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.lua.protected_render;
import imlui.lua.value;
import imlui.runtime.back_press;
import imlui.runtime.context_key;
import imlui.runtime.frame_request;
import imlui.runtime.layout_box;
import imlui.runtime.press_yield;
import imlui.runtime.touch_scroll;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.types.render_host;
import imlui.ui.tracked_states;
import imlui.widgets;

export namespace imlui {

class DragDrop {
public:
    /// How far (dp) a mouse or a pen moves before the element it pressed is dragged.
    static constexpr float startDp = 4.0f;
    /// How long a finger holds still (within touch::slopDp) before the element under it is dragged.
    static constexpr float touchHoldSeconds = 0.4f;
    /// Within this distance (dp) of a scroll view's edge, at most a quarter of its size, a drag scrolls it...
    static constexpr float scrollEdgeDp = 40.0f;
    /// ...up to this fast (dp per second), at the edge itself.
    static constexpr float scrollSpeedDp = 900.0f;

    /// Whether something is dragged: the calls below have something to do.
    [[nodiscard]] bool active() const { return m_drag.on || m_now.on || drop::waiting(); }
    /// Before the tree renders, while active().
    void beginFrame(lua::State* state);
    /// The element whose group was just ended, which holds `dragValue` or `onDropped`; `key` its elementId(), `held`
    /// whether the press under way is its own (PointerProps::holds(), asked only with `dragValue`).
    void track(const luaui::Node& node, std::uint64_t key, bool held);
    /// After the tree and the overlays, while active(): the preview, and the end of a dropped drag.
    void finishFrame(RenderHost& host, lua::State* state);
    /// After the tree, on every frame (before finishFrame()): writes the `dropHovered` and `dragging` falls of elements
    /// in two places that track() kept for the end of the frame, and calls their handlers.
    void deliver(lua::State* state);

    /// The tracked states' size, for the cache registry (the Renderer's "renderer.tracked").
    [[nodiscard]] TrackedStates::Size trackedSize() const { return m_hovered.size() + m_dragging.size(); }

private:
    /// A drag of one of the app's elements. Its source, value and preview are in the Lua registry (dragField).
    struct Drag {
        bool on = false;
        bool touch = false;        ///< by a finger
        std::uint64_t context = 0; ///< the ImGui context it started in (contextKey())
        std::uint64_t key = 0;     ///< the source's elementId()
        ImVec2 size{0.0f, 0.0f};   ///< the source's size when it started (pixels)
        float scale = 1.0f;        ///< dpiScale() then
        ImVec2 last{0.0f, 0.0f};   ///< where it was last: a touch lets go of the mouse position with the press
    };
    /// What is dragged on this frame, as the elements see it.
    struct Now {
        bool on = false;
        bool external = false; ///< from another program
        bool dropped = false;  ///< let go on this frame
        bool taken = false;    ///< a target accepted it
        ImVec2 at{0.0f, 0.0f};
        ImGuiWindow* window = nullptr; ///< the window it is over
        drop::Content content;         ///< what was dropped from another program
    };

    void tryStart(const luaui::Node& node, std::uint64_t key);
    /// Ends the app's own drag: `dragging = false` on its source (which may not render any more).
    void endDrag(lua::State* state);
    /// Writes `dragging` when it changes, as the tree sees it (TrackedStates::write(); endDrag() writes its end).
    void writeDragging(const luaui::Node& node, std::uint64_t key, bool now);
    /// Whether the drag is over the last item, in a window of its own.
    [[nodiscard]] bool overItem() const;
    /// Whether the target takes the drag (`onDragOver`).
    [[nodiscard]] bool accepts(const luaui::Node& node) const;
    /// Pushes what the handlers get.
    void pushDrop(const luaui::Node& node) const;
    /// Scrolls the views the drag is near an edge of.
    void scrollViews();
    void drawPreview(RenderHost& host, lua::State* state);

    Drag m_drag;
    Now m_now;
    ImVec2 m_scrollRest{0.0f, 0.0f}; ///< what scrollViews() has left to scroll below a pixel
    TrackedStates m_hovered;         ///< `dropHovered`
    TrackedStates m_dragging;        ///< `dragging`
};

} // namespace imlui

module :private;

namespace imlui {

using luaui::Node;

namespace {

/// The registry's field with the app's drag: { source, value, preview }. A state that replaced the drag's (a reload)
/// has none, also when it was allocated at the same address.
constexpr const char* dragField = "imlui.drag";
constexpr int sourceSlot = 1;
constexpr int valueSlot = 2;
constexpr int previewSlot = 3;

/// The item that holds ImGui's active ID during a drag.
ImGuiID dragItem() { return ImHashStr("##imlui.drag"); }

/// Pushes the slot of the drag's table (nil without one).
lua::Type pushSlot(lua::State* state, int slot) {
    lua::checkstack(state, 4);
    if (lua::getfield(state, lua::registryIndex, dragField) != lua::Type::Table) return lua::Type::Nil;
    const lua::Type type = lua::rawgeti(state, -1, slot);
    lua::remove(state, -2);
    return type;
}

void forgetDrags(lua::State* state) {
    lua::pushnil(state);
    lua::setfield(state, lua::registryIndex, dragField);
}

/// The window at `at`, as ImGui finds the one under the mouse (which isn't there while another program drags).
ImGuiWindow* windowAt(ImVec2 at) {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    ImGuiWindow* found = nullptr;
    for (int i = g.Windows.Size - 1; i >= 0 && !found; --i) {
        ImGuiWindow* w = g.Windows[i];
        if (w->WasActive && !w->Hidden && (w->Flags & ImGuiWindowFlags_NoMouseInputs) == 0 &&
            ImRect{w->OuterRectClipped}.Contains(at))
            found = w;
    }
    ImGuiWindow* modal = ImGui::GetTopMostPopupModal();
    if (found && modal && !ImGui::IsWindowWithinBeginStackOf(found->RootWindow, modal)) return nullptr;
    return found;
}

/// How far into an edge zone of [min, max] the position `at` is: from 0 to -1 at `min`, to 1 at `max`; 0 between.
float edge(float at, float min, float max) {
    const float zone = std::min(dp(DragDrop::scrollEdgeDp), (max - min) * 0.25f);
    if (zone <= 0.0f || at < min || at > max) return 0.0f;
    if (at < min + zone) return (at - min) / zone - 1.0f;
    if (at > max - zone) return 1.0f - (max - at) / zone;
    return 0.0f;
}

} // namespace

void DragDrop::beginFrame(lua::State* state) {
    m_now = {};
    if (m_drag.on) {
        const lua::StackGuard guard{state};
        if (m_drag.context != contextKey() || pushSlot(state, sourceSlot) != lua::Type::Table)
            m_drag = {}; // the ImGui context it was in, or its Lua state, is gone
    }
    if (m_drag.on) {
        const ImGuiIO& io = ImGui::GetIO();
        ImGuiContext& g = *ImGui::GetCurrentContext();
        const ImGuiID item = dragItem();
        // Nothing else sees Escape while something is dragged: not a dialog, a menu or a shortcut.
        ImGui::SetKeyOwner(ImGuiKey_Escape, item, ImGuiInputFlags_LockUntilRelease);
        const bool released = !ImGui::IsMouseDown(ImGuiMouseButton_Left);
        // A finger that only held the element and lifted dropped it nowhere.
        const bool stayed = released && m_drag.touch && std::sqrt(io.MouseDragMaxDistanceSqr[0]) < dp(touch::slopDp);
        if (stayed || io.AppFocusLost || ImGui::IsKeyPressed(ImGuiKey_Escape, ImGuiInputFlags_None, item) ||
            back::take()) {
            endDrag(state);
        } else {
            if (ImGui::IsMousePosValid()) m_drag.last = io.MousePos;
            m_now.on = true;
            m_now.at = m_drag.last;
            m_now.dropped = released;
            m_now.window = g.HoveredWindow;
            // Something took the active item (a field that focuses itself): back, or it would follow the mouse.
            if (g.ActiveId != item) ImGui::SetActiveID(item, g.CurrentWindow);
            ImGui::KeepAliveID(item);
        }
    }
    if (drop::waiting()) {
        drop::Frame frame = drop::take();
        if (!m_now.on && frame.over) {
            m_now.on = m_now.external = true;
            m_now.at = frame.at;
            m_now.window = windowAt(frame.at);
            m_now.dropped = frame.content.has_value();
            if (frame.content) m_now.content = std::move(*frame.content);
        }
        if (drop::waiting() && frame.content) requestFrame(); // the next drag is over the app already
    }
    if (m_now.on && !m_now.dropped) scrollViews();
}

void DragDrop::track(const Node& n, std::uint64_t key, bool held) {
    if (held && !m_drag.on) tryStart(n, key);
    if (n.has(luaui::keys::dragging) || n.has(luaui::keys::onDraggingChanged))
        writeDragging(n, key, m_drag.on && m_drag.key == key);

    if (!n.has(luaui::keys::onDropped)) return;
    drop::wantDrops();
    // Innermost first: what an element inside took isn't offered to the ones around it.
    const bool over =
        m_now.on && !m_now.taken && !widgets::itemDisabled() && widgets::inertDepth() == 0 && overItem() && accepts(n);
    if (over) m_now.taken = true;
    const bool hovered = over && !m_now.dropped;
    // One element in two places is drop-hovered while either copy is (only one takes it): its fall may come at the end
    // of the frame (TrackedStates::write(), deliver()).
    if ((n.has(luaui::keys::dropHovered) || n.has(luaui::keys::onDropHoveredChanged)) &&
        m_hovered.write(n, luaui::keys::dropHovered, "dropHovered", "onDropHoveredChanged", key, hovered)) {
        n.emit("onDropHoveredChanged", {luaui::Value{hovered}});
        requestFrame();
    }
    if (!over || !m_now.dropped) return;
    lua::State* state = n.state();
    lua::checkstack(state, 8);
    if (n.pushRaw(luaui::keys::onDropped) == lua::Type::Function) {
        lua::pushvalue(state, n.index());
        pushDrop(n);
        const luaui::ElementScope scope{state, n.index(), 2};
        luaui::safeCall(state, scope.nargs(), 0);
    } else {
        lua::pop(state);
    }
    requestFrame();
}

void DragDrop::finishFrame(RenderHost& host, lua::State* state) {
    if (m_drag.on && m_now.on) {
        if (m_now.dropped)
            endDrag(state);
        else
            drawPreview(host, state);
    }
    m_now = {};
}

void DragDrop::deliver(lua::State* state) {
    m_hovered.deliver(state);
    m_dragging.deliver(state);
}

void DragDrop::tryStart(const Node& n, std::uint64_t key) {
    const ImGuiIO& io = ImGui::GetIO();
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    // A press in a popup the source opened (a DatePicker's calendar, a ComboBox's list) goes to the source, but the
    // popup isn't what is dragged.
    if (!g.ActiveIdWindow || !ImGui::IsWindowChildOf(g.ActiveIdWindow, g.CurrentWindow, false, false)) return;
    if (io.MouseClicked[0]) {
        // On selectable text inside: it would take the press back to select, at about the distance a drag starts.
        const lua::StackGuard guard{n.state()};
        lua::checkstack(n.state(), 8);
        n.push(luaui::keys::dragValue);
        if (lua::toboolean(n.state(), -1)) press::keep();
    }
    const bool finger = io.MouseSource == ImGuiMouseSource_TouchScreen;
    const float moved = std::sqrt(io.MouseDragMaxDistanceSqr[0]);
    if (finger) {
        // Past the slop the press is still the element's only when no scroll view wants that direction.
        if (moved >= dp(touch::slopDp)) {
            if (touch::pressHeld()) return;
        } else if (io.MouseDownDuration[0] < touchHoldSeconds) {
            requestFrameAfter(static_cast<double>(touchHoldSeconds - io.MouseDownDuration[0]));
            return;
        }
    } else if (moved < dp(startDp)) {
        return;
    }
    lua::State* state = n.state();
    lua::checkstack(state, 8);
    const lua::StackGuard guard{state};
    if (n.push(luaui::keys::dragValue) == lua::Type::Nil || !lua::toboolean(state, -1)) return;
    const int value = lua::gettop(state);
    const bool preview = n.push("dragPreview") == lua::Type::Table;
    lua::createtable(state, 3, 0);
    lua::pushvalue(state, n.index());
    lua::rawseti(state, -2, sourceSlot);
    lua::pushvalue(state, value);
    lua::rawseti(state, -2, valueSlot);
    if (preview) {
        lua::pushvalue(state, value + 1);
        lua::rawseti(state, -2, previewSlot);
    }
    lua::setfield(state, lua::registryIndex, dragField);

    if (finger) touch::claimPress();
    m_drag = {.on = true,
              .touch = finger,
              .context = contextKey(),
              .key = key,
              .size = ImGui::GetItemRectSize(),
              .scale = dpiScale(),
              .last = io.MousePos};
    m_scrollRest = {};
    ImGui::SetActiveID(dragItem(), ImGui::GetCurrentWindow()); // the source lets go: no click on release
    ImGui::SetKeyOwner(ImGuiKey_Escape, dragItem(), ImGuiInputFlags_LockUntilRelease);
    requestFrame();
}

void DragDrop::endDrag(lua::State* state) {
    const Drag drag = std::exchange(m_drag, {});
    if (ImGui::GetActiveID() == dragItem()) ImGui::ClearActiveID();
    if (pushSlot(state, sourceSlot) == lua::Type::Table) {
        const Node source{state, lua::gettop(state)};
        forgetDrags(state);
        // Written at once (writeNow()): the end is decided here, not seen by one more copy. After a drop, the tree saw
        // `dragging` true on this frame, and write() would keep that true.
        if ((source.has(luaui::keys::dragging) || source.has(luaui::keys::onDraggingChanged)) &&
            m_dragging.writeNow(source, luaui::keys::dragging, "dragging", drag.key, false))
            source.emit("onDraggingChanged", {luaui::Value{false}});
    }
    lua::pop(state);
    requestFrame();
}

void DragDrop::writeDragging(const Node& n, std::uint64_t key, bool now) {
    if (!m_dragging.write(n, luaui::keys::dragging, "dragging", "onDraggingChanged", key, now)) return;
    n.emit("onDraggingChanged", {luaui::Value{now}});
    requestFrame();
}

bool DragDrop::overItem() const {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    ImRect rect{ImGui::GetItemRectMin(), ImGui::GetItemRectMax()};
    rect.ClipWith(ImRect{window->ClipRect});
    if (!rect.Contains(m_now.at)) return false;
    // In this window, or in a child window that began already: one the element rendered (a Card's, a ScrollView's). A
    // child window that begins later (a later Box layer) is drawn over this one; a popup isn't part of it.
    const int frame = ImGui::GetFrameCount();
    for (const ImGuiWindow* w = m_now.window; w; w = w->ParentWindow) {
        if (w == window) return true;
        if ((w->Flags & ImGuiWindowFlags_ChildWindow) == 0 || (w->Flags & ImGuiWindowFlags_Popup) != 0) return false;
        if (w->LastFrameActive != frame) return false;
    }
    return false;
}

bool DragDrop::accepts(const Node& n) const {
    lua::State* state = n.state();
    lua::checkstack(state, 8);
    const lua::StackGuard guard{state};
    if (n.pushRaw(luaui::keys::onDragOver) != lua::Type::Function) return true;
    lua::pushvalue(state, n.index());
    pushDrop(n);
    const luaui::ElementScope scope{state, n.index(), 2};
    if (!luaui::safeCall(state, scope.nargs(), 1)) return false; // reported: refused
    return lua::type(state, -1) == lua::Type::Nil || lua::toboolean(state, -1);
}

void DragDrop::pushDrop(const Node& n) const {
    lua::State* state = n.state();
    const ImVec2 min = ImGui::GetItemRectMin();
    const float scale = dpiScale();
    lua::createtable(state, 0, 4);
    const auto number = [&](const char* name, float value) {
        lua::pushnumber(state, static_cast<double>(value));
        lua::setfield(state, -2, name);
    };
    number("x", (m_now.at.x - min.x) / scale);
    number("y", (m_now.at.y - min.y) / scale);
    if (!m_now.external) {
        pushSlot(state, valueSlot);
        lua::setfield(state, -2, "value");
        pushSlot(state, sourceSlot);
        lua::setfield(state, -2, "source");
        return;
    }
    lua::pushboolean(state, true);
    lua::setfield(state, -2, "external");
    if (!m_now.dropped) return; // the system tells what it is when it is dropped
    if (m_now.content.files.empty()) {
        lua::pushstring(state, m_now.content.text);
        lua::setfield(state, -2, "text");
        return;
    }
    lua::createtable(state, static_cast<int>(m_now.content.files.size()), 0);
    lua::Integer i = 0;
    for (const std::string& file : m_now.content.files) {
        lua::pushstring(state, file);
        lua::rawseti(state, -2, ++i);
    }
    lua::setfield(state, -2, "files");
}

void DragDrop::scrollViews() {
    const float seconds = std::min(ImGui::GetIO().DeltaTime, 0.05f);
    for (const std::size_t axis : {std::size_t{0}, std::size_t{1}}) {
        // The innermost view that can scroll on towards the edge the drag is near.
        for (ImGuiWindow* w = m_now.window; w;
             w = (w->Flags & ImGuiWindowFlags_ChildWindow) != 0 ? w->ParentWindow : nullptr) {
            const ImRect view{w->InnerRect};
            if (!view.Contains(m_now.at) || (w->Flags & ImGuiWindowFlags_NoScrollWithMouse) != 0) continue;
            const float by = edge(m_now.at[axis], view.Min[axis], view.Max[axis]);
            const float scroll = w->Scroll[axis], max = w->ScrollMax[axis];
            if (by == 0.0f || (by < 0.0f ? scroll <= 0.0f : scroll >= max)) continue;
            // Faster towards the edge; what is left below a pixel waits for the next frame.
            m_scrollRest[axis] += by * std::abs(by) * dp(scrollSpeedDp) * seconds;
            const float whole = std::trunc(m_scrollRest[axis]);
            m_scrollRest[axis] -= whole;
            const float to = std::clamp(scroll + whole, 0.0f, max);
            if (whole != 0.0f) axis == 0 ? ImGui::SetScrollX(w, to) : ImGui::SetScrollY(w, to);
            requestFrame();
            break;
        }
    }
}

void DragDrop::drawPreview(RenderHost& host, lua::State* state) {
    const lua::StackGuard guard{state};
    if (!m_now.taken) ImGui::SetMouseCursor(ImGuiMouseCursor_NotAllowed);
    const bool custom = pushSlot(state, previewSlot) == lua::Type::Table;
    const int element = lua::gettop(state);

    // Beside the mouse, or above the finger, which would hide it.
    const float gap = dp(12);
    ImGui::SetNextWindowPos({m_now.at.x + (m_drag.touch ? 0.0f : gap), m_now.at.y + (m_drag.touch ? -dp(24) : gap)},
                            ImGuiCond_Always, m_drag.touch ? ImVec2{0.5f, 1.0f} : ImVec2{0.0f, 0.0f});
    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_Tooltip | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoDocking;
    const Scheme& s = widgets::scheme();
    const float width = m_drag.size.x * dpiScale() / m_drag.scale;
    const float height = m_drag.size.y * dpiScale() / m_drag.scale;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, {1.0f, 1.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
    ImGui::Begin("##imlui.dragPreview", nullptr, flags);
    ImGui::PopStyleVar(4);
    if (custom) {
        // As wide as the source where it fills; an element that isn't one is reported by the renderer.
        const layout::BoxScope box{layout::shrinkToFitBox(width, std::max(width, dp(560)))};
        lua::pushvalue(state, element);
        luaui::renderProtected(state, 1, [&host](lua::State* st) {
            const Node preview{st, 1};
            host.renderShown(preview, host.identity(preview));
        });
    } else {
        std::string label;
        pushSlot(state, sourceSlot);
        const Node source{state, lua::gettop(state)};
        if (source.has("text")) label = source.string("text");
        if (label.empty()) {
            const lua::Type type = pushSlot(state, valueSlot);
            if (type == lua::Type::String || type == lua::Type::Number) label = lua::tostring(state, -1);
        }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float radius = dp(widgets::shape().small);
        if (label.empty()) {
            const ImVec2 q{p.x + std::clamp(width, dp(24), dp(320)), p.y + std::clamp(height, dp(24), dp(160))};
            draw::fillRoundRect(dl, p, q, radius, s.surfaceContainerHigh.withAlpha(0.7f));
            draw::strokeRoundRect(dl, p, q, radius, s.outline, dp(1));
            ImGui::Dummy({q.x - p.x, q.y - p.y});
        } else {
            const ImVec2 pad{dp(12), dp(8)};
            const float wrap = dp(280);
            const ImVec2 text = text::textBlockSize(label, TextStyle::BodyMedium, wrap);
            const ImVec2 q{p.x + text.x + 2.0f * pad.x, p.y + text.y + 2.0f * pad.y};
            draw::fillRoundRect(dl, p, q, radius, s.surfaceContainerHigh);
            draw::strokeRoundRect(dl, p, q, radius, s.outlineVariant, dp(1));
            ImGui::SetCursorScreenPos({p.x + pad.x, p.y + pad.y});
            ImGui::PushStyleColor(ImGuiCol_Text, s.onSurface.vec4());
            text::textBlock(label, TextStyle::BodyMedium, wrap);
            ImGui::PopStyleColor();
            ImGui::SetCursorScreenPos(p);
            ImGui::Dummy({q.x - p.x, q.y - p.y});
        }
    }
    ImGui::End();
}

} // namespace imlui
