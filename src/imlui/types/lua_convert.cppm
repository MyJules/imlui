// LuaConvert<T>: how a C++ value crosses into and out of Lua. Umbrella of its parts, so that a LuaConvert<T> finds
// every built-in specialization wherever it is instantiated (a struct whose fields are vectors of variants): import
// this one, not the parts.
//
//   imlui.types.lua_convert_core        the trait and its protocol (the module comment), concepts and helpers
//                                       (luaMismatch, luaEquals, luaTryGet, luaTypeOf), EnumNames, LuaFields,
//                                       LuaNesting; bool, numbers, strings, Color, std::optional
//   imlui.types.lua_convert_containers  std::vector, string-keyed std::map / std::unordered_map, std::pair,
//                                       std::tuple, std::variant, std::monostate
//   imlui.types.lua_convert_structs     enums with EnumNames<E>, structs with LuaFields<T>
//
// (imlui.types.lua_convert_detail, what the parts share, isn't exported.)
export module imlui.types.lua_convert;

export import imlui.types.lua_convert_core;
export import imlui.types.lua_convert_containers;
export import imlui.types.lua_convert_structs;
