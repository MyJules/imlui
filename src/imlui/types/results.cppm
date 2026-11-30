// Results<Ts...>: what a method callable from Lua returns to give Lua several values, `ok, message` say:
//
//   imlui::Results<bool, std::optional<std::string>> load(std::string text);   // return {{false, "why"}};
//   type.method("load", &Thing::load, {"text"});                               -- local ok, why = thing:load(s)
//
// Each value converts with its own LuaConvert, in order (an empty std::optional is nil), and the Lua definitions
// give the method each one's type ("fun(self: Thing, text: string): boolean, string?"). A plain struct template,
// so it lives in the interface (CODE_STYLE).
export module imlui.types.results;

import std;

export namespace imlui {

/// Several results of a method called from Lua, returned as that many Lua values.
template <class... Ts>
struct Results {
    std::tuple<Ts...> values;
};

} // namespace imlui
