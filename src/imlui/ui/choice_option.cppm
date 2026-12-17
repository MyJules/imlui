// ChoiceOption and ChoiceValue: the `options` and `value` of ComboBox, SegmentedButton and RadioGroup in Lua.
//
//   "Small"                                          a string: its text, which is also its value
//   { "Name", value = "name", icon = "arrow_sort" }  a table: the text first, then a value and an icon
//
// A value is a Lua string, integer, float or boolean and keeps its type: the control writes back what the option
// holds. Two values are equal as in Lua: 2 and 2.0 are, 2 and "2" aren't. An option that isn't changed compares in
// place (LuaConvert's equals()), with no allocation: the sync of an element reads its tables on every frame.
export module imlui.ui.choice_option;

import std;

import lua;
import imlui.theme.icons;
import imlui.theme.theme;
import imlui.types.lua_convert;
import imlui.types.lua_types;

export namespace imlui {

/// An option's value: a Lua string, integer, float or boolean.
struct ChoiceValue {
    std::variant<std::string, std::int64_t, double, bool> value;

    /// Lua's equality: an integer and a float are equal when they are the same number; other types never are.
    friend bool operator==(const ChoiceValue& a, const ChoiceValue& b);
};

/// An option of a ComboBox, SegmentedButton or RadioGroup.
struct ChoiceOption {
    std::string text;
    ChoiceValue value; ///< the text when the option gives none
    std::string icon;  ///< "" for none

    bool operator==(const ChoiceOption&) const = default;
};

/// The index of the first of `options` whose value is `value`; -1 for none (also for nullopt).
[[nodiscard]] int indexOfValue(const std::vector<ChoiceOption>& options, const std::optional<ChoiceValue>& value);

/// The options' icon names through the theme's `icons` map (appIcon()), as a skin takes them: one per option, or none
/// when no option has an icon. Made again only after reset() (the options changed) or a theme change.
class ChoiceIcons {
public:
    void reset() { m_made = false; }
    [[nodiscard]] const std::vector<std::string>& of(const std::vector<ChoiceOption>& options);

private:
    std::vector<std::string> m_icons;
    std::uint64_t m_generation = 0; ///< the themeGeneration() they were made at
    bool m_made = false;
};

template <>
struct LuaConvert<ChoiceValue> {
    static constexpr std::string_view name = "string|number|boolean";
    static std::string luaType(LuaTypes& types);
    static void push(lua::State* s, const ChoiceValue& v);
    /// A string, a number or a boolean; a number string stays a string.
    static bool check(lua::State* s, int idx);
    static ChoiceValue get(lua::State* s, int idx);
    static bool equals(lua::State* s, int idx, const ChoiceValue& v);
    static std::string mismatch(lua::State* s, int idx);
};

template <>
struct LuaConvert<ChoiceOption> {
    static constexpr std::string_view name = "string|ChoiceOption";
    static std::string luaType(LuaTypes& types);
    /// The string alone when the option has neither a value of its own nor an icon.
    static void push(lua::State* s, const ChoiceOption& v);
    static bool check(lua::State* s, int idx);
    static ChoiceOption get(lua::State* s, int idx);
    static bool equals(lua::State* s, int idx, const ChoiceOption& v);
    static std::string mismatch(lua::State* s, int idx);
};

} // namespace imlui

module :private;

namespace imlui {

namespace {

const lua::Key& valueKey() {
    static const lua::Key key{"value"};
    return key;
}

const lua::Key& iconKey() {
    static const lua::Key key{"icon"};
    return key;
}

/// Whether integer `i` and float `d` are the same number (Lua's `i == d`).
bool sameNumber(std::int64_t i, double d) {
    constexpr double limit = 9223372036854775808.0; // 2^63
    if (!(d >= -limit && d < limit) || std::trunc(d) != d) return false;
    return static_cast<std::int64_t>(d) == i;
}

/// Whether the value at `idx` is a string with the bytes of `text` (a number isn't).
bool isString(lua::State* s, int idx, std::string_view text) {
    return lua::type(s, idx) == lua::Type::String && lua::tostring(s, idx) == text;
}

bool isValueType(lua::Type t) { return t == lua::Type::String || t == lua::Type::Number || t == lua::Type::Boolean; }

/// Whether the option at `idx` has text and holds a value and an icon of the right types (a table is at `idx`).
bool tableOk(lua::State* s, int idx) {
    bool ok = lua::rawgeti(s, idx, 1) == lua::Type::String;
    lua::pop(s, 1);
    const lua::Type value = lua::rawget(s, idx, valueKey());
    ok = ok && (value == lua::Type::Nil || isValueType(value));
    lua::pop(s, 1);
    const lua::Type icon = lua::rawget(s, idx, iconKey());
    ok = ok && (icon == lua::Type::Nil || icon == lua::Type::String);
    lua::pop(s, 1);
    return ok;
}

} // namespace

bool operator==(const ChoiceValue& a, const ChoiceValue& b) {
    if (const auto* i = std::get_if<std::int64_t>(&a.value)) {
        if (const auto* d = std::get_if<double>(&b.value)) return sameNumber(*i, *d);
    } else if (const auto* d = std::get_if<double>(&a.value)) {
        if (const auto* j = std::get_if<std::int64_t>(&b.value)) return sameNumber(*j, *d);
    }
    return a.value == b.value;
}

int indexOfValue(const std::vector<ChoiceOption>& options, const std::optional<ChoiceValue>& value) {
    if (!value) return -1;
    for (std::size_t i = 0; i < options.size(); ++i)
        if (options[i].value == *value) return static_cast<int>(i);
    return -1;
}

const std::vector<std::string>& ChoiceIcons::of(const std::vector<ChoiceOption>& options) {
    if (m_made && m_generation == themeGeneration()) return m_icons;
    m_icons.clear();
    if (std::ranges::any_of(options, [](const ChoiceOption& o) { return !o.icon.empty(); }))
        for (const ChoiceOption& o : options)
            m_icons.emplace_back(appIcon(o.icon));
    m_generation = themeGeneration();
    m_made = true;
    return m_icons;
}

std::string LuaConvert<ChoiceValue>::luaType(LuaTypes& types) {
    if (types.claim("ChoiceValue"))
        types.define("ChoiceValue",
                     LuaTypes::docLines("An option's value (`ComboBox`, `SegmentedButton`, `RadioGroup`): it keeps its "
                                        "Lua type, so `2` and `\"2\"` are different values.") +
                         "---@alias ChoiceValue string|number|boolean\n");
    return "ChoiceValue";
}

void LuaConvert<ChoiceValue>::push(lua::State* s, const ChoiceValue& v) {
    std::visit(
        [&]<class V>(const V& x) {
            if constexpr (std::is_same_v<V, std::string>)
                lua::pushstring(s, x);
            else if constexpr (std::is_same_v<V, std::int64_t>)
                lua::pushinteger(s, static_cast<lua::Integer>(x));
            else if constexpr (std::is_same_v<V, double>)
                lua::pushnumber(s, x);
            else
                lua::pushboolean(s, x);
        },
        v.value);
}

bool LuaConvert<ChoiceValue>::check(lua::State* s, int idx) { return isValueType(lua::type(s, idx)); }

ChoiceValue LuaConvert<ChoiceValue>::get(lua::State* s, int idx) {
    switch (lua::type(s, idx)) {
    case lua::Type::Boolean: return {lua::toboolean(s, idx)};
    case lua::Type::Number:
        if (lua::isinteger(s, idx)) return {static_cast<std::int64_t>(lua::tointeger(s, idx))};
        return {lua::tonumber(s, idx)};
    default: return {std::string{lua::tostring(s, idx)}};
    }
}

bool LuaConvert<ChoiceValue>::equals(lua::State* s, int idx, const ChoiceValue& v) {
    switch (lua::type(s, idx)) {
    case lua::Type::String: {
        const auto* text = std::get_if<std::string>(&v.value);
        return text && lua::tostring(s, idx) == *text;
    }
    case lua::Type::Boolean: {
        const auto* b = std::get_if<bool>(&v.value);
        return b && *b == lua::toboolean(s, idx);
    }
    case lua::Type::Number: return get(s, idx) == v;
    default: return false;
    }
}

std::string LuaConvert<ChoiceValue>::mismatch(lua::State* s, int idx) {
    return std::format("a string, number or boolean expected, got {}", lua::typeName(s, idx));
}

std::string LuaConvert<ChoiceOption>::luaType(LuaTypes& types) {
    if (types.claim("ChoiceOption")) {
        const std::string value = luaTypeOf<ChoiceValue>(types);
        types.define("ChoiceOption",
                     LuaTypes::docLines("An option of a `ComboBox`, `SegmentedButton` or `RadioGroup` with more than "
                                        "its text: `{ \"Name\", value = \"name\", icon = \"sort\" }`.") +
                         "---@class ChoiceOption\n---@field [1] string The text shown.\n" +
                         LuaTypes::docLines("What `value` is when it is picked (default: the text).") +
                         "---@field value? " + value + "\n" +
                         LuaTypes::docLines("An icon's name, where the control shows icons.") +
                         "---@field icon? string\n");
    }
    return "string|ChoiceOption";
}

void LuaConvert<ChoiceOption>::push(lua::State* s, const ChoiceOption& v) {
    const auto* text = std::get_if<std::string>(&v.value.value);
    if (v.icon.empty() && text && *text == v.text) return lua::pushstring(s, v.text);
    lua::checkstack(s, 2);
    lua::createtable(s, 1, 2);
    lua::pushstring(s, v.text);
    lua::rawseti(s, -2, 1);
    LuaConvert<ChoiceValue>::push(s, v.value);
    lua::setfield(s, -2, "value");
    if (!v.icon.empty()) {
        lua::pushstring(s, v.icon);
        lua::setfield(s, -2, "icon");
    }
}

bool LuaConvert<ChoiceOption>::check(lua::State* s, int idx) {
    const lua::Type t = lua::type(s, idx);
    if (t == lua::Type::String) return true;
    if (t != lua::Type::Table || !lua::checkstack(s, 2)) return false;
    return tableOk(s, lua::absindex(s, idx));
}

ChoiceOption LuaConvert<ChoiceOption>::get(lua::State* s, int idx) {
    ChoiceOption v;
    if (lua::type(s, idx) == lua::Type::String) {
        v.text = lua::tostring(s, idx);
        v.value.value = v.text;
        return v;
    }
    lua::checkstack(s, 2);
    idx = lua::absindex(s, idx);
    lua::rawgeti(s, idx, 1);
    v.text = lua::tostring(s, -1);
    lua::pop(s, 1);
    if (lua::rawget(s, idx, valueKey()) == lua::Type::Nil)
        v.value.value = v.text;
    else
        v.value = LuaConvert<ChoiceValue>::get(s, -1);
    lua::pop(s, 1);
    if (lua::rawget(s, idx, iconKey()) == lua::Type::String) v.icon = lua::tostring(s, -1);
    lua::pop(s, 1);
    return v;
}

bool LuaConvert<ChoiceOption>::equals(lua::State* s, int idx, const ChoiceOption& v) {
    const lua::Type t = lua::type(s, idx);
    if (t == lua::Type::String) {
        const auto* text = std::get_if<std::string>(&v.value.value);
        return v.icon.empty() && text && *text == v.text && lua::tostring(s, idx) == v.text;
    }
    if (t != lua::Type::Table || !lua::checkstack(s, 2)) return false;
    idx = lua::absindex(s, idx);
    lua::rawgeti(s, idx, 1);
    bool same = isString(s, -1, v.text);
    lua::pop(s, 1);
    if (!same) return false;
    if (lua::rawget(s, idx, valueKey()) == lua::Type::Nil) {
        const auto* text = std::get_if<std::string>(&v.value.value);
        same = text && *text == v.text;
    } else {
        same = LuaConvert<ChoiceValue>::equals(s, -1, v.value);
    }
    lua::pop(s, 1);
    if (!same) return false;
    const lua::Type icon = lua::rawget(s, idx, iconKey());
    same = icon == lua::Type::Nil ? v.icon.empty() : isString(s, -1, v.icon);
    lua::pop(s, 1);
    return same;
}

std::string LuaConvert<ChoiceOption>::mismatch(lua::State* s, int idx) {
    if (lua::type(s, idx) != lua::Type::Table)
        return std::format("an option (a string, or a table with its text first) expected, got {}",
                           lua::typeName(s, idx));
    lua::checkstack(s, 2);
    idx = lua::absindex(s, idx);
    std::string why;
    if (lua::rawgeti(s, idx, 1) != lua::Type::String)
        why = std::format("[1]: the option's text (a string) expected, got {}", lua::typeName(s, -1));
    lua::pop(s, 1);
    if (!why.empty()) return why;
    if (const lua::Type value = lua::rawget(s, idx, valueKey()); value != lua::Type::Nil && !isValueType(value))
        why = ".value: " + LuaConvert<ChoiceValue>::mismatch(s, -1);
    lua::pop(s, 1);
    if (!why.empty()) return why;
    if (const lua::Type icon = lua::rawget(s, idx, iconKey()); icon != lua::Type::Nil && icon != lua::Type::String)
        why = std::format(".icon: an icon's name (a string) expected, got {}", lua::typeName(s, -1));
    lua::pop(s, 1);
    return why;
}

} // namespace imlui
