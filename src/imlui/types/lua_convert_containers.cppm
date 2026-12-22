// LuaConvert<T> of the containers: std::vector, std::map and std::unordered_map with string keys, std::pair,
// std::tuple, std::variant and std::monostate (nil). See imlui.types.lua_convert_core for the protocol; import
// imlui.types.lua_convert, which has every built-in conversion.
//
// Templates, so everything lives in the interface (CODE_STYLE: templates are the exception).
export module imlui.types.lua_convert_containers;

import std;

import lua;
import imlui.types.lua_types;
import imlui.types.lua_convert_core;
import imlui.types.lua_convert_detail;

namespace imlui::lua_convert_detail {

/// luaEquals<T> of the value on top of the stack, of Lua type `t`, to `v`: an element of a list compared in place. A
/// number to a numeric T is read at once, without asking again whether it converts (the most of a plot's samples).
template <class T>
bool elementEqualsTop(lua::State* s, lua::Type t, const T& v) {
    if constexpr ((std::is_arithmetic_v<T> && !std::is_same_v<T, bool>) || std::is_same_v<T, Sample>) {
        if (t == lua::Type::Number) return LuaConvert<T>::get(s, -1) == v;
    }
    return luaEquals<T>(s, -1, v);
}

/// The entry of `m` under the Lua string `key`: looked up by the view when the map's comparison takes one, else by a
/// copy of it.
template <class Map>
auto findKey(const Map& m, std::string_view key) {
    if constexpr (requires { m.find(key); })
        return m.find(key);
    else
        return m.find(std::string{key});
}

/// A table with string keys <-> a map keyed by std::string (std::map, std::unordered_map).
template <class Map>
struct MapConvert {
    using Value = typename Map::mapped_type;
    static constexpr std::string_view name = builtName<MapName<Value>>;
    static std::string luaType(LuaTypes& types) { return "table<string, " + luaTypeOf<Value>(types) + ">"; }
    static void push(lua::State* s, const Map& m) {
        lua::checkstack(s, 3);
        lua::createtable(s, 0, static_cast<int>(m.size()));
        for (const auto& [key, value] : m) {
            lua::pushstring(s, key);
            LuaConvert<Value>::push(s, value);
            lua::rawset(s, -3);
        }
    }
    /// Every key must be a string (a number key fails: `{ "a" }` is no map) and every value convert.
    static bool check(lua::State* s, int idx) {
        const LuaNesting nesting;
        if (!nesting.ok() || !lua::istable(s, idx) || !lua::checkstack(s, 3)) return false;
        idx = lua::absindex(s, idx);
        lua::pushnil(s);
        while (lua::next(s, idx) != 0) {
            if (lua::type(s, -2) != lua::Type::String || !LuaConvert<Value>::check(s, -1)) {
                lua::pop(s, 2);
                return false;
            }
            lua::pop(s);
        }
        return true;
    }
    /// The first key that isn't a string, or the first value that doesn't convert: `.x: number expected, got string`.
    static std::string mismatch(lua::State* s, int idx) {
        const LuaNesting nesting;
        if (!nesting.ok()) return tooDeep();
        if (!lua::istable(s, idx) || !lua::checkstack(s, 3)) return expectedGot(name, s, idx);
        idx = lua::absindex(s, idx);
        lua::pushnil(s);
        while (lua::next(s, idx) != 0) {
            std::string why;
            if (lua::type(s, -2) != lua::Type::String)
                why = std::string{name} + " expected, got table with " + describeKey(s, -2);
            else if (!LuaConvert<Value>::check(s, -1))
                why = prefixPath(keySegment(lua::tostring(s, -2)), luaMismatch<Value>(s, -1));
            if (!why.empty()) {
                lua::pop(s, 2);
                return why;
            }
            lua::pop(s);
        }
        return expectedGot(name, s, idx);
    }
    static Map get(lua::State* s, int idx) {
        lua::checkstack(s, 3);
        idx = lua::absindex(s, idx);
        Map out;
        lua::pushnil(s);
        while (lua::next(s, idx) != 0) {
            out.insert_or_assign(std::string{lua::tostring(s, -2)}, LuaConvert<Value>::get(s, -1));
            lua::pop(s);
        }
        return out;
    }
    /// check() and get() in one pass.
    static std::optional<Map> tryGet(lua::State* s, int idx) {
        const LuaNesting nesting;
        if (!nesting.ok() || !lua::istable(s, idx) || !lua::checkstack(s, 3)) return std::nullopt;
        idx = lua::absindex(s, idx);
        Map out;
        lua::pushnil(s);
        while (lua::next(s, idx) != 0) {
            std::optional<Value> v;
            if (lua::type(s, -2) == lua::Type::String) v = luaTryGet<Value>(s, -1);
            if (!v) {
                lua::pop(s, 2);
                return std::nullopt;
            }
            out.insert_or_assign(std::string{lua::tostring(s, -2)}, std::move(*v));
            lua::pop(s);
        }
        return out;
    }
    /// One pass over the table, comparing in place: every key a string that `m` holds, its value equal to m's, and as
    /// many keys as `m` has (Lua's keys are distinct, so each of m's was met once).
    static bool equals(lua::State* s, int idx, const Map& m)
        requires std::equality_comparable<Value>
    {
        if (!lua::istable(s, idx) || !lua::checkstack(s, 3)) return false;
        idx = lua::absindex(s, idx);
        std::size_t seen = 0;
        lua::pushnil(s);
        while (lua::next(s, idx) != 0) {
            bool same = false;
            if (lua::type(s, -2) == lua::Type::String) {
                const auto it = findKey(m, lua::tostring(s, -2));
                same = it != m.end() && luaEquals<Value>(s, -1, it->second);
            }
            if (!same) {
                lua::pop(s, 2);
                return false;
            }
            ++seen;
            lua::pop(s);
        }
        return seen == m.size();
    }
};

/// A Lua sequence {a, b, ...} <-> std::pair / std::tuple: element i converts as the i-th type. A longer sequence, or a
/// table with other keys, fails check(); missing trailing elements are nil (which a std::optional element takes).
template <class Tuple, class... Ts>
struct TupleConvert {
    static constexpr std::string_view name = builtName<TupleName<Ts...>>;
    /// A LuaLS tuple: "[integer, string]".
    static std::string luaType(LuaTypes& types) {
        std::string out = "[";
        bool first = true;
        ((out += (first ? "" : ", ") + luaTypeOf<Ts>(types), first = false), ...);
        return out + "]";
    }
    static void push(lua::State* s, const Tuple& v) {
        lua::checkstack(s, 2);
        lua::createtable(s, static_cast<int>(sizeof...(Ts)), 0);
        std::apply(
            [&](const auto&... e) {
                lua::Integer i = 0;
                ((LuaConvert<Ts>::push(s, e), lua::rawseti(s, -2, ++i)), ...);
            },
            v);
    }
    static bool check(lua::State* s, int idx) {
        const LuaNesting nesting;
        if (!nesting.ok() || !lua::istable(s, idx) || !lua::checkstack(s, 3)) return false;
        idx = lua::absindex(s, idx);
        if (!sequenceKeys(s, idx, static_cast<lua::Integer>(sizeof...(Ts)))) return false;
        return [&]<std::size_t... I>(std::index_sequence<I...>) {
            return (checkElement<Ts>(s, idx, static_cast<lua::Integer>(I + 1)) && ...);
        }(std::index_sequence_for<Ts...>{});
    }
    static std::string mismatch(lua::State* s, int idx) {
        const LuaNesting nesting;
        if (!nesting.ok()) return tooDeep();
        if (!lua::istable(s, idx) || !lua::checkstack(s, 3)) return expectedGot(name, s, idx);
        idx = lua::absindex(s, idx);
        if (std::string key = nonSequenceKey(s, idx, static_cast<lua::Integer>(sizeof...(Ts))); !key.empty())
            return std::string{name} + " expected, got table with " + key;
        std::string why;
        [&]<std::size_t... I>(std::index_sequence<I...>) {
            // `||` stops at the first element that doesn't convert.
            static_cast<void>((elementFails<Ts>(s, idx, static_cast<lua::Integer>(I + 1), why) || ...));
        }(std::index_sequence_for<Ts...>{});
        return why.empty() ? expectedGot(name, s, idx) : why;
    }
    static Tuple get(lua::State* s, int idx) {
        lua::checkstack(s, 2);
        idx = lua::absindex(s, idx);
        // Braced initialization: the elements are read in order.
        return [&]<std::size_t... I>(std::index_sequence<I...>) {
            return Tuple{getElement<Ts>(s, idx, static_cast<lua::Integer>(I + 1))...};
        }(std::index_sequence_for<Ts...>{});
    }
};

} // namespace imlui::lua_convert_detail

export namespace imlui {

/// A Lua sequence {v1, v2, ...}: a table whose keys are all integers 1..n (`{}` is an empty one; `{x = 1}` and
/// `{1, x = 2}` are no sequences). Reading checks every element. n is the largest key, however the table was built,
/// so a hole (a nil below it) is an element that must convert from nil: a std::nullopt in a vector<optional<T>>, an
/// error for a vector<int>. A table with more holes than elements + 16 is no sequence ("too many holes"). Pushing
/// leaves a std::nullopt out (a hole), so trailing nullopts don't come back: {1, nullopt} reads back as {1}.
template <class T>
struct LuaConvert<std::vector<T>> {
    static constexpr std::string_view name = lua_convert_detail::builtName<lua_convert_detail::SequenceName<T>>;
    static std::string luaType(LuaTypes& types) { return LuaTypes::grouped(luaTypeOf<T>(types)) + "[]"; }
    static void push(lua::State* s, const std::vector<T>& v) {
        lua::checkstack(s, 2);
        lua::createtable(s, static_cast<int>(v.size()), 0);
        lua::Integer i = 0;
        for (const auto& e : v) {
            LuaConvert<T>::push(s, e);
            lua::rawseti(s, -2, ++i);
        }
    }
    static bool check(lua::State* s, int idx) {
        const LuaNesting nesting;
        if (!nesting.ok() || !lua::istable(s, idx) || !lua::checkstack(s, 3)) return false;
        idx = lua::absindex(s, idx);
        const std::optional<lua::Integer> length = lua_convert_detail::sequenceLength(s, idx);
        if (!length) return false;
        const lua::Integer n = *length;
        for (lua::Integer i = 1; i <= n; ++i)
            if (!lua_convert_detail::checkElement<T>(s, idx, i)) return false;
        return true;
    }
    /// A key that isn't an index (`got table with key "x"`), or the first element that doesn't convert
    /// (`[3].x: number expected, got string`).
    static std::string mismatch(lua::State* s, int idx) {
        const LuaNesting nesting;
        if (!nesting.ok()) return lua_convert_detail::tooDeep();
        if (!lua::istable(s, idx) || !lua::checkstack(s, 3)) return lua_convert_detail::expectedGot(name, s, idx);
        idx = lua::absindex(s, idx);
        const std::optional<lua::Integer> length = lua_convert_detail::sequenceLength(s, idx);
        if (!length) return lua_convert_detail::notASequence(name, s, idx);
        const lua::Integer n = *length;
        for (lua::Integer i = 1; i <= n; ++i)
            if (!lua_convert_detail::checkElement<T>(s, idx, i))
                return lua_convert_detail::elementMismatch<T>(s, idx, i);
        return lua_convert_detail::expectedGot(name, s, idx);
    }
    static std::vector<T> get(lua::State* s, int idx) {
        lua::checkstack(s, 2);
        idx = lua::absindex(s, idx);
        const lua::Integer n = lua_convert_detail::sequenceLength(s, idx).value_or(0);
        std::vector<T> out;
        out.reserve(static_cast<std::size_t>(n));
        for (lua::Integer i = 1; i <= n; ++i)
            out.push_back(lua_convert_detail::getElement<T>(s, idx, i));
        return out;
    }
    /// check() and get() in one pass.
    static std::optional<std::vector<T>> tryGet(lua::State* s, int idx) {
        const LuaNesting nesting;
        if (!nesting.ok() || !lua::istable(s, idx) || !lua::checkstack(s, 3)) return std::nullopt;
        idx = lua::absindex(s, idx);
        const std::optional<lua::Integer> length = lua_convert_detail::sequenceLength(s, idx);
        if (!length) return std::nullopt;
        const lua::Integer n = *length;
        std::vector<T> out;
        out.reserve(static_cast<std::size_t>(n));
        for (lua::Integer i = 1; i <= n; ++i) {
            std::optional<T> e = lua_convert_detail::tryGetElement<T>(s, idx, i);
            if (!e) return std::nullopt;
            out.push_back(std::move(*e));
        }
        return out;
    }
    /// Compares each element in place: the table's keys read straight from it (lua::intKeys: only integer keys, the
    /// largest v's size), then t[1..size] by index, each equal to v's (a hole to a nullopt). False for a v that get()
    /// can't give back (trailing nullopts, too many holes). A property sync re-reads a list prop on every frame (a Lua
    /// table can change in place), so this is a plot's per-frame cost: one indexed read per element, and a number
    /// element compared without asking again whether it is one (elementEqualsTop), where a walk with lua::next pushed
    /// each key too and looked up where it was.
    static bool equals(lua::State* s, int idx, const std::vector<T>& v)
        requires std::equality_comparable<T>
    {
        if (!lua::istable(s, idx) || !lua::checkstack(s, 2)) return false;
        idx = lua::absindex(s, idx);
        const auto size = static_cast<lua::Integer>(v.size());
        if constexpr (lua_convert_detail::isOptional<T>) {
            if (!v.empty() && !v.back()) return false; // a trailing nullopt doesn't come back
        }
        const lua::IntKeys keys = lua::intKeys(s, idx, false);
        if (keys.others != 0 || keys.maxn != size) return false;
        lua::Integer present = 0; // the elements that aren't holes
        for (lua::Integer i = 1; i <= size; ++i) {
            const lua::Type t = lua::rawgeti(s, idx, i);
            const bool same = lua_convert_detail::elementEqualsTop<T>(s, t, v[static_cast<std::size_t>(i - 1)]);
            lua::pop(s);
            if (!same) return false;
            if (t != lua::Type::Nil) ++present;
        }
        // As sequenceLength() reads it: a hole is an element only while they are few (a nil equals a nullopt, or a
        // `false` of a vector<bool>, inside a list get() refuses as too sparse).
        return size - present <= present + lua_convert_detail::maxSequenceSlack;
    }
};

/// A table with string keys (every key must be a string).
template <class T, class Compare, class Alloc>
struct LuaConvert<std::map<std::string, T, Compare, Alloc>>
    : lua_convert_detail::MapConvert<std::map<std::string, T, Compare, Alloc>> {};

/// A table with string keys (every key must be a string).
template <class T, class Hash, class Equal, class Alloc>
struct LuaConvert<std::unordered_map<std::string, T, Hash, Equal, Alloc>>
    : lua_convert_detail::MapConvert<std::unordered_map<std::string, T, Hash, Equal, Alloc>> {};

/// A sequence {first, second}.
template <class A, class B>
struct LuaConvert<std::pair<A, B>> : lua_convert_detail::TupleConvert<std::pair<A, B>, A, B> {};

/// A sequence {a, b, ...}.
template <class... Ts>
struct LuaConvert<std::tuple<Ts...>> : lua_convert_detail::TupleConvert<std::tuple<Ts...>, Ts...> {};

/// nil: the empty alternative of a std::variant.
template <>
struct LuaConvert<std::monostate> {
    static constexpr std::string_view name = "nil";
    static std::string luaType() { return "nil"; }
    static void push(lua::State* s, std::monostate);
    static bool check(lua::State* s, int idx);
    static std::monostate get(lua::State*, int) { return {}; }
};

/// Pushes the active alternative. Reading takes the first alternative whose check() passes, so list the specific ones
/// first: `bool` takes every value and `std::string` takes numbers. `{}` is both an empty sequence and an empty map:
/// whichever of those alternatives comes first takes it.
template <class... Ts>
struct LuaConvert<std::variant<Ts...>> {
    static constexpr std::string_view name = lua_convert_detail::builtName<lua_convert_detail::VariantName<Ts...>>;
    static constexpr bool takesFunction = (takesLuaFunction<Ts>() || ...);
    /// "integer|string"; with std::monostate, "nil" is one of the alternatives.
    static std::string luaType(LuaTypes& types) {
        std::string out;
        ((out += (out.empty() ? "" : "|") + LuaTypes::grouped(luaTypeOf<Ts>(types))), ...);
        return out;
    }
    static void push(lua::State* s, const std::variant<Ts...>& v) {
        std::visit([&]<class A>(const A& a) { LuaConvert<A>::push(s, a); }, v);
    }
    static bool check(lua::State* s, int idx) { return (LuaConvert<Ts>::check(s, idx) || ...); }
    /// When exactly one alternative failed inside the value (its mismatch has a path: the value had its shape), that
    /// one's: "[2]: number expected, got string". Otherwise "integer|{x, y} expected, got string".
    static std::string mismatch(lua::State* s, int idx) {
        std::string found;
        int inside = 0;
        const auto look = [&](std::string why) {
            if (lua_convert_detail::hasPath(why) && ++inside == 1) found = std::move(why);
        };
        (look(luaMismatch<Ts>(s, idx)), ...);
        return inside == 1 ? found : lua_convert_detail::expectedGot(name, s, idx);
    }
    static std::variant<Ts...> get(lua::State* s, int idx) {
        std::optional<std::variant<Ts...>> out;
        // `||` stops at the first alternative that passes.
        static_cast<void>((getAs<Ts>(s, idx, out) || ...));
        return out ? std::move(*out) : std::variant<Ts...>{};
    }
    /// check() and get() in one pass: the first alternative that reads the value.
    static std::optional<std::variant<Ts...>> tryGet(lua::State* s, int idx) {
        std::optional<std::variant<Ts...>> out;
        // `||` stops at the first alternative that reads it.
        static_cast<void>((tryGetAs<Ts>(s, idx, out) || ...));
        return out;
    }
    /// get() takes the first alternative whose check() passes: equal when none before v's alternative takes the value
    /// and v's alternative compares equal to it.
    static bool equals(lua::State* s, int idx, const std::variant<Ts...>& v)
        requires(std::equality_comparable<Ts> && ...)
    {
        bool equal = false;
        [&]<std::size_t... I>(std::index_sequence<I...>) {
            // `||` stops at v's alternative, or at an earlier one that takes the value.
            static_cast<void>((equalsAt<I>(s, idx, v, equal) || ...));
        }(std::index_sequence_for<Ts...>{});
        return equal;
    }

private:
    /// equals() at alternative I: returns true when it decided (`equal` set).
    template <std::size_t I>
    static bool equalsAt(lua::State* s, int idx, const std::variant<Ts...>& v, bool& equal) {
        using A = std::variant_alternative_t<I, std::variant<Ts...>>;
        if (v.index() == I) {
            equal = luaEquals<A>(s, idx, std::get<I>(v));
            return true;
        }
        return LuaConvert<A>::check(s, idx); // an earlier alternative takes it: not equal (`equal` stays false)
    }

    template <class A>
    static bool tryGetAs(lua::State* s, int idx, std::optional<std::variant<Ts...>>& out) {
        std::optional<A> v = luaTryGet<A>(s, idx);
        if (!v) return false;
        out.emplace(std::in_place_type<A>, std::move(*v));
        return true;
    }
    template <class A>
    static bool getAs(lua::State* s, int idx, std::optional<std::variant<Ts...>>& out) {
        if (!LuaConvert<A>::check(s, idx)) return false;
        out.emplace(std::in_place_type<A>, LuaConvert<A>::get(s, idx));
        return true;
    }
};

} // namespace imlui

module :private;

namespace imlui {

void LuaConvert<std::monostate>::push(lua::State* s, std::monostate) { lua::pushnil(s); }
bool LuaConvert<std::monostate>::check(lua::State* s, int idx) { return lua::isnoneornil(s, idx); }

} // namespace imlui
