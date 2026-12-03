// Lua 5.5, compiled as C++ in a single translation unit (Lua's own onelua.c), so that raising an error throws a C++
// exception instead of longjmp-ing: the destructors of the C++ frames between a raise and the protected call that
// catches it run. The vendored sources are unchanged but for two marked patches (the hidden key and the separation
// mark, below); the error-handling hooks ldo.c leaves to the build (LUAI_THROW / LUAI_TRY, used when they're defined)
// are set here:
//   - Lua throws imlui_lua_error (a type the wrapper module can name: lua::Raised), not its internal lua_longjmp*.
//     It carries the protected call it's for (its lua_longjmp), as Lua's own C++ handling does: a try block that
//     catches an error meant for an outer one rethrows it. Lua 5.5 throws past the innermost protected call when a
//     coroutine closes itself (coroutine.close() of the running coroutine: luaD_throwbaselevel).
//   - A std::bad_alloc thrown by C++ code under a protected call becomes a Lua memory error ("not enough memory").
//   - Any other foreign C++ exception becomes status IMLUI_LUA_ERRFOREIGN (255: upstream Lua's -1 in 5.5's byte-sized
//     status): not an error with a usable message.
//     The library's C functions turn their C++ exceptions into Lua errors themselves (luaui::catchCxx).
// It also defines the additions of imlui_lua_state.h, which need Lua's internals: luaL_newstate with another allocator
// (lauxlib's private panic and warning functions), imlui_lua_reservehash and imlui_lua_compacthash (ltable.c),
// imlui_lua_hiddenkey and imlui_lua_pushuserdata (with the two local patches to the vendored sources),
// imlui_lua_rawgetfield and imlui_lua_strid (lapi.c's helpers, the strings' hashes), imlui_lua_tablestamp and
// imlui_lua_intkeys (a table's array and nodes).
#include <new>

#include "imlui_lua_error.h"

#define LUAI_THROW(L, c) throw imlui_lua_error{c}
#define LUAI_TRY(L, c, f, ud)                                                                                          \
    try {                                                                                                              \
        (f)(L, ud);                                                                                                    \
    } catch (const imlui_lua_error& e) {                                                                               \
        if (e.target != (c)) throw; /* for an outer protected call; else (c)->status is already set */                 \
    } catch (const std::bad_alloc&) {                                                                                  \
        if ((c)->status == 0) (c)->status = LUA_ERRMEM;                                                                \
    } catch (...) {                                                                                                    \
        if ((c)->status == 0) (c)->status = IMLUI_LUA_ERRFOREIGN;                                                      \
    }

// Every read of a field by name (lua_getfield, imlui_lua_rawgetfield) finds its key through luaS_new's cache of
// recently used C strings, by address and then compared with strcmp. imlui reads ~20 fields per element per frame,
// so: a bigger cache (the default, 53 x 2, misses on a page's set of keys and interns the key again), and an inline
// comparison instead of a call into the C runtime (Lua only tests strcmp for equality, except lparser/ldebug, where
// this gives the same answers). Neither changes a result.
#include <cstring>
#define STRCACHE_N 509
#define STRCACHE_M 2
static inline int imlui_strcmp(const char* a, const char* b) {
    while (*a != '\0' && *a == *b) {
        ++a;
        ++b;
    }
    return static_cast<int>(static_cast<unsigned char>(*a)) - static_cast<int>(static_cast<unsigned char>(*b));
}
#define strcmp imlui_strcmp

// The main thread's extra space (LUA_EXTRASPACE) holds the state's key cache (imlui_lua_rawgetkey); lua_newstate
// leaves it uninitialized, so every new state starts without one. (New threads copy the main thread's.)
#define luai_userstateopen(L) (*static_cast<void**>(lua_getextraspace(L)) = nullptr)

// The hidden key (imlui_lua_hiddenkey): a light userdata, the address of this variable. A local patch to the
// vendored sources (marked "imlui patch" in ltable.c's luaH_next) skips a node with this key in every traversal
// (lua_next, so `next` and `pairs`), so no script can see the key, read it from a table or clear what it holds. Nothing
// else treats it apart: the collector traverses its value as any other (a strong value of a table that isn't weak).
static char imlui_hidden_key = 0;
#define IMLUI_LUA_HIDDENKEY(n) (keytt(n) == LUA_VLIGHTUSERDATA && keyval(n).p == static_cast<void*>(&imlui_hidden_key))

// The separation mark (imlui_lua_pushuserdata): the other local patch (marked "imlui patch" in lgc.c's
// separatetobefnz) calls this for every object the collector found unreachable and moved to the list of objects to be
// finalized. It sets the header's TESTBIT, which only ltests.c uses (LUA_DEBUG builds, not this one) and the collector
// never clears (its color and age updates keep the other bits): the object was doomed, whatever happens to it after
// (its finalizer may resurrect it). Only objects with a __gc get there.
#define IMLUI_LUA_SEPARATED(o) l_setbit((o)->marked, TESTBIT)

#define MAKE_LIB
#include "onelua.c"
#undef strcmp

#include "imlui_lua_state.h"

// lauxlib.c's luaL_newstate, with `f` for its luaL_alloc. Unlike 5.5's luaL_newstate (warnings on), warnings start
// off, as they did in 5.4: a script turns them on with warn("@on").
lua_State* imlui_lua_newstate(lua_Alloc f, void* ud) {
    lua_State* L = lua_newstate(f, ud, luaL_makeseed(nullptr));
    if (L) {
        lua_atpanic(L, &panic);
        lua_setwarnf(L, warnfoff, L);
    }
    return L;
}

const void* imlui_lua_hiddenkey() { return &imlui_hidden_key; }

int imlui_lua_pushuserdata(lua_State* L, void* block, int nuvalue) {
    Udata* u = reinterpret_cast<Udata*>(static_cast<char*>(block) - udatamemoffset(nuvalue));
    lua_assert(u->nuvalue == nuvalue && getudatamem(u) == static_cast<char*>(block));
    if (testbit(u->marked, TESTBIT)) return 0; // separated for finalization: being collected
    lua_lock(L);
    setuvalue(L, s2v(L->top.p), u);
    api_incr_top(L);
    lua_unlock(L);
    return 1;
}

void imlui_lua_reservehash(lua_State* L, int idx, int n) {
    Table* t = hvalue(index2value(L, idx));
    unsigned int used = 0;
    if (!isdummy(t)) {
        for (Node *node = gnode(t, 0), *end = gnode(t, sizenode(t)); node < end; ++node)
            if (!isempty(gval(node))) ++used;
        if (used + static_cast<unsigned int>(n) <= sizenode(t)) return;
    }
    luaH_resize(L, t, t->asize, used + static_cast<unsigned int>(n));
}

int imlui_lua_compacthash(lua_State* L, int idx, int minnodes) {
    Table* t = hvalue(index2value(L, idx));
    if (isdummy(t) || static_cast<int>(sizenode(t)) < minnodes) return 0;
    unsigned int used = 0;
    for (Node *node = gnode(t, 0), *end = gnode(t, sizenode(t)); node < end; ++node)
        if (!isempty(gval(node))) ++used;
    if (used * 4 >= sizenode(t)) return 0;
    luaH_resize(L, t, t->asize, used);
    return 1;
}

int imlui_lua_rawgetfield(lua_State* L, int idx, const char* k) {
    lua_lock(L);
    Table* t = gettable(L, idx);
    // luaS_new: the string cache by address, checked with strcmp, else interned (a new string is garbage once this
    // returns, and no collection step runs before then).
    return finishrawget(L, luaH_getstr(t, luaS_new(L, k), s2v(L->top.p)));
}

unsigned long long imlui_lua_strid(lua_State* L, int idx) {
    lua_lock(L);
    const TValue* o = index2value(L, idx);
    api_check(L, ttisstring(o), "string expected");
    TString* ts = tsvalue(o);
    const unsigned long long hash = ttisshrstring(o) ? ts->hash : luaS_hashlongstr(ts);
    const unsigned long long len = tsslen(ts);
    lua_unlock(L);
    return (reinterpret_cast<unsigned long long>(ts) * 0x9E3779B97F4A7C15ull) ^ (hash << 32) ^ len;
}

namespace {

/// A state's key cache (imlui_lua_rawgetkey): slot -> the key's string. The strings are kept alive by a table in the
/// registry; the cache itself is reached through the extra space of the state's threads (LUA_EXTRASPACE, which
/// lua_newthread copies from the main thread), so finding it costs no table read.
struct KeyCache {
    TString** keys = nullptr;
    int size = 0;
};

/// The registry key (by address) of the table that keeps the cached keys' strings alive.
char keyAnchor = 0;

KeyCache* keyCache(lua_State* L) {
    auto** extra = static_cast<KeyCache**>(lua_getextraspace(L));
    if (*extra) return *extra;
    // A thread made before the cache was: the main thread has it, or makes it now.
    auto** main = static_cast<KeyCache**>(lua_getextraspace(mainthread(G(L))));
    if (!*main) *main = new KeyCache{};
    *extra = *main;
    return *extra;
}

/// Makes slot `slot`'s key, `k`: interned, kept alive in the registry, cached. Leaves the stack as it was.
TString* makeKey(lua_State* L, KeyCache* cache, int slot, const char* k) {
    if (slot >= cache->size) {
        int size = cache->size > 0 ? cache->size : 64;
        while (size <= slot)
            size *= 2;
        auto* keys = new TString*[static_cast<std::size_t>(size)]{};
        for (int i = 0; i < cache->size; ++i)
            keys[i] = cache->keys[i];
        delete[] cache->keys;
        cache->keys = keys;
        cache->size = size;
    }
    lua_pushstring(L, k);
    TString* ts = tsvalue(s2v(L->top.p - 1));
    if (lua_rawgetp(L, LUA_REGISTRYINDEX, &keyAnchor) != LUA_TTABLE) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_rawsetp(L, LUA_REGISTRYINDEX, &keyAnchor);
    }
    lua_pushvalue(L, -2);
    lua_rawseti(L, -2, slot + 1);
    lua_pop(L, 2);
    cache->keys[slot] = ts;
    return ts;
}

} // namespace

int imlui_lua_rawgetkey(lua_State* L, int idx, int slot, const char* k) {
    KeyCache* cache = keyCache(L);
    TString* key = slot < cache->size ? cache->keys[slot] : nullptr;
    if (!key) key = makeKey(L, cache, slot, k); // before `idx` is resolved: it pushes and pops
    lua_lock(L);
    Table* t = gettable(L, idx);
    return finishrawget(L, luaH_getstr(t, key, s2v(L->top.p)));
}

void imlui_lua_pushkey(lua_State* L, int slot, const char* k) {
    KeyCache* cache = keyCache(L);
    TString* key = slot < cache->size ? cache->keys[slot] : nullptr;
    if (!key) key = makeKey(L, cache, slot, k);
    lua_lock(L);
    setsvalue2s(L, L->top.p, key);
    api_incr_top(L);
    lua_unlock(L);
}

void* imlui_lua_keys(lua_State* L) { return *static_cast<void**>(lua_getextraspace(mainthread(G(L)))); }

void imlui_lua_freekeys(void* keys) {
    auto* cache = static_cast<KeyCache*>(keys);
    if (!cache) return;
    delete[] cache->keys;
    delete cache;
}

namespace {

/// splitmix64's finalizer.
unsigned long long stampMix(unsigned long long z) {
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}

/// What a value contributes to a stamp: its tag, and its payload unless the tag says it all (nil, the booleans);
/// a string also by its hash and length, like imlui_lua_strid.
unsigned long long stampValue(lu_byte tt, const Value& v) {
    unsigned long long x = static_cast<unsigned long long>(tt) << 56;
    if (novariant(tt) == LUA_TNIL || novariant(tt) == LUA_TBOOLEAN) return x;
    unsigned long long bits = 0;
    static_assert(sizeof(Value) == sizeof bits);
    std::memcpy(&bits, &v, sizeof bits);
    x ^= bits * 0x9E3779B97F4A7C15ull;
    if (novariant(tt) == LUA_TSTRING) {
        TString* ts = gco2ts(v.gc);
        const bool shortString = tt == ctb(LUA_VSHRSTR);
        const unsigned long long hash = shortString ? ts->hash : luaS_hashlongstr(ts);
        x ^= (hash << 32) ^ tsslen(ts);
    }
    return x;
}

} // namespace

unsigned long long imlui_lua_tablestamp(lua_State* L, int idx, int maxnodes) {
    lua_lock(L);
    const Table* t = gettable(L, idx);
    if (static_cast<int>(sizenode(t)) > maxnodes) {
        lua_unlock(L);
        return 0;
    }
    unsigned long long h = stampMix(reinterpret_cast<unsigned long long>(t->metatable) + 0x9E3779B97F4A7C15ull);
    // The array part (5.5): values before t->array, tags after it.
    if (t->asize > 0 && !tagisempty(*getArrTag(t, 0)))
        h = stampMix(h ^ stampValue(*getArrTag(t, 0), *getArrVal(t, 0)) ^ 1);
    for (const Node *node = gnode(t, 0), *end = gnode(t, sizenode(t)); node < end; ++node) {
        if (isempty(gval(node))) continue; // (the collector may mark the key of an empty node dead)
        h = stampMix(h ^ stampValue(keytt(node), keyval(node)) ^ (stampValue(rawtt(gval(node)), gval(node)->value_) *
                                                                    0xD6E8FEB86659FD93ull));
    }
    lua_unlock(L);
    return h == 0 ? 1 : h;
}

void imlui_lua_intkeys(lua_State* L, int idx, int count, imlui_lua_IntKeys* out) {
    lua_lock(L);
    const Table* t = gettable(L, idx);
    // The hash part: positive integer keys there are past the array part (luaH keeps 1..asize in the array).
    lua_Integer maxn = 0, hashInts = 0, others = 0;
    for (const Node *node = gnode(t, 0), *end = gnode(t, sizenode(t)); node < end; ++node) {
        if (isempty(gval(node))) continue; // (the collector may mark the key of an empty node dead)
        if (IMLUI_LUA_HIDDENKEY(node)) continue; // not a key any script sees
        if (keytt(node) == LUA_VNUMINT && keyival(node) > 0) {
            ++hashInts;
            if (keyival(node) > maxn) maxn = keyival(node);
        } else {
            ++others;
        }
    }
    // The array part (5.5: values before t->array, tags after it): its last value, from the end (most often the
    // first slot looked at), unless a hash key is beyond it.
    const lua_Integer asize = static_cast<lua_Integer>(t->asize);
    if (maxn < asize) {
        lua_Integer last = asize;
        while (last > maxn && tagisempty(*getArrTag(t, static_cast<lua_Unsigned>(last - 1))))
            --last;
        maxn = last;
    }
    lua_Integer n = -1;
    if (count || maxn > asize) {
        n = hashInts;
        for (lua_Unsigned i = 0; i < static_cast<lua_Unsigned>(asize); ++i)
            if (!tagisempty(*getArrTag(t, i))) ++n;
    }
    lua_unlock(L);
    out->maxn = maxn;
    out->count = n;
    out->others = others;
    out->arraysize = asize;
}
