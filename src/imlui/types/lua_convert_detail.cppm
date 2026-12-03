// What the built-in conversions of LuaConvert<T> share (imlui.types.lua_convert_containers and _structs): their type
// names, built at compile time ("{x, y}", "'low'|'high'"), the texts of their mismatches, and reading a table as a
// sequence. Namespace imlui::lua_convert_detail; imlui.types.lua_convert doesn't export it.
//
// Templates, so they live in the interface (CODE_STYLE: templates are the exception).
export module imlui.types.lua_convert_detail;

import std;

import lua;
import imlui.types.lua_convert_core;

export namespace imlui::lua_convert_detail {

/// Writes a type name into `out`, or only counts its length (`out` null): a name is built twice at compile time, once
/// to size its storage and once to fill it.
struct NameWriter {
    char* out = nullptr;
    std::size_t size = 0;
    constexpr NameWriter& operator<<(std::string_view text) {
        for (const char c : text) {
            if (out) out[size] = c;
            ++size;
        }
        return *this;
    }
};

/// The name `Build::write(NameWriter&)` writes, built at compile time and kept in static storage (builtName<Build>).
template <class Build>
constexpr std::size_t builtNameSize() {
    NameWriter w;
    Build::write(w);
    return w.size;
}
template <class Build>
constexpr std::array<char, builtNameSize<Build>() + 1> builtNameChars() {
    std::array<char, builtNameSize<Build>() + 1> chars{};
    NameWriter w{chars.data()};
    Build::write(w);
    return chars;
}
template <class Build>
inline constexpr std::array<char, builtNameSize<Build>() + 1> builtNameStorage = builtNameChars<Build>();
template <class Build>
inline constexpr std::string_view builtName{builtNameStorage<Build>.data(), builtNameSize<Build>()};

/// Writes `parts` separated by `separator`.
template <class... Parts>
constexpr void writeJoined(NameWriter& w, std::string_view separator, const Parts&... parts) {
    bool first = true;
    ((w << (first ? std::string_view{} : separator) << std::string_view{parts}, first = false), ...);
}

/// 'low'|'mid'|'high'
template <class E>
struct EnumName {
    static constexpr void write(NameWriter& w) {
        bool first = true;
        for (const auto& [value, text] : EnumNames<E>::values) {
            w << (first ? "'" : "|'") << text << "'";
            first = false;
        }
    }
};

/// {x, y}
template <class T>
struct StructName {
    static constexpr void write(NameWriter& w) {
        w << "{";
        std::apply([&](const auto&... f) { writeJoined(w, ", ", f.name...); }, LuaFields<T>::fields);
        w << "}";
    }
};

/// {integer...}
template <class T>
struct SequenceName {
    static constexpr void write(NameWriter& w) { w << "{" << LuaConvert<T>::name << "...}"; }
};

/// {[string] = integer}
template <class T>
struct MapName {
    static constexpr void write(NameWriter& w) { w << "{[string] = " << LuaConvert<T>::name << "}"; }
};

/// {integer, string}
template <class... Ts>
struct TupleName {
    static constexpr void write(NameWriter& w) {
        w << "{";
        writeJoined(w, ", ", LuaConvert<Ts>::name...);
        w << "}";
    }
};

/// integer|string
template <class... Ts>
struct VariantName {
    static constexpr void write(NameWriter& w) { writeJoined(w, "|", LuaConvert<Ts>::name...); }
};

template <class T>
inline constexpr bool isOptional = false;
template <class T>
inline constexpr bool isOptional<std::optional<T>> = true;

/// What mismatch() says past LuaNesting::maxDepth.
[[nodiscard]] std::string tooDeep();

/// The first key of the table at `tbl` (absolute) that isn't an integer in 1..max, described for a message
/// (`key "x"`, `key 0`, `a boolean key`); empty when every key is one. Raw (lua::next): never runs Lua code.
[[nodiscard]] std::string nonSequenceKey(lua::State* s, int tbl, lua::Integer max);
/// Whether every key of the table at `tbl` (absolute) is an integer in 1..max (holes allowed): a sequence of at most
/// `max` elements.
[[nodiscard]] bool sequenceKeys(lua::State* s, int tbl, lua::Integer max);
/// How many more holes than elements a sequence may have (see sequenceLength): lua::holeSlack, as for the walk over an
/// element's children (lua::lastIndex).
inline constexpr lua::Integer maxSequenceSlack = lua::holeSlack;
/// The length of the table at `tbl` (absolute) read as a sequence: its largest key, when every key is an integer
/// >= 1 and the holes (the missing keys below it) are at most the elements + maxSequenceSlack; nullopt otherwise.
/// Not Lua's border (rawlen), which a table with holes leaves unspecified. Read straight from the table
/// (lua::intKeys): never runs Lua code.
[[nodiscard]] std::optional<lua::Integer> sequenceLength(lua::State* s, int tbl);
/// What mismatch() says for a table that has no sequenceLength(): its first key that isn't an index, else its holes.
[[nodiscard]] std::string notASequence(std::string_view name, lua::State* s, int tbl);
/// The key at `idx` described for a message, like nonSequenceKey().
[[nodiscard]] std::string describeKey(lua::State* s, int idx);
/// `"text"`, cut after 40 bytes (`"text..."`).
[[nodiscard]] std::string quoted(std::string_view text);
/// "<name> expected, got <Lua type>".
[[nodiscard]] std::string expectedGot(std::string_view name, lua::State* s, int idx);
/// `segment` ("[3]", ".x") followed by `why`: "[3].x: ..." when `why` has a path, else "[3]: ...".
[[nodiscard]] std::string prefixPath(std::string_view segment, std::string_view why);
/// The path segment of a string key: ".name" for an identifier, else `["some key"]`.
[[nodiscard]] std::string keySegment(std::string_view key);

/// The mismatch of t[i] for the table at `tbl` (absolute), prefixed with "[i]".
template <class T>
std::string elementMismatch(lua::State* s, int tbl, lua::Integer i) {
    lua::rawgeti(s, tbl, i);
    std::string why = prefixPath("[" + std::to_string(i) + "]", luaMismatch<T>(s, -1));
    lua::pop(s);
    return why;
}

/// LuaConvert<T>::check of t[i] for the table at `tbl` (absolute), read raw.
template <class T>
bool checkElement(lua::State* s, int tbl, lua::Integer i) {
    lua::rawgeti(s, tbl, i);
    const bool ok = LuaConvert<T>::check(s, -1);
    lua::pop(s);
    return ok;
}

/// LuaConvert<T>::get of t[i] for the table at `tbl` (absolute), read raw.
template <class T>
T getElement(lua::State* s, int tbl, lua::Integer i) {
    lua::rawgeti(s, tbl, i);
    T v = LuaConvert<T>::get(s, -1);
    lua::pop(s);
    return v;
}

/// luaTryGet<T> of t[i] for the table at `tbl` (absolute), read raw.
template <class T>
std::optional<T> tryGetElement(lua::State* s, int tbl, lua::Integer i) {
    lua::rawgeti(s, tbl, i);
    std::optional<T> v = luaTryGet<T>(s, -1);
    lua::pop(s);
    return v;
}

/// Sets `why` to t[i]'s mismatch and returns true when t[i] (the table at `tbl`, absolute) doesn't convert to T.
template <class T>
bool elementFails(lua::State* s, int tbl, lua::Integer i, std::string& why) {
    if (checkElement<T>(s, tbl, i)) return false;
    why = elementMismatch<T>(s, tbl, i);
    return true;
}

} // namespace imlui::lua_convert_detail

module :private;

namespace imlui::lua_convert_detail {

std::string tooDeep() {
    return "table nested more than " + std::to_string(LuaNesting::maxDepth) + " levels deep (a cycle?)";
}

std::string nonSequenceKey(lua::State* s, int tbl, lua::Integer max) {
    lua::pushnil(s);
    while (lua::next(s, tbl) != 0) {
        if (!lua::isinteger(s, -2) || lua::tointeger(s, -2) < 1 || lua::tointeger(s, -2) > max) {
            std::string key = describeKey(s, -2);
            lua::pop(s, 2);
            return key;
        }
        lua::pop(s);
    }
    return {};
}

std::optional<lua::Integer> sequenceLength(lua::State* s, int tbl) {
    const lua::IntKeys keys = lua::intKeys(s, tbl, true);
    if (keys.others > 0) return std::nullopt;
    // The keys are distinct, so maxn >= count. A list this sparse would be mostly holes: no sequence (and no loop or
    // allocation sized by a stray huge key).
    if (keys.maxn - keys.count > keys.count + maxSequenceSlack) return std::nullopt;
    return keys.maxn;
}

std::string notASequence(std::string_view name, lua::State* s, int tbl) {
    std::string key = nonSequenceKey(s, tbl, std::numeric_limits<lua::Integer>::max());
    return std::string{name} + " expected, got table with " + (key.empty() ? "too many holes" : key);
}

bool sequenceKeys(lua::State* s, int tbl, lua::Integer max) {
    lua::pushnil(s);
    while (lua::next(s, tbl) != 0) {
        if (!lua::isinteger(s, -2) || lua::tointeger(s, -2) < 1 || lua::tointeger(s, -2) > max) {
            lua::pop(s, 2);
            return false;
        }
        lua::pop(s);
    }
    return true;
}

std::string describeKey(lua::State* s, int idx) {
    switch (lua::type(s, idx)) {
    case lua::Type::String: return "key " + quoted(lua::tostring(s, idx));
    case lua::Type::Number:
        if (lua::isinteger(s, idx)) return "key " + std::to_string(lua::tointeger(s, idx));
        return std::format("key {}", lua::tonumber(s, idx));
    default: return std::string{"a "} + lua::typeName(s, idx) + " key";
    }
}

std::string quoted(std::string_view text) {
    constexpr std::size_t limit = 40;
    std::string out = "\"";
    out += text.substr(0, limit);
    out += text.size() > limit ? "...\"" : "\"";
    return out;
}

std::string expectedGot(std::string_view name, lua::State* s, int idx) {
    std::string out{name};
    out += " expected, got ";
    out += lua::typeName(s, idx);
    return out;
}

std::string prefixPath(std::string_view segment, std::string_view why) {
    std::string out{segment};
    if (!hasPath(why)) out += ": ";
    out += why;
    return out;
}

std::string keySegment(std::string_view key) {
    if (isIdentifier(key)) return "." + std::string{key};
    return "[" + quoted(key) + "]";
}

} // namespace imlui::lua_convert_detail
