// LuaConvert<md::TextSpan>: the parts of a Text's `spans` in Lua.
//
//   "plain"                                        a string (or a number)
//   { "bold", bold = true }                        a table: the text first (or as `text`), and its look
//   { "docs", link = "https://example.com" }
//
// A part that isn't changed compares in place (LuaConvert's equals()), with no allocation: the sync of an element reads
// its tables on every frame.
export module imlui.ui.text_span;

import std;

import lua;
import imlui.color;
import imlui.types.lua_convert;
import imlui.types.lua_types;
import imlui.widgets.text_span;

export namespace imlui {

template <>
struct LuaConvert<md::TextSpan> {
    static constexpr std::string_view name = "string|TextSpan";
    static std::string luaType(LuaTypes& types);
    /// The string alone when the part has no look of its own.
    static void push(lua::State* s, const md::TextSpan& v);
    static bool check(lua::State* s, int idx);
    static md::TextSpan get(lua::State* s, int idx);
    static bool equals(lua::State* s, int idx, const md::TextSpan& v);
    static std::string mismatch(lua::State* s, int idx);
};

} // namespace imlui

module :private;

namespace imlui {

namespace {

using md::TextSpan;

/// A field of a part's table.
template <class M>
struct SpanField {
    lua::Key key;
    M TextSpan::* member;
    std::string_view doc;
};

/// Calls `f` with each field until it returns false.
template <class F>
bool allFields(F&& f) {
    static const std::tuple fields{
        SpanField{lua::Key{"bold"}, &TextSpan::bold,
                  "In the theme's medium face, where the text is in the regular one."},
        SpanField{lua::Key{"code"}, &TextSpan::code,
                  "Inline code: the theme's font `mono` when it declares one, on a tint of the text color."},
        SpanField{lua::Key{"font"}, &TextSpan::font, "A font the theme declares, as `Text.font`."},
        SpanField{lua::Key{"size"}, &TextSpan::size, "The size in dp, as `Text.size`."},
        SpanField{lua::Key{"color"}, &TextSpan::color, "The text's color."},
        SpanField{lua::Key{"background"}, &TextSpan::background, "A color behind the text."},
        SpanField{lua::Key{"underline"}, &TextSpan::underline,
                  "Underlined; a link is unless this is `false`."},
        SpanField{lua::Key{"strikethrough"}, &TextSpan::strikethrough, "Struck through."},
        SpanField{lua::Key{"link"}, &TextSpan::link, "Makes it a link: what `onLinkClicked` gets."},
    };
    return std::apply([&](const auto&... field) { return (f(field) && ...); }, fields);
}

const TextSpan noLook;

bool hasLook(const TextSpan& v) {
    return !allFields([&](const auto& f) { return v.*f.member == noLook.*f.member; });
}

/// Pushes the text of the part at `idx`: its first value, else its `text`.
void pushText(lua::State* s, int idx) {
    static const lua::Key key{"text"};
    if (lua::rawgeti(s, idx, 1) != lua::Type::Nil) return;
    lua::pop(s, 1);
    lua::rawget(s, idx, key);
}

/// Whether the field pushed last can be an M. A function isn't called in here (a binding is `spans` itself), and as a
/// boolean it would be true.
template <class M>
bool checkField(lua::State* s) {
    return lua::type(s, -1) == lua::Type::Nil ||
           (lua::type(s, -1) != lua::Type::Function && LuaConvert<M>::check(s, -1));
}

} // namespace

std::string LuaConvert<TextSpan>::luaType(LuaTypes& types) {
    if (types.claim("TextSpan")) {
        std::string cls = LuaTypes::docLines("A part of a `Text`'s `spans`: its text (first, or as `text`) and its look. "
                                             "What isn't set is the `Text`'s.") +
                          "---@class TextSpan\n---@field [1]? string\n---@field text? string\n";
        allFields([&]<class M>(const SpanField<M>& f) {
            cls += LuaTypes::docLines(f.doc) + "---@field " + f.key.name() + "? " +
                   std::string{LuaTypes::required(luaTypeOf<M>(types))} + "\n";
            return true;
        });
        types.define("TextSpan", cls);
    }
    return "string|TextSpan";
}

void LuaConvert<TextSpan>::push(lua::State* s, const TextSpan& v) {
    if (!hasLook(v)) return lua::pushstring(s, v.text);
    lua::checkstack(s, 2);
    lua::createtable(s, 1, 4);
    lua::pushstring(s, v.text);
    lua::rawseti(s, -2, 1);
    allFields([&]<class M>(const SpanField<M>& f) {
        if (v.*f.member == noLook.*f.member) return true;
        LuaConvert<M>::push(s, v.*f.member);
        lua::setfield(s, -2, f.key.name().c_str());
        return true;
    });
}

bool LuaConvert<TextSpan>::check(lua::State* s, int idx) {
    if (!lua::istable(s, idx)) return LuaConvert<std::string>::check(s, idx);
    if (!lua::checkstack(s, 2)) return false;
    idx = lua::absindex(s, idx);
    pushText(s, idx);
    const bool text = LuaConvert<std::string>::check(s, -1);
    lua::pop(s, 1);
    return text && allFields([&]<class M>(const SpanField<M>& f) {
               lua::rawget(s, idx, f.key);
               const bool ok = checkField<M>(s);
               lua::pop(s, 1);
               return ok;
           });
}

TextSpan LuaConvert<TextSpan>::get(lua::State* s, int idx) {
    TextSpan v;
    if (!lua::istable(s, idx)) {
        v.text = LuaConvert<std::string>::get(s, idx);
        return v;
    }
    lua::checkstack(s, 2);
    idx = lua::absindex(s, idx);
    pushText(s, idx);
    v.text = LuaConvert<std::string>::get(s, -1);
    lua::pop(s, 1);
    allFields([&]<class M>(const SpanField<M>& f) {
        if (lua::rawget(s, idx, f.key) != lua::Type::Nil) v.*f.member = LuaConvert<M>::get(s, -1);
        lua::pop(s, 1);
        return true;
    });
    return v;
}

bool LuaConvert<TextSpan>::equals(lua::State* s, int idx, const TextSpan& v) {
    if (!lua::istable(s, idx)) return LuaConvert<std::string>::equals(s, idx, v.text) && !hasLook(v);
    if (!lua::checkstack(s, 2)) return false;
    idx = lua::absindex(s, idx);
    pushText(s, idx);
    const bool text = LuaConvert<std::string>::equals(s, -1, v.text);
    lua::pop(s, 1);
    return text && allFields([&]<class M>(const SpanField<M>& f) {
               const bool unset = lua::rawget(s, idx, f.key) == lua::Type::Nil;
               const bool same = unset ? v.*f.member == noLook.*f.member
                                       : checkField<M>(s) && luaEquals<M>(s, -1, v.*f.member);
               lua::pop(s, 1);
               return same;
           });
}

std::string LuaConvert<TextSpan>::mismatch(lua::State* s, int idx) {
    const auto expected = [&](std::string_view what) {
        return std::format("{} expected, got {}", what, lua::typeName(s, -1));
    };
    lua::checkstack(s, 3);
    idx = lua::absindex(s, idx);
    if (!lua::istable(s, idx)) {
        lua::pushvalue(s, idx);
        std::string why = expected("a string or a table (a part of the text)");
        lua::pop(s, 1);
        return why;
    }
    pushText(s, idx);
    std::string why = LuaConvert<std::string>::check(s, -1) ? std::string{} : "[1]: " + expected("the part's text");
    lua::pop(s, 1);
    if (!why.empty()) return why;
    allFields([&]<class M>(const SpanField<M>& f) {
        lua::rawget(s, idx, f.key);
        if (lua::type(s, -1) == lua::Type::Function)
            why = "." + f.key.name() + ": a function isn't called inside a part (bind the whole list)";
        else if (!checkField<M>(s))
            why = luaMismatchAt("." + f.key.name(), luaMismatch<M>(s, -1));
        lua::pop(s, 1);
        return why.empty();
    });
    return why;
}

} // namespace imlui
