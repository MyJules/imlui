// TrackedStates: writes an opt-in two-way bool prop that the renderer keeps for an element (`hovered`, `pressed`,
// `dropHovered`, `dragging`) when it changes. One per prop, by the Renderer's PointerProps and DragDrop.
export module imlui.ui.tracked_states;

import std;

import lua;
import imgui;
import imlui.runtime.context_key;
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

    /// Their size, for the cache registry (the Renderer's "renderer.tracked").
    struct Size {
        std::size_t entries = 0;
        std::size_t bytes = 0;

        Size operator+(const Size& other) const { return {entries + other.entries, bytes + other.bytes}; }
    };
    [[nodiscard]] Size size() const { return {m_byId.size(), m_byId.bytes()}; }

private:
    /// What an element with a function binding was last given. One that isn't rendered for a while (hidden, gone) loses
    /// its entry; it compares with the read again when it next renders.
    struct State {
        bool value = false;
        int frame = -1; ///< the last frame it was tracked on
    };

    std::uint64_t m_context = 0; ///< the key of the ImGui context they are of (contextKey())
    int m_swept = 0;
    IdMap<State> m_byId;
};

} // namespace imlui

module :private;

namespace imlui {

bool TrackedStates::write(const luaui::Node& n, const lua::Key& field, const char* name, std::uint64_t key, bool now) {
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
    if (now == was) return false;
    // Written like a widget's write-back: a bind() writes its source; a function binding keeps its own value.
    n.set(name, luaui::Value{now});
    return true;
}

} // namespace imlui
