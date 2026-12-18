// TrackedStates: writes an opt-in two-way bool prop that the renderer keeps for an element (`hovered`, `pressed`,
// `focused`, `dropHovered`, `dragging`) when it changes. One per prop, by the Renderer, its PointerProps and DragDrop.
// `hovered` and `focused` are written at the end of the frame (writeLater(), deliver()): they change without a press
// on the element (the pointer moved on, a click elsewhere took the focus), often on the very frame a press goes to
// another element, and a handler that moved the layout mid-frame (a row hidden above it) would move that element from
// under the pointer before it rendered, and the press would be lost.
export module imlui.ui.tracked_states;

import std;

import lua;
import imgui;
import imlui.runtime.context_key;
import imlui.runtime.frame_request;
import imlui.lua.node;
import imlui.lua.value;
import imlui.runtime.id_map;
import imlui.runtime.layout_cache;

export namespace imlui {

class TrackedStates {
public:
    /// Whether the two-way bool `field` (`name` its name) of element `key` (its elementId()) changes to `now`; then it
    /// is written (a bind() writes its source; a function binding keeps its own value). The change of an element whose
    /// prop is a function binding is measured against what it was last given, not against a read of the binding, which
    /// answers with its own value whatever was written (a change would be seen, and its handler called, on every
    /// frame).
    bool write(const luaui::Node& node, const lua::Key& field, const char* name, std::uint64_t key, bool now);
    /// write() at the end of the frame: when `field` changes to `now`, the element's table is kept until deliver()
    /// writes it and calls `handler(self, now)`. Seen twice on a frame (one element in two places), the last one
    /// counts.
    void writeLater(const luaui::Node& node, const lua::Key& field, const char* name, const char* handler,
                    std::uint64_t key, bool now);
    /// After the frame's tree and overlays rendered (the Renderer's finishFrame()): writes what writeLater() kept, in
    /// the order it was seen, calls the handlers and asks for the frame that shows it. What was kept from another Lua
    /// state (gone with a hot reload) is dropped.
    void deliver(lua::State* state);

    /// Their size, for the cache registry (the Renderer's "renderer.tracked").
    struct Size {
        std::size_t entries = 0;
        std::size_t bytes = 0;

        Size operator+(const Size& other) const { return {entries + other.entries, bytes + other.bytes}; }
    };
    [[nodiscard]] Size size() const { return {m_byId.size(), m_byId.bytes()}; }

private:
    /// Whether `field` of element `key` changes to `now` (a function binding's element takes `now` as what it was last
    /// given).
    bool changes(const luaui::Node& node, const lua::Key& field, std::uint64_t key, bool now);

    /// A change writeLater() keeps for deliver(): the element's table in `state`'s registry.
    struct Pending {
        lua::State* state = nullptr;
        int ref = 0;
        std::uint64_t key = 0;
        const char* name = nullptr;
        const char* handler = nullptr;
        bool now = false;
    };

    /// What an element with a function binding was last given. One that isn't rendered for a while (hidden, gone) loses
    /// its entry; it compares with the read again when it next renders.
    struct State {
        bool value = false;
        int frame = -1; ///< the last frame it was tracked on
    };

    std::uint64_t m_context = 0; ///< the key of the ImGui context they are of (contextKey())
    int m_swept = 0;
    IdMap<State> m_byId;
    std::vector<Pending> m_pending; ///< writeLater()'s, in the order seen
    std::vector<Pending> m_delivering;
};

} // namespace imlui

module :private;

namespace imlui {

bool TrackedStates::write(const luaui::Node& n, const lua::Key& field, const char* name, std::uint64_t key, bool now) {
    if (!changes(n, field, key, now)) return false;
    // Written like a widget's write-back: a bind() writes its source; a function binding keeps its own value.
    n.set(name, luaui::Value{now});
    return true;
}

void TrackedStates::writeLater(const luaui::Node& n, const lua::Key& field, const char* name, const char* handler,
                               std::uint64_t key, bool now) {
    if (!changes(n, field, key, now)) return;
    const auto seen = std::ranges::find(m_pending, key, &Pending::key);
    if (seen != m_pending.end()) {
        seen->now = now;
        return;
    }
    lua::State* state = n.state();
    lua::pushvalue(state, n.index());
    m_pending.push_back({state, lua::ref(state), key, name, handler, now});
}

void TrackedStates::deliver(lua::State* state) {
    if (m_pending.empty()) return;
    // Taken first: a handler that renders nothing adds none, but the list it walks must not move under it.
    m_delivering.swap(m_pending);
    lua::checkstack(state, 2);
    for (const Pending& p : m_delivering) {
        if (p.state != state) continue; // another Lua state (a hot reload): its tables are gone with it
        if (lua::rawgeti(state, lua::registryIndex, p.ref) == lua::Type::Table) {
            const luaui::Node n{state, lua::gettop(state)};
            // Written like a widget's write-back: a bind() writes its source; a function binding keeps its own value.
            n.set(p.name, luaui::Value{p.now});
            n.emit(p.handler, {luaui::Value{p.now}});
        }
        lua::pop(state);
        lua::unref(state, p.ref);
    }
    m_delivering.clear();
    requestFrame(); // the frame that shows it, as this one's bindings have run
}

bool TrackedStates::changes(const luaui::Node& n, const lua::Key& field, std::uint64_t key, bool now) {
    const std::uint64_t context = contextKey();
    const int frame = ImGui::GetFrameCount();
    if (m_context != context) {
        m_byId.clear();
        m_context = context;
        m_swept = frame;
    }
    if (frame - m_swept >= layout::ageSweepFrames || frame < m_swept) {
        m_swept = frame;
        m_byId.eraseIf(
            [&](std::uint64_t, const State& t) { return frame - t.frame >= layout::keepFrames || t.frame > frame; });
    }
    // A value or a bind() holds what was written: compared with its read, so a script's write is corrected too. A
    // function binding answers with its own value whatever was written, so it is compared with what was last given
    // (first, or again after a while, with its read).
    lua::State* state = n.state();
    const bool function = n.pushRaw(field) == lua::Type::Function;
    lua::pop(state);
    bool was = false;
    if (function) {
        const State* last = m_byId.find(key);
        was = last ? last->value : n.boolean(field, false);
        m_byId[key] = {now, frame};
    } else {
        was = n.boolean(field, false);
    }
    return now != was;
}

} // namespace imlui
