// TrackedStates: writes an opt-in two-way bool prop that the renderer keeps for an element (`hovered`, `pressed`,
// `focused`, `dropHovered`, `dragging`) when it changes. One per prop, by the Renderer, its PointerProps and DragDrop,
// each written one way: write() (with writeNow()) or writeLater().
// `hovered` and `focused` are written at the end of the frame (writeLater(), deliver()): they change without a press
// on the element (the pointer moved on, a click elsewhere took the focus), often on the very frame a press goes to
// another element, and a handler that moved the layout mid-frame (a row hidden above it) would move that element from
// under the pointer before it rendered, and the press would be lost.
// One element table in two places is seen twice a frame under one key (its elementId()), and is one element: its prop
// is true while any copy's is. A copy that isn't doesn't undo it, so it holds still instead of flipping on every frame
// (and calling its handler, and asking for a frame, on each).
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
    /// What one copy of element `key` (its elementId()) saw while the tree rendered: whether its two-way bool `field`
    /// (`name` its name) changes to `now`; then it is written at once (a bind() writes its source; a function binding
    /// keeps its own value) and the caller calls the handler. The change of an element whose prop is a function
    /// binding is measured against what it was last given, not against a read of the binding, which answers with its
    /// own value whatever was written (a change would be seen, and its handler called, on every frame).
    /// Seen again on the frame (one element in two places), only a true counts, as writeLater() does: a false doesn't
    /// undo a copy's true. An element seen in two places on its last frame doesn't fall at once either, as a later copy
    /// may still be true: the fall is kept, and deliver() writes it and calls `handler(self, false)` unless a copy was
    /// true. One copy alone is written at once, both ways, as ever.
    bool write(const luaui::Node& node, const lua::Key& field, const char* name, const char* handler, std::uint64_t key,
               bool now);
    /// write() for what is decided outside the tree (an end of drag, a release of an element that stopped rendering):
    /// written at once, not combined with the frame's copies. A fall write() kept for the end of the frame stays with
    /// deliver() (false), or is taken back (true).
    bool writeNow(const luaui::Node& node, const lua::Key& field, const char* name, std::uint64_t key, bool now);
    /// Whether element `key`, just seen by write(), is in two places: seen twice on this frame or on its last one.
    [[nodiscard]] bool seenTwice(std::uint64_t key) const;
    /// write() at the end of the frame: when `field` changes to `now`, the element's table is kept until deliver()
    /// writes it and calls `handler(self, now)`. Seen more than once on a frame (one element in two places), it is
    /// true when any of them is (the pointer over one copy, the focus in one): a copy that isn't doesn't undo it, and
    /// what the frame ends with is compared with the field, so it holds still instead of flipping on every frame.
    void writeLater(const luaui::Node& node, const lua::Key& field, const char* name, const char* handler,
                    std::uint64_t key, bool now);
    /// After the frame's tree and overlays rendered (the Renderer's finishFrame()): writes what writeLater() kept and
    /// changed, and the falls write() kept, in the order seen, calls the handlers and asks for the frame that shows it
    /// (none when nothing changed). What was kept from another Lua state (gone with a hot reload) is dropped.
    void deliver(lua::State* state);

    /// Their size, for the cache registry (the Renderer's "renderer.tracked").
    struct Size {
        std::size_t entries = 0;
        std::size_t bytes = 0;

        Size operator+(const Size& other) const { return {entries + other.entries, bytes + other.bytes}; }
    };
    [[nodiscard]] Size size() const { return {m_byId.size() + m_seen.size(), m_byId.bytes() + m_seen.bytes()}; }

private:
    /// Drops what is of another ImGui context, and every while what wasn't tracked for a while.
    void sweep();
    /// What `field` of element `key` is before it changes to `now` (a function binding's element takes `now` as what
    /// it was last given).
    bool previous(const luaui::Node& node, const lua::Key& field, std::uint64_t key, bool now);
    /// Keeps `field`'s fall to false for deliver() (none when it is false already).
    void keepFall(const luaui::Node& node, const lua::Key& field, const char* name, const char* handler,
                  std::uint64_t key);
    /// Takes back a fall of `key` kept for deliver(): it stays true. Whether there was one.
    bool takeBackFall(std::uint64_t key);

    /// What writeLater() and write() keep for deliver(): a change, with the element's table in `state`'s registry,
    /// or a true that didn't change (no table), which a later copy's false on the frame must not undo.
    struct Pending {
        lua::State* state = nullptr;
        int ref = 0; ///< 0: none (no change)
        std::uint64_t key = 0;
        const char* name = nullptr;
        const char* handler = nullptr;
        bool was = false;
        bool now = false;
    };

    /// What an element with a function binding was last given. One that isn't rendered for a while (hidden, gone) loses
    /// its entry; it compares with the read again when it next renders.
    struct State {
        bool value = false;
        int frame = -1; ///< the last frame it was tracked on
    };

    /// write()'s copies of an element on its last frame: how many, and whether one was true.
    struct Sighting {
        int frame = -1;      ///< the last frame it was seen on
        bool any = false;    ///< a copy was true on it
        bool twice = false;  ///< seen more than once on it
        bool before = false; ///< seen more than once on the frame it was seen on before that one
    };

    std::uint64_t m_context = 0; ///< the key of the ImGui context they are of (contextKey())
    int m_swept = 0;
    IdMap<State> m_byId;
    IdMap<Sighting> m_seen;         ///< write()'s
    std::vector<Pending> m_pending; ///< writeLater()'s and write()'s kept falls, in the order seen
    std::vector<Pending> m_delivering;
};

} // namespace imlui

module :private;

namespace imlui {

bool TrackedStates::write(const luaui::Node& n, const lua::Key& field, const char* name, const char* handler,
                          std::uint64_t key, bool now) {
    sweep();
    const int frame = ImGui::GetFrameCount();
    Sighting& seen = m_seen[key];
    const bool first = seen.frame != frame;
    if (first)
        seen = {.frame = frame, .any = false, .twice = false, .before = seen.twice};
    else
        seen.twice = true;
    if (seen.any) return false; // another copy is true on this frame: written already, and a false doesn't undo it
    if (now) {
        seen.any = true;
        if (takeBackFall(key)) return false; // an earlier copy's fall, kept: it stays true
    } else if (!first) {
        return false; // the first copy decided the frame's false (written, or kept for the end of the frame)
    } else if (seen.before) {
        keepFall(n, field, name, handler, key); // in two places: a later copy may still be true
        return false;
    }
    // One copy (or the first frame a second one shows: then a later copy's true writes it back once).
    if (previous(n, field, key, now) == now) return false;
    // Written like a widget's write-back: a bind() writes its source; a function binding keeps its own value.
    n.set(name, luaui::Value{now});
    return true;
}

bool TrackedStates::writeNow(const luaui::Node& n, const lua::Key& field, const char* name, std::uint64_t key,
                             bool now) {
    sweep();
    if (std::ranges::find(m_pending, key, &Pending::key) != m_pending.end()) {
        if (now) takeBackFall(key);
        return false; // a fall kept for deliver(): it writes it, or it was true and stays
    }
    if (previous(n, field, key, now) == now) return false;
    n.set(name, luaui::Value{now});
    return true;
}

bool TrackedStates::seenTwice(std::uint64_t key) const {
    const Sighting* seen = m_seen.find(key);
    return seen && seen->frame == ImGui::GetFrameCount() && (seen->twice || seen->before);
}

void TrackedStates::keepFall(const luaui::Node& n, const lua::Key& field, const char* name, const char* handler,
                             std::uint64_t key) {
    if (!previous(n, field, key, false)) return; // false already: nothing falls
    lua::State* state = n.state();
    lua::pushvalue(state, n.index());
    const int ref = lua::ref(state);
    m_pending.push_back({state, ref, key, name, handler, true, false});
}

bool TrackedStates::takeBackFall(std::uint64_t key) {
    const auto kept = std::ranges::find(m_pending, key, &Pending::key);
    if (kept == m_pending.end()) return false;
    kept->now = kept->was;                                  // deliver() writes nothing
    if (State* last = m_byId.find(key)) last->value = true; // a function binding's: given true after all
    return true;
}

void TrackedStates::writeLater(const luaui::Node& n, const lua::Key& field, const char* name, const char* handler,
                               std::uint64_t key, bool now) {
    sweep();
    // Seen before on this frame (one element in two places): true when any copy is. Only a change to false is kept
    // with a false, so a true here takes it back to what it was, and deliver() writes nothing.
    const auto seen = std::ranges::find(m_pending, key, &Pending::key);
    if (seen != m_pending.end()) {
        if (now && !seen->now) {
            seen->now = true;
            if (State* last = m_byId.find(key)) last->value = true; // a function binding's: given true after all
        }
        return;
    }
    const bool was = previous(n, field, key, now);
    if (!now && !was) return; // nothing to write, nothing a later copy must keep
    lua::State* state = n.state();
    int ref = 0;
    if (now != was) {
        lua::pushvalue(state, n.index());
        ref = lua::ref(state);
    }
    m_pending.push_back({state, ref, key, name, handler, was, now});
}

void TrackedStates::deliver(lua::State* state) {
    if (m_pending.empty()) return;
    // Taken first: a handler that renders nothing adds none, but the list it walks must not move under it.
    m_delivering.swap(m_pending);
    lua::checkstack(state, 2);
    bool written = false;
    for (const Pending& p : m_delivering) {
        if (p.ref == 0) continue;       // a true that didn't change: no table kept
        if (p.state != state) continue; // another Lua state (a hot reload): its tables are gone with it
        // A change that another copy took back on the same frame (false, then true again) writes nothing.
        if (p.now != p.was) {
            if (lua::rawgeti(state, lua::registryIndex, p.ref) == lua::Type::Table) {
                const luaui::Node n{state, lua::gettop(state)};
                // Written like a widget's write-back: a bind() writes its source; a function binding keeps its own
                // value.
                n.set(p.name, luaui::Value{p.now});
                n.emit(p.handler, {luaui::Value{p.now}});
                written = true;
            }
            lua::pop(state);
        }
        lua::unref(state, p.ref);
    }
    m_delivering.clear();
    if (written) requestFrame(); // the frame that shows it, as this one's bindings have run
}

void TrackedStates::sweep() {
    const std::uint64_t context = contextKey();
    const int frame = ImGui::GetFrameCount();
    if (m_context != context) {
        m_byId.clear();
        m_seen.clear();
        m_context = context;
        m_swept = frame;
    }
    if (frame - m_swept >= layout::ageSweepFrames || frame < m_swept) {
        m_swept = frame;
        m_byId.eraseIf(
            [&](std::uint64_t, const State& t) { return frame - t.frame >= layout::keepFrames || t.frame > frame; });
        m_seen.eraseIf(
            [&](std::uint64_t, const Sighting& s) { return frame - s.frame >= layout::keepFrames || s.frame > frame; });
    }
}

bool TrackedStates::previous(const luaui::Node& n, const lua::Key& field, std::uint64_t key, bool now) {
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
        m_byId[key] = {now, ImGui::GetFrameCount()};
    } else {
        was = n.boolean(field, false);
    }
    return was;
}

} // namespace imlui
