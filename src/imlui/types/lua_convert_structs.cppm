// LuaConvert<T> of an enum with EnumNames<E> (its names, as strings) and of a struct with LuaFields<T> (a table with
// its fields as string keys). See imlui.types.lua_convert_core for the protocol and for EnumNames and LuaFields; import
// imlui.types.lua_convert, which has every built-in conversion.
//
// Templates, so everything lives in the interface (CODE_STYLE: templates are the exception).
export module imlui.types.lua_convert_structs;

import std;

import lua;
import imlui.types.lua_types;
import imlui.types.lua_convert_core;
import imlui.types.lua_convert_detail;

export namespace imlui {

/// An enum with EnumNames<E>: its names, as strings.
template <LuaNamedEnum E>
struct LuaConvert<E> {
    // One name per value, so a value reads back as the name it was written as.
    static_assert(
        [] {
            const auto& values = EnumNames<E>::values;
            for (std::size_t i = 0; i < std::size(values); ++i)
                for (std::size_t j = i + 1; j < std::size(values); ++j)
                    if (values[i].first == values[j].first) return false;
            return true;
        }(),
        "EnumNames<E>::values gives a value two names");
    static constexpr std::string_view name = [] {
        if constexpr (requires { std::string_view{EnumNames<E>::name}; })
            return std::string_view{EnumNames<E>::name};
        else
            return lua_convert_detail::builtName<lua_convert_detail::EnumName<E>>;
    }();
    /// A union of string literals, declared as an `---@alias` when EnumNames<E> has a `name` that is an identifier.
    static std::string luaType(LuaTypes& types) {
        std::string names;
        for (const auto& [value, text] : EnumNames<E>::values)
            names += (names.empty() ? "" : "|") + LuaTypes::quoted(text);
        if (names.empty()) names = "string";
        if constexpr (requires { std::string_view{EnumNames<E>::name}; }) {
            const std::string_view alias = EnumNames<E>::name;
            if (LuaTypes::isIdentifier(alias)) {
                if (types.claim(alias))
                    types.define(alias, LuaTypes::docLines(enumDoc()) + "---@alias " + std::string{alias} + " " +
                                            names + "\n");
                return std::string{alias};
            }
        }
        return names;
    }
    static void push(lua::State* s, E v) {
        for (const auto& [value, text] : EnumNames<E>::values) {
            if (value == v) {
                lua::pushstring(s, text);
                return;
            }
        }
        // No name: the underlying integer, so the value isn't lost (it doesn't read back).
        lua::pushinteger(s, static_cast<lua::Integer>(static_cast<std::underlying_type_t<E>>(v)));
    }
    /// One of the names, as a string (case-sensitive). Numbers don't convert.
    static bool check(lua::State* s, int idx) { return find(s, idx).has_value(); }
    static E get(lua::State* s, int idx) { return find(s, idx).value_or(E{}); }
    /// Shows the string it got and, for a named enum, its names too: `'low'|'high' expected, got string "medium"`,
    /// `Quality ('low'|'high') expected, got string "medium"`.
    static std::string mismatch(lua::State* s, int idx) {
        if (lua::type(s, idx) != lua::Type::String) return lua_convert_detail::expectedGot(name, s, idx);
        return expectedNames() + " expected, got string " + lua_convert_detail::quoted(lua::tostring(s, idx));
    }

private:
    /// What a mismatch says was expected: the names, after the enum's own name when it has one.
    static std::string expectedNames() {
        constexpr std::string_view names = lua_convert_detail::builtName<lua_convert_detail::EnumName<E>>;
        if (name == names) return std::string{names};
        return std::string{name} + " (" + std::string{names} + ")";
    }
    static constexpr std::string_view enumDoc() {
        if constexpr (requires { std::string_view{EnumNames<E>::doc}; })
            return EnumNames<E>::doc;
        else
            return {};
    }
    static std::optional<E> find(lua::State* s, int idx) {
        if (lua::type(s, idx) != lua::Type::String) return std::nullopt;
        const std::string_view text = lua::tostring(s, idx);
        for (const auto& [value, n] : EnumNames<E>::values)
            if (n == text) return value;
        return std::nullopt;
    }
};

/// A struct with LuaFields<T>: a table with its fields as string keys (see LuaFields).
template <LuaStruct T>
struct LuaConvert<T> {
    static constexpr std::string_view name = [] {
        if constexpr (requires { std::string_view{LuaFields<T>::name}; })
            return std::string_view{LuaFields<T>::name};
        else
            return lua_convert_detail::builtName<lua_convert_detail::StructName<T>>;
    }();
    /// A `---@class` with a field per LuaField when LuaFields<T> has a `name` that is an identifier, else an inline
    /// table type ("{ x: number, y: number }"). The class's fields are required when the struct is output only (see
    /// LuaFields), else optional: a missing one keeps its default. Records the use in the current flow (LuaTypes::use)
    /// and describes the fields in it, so the structs inside get it too (Output for an `outputOnly` one).
    static std::string luaType(LuaTypes& types) {
        if constexpr (requires { std::string_view{LuaFields<T>::name}; }) {
            const std::string_view cls = LuaFields<T>::name;
            if (LuaTypes::isIdentifier(cls)) {
                const LuaTypes::Flow outer = types.flow();
                if constexpr (declaredOutputOnly()) types.setFlow(LuaTypes::Flow::Output);
                const bool newUse = types.use(cls);
                if (types.claim(cls))
                    types.define(cls, declaration(cls, types));
                else if (newUse) // a use in another flow: the structs inside get it too
                    std::apply([&](const auto&... f) { (static_cast<void>(fieldLuaType(f, types)), ...); },
                               LuaFields<T>::fields);
                types.setFlow(outer);
                return std::string{cls};
            }
        }
        std::string out = "{ ";
        bool first = true;
        std::apply(
            [&](const auto&... f) {
                ((out += (first ? "" : ", ") + std::string{f.name} + ": " + fieldLuaType(f, types), first = false),
                 ...);
            },
            LuaFields<T>::fields);
        return out + " }";
    }
    static void push(lua::State* s, const T& v) {
        lua::checkstack(s, 2);
        constexpr auto count = std::tuple_size_v<std::remove_cvref_t<decltype(LuaFields<T>::fields)>>;
        lua::createtable(s, 0, static_cast<int>(count));
        std::apply([&](const auto&... f) { (pushField(s, v.*(f.member), f.name), ...); }, LuaFields<T>::fields);
    }
    /// A table whose fields convert (read raw). A missing (nil) field passes: it keeps its default.
    static bool check(lua::State* s, int idx) {
        const LuaNesting nesting;
        if (!nesting.ok() || !lua::istable(s, idx) || !lua::checkstack(s, 2)) return false;
        idx = lua::absindex(s, idx);
        return std::apply([&](const auto&... f) { return (checkField(s, idx, f) && ...); }, LuaFields<T>::fields);
    }
    /// The first present field that doesn't convert: `.from.x: number expected, got string`.
    static std::string mismatch(lua::State* s, int idx) {
        const LuaNesting nesting;
        if (!nesting.ok()) return lua_convert_detail::tooDeep();
        if (!lua::istable(s, idx) || !lua::checkstack(s, 2)) return lua_convert_detail::expectedGot(name, s, idx);
        idx = lua::absindex(s, idx);
        std::string why;
        std::apply([&](const auto&... f) { static_cast<void>((fieldFails(s, idx, f, why) || ...)); },
                   LuaFields<T>::fields);
        return why.empty() ? lua_convert_detail::expectedGot(name, s, idx) : why;
    }
    static T get(lua::State* s, int idx) {
        lua::checkstack(s, 2);
        idx = lua::absindex(s, idx);
        T out{};
        std::apply([&](const auto&... f) { (getField(s, idx, out.*(f.member), f.name), ...); }, LuaFields<T>::fields);
        return out;
    }
    /// check() and get() in one pass.
    static std::optional<T> tryGet(lua::State* s, int idx) {
        const LuaNesting nesting;
        if (!nesting.ok() || !lua::istable(s, idx) || !lua::checkstack(s, 2)) return std::nullopt;
        idx = lua::absindex(s, idx);
        std::optional<T> out{std::in_place};
        T& value = *out;
        // `&&` stops at the first field that doesn't convert.
        const bool ok =
            std::apply([&](const auto&... f) { return (tryGetField(s, idx, value.*(f.member), f.name) && ...); },
                       LuaFields<T>::fields);
        if (!ok) return std::nullopt;
        return out;
    }

private:
    static constexpr bool declaredOutputOnly() {
        if constexpr (requires { bool{LuaFields<T>::outputOnly}; })
            return LuaFields<T>::outputOnly;
        else
            return false;
    }
    static constexpr std::string_view structDoc() {
        if constexpr (requires { std::string_view{LuaFields<T>::doc}; })
            return LuaFields<T>::doc;
        else
            return {};
    }
    /// The `---@class` of named struct `cls`: its doc, and a `---@field` with its doc per field.
    static std::string declaration(std::string_view cls, LuaTypes& types) {
        const bool required = declaredOutputOnly() || types.outputOnly(cls);
        std::string decl = LuaTypes::docLines(structDoc()) + "---@class " + std::string{cls} + "\n";
        std::apply([&](const auto&... f) { ((decl += fieldDeclaration(f, required, types)), ...); },
                   LuaFields<T>::fields);
        return decl;
    }
    /// "---@field name type", or "name? type" when it is optional (not `required`, or a std::optional field). A
    /// function type is in parentheses: after a line that ends in a bare `fun(...)`, LuaLS (3.19) looks for its return
    /// type on the next line and loses the doc there.
    template <class C, class M>
    static std::string fieldDeclaration(const LuaField<C, M>& f, bool required, LuaTypes& types) {
        const std::string type = fieldLuaType(f, types);
        const bool optional = !required || type.ends_with('?');
        std::string shown{LuaTypes::required(type)};
        if (shown.starts_with("fun(")) shown = LuaTypes::grouped(shown);
        return LuaTypes::docLines(f.description) + "---@field " + f.name + (optional ? "? " : " ") + shown + "\n";
    }
    template <class C, class M>
    static std::string fieldLuaType(const LuaField<C, M>&, LuaTypes& types) {
        return luaTypeOf<M>(types);
    }
    template <class M>
    static void pushField(lua::State* s, const M& v, const char* key) {
        LuaConvert<M>::push(s, v);
        lua::setfield(s, -2, key);
    }
    template <class C, class M>
    static bool checkField(lua::State* s, int tbl, const LuaField<C, M>& f) {
        const lua::Type t = lua::rawgetfield(s, tbl, f.name);
        const bool ok = t == lua::Type::Nil || LuaConvert<M>::check(s, -1);
        lua::pop(s);
        return ok;
    }
    /// Sets `why` and returns true when field `f` is present and doesn't convert.
    template <class C, class M>
    static bool fieldFails(lua::State* s, int tbl, const LuaField<C, M>& f, std::string& why) {
        const lua::Type t = lua::rawgetfield(s, tbl, f.name);
        if (t != lua::Type::Nil && !LuaConvert<M>::check(s, -1))
            why = lua_convert_detail::prefixPath(std::string{"."} + f.name, luaMismatch<M>(s, -1));
        lua::pop(s);
        return !why.empty();
    }
    /// getField() for a field that may not convert: returns false then.
    template <class M>
    static bool tryGetField(lua::State* s, int tbl, M& out, const char* key) {
        const lua::Type t = lua::rawgetfield(s, tbl, key);
        bool ok = true;
        if (t != lua::Type::Nil || lua_convert_detail::isOptional<M>) {
            std::optional<M> v = luaTryGet<M>(s, -1);
            ok = v.has_value();
            if (ok) out = std::move(*v);
        }
        lua::pop(s);
        return ok;
    }
    /// A nil field keeps `out`'s default, unless it's a std::optional (nil is std::nullopt).
    template <class M>
    static void getField(lua::State* s, int tbl, M& out, const char* key) {
        const lua::Type t = lua::rawgetfield(s, tbl, key);
        if (t != lua::Type::Nil || lua_convert_detail::isOptional<M>) out = LuaConvert<M>::get(s, -1);
        lua::pop(s);
    }
};

} // namespace imlui
