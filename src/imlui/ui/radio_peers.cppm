// Radio groups: the RadioButtons and MenuItems that share a Lua-side `group` value act as one group.
// src/resources/imlui/_dsl/elements.lua wraps both constructors and puts the group's member set (a weak-keyed table) in
// the element's `__radioGroup`; choosing a member writes `checked = false` to the others through their bindings.
export module imlui.ui.radio_peers;

import lua;
import imlui.lua.node;

export namespace imlui {

/// Whether the element has a `group` (its `__radioGroup` member set).
[[nodiscard]] bool inRadioGroup(const luaui::Node& n);
/// Writes `checked = false` to the other members of the element's `group` (through their `bind`s; a function binding
/// is left alone). Nothing without a group.
void uncheckRadioPeers(const luaui::Node& n);

} // namespace imlui

module :private;

namespace imlui {

bool inRadioGroup(const luaui::Node& n) {
    lua::State* state = n.state();
    const int base = lua::gettop(state);
    const bool grouped = n.pushRaw("__radioGroup") == lua::Type::Table;
    lua::settop(state, base);
    return grouped;
}

void uncheckRadioPeers(const luaui::Node& n) {
    lua::State* state = n.state();
    const int base = lua::gettop(state);
    if (n.pushRaw("__radioGroup") == lua::Type::Table) {
        // Collect first: Node::set may run Lua (bindings) that changes the group.
        const int group = lua::gettop(state);
        lua::pushnil(state);
        while (lua::next(state, group) != 0) {
            lua::pop(state); // value; the key stays for lua::next
            // A copy of the key becomes next()'s cursor, leaving the original collected below it.
            if (lua::istable(state, -1) && lua::topointer(state, -1) != n.ptr() && lua::checkstack(state, 2))
                lua::pushvalue(state, -1);
        }
        for (int i = group + 1; i <= lua::gettop(state); ++i)
            luaui::Node{state, i}.set("checked", false);
    }
    lua::settop(state, base);
}

} // namespace imlui
