// The C++ side's calls to the delegates the Lua side builds (src/resources/imlui/_dsl/containers.lua): `__count`
// resolves the model once a render, `__range` gives the delegates of the indices shown, built on demand and cached.
// Shared by ListView (a row each) and Table (the cells its columns' `cell` functions build).
export module imlui.ui.delegates;

import std;

import lua;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.types.list_model;

export namespace imlui::delegates {

/// What `__count` returned: the model's length, and the model when it is a C++ list model.
struct Counted {
    std::size_t n = 0;
    const ListModel* model = nullptr;
};

/// Calls `__count(self, cacheSize)`: the model's length (resolving it for the __range calls of this render), and the
/// model when it is a C++ list model. nullopt when it failed (reported) or the element has no `__count`.
[[nodiscard]] std::optional<Counted> count(const luaui::Node& node, int cacheSize);

/// Pushes `__range(self, first, last)` (1-based, inclusive): the delegates for those model indices, in order (an
/// entry is false for a delegate that returned nil). False, with nothing pushed, when it failed (reported).
[[nodiscard]] bool pushRange(const luaui::Node& node, std::size_t first, std::size_t last);

} // namespace imlui::delegates

module :private;

namespace imlui::delegates {

std::optional<Counted> count(const luaui::Node& node, int cacheSize) {
    lua::State* state = node.state();
    if (node.pushRaw("__count") != lua::Type::Function) {
        lua::pop(state);
        return std::nullopt;
    }
    lua::pushvalue(state, node.index());
    lua::pushinteger(state, cacheSize);
    if (!luaui::safeRead(state, 2, 2)) return std::nullopt;
    const lua::Integer n = lua::isinteger(state, -2) ? lua::tointeger(state, -2) : 0;
    const ListModel* model = ListModel::fromLua(state, -1);
    lua::pop(state, 2);
    return Counted{static_cast<std::size_t>(std::max<lua::Integer>(0, n)), model};
}

bool pushRange(const luaui::Node& node, std::size_t first, std::size_t last) {
    lua::State* state = node.state();
    if (node.pushRaw("__range") != lua::Type::Function) {
        lua::pop(state);
        return false;
    }
    lua::pushvalue(state, node.index());
    lua::pushinteger(state, static_cast<lua::Integer>(first));
    lua::pushinteger(state, static_cast<lua::Integer>(last));
    if (!luaui::safeRead(state, 3, 1)) return false;
    if (!lua::istable(state, -1)) {
        lua::pop(state);
        return false;
    }
    return true;
}

} // namespace imlui::delegates
