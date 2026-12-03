// What imlui_lua.cpp adds to the Lua API, besides its error handling (imlui_lua_error.h). Included by the wrapper
// module (src/wrap/lua.cppm) only.
#pragma once

#include "lua.h"

/// luaL_newstate with the memory allocator `f` (called with `ud`) instead of lauxlib's: the same panic function and
/// warning functions, which are private to lauxlib.c, but warnings off until "@on" (5.5's luaL_newstate starts them on,
/// 5.4's off). A hash seed like luaL_newstate's (luaL_makeseed). NULL when the state can't be created.
lua_State* imlui_lua_newstate(lua_Alloc f, void* ud);

/// The hidden key: a light userdata that no traversal returns (lua_next, `next`, `pairs` skip it: a local patch to
/// Lua, in ltable.c's luaH_next), so no script can obtain it, read what a table holds under it or clear it. Read and
/// written with lua_rawgetp / lua_rawsetp; never with lua_gettable / lua_settable (a metamethod would see the key).
/// The value is an ordinary table entry: the collector keeps it alive as long as the table (unless the table is weak).
const void* imlui_lua_hiddenkey(void);

/// Pushes the full userdata whose memory block (lua_touserdata's address) is `block`, made with `nuvalue` user values
/// (lua_newuserdatauv), and returns 1; pushes nothing and returns 0 once the collector has found it unreachable and
/// separated it for finalization (its __gc is pending or ran: the other local patch, lgc.c's separatetobefnz, marks it
/// then), as a weak table's value would read nil from then on. For C++ code that keeps the address of a userdata with
/// a __gc whose finalizer tells it the userdata is gone: until then the block is valid. Only such a userdata, of this
/// state.
int imlui_lua_pushuserdata(lua_State* L, void* block, int nuvalue);

/// Makes room in the hash part of the table at `idx` for `n` more keys, in one resize: a table that gets several new
/// keys at once (an element table: `__type`, then `__native`) otherwise grows at each key that doesn't fit, which
/// reallocates and rehashes the whole hash part each time. Only a hint: does nothing when the keys fit already.
/// Raises a memory error like any table insertion.
void imlui_lua_reservehash(lua_State* L, int idx, int n);
/// Shrinks the hash part of the table at `idx` to fit the keys it holds when it has at least `minnodes` slots and
/// holds less than a quarter of them: Lua never shrinks a hash part when its entries go (a weak table's entries the
/// collector cleared, keys set to nil), only when an insertion finds it full, so a weak table whose keys come and go
/// keeps the size of its biggest crowd of not-yet-collected entries. Returns 1 when it shrank. Raises a memory error
/// like any table resize.
int imlui_lua_compacthash(lua_State* L, int idx, int minnodes);

/// lua_rawget of `t[k]` for the table at `idx` and the string key `k`, in one call: pushes the value (nil when absent)
/// and returns its type. The key is looked up as lua_getfield does (Lua's string cache, checked against the bytes, so
/// `k` may be any NUL-terminated string), without being pushed. No metamethods; the value at `idx` must be a table.
int imlui_lua_rawgetfield(lua_State* L, int idx, const char* k);

/// An identity of the string at `idx` for change detection: its address, length and Lua's hash of its bytes (computed
/// once per long string, kept with it). Equal strings that are one object (every short string) give the same value;
/// the same address reused by a different string after a collection gives another one unless its hash and length are
/// equal too. The value at `idx` must be a string.
unsigned long long imlui_lua_strid(lua_State* L, int idx);

/// lua_rawget of `t[k]` for the table at `idx`, the key a string made once per state: kept in slot `slot` of the
/// state's key cache (made on its first use, with `k`), so the read finds it by index, with no lookup of `k`. A slot
/// must always be given the same `k` (lua::Key). Pushes the value, returns its type. The cache lives until
/// imlui_lua_freekeys().
int imlui_lua_rawgetkey(lua_State* L, int idx, int slot, const char* k);

/// Pushes the string of slot `slot` of the state's key cache (made on its first use, with `k`, as imlui_lua_rawgetkey
/// does): a known key pushed with no hashing or lookup of `k`, for a write (lua_rawset) of a field read with
/// imlui_lua_rawgetkey.
void imlui_lua_pushkey(lua_State* L, int slot, const char* k);

/// The key cache of `L`'s state (null when none was made). Read it before lua_close, which may still use it (a
/// finalizer that reads fields), and free it with imlui_lua_freekeys() after.
void* imlui_lua_keys(lua_State* L);
void imlui_lua_freekeys(void* keys);

/// A stamp of the table at `idx` for change detection, without a lookup: a hash of its metatable, the value of [1]
/// when the array part holds it, and every key and value of its hash part (a string by its address, length and hash,
/// as imlui_lua_strid; a table, function or userdata by its address; a number by its bits). Any write that changes
/// what a raw read of a string key, of [1] or getmetatable returns changes it (but for hash collisions); a write that
/// changes nothing a read sees may change it too (a resize). Never 0: 0 means the hash part has more than `maxnodes`
/// slots and wasn't looked at. Runs no Lua and can't raise. The value at `idx` must be a table.
unsigned long long imlui_lua_tablestamp(lua_State* L, int idx, int maxnodes);

/// What imlui_lua_intkeys() found in a table's keys.
typedef struct imlui_lua_IntKeys {
    lua_Integer maxn;      ///< its largest positive integer key (5.1's table.maxn); 0 when it has none
    lua_Integer count;     ///< how many positive integer keys it has; -1 when not counted
    lua_Integer others;    ///< how many keys of other kinds (strings, floats, integers <= 0, ...) it has
    lua_Integer arraysize; ///< the size of its array part (every key up to it lives there)
} imlui_lua_IntKeys;

/// The integer keys of the table at `idx`, read straight from it: whatever border `#t` would pick, so a table with
/// holes gives the same answer however it was built. One pass over the hash part, and from the end of the array part
/// to its last value; the array part's values are counted only when `count` is set or the largest key is past it.
/// Runs no Lua and can't raise. The value at `idx` must be a table.
void imlui_lua_intkeys(lua_State* L, int idx, int count, imlui_lua_IntKeys* out);
