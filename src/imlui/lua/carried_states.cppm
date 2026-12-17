// The plain data of a Lua state's `state {}` tables, carried from the old Lua state to the new one over a hot reload.
//
// The DSL (src/resources/imlui/_dsl/state.lua, "States across a hot reload") does the matching: the old state's
// snapshot function (the registry's "imlui.stateSnapshot") returns its states' plain data, by script and by order or
// name, and the new state's DSL takes the copy from its registry ("imlui.carriedStates") when it runs. In between the
// two states are separate heaps, so the snapshot is copied out of the old one into C++ (booleans, numbers, strings and
// tables of those) and pushed into the new one. It lives for the reload only: Engine::reloadNow and
// HeadlessFrame::reload hold it in a local. Before it, saveStates has the old state's `savedState`s write their files.
export module imlui.lua.carried_states;

import std;

import lua;
import imlui.log;

export namespace imlui::luaui {

class CarriedStates {
public:
    /// The snapshot of `from`'s states: empty when it has none (no DSL, `ui.reload{ fresh = true }`) or the call
    /// failed (logged). Runs Lua in `from`, which must be idle (between frames).
    [[nodiscard]] static CarriedStates take(lua::State* from);
    /// Hands the snapshot to the DSL that `to` runs next (call it before `require "imlui"`). Nothing when empty. May
    /// raise a Lua error in `to` (out of memory): call it protected.
    void give(lua::State* to) const;
    [[nodiscard]] bool empty() const { return m_tokens.empty(); }
    /// The old script asked for a fresh reload (`ui.reload{ fresh = true }`): nothing carries over, the elements' UI
    /// states (`keepUiState`) neither.
    [[nodiscard]] bool fresh() const { return m_fresh; }

private:
    enum class Kind : std::uint8_t { False, True, Integer, Number, String, Table, End };
    /// One value, in prefix order: a table is Table, its keys and values in pairs, End.
    struct Token {
        Kind kind = Kind::False;
        lua::Integer integer = 0;
        lua::Number number = 0;
        std::string string;
    };

    /// Appends a token of kind `kind`.
    Token& add(Kind kind);
    /// Appends the value at `idx` of `state`; false (nothing appended) when it isn't plain data.
    bool read(lua::State* state, int idx, int depth);
    /// Pushes the value starting at token `i` into `state`; `i` moves past it.
    void push(lua::State* state, std::size_t& i) const;

    std::vector<Token> m_tokens;
    bool m_fresh = false;
};

/// Has `from`'s saved states (`savedState`) write what they hold unsaved (the registry's "imlui.saveStates"), before a
/// reload replaces the state, fresh or not: the new script reads their files. Runs Lua in `from`, which must be idle
/// (between frames); a failure is logged. Nothing without a state.
void saveStates(lua::State* from);

} // namespace imlui::luaui

module :private;

namespace imlui::luaui {

namespace {

/// Deeper tables aren't plain data here (the DSL's snapshot stops at 100 already): bounds the recursion.
constexpr int maxDepth = 128;
constexpr const char* snapshotKey = "imlui.stateSnapshot";
constexpr const char* carriedKey = "imlui.carriedStates";
constexpr const char* saveStatesKey = "imlui.saveStates";

} // namespace

CarriedStates CarriedStates::take(lua::State* from) {
    CarriedStates out;
    if (from == nullptr || !lua::checkstack(from, 2)) return out;
    const int top = lua::gettop(from);
    if (lua::getfield(from, lua::registryIndex, snapshotKey) == lua::Type::Function) {
        if (lua::pcall(from, 0, 1, 0) != lua::ok)
            log::warn("hot reload: reading the states failed, they start from their initial values: {}",
                      lua::toStringAny(from, -1));
        else if (lua::istable(from, -1))
            out.read(from, -1, 0);
        else if (lua::isboolean(from, -1) && !lua::toboolean(from, -1))
            out.m_fresh = true; // the snapshot function's answer to ui.reload{ fresh = true }
    }
    lua::settop(from, top);
    return out;
}

void saveStates(lua::State* from) {
    if (from == nullptr || !lua::checkstack(from, 2)) return;
    const int top = lua::gettop(from);
    if (lua::getfield(from, lua::registryIndex, saveStatesKey) == lua::Type::Function &&
        lua::pcall(from, 0, 0, 0) != lua::ok)
        log::warn("hot reload: saving the saved states failed: {}", lua::toStringAny(from, -1));
    lua::settop(from, top);
}

CarriedStates::Token& CarriedStates::add(Kind kind) {
    Token& t = m_tokens.emplace_back();
    t.kind = kind;
    return t;
}

bool CarriedStates::read(lua::State* state, int idx, int depth) {
    switch (lua::type(state, idx)) {
    case lua::Type::Boolean: add(lua::toboolean(state, idx) ? Kind::True : Kind::False); return true;
    case lua::Type::Number:
        if (lua::isinteger(state, idx))
            add(Kind::Integer).integer = lua::tointeger(state, idx);
        else
            add(Kind::Number).number = lua::tonumber(state, idx);
        return true;
    case lua::Type::String: add(Kind::String).string = lua::tostring(state, idx); return true;
    case lua::Type::Table: {
        if (depth >= maxDepth || !lua::checkstack(state, 3)) return false;
        if (lua::getmetatable(state, idx) != 0) {
            lua::pop(state);
            return false;
        }
        idx = lua::absindex(state, idx);
        add(Kind::Table);
        lua::pushnil(state);
        while (lua::next(state, idx) != 0) {
            // A pair whose key or value isn't plain is left out. A table key is never one (the DSL makes none).
            const std::size_t mark = m_tokens.size();
            if (lua::type(state, -2) == lua::Type::Table || !read(state, -2, depth + 1) || !read(state, -1, depth + 1))
                m_tokens.resize(mark);
            lua::pop(state); // the value; the key stays for next()
        }
        add(Kind::End);
        return true;
    }
    default: return false;
    }
}

void CarriedStates::give(lua::State* to) const {
    if (empty()) return;
    std::size_t i = 0;
    push(to, i);
    lua::setfield(to, lua::registryIndex, carriedKey);
}

void CarriedStates::push(lua::State* state, std::size_t& i) const {
    const Token& t = m_tokens[i++];
    switch (t.kind) {
    case Kind::False: lua::pushboolean(state, false); return;
    case Kind::True: lua::pushboolean(state, true); return;
    case Kind::Integer: lua::pushinteger(state, t.integer); return;
    case Kind::Number: lua::pushnumber(state, t.number); return;
    case Kind::String: lua::pushstring(state, t.string); return;
    case Kind::Table:
        if (!lua::checkstack(state, 3)) { // read() checked the same depth in the old state, but a value goes as a whole
            for (int open = 1; open > 0; ++i)
                open += m_tokens[i].kind == Kind::Table ? 1 : m_tokens[i].kind == Kind::End ? -1 : 0;
            lua::pushnil(state);
            return;
        }
        lua::newtable(state);
        while (m_tokens[i].kind != Kind::End) {
            push(state, i); // key
            push(state, i); // value
            lua::rawset(state, -3);
        }
        ++i;
        return;
    case Kind::End: lua::pushnil(state); return; // not reached: an End closes a Table above
    }
}

} // namespace imlui::luaui
