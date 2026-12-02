// The exception Lua throws to raise an error. Lua is compiled as C++ (imlui_lua.cpp): lua_error, luaL_error, a
// memory error ... throw it, and the protected call that catches it (lua_pcall, lua_resume) reads the error from
// the Lua state. Included by imlui_lua.cpp and by the wrapper module (src/wrap/lua.cppm, exported as lua::Raised),
// so C++ code between Lua frames can let it pass: catch it only to rethrow it, never to swallow it.
#pragma once

/// The status a protected call (lua_pcall, lua_resume) returns when a foreign C++ exception ended it: one that is no
/// Lua error, no std::bad_alloc and wasn't turned into a Lua error by the C function. Upstream Lua's C++ handling sets
/// -1, which Lua 5.5 keeps in a byte (TStatus) and so returns as 255; imlui_lua.cpp sets this value outright. The
/// value Lua leaves on the stack then is whatever was on top, not a message.
#define IMLUI_LUA_ERRFOREIGN 255

struct imlui_lua_error {
    /// The protected call the error is for (Lua's lua_longjmp): one that catches an error for another rethrows it.
    const void* target = nullptr;
};
