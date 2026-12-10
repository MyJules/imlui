// LuaFunction: a C++ handle to a Lua function, so a script can hand C++ a callback:
// `backend:forEach(function(x) ... end)`.
//
// It converts through LuaConvert like any value (a property, a method argument or result, a struct field, a signal
// argument) and is called with C++ arguments, which convert through LuaConvert too:
//
//   void Backend::forEach(imlui::LuaFunction fn) { for (int x : m_items) fn.call(x); }
//   std::optional<bool> keep = filter.call<bool>(item);   // nullopt: an error, or expired (bool: Lua truthiness)
//
// The function lives in a Lua state, which a hot reload closes. The handle never keeps a state alive and never
// dangles: each state carries a liveness token (a userdata in its registry whose finalizer clears the token when the
// state closes; lua_close runs every finalizer before it frees anything), and a handle holds that token. Once the
// state is closing or closed, the handle is expired(): calling it does nothing and returns false/nullopt, pushing it
// pushes nil, and destroying it doesn't touch the state. While the state lives, destroying the last copy releases
// the function's registry reference.
//
// Who keeps the function. A handle made while C++ code of an element runs for Lua (a property sync, a method call:
// the registry opens an Owner scope there) belongs to that element: the function is kept with the element table (an
// ephemeron, weak keys), not in the registry. A function that refers to its element (`h = Holder { fn = function()
// return h end }`) would otherwise never be collected: element table -> instance -> registry -> function -> element
// table is a cycle Lua can't see through C++. When the collector finalizes the element, the type registry moves its
// functions into the Lua registry (releaseOwner), before destroyed(): destroyed() can still call them, and a handle that
// outlives the element (a copy it gave away, the link of a future it returned, which its death cancels) keeps working
// as any other, until its last copy dies. A handle made anywhere else (a singleton, a posted function) keeps its
// function in the registry from the start.
// A weak handle (LuaFunction::weak) keeps nothing: it reads the function while Lua holds it (an adopted future's link,
// which the future holds itself).
//
// Main thread only, like everything that touches Lua: create, copy, call and destroy it there. A worker that wants to
// call it posts to the main thread (ScriptObject::Handle::post) and calls a copy the object keeps.
export module imlui.types.lua_function;

import std;

import lua;
import imlui.lua.errors;
import imlui.types.lua_convert;
import imlui.diag.cache_registry;
import imlui.platform.leak_report;

export namespace imlui {

class LuaFunction {
public:
    /// What call<R>() returns: bool for R = void (whether the function ran without an error), else the result.
    template <class R>
    using CallResult = std::conditional_t<std::is_void_v<R>, bool, std::optional<R>>;

    /// The tag of the weak handle constructor.
    struct Weak {};
    static constexpr Weak weak{};

    /// Main thread, RAII: while it lives, the handles made on this thread belong to the element whose
    /// ScriptObject::objectId() is `objectId` (0: to no element, they keep their function in the registry). Scopes
    /// nest; each restores the one it replaced. The type registry opens one around a property sync and a method call
    /// (an element's, or 0 for a singleton's), and a call of a LuaFunction opens one for 0 around the Lua code it runs.
    class Owner {
    public:
        explicit Owner(std::uint64_t objectId);
        ~Owner();
        Owner(const Owner&) = delete;
        Owner& operator=(const Owner&) = delete;
        Owner(Owner&&) = delete;
        Owner& operator=(Owner&&) = delete;

    private:
        std::uint64_t m_previous;
    };

    /// An empty handle: expired, calls do nothing.
    LuaFunction() = default;

    /// Main thread: a handle to the function at `idx` of `state` (any thread of the state: it is kept through the
    /// state's main thread). Empty if the value isn't a function. Inside an Owner scope of an element, the function is
    /// kept with the element (see the top of this file); otherwise in the registry. May raise a Lua memory error.
    LuaFunction(lua::State* state, int idx);
    /// Main thread: a handle that doesn't keep the function: it expires when Lua collects it. For a function that
    /// what calls it holds itself (a future's link).
    LuaFunction(lua::State* state, int idx, Weak);

    /// True for an empty handle, once the function's state is closing or closed, and once a function the handle
    /// doesn't keep (its element's, a weak handle's) was collected.
    [[nodiscard]] bool expired() const;
    explicit operator bool() const { return !expired(); }

    /// Calls the function with `args` (converted by LuaConvert) on the main thread of its state. Errors (a Lua
    /// error with its traceback, a C++ exception while converting) go to the error overlay and never propagate.
    /// R = void: returns whether the function ran without an error (false when expired). Otherwise the first result
    /// converted to R, or std::nullopt when expired, after an error, or when the result doesn't convert (reported:
    /// "LuaFunction: bad result (integer expected, got string)"). R = bool reads Lua truthiness, so a function that
    /// returns nothing gives false; call<std::optional<bool>> tells nil (nullopt inside) from false. Doesn't request a
    /// frame: call imlui::requestFrame() if the callback changed what is shown and no frame is coming anyway.
    template <class R = void, class... Args>
    CallResult<R> call(const Args&... args) const {
        CallResult<R> result{};
        lua::State* state = liveState();
        if (!state) return result;
        // The Lua code it runs isn't the calling element's: what it hands C++ isn't kept with that element (a method of
        // an element opens its own scope).
        const Owner noOwner{0};
        luaui::protectedCall(state, "LuaFunction", [&] {
            lua::checkstack(state, static_cast<int>(sizeof...(Args)) + 4);
            if (!pushFunction(state)) return; // collected with its element
            (LuaConvert<LuaArgType<Args>>::push(state, args), ...);
            if (!luaui::safeCall(state, static_cast<int>(sizeof...(Args)), std::is_void_v<R> ? 0 : 1)) return;
            if constexpr (std::is_void_v<R>) {
                result = true;
            } else {
                static_assert(LuaReadable<R>, "call<R>: R needs a LuaConvert<R> with check() and get()");
                if (LuaConvert<R>::check(state, -1))
                    result.emplace(LuaConvert<R>::get(state, -1));
                else
                    reportBadResult(luaMismatchOf(LuaConvert<R>::name, luaMismatch<R>(state, -1)));
            }
        });
        return result;
    }

    /// Main thread: pushes the function onto `state`, or nil when expired or when `state` belongs to another Lua
    /// state (a handle from before a hot reload). Returns whether it pushed the function.
    bool push(lua::State* state) const;

    /// Main thread, from the finalizer of element `objectId`'s instance, whose table is at `table`: the functions its
    /// handles hold are kept in the registry from now on, until those handles die (the instance's own die right after,
    /// the others when they do). Never raises (a memory error is reported).
    static void releaseOwner(lua::State* state, int table, std::uint64_t objectId);

    /// The same Lua function (in the same state). Empty handles are equal.
    [[nodiscard]] bool operator==(const LuaFunction& other) const;

    /// Whether the value at `idx` of `state` is this handle's function (in its state, which lives): what a handle made
    /// from it would compare equal to, without making one.
    [[nodiscard]] bool refersTo(lua::State* state, int idx) const;

private:
    /// A state's liveness token, shared by the handles of its functions.
    struct Life;
    /// The registry reference of one function, shared by the copies of a handle; released by the last one.
    struct Ref;

    /// The main thread of the function's state, or nullptr when expired.
    [[nodiscard]] lua::State* liveState() const;
    /// Pushes the function onto `state` (its state's main thread, which lives), or nil when a function the handle
    /// doesn't keep was collected. Returns whether it pushed the function.
    bool pushFunction(lua::State* state) const;
    /// Makes the handle of the function at `idx` (absolute) of `state`, a live state whose token is `life`: kept with
    /// the element `owner` (when its table is found), else in the registry when `keep`, else not at all.
    void make(lua::State* state, int idx, const std::shared_ptr<Life>& life, std::uint64_t owner, bool keep);
    /// The owner scope of this thread: an element's id, or 0.
    static std::uint64_t& currentOwner();
    /// releaseOwner's protected part.
    static int releaseOwnerFn(lua::State* state);
    /// Reports "LuaFunction: bad result (<why>)".
    static void reportBadResult(std::string_view why);
    /// The userdata that holds a state's Life in its registry.
    struct Token;
    /// The last state lifeOf() looked up, and its Life.
    struct LifeCache {
        std::shared_ptr<Life> life;
    };

    /// The liveness token of the state `state` belongs to, made at its first use; a closing state's is dead. The
    /// reference is valid until the next call.
    static const std::shared_ptr<Life>& lifeOf(lua::State* state);
    static LifeCache& lifeCache();
    /// The token at `idx`, or nullptr when the value isn't one (checked by its size and tag).
    static Token* tokenAt(lua::State* state, int idx);
    /// The token's finalizer (__gc).
    static int lifeGc(lua::State* state);

    std::shared_ptr<const Ref> m_ref;
};

/// A Lua function. nil reads as an empty handle only through std::optional<LuaFunction>.
template <>
struct LuaConvert<LuaFunction> {
    static constexpr std::string_view name = "function";
    /// A function field of an element is the property's value, not a binding (see takesLuaFunction).
    static constexpr bool takesFunction = true;
    static void push(lua::State* s, const LuaFunction& f);
    static bool check(lua::State* s, int idx);
    static LuaFunction get(lua::State* s, int idx);
    static bool equals(lua::State* s, int idx, const LuaFunction& f);
};

} // namespace imlui

module :private;

namespace imlui {

struct LuaFunction::Life {
    lua::State* state = nullptr; ///< the main thread; valid while `alive`
    bool alive = false;          ///< main thread only, like the state
    lua::Integer lastId = 0;     ///< the last id of a function not kept in the registry (Ref::id)
    /// The ids of the live handles whose function an element keeps. A handle that dies always leaves it, also while its
    /// element waits for its finalizer and can't be found any more: releaseOwner keeps only the functions of these.
    std::unordered_set<lua::Integer> ownedIds{};
    diag::CacheRegistration registration{}; ///< of ownedIds
};

namespace {

/// Registry key of the state's liveness token: a full userdata holding a Token.
constexpr const char* lifeKey = "imlui.LuaFunction.life";
/// Registry key of { [id] = function } with weak values: the functions of the handles that don't keep them in the
/// registry (an element's, a weak one), found by the handle's id while something else holds them.
constexpr const char* weakKey = "imlui.LuaFunction.weak";
/// Registry key of { [element table] = { [id] = function } } with weak keys (an ephemeron): the functions the handles
/// of an element hold, kept while the element table lives, also when they refer to it.
constexpr const char* ownedKey = "imlui.LuaFunction.owned";
/// Registry key of { [objectId] = { [id] = function } }: the functions of the elements that died while handles of them
/// lived (releaseOwner), kept until those handles die.
constexpr const char* orphansKey = "imlui.LuaFunction.orphans";
/// Registry key of ScriptObject's links, { [objectId] = element table or singleton } (weak values): how an owner's id
/// finds its table (imlui.types.script_object, which imports this module, uses the same key).
constexpr const char* functionLinksKey = "imlui.objects";

/// Pushes the registry table under `key`, made on first use with `mode` as its __mode.
void pushWeakTable(lua::State* state, const char* key, const char* mode) {
    if (lua::getfield(state, lua::registryIndex, key) == lua::Type::Table) return;
    lua::pop(state);
    lua::newtable(state);
    lua::createtable(state, 0, 1);
    lua::pushstring(state, mode);
    lua::setfield(state, -2, "__mode");
    lua::setmetatable(state, -2);
    lua::pushvalue(state, -1);
    lua::setfield(state, lua::registryIndex, key);
}

/// Pushes the registry table under `key`, made on first use.
void pushRegistryTable(lua::State* state, const char* key) {
    if (lua::getfield(state, lua::registryIndex, key) == lua::Type::Table) return;
    lua::pop(state);
    lua::newtable(state);
    lua::pushvalue(state, -1);
    lua::setfield(state, lua::registryIndex, key);
}

/// Pushes function `id` of an element that Lua is collecting but hasn't finalized yet, and returns true; pushes nothing
/// and returns false when there is none. Lua cleared the weak values by then (weakKey's entry, the element's link), but
/// not the weak keys of what waits for a finalizer: the function is still under its element's table, found by a walk.
/// Only for a handle whose function is neither in weakKey's table nor in orphansKey's, which is rare. A path without
/// the walk (from the id, strong) would keep the element alive through a function that refers to it. Neither allocates
/// nor raises.
bool pushDying(lua::State* state, lua::Integer id) {
    const int top = lua::gettop(state);
    if (lua::getfield(state, lua::registryIndex, ownedKey) == lua::Type::Table) {
        lua::pushnil(state);
        while (lua::next(state, top + 1)) {
            if (lua::istable(state, -1) && lua::rawgeti(state, -1, id) == lua::Type::Function) {
                lua::insert(state, top + 1);
                lua::settop(state, top + 1);
                return true;
            }
            lua::settop(state, top + 2); // the key
        }
    }
    lua::settop(state, top);
    return false;
}

/// Pushes the table of element `owner` (its link) and returns true; pushes nothing and returns false when it has none
/// (gone, or being finalized: Lua clears weak values before finalizers run).
bool pushOwner(lua::State* state, std::uint64_t owner) {
    if (lua::getfield(state, lua::registryIndex, functionLinksKey) != lua::Type::Table) {
        lua::pop(state);
        return false;
    }
    const lua::Type t = lua::rawgeti(state, -1, static_cast<lua::Integer>(owner));
    lua::remove(state, -2);
    if (t == lua::Type::Table) return true;
    lua::pop(state);
    return false;
}

} // namespace

struct LuaFunction::Ref {
    Ref(std::shared_ptr<Life> life, int ref, lua::Integer id, std::uint64_t owner, const void* identity)
        : life{std::move(life)}, ref{ref}, id{id}, owner{owner}, identity{identity} {
        if (owner != 0) this->life->ownedIds.insert(id);
    }
    Ref(const Ref&) = delete;
    Ref& operator=(const Ref&) = delete;
    Ref(Ref&&) = delete;
    Ref& operator=(Ref&&) = delete;
    /// Releases the function while the state lives; a closed state (or one closing, whose token was cleared) isn't
    /// touched. Runs inside finalizers too (an element's destructor): only raw reads, and writes of nil, which neither
    /// allocate nor raise.
    ~Ref() {
        if (owner != 0) life->ownedIds.erase(id);
        if (!life->alive) return;
        lua::State* state = life->state;
        if (id == 0) {
            lua::unref(state, ref);
            return;
        }
        if (!lua::checkstack(state, 6)) return;
        if (lua::getfield(state, lua::registryIndex, weakKey) == lua::Type::Table) {
            lua::pushnil(state);
            lua::rawseti(state, -2, id);
        }
        lua::pop(state);
        if (owner == 0) return;
        if (lua::getfield(state, lua::registryIndex, orphansKey) == lua::Type::Table) {
            if (lua::rawgeti(state, -1, static_cast<lua::Integer>(owner)) == lua::Type::Table) {
                lua::pushnil(state);
                lua::rawseti(state, -2, id);
                lua::pushnil(state);
                if (lua::next(state, -2) == 0) { // the element's last one: forget the element
                    lua::pushnil(state);
                    lua::rawseti(state, -3, static_cast<lua::Integer>(owner));
                } else {
                    lua::pop(state, 2);
                }
            }
            lua::pop(state);
        }
        lua::pop(state);
        if (!pushOwner(state, owner)) return; // its element is gone, or about to be: releaseOwner drops the function
        if (lua::getfield(state, lua::registryIndex, ownedKey) == lua::Type::Table) {
            lua::pushvalue(state, -2);
            if (lua::rawget(state, -2) == lua::Type::Table) {
                lua::pushnil(state);
                lua::rawseti(state, -2, id);
            }
            lua::pop(state);
        }
        lua::pop(state, 2);
    }

    /// Pushes the function: nil when it isn't kept in the registry and was collected.
    void push(lua::State* state) const {
        if (id == 0) {
            lua::rawgeti(state, lua::registryIndex, ref);
            return;
        }
        lua::checkstack(state, 6);
        if (lua::getfield(state, lua::registryIndex, weakKey) == lua::Type::Table)
            lua::rawgeti(state, -1, id);
        else
            lua::pushnil(state);
        lua::remove(state, -2);
        if (owner == 0 || !lua::isnil(state, -1)) return;
        // Its element died (Lua cleared the weak entry, releaseOwner kept the function), or is about to.
        const int base = lua::gettop(state); // the nil is the result unless the function is found
        if (lua::getfield(state, lua::registryIndex, orphansKey) == lua::Type::Table &&
            lua::rawgeti(state, -1, static_cast<lua::Integer>(owner)) == lua::Type::Table &&
            lua::rawgeti(state, -1, id) != lua::Type::Nil) {
            lua::insert(state, base); // the function in place of the nil
            lua::settop(state, base);
            return;
        }
        lua::settop(state, base);
        if (pushDying(state, id)) lua::remove(state, base);
    }

    /// Whether the function is still there (always while it is kept in the registry). The state lives.
    [[nodiscard]] bool present() const {
        if (id == 0) return true;
        lua::State* state = life->state;
        push(state);
        const bool there = !lua::isnil(state, -1);
        lua::pop(state);
        return there;
    }

    std::shared_ptr<Life> life;
    int ref;              ///< the registry reference (id 0)
    lua::Integer id;      ///< the key in the weak table: the function isn't kept in the registry (0: it is)
    std::uint64_t owner;  ///< the element that keeps it (0: none)
    const void* identity; ///< the function's address, for operator== (while it is there, it can't be reused)
};

namespace {

/// What the token userdata starts with: the address of this constant. tokenAt() checks it (with the size), so a script
/// that puts another userdata under lifeKey (debug.getregistry) or hands the finalizer one (io.stdout, whose size may
/// match) gets nothing read as a std::shared_ptr: no Lua code can write this address into a userdata.
constexpr char lifeTag = 0;

} // namespace

/// The token userdata: the tag, then the shared pointer to the state's Life.
struct LuaFunction::Token {
    const void* tag = &lifeTag;
    std::shared_ptr<Life> life;
};

LuaFunction::Token* LuaFunction::tokenAt(lua::State* state, int idx) {
    if (lua::type(state, idx) != lua::Type::UserData ||
        lua::rawlen(state, idx) != static_cast<lua::Integer>(sizeof(Token)))
        return nullptr;
    void* p = lua::touserdata(state, idx);
    const void* tag = nullptr;
    std::memcpy(&tag, p, sizeof tag); // a foreign userdata of this size holds anything: read its first bytes as bytes
    return tag == &lifeTag ? std::launder(static_cast<Token*>(p)) : nullptr;
}

/// The token's finalizer: runs when the state closes (lua_close runs finalizers before freeing anything; the token
/// is reachable from the registry, so it isn't collected earlier). Marks every handle of the state expired and leaves
/// an empty pointer, which a later lifeOf() (a finalizer that runs after this one) reads as "closing".
int LuaFunction::lifeGc(lua::State* state) {
    // Only a token (tokenAt): a script that reached this function (debug.getregistry, debug.getmetatable) may call it
    // on any userdata. A script may call it on the token itself too, which makes the state's handles expire early:
    // nothing dangles.
    Token* token = tokenAt(state, 1);
    if (token && token->life) {
        token->life->alive = false;
        token->life.reset();
    }
    if (lifeCache().life && !lifeCache().life->alive) lifeCache() = {};
    return 0;
}

LuaFunction::LifeCache& LuaFunction::lifeCache() {
    // Per thread, like the states it caches (each used on one thread only). Never destroyed: a state may close during
    // static destruction (a host with a static Engine that calls std::exit), after the thread_local objects are gone.
    thread_local LifeCache* const cache = platform::newUntilExit<LifeCache>();
    return *cache;
}

const std::shared_ptr<LuaFunction::Life>& LuaFunction::lifeOf(lua::State* state) {
    // Every conversion of a function asks: the last state's token is kept here, so the usual case reads no registry
    // field. A closed state's Life is dead (lifeGc), so a new state at the same address misses.
    lua::State* main = lua::mainthread(state);
    LifeCache& cache = lifeCache();
    if (cache.life && cache.life->alive && cache.life->state == main) return cache.life;
    lua::checkstack(state, 3);
    lua::getfield(state, lua::registryIndex, lifeKey);
    if (const Token* token = tokenAt(state, -1)) {
        lua::pop(state);
        cache = {token->life ? token->life : std::make_shared<Life>()}; // finalized: the state is closing
        return cache.life;
    }
    lua::pop(state); // none yet, or a script put something else there: a new token
    if (lua::closing(state)) { // too late for one: it would never be finalized, and the handles never expire
        cache = {std::make_shared<Life>()};
        return cache.life;
    }
    // The metatable first: once the userdata holds the pointer it must get its finalizer without another allocation
    // (which could raise) in between.
    lua::createtable(state, 0, 2);
    lua::pushcfunction(state, &lifeGc);
    lua::setfield(state, -2, "__gc");
    lua::pushboolean(state, false);
    lua::setfield(state, -2, "__metatable");
    auto life = std::make_shared<Life>();
    life->state = main;
    life->alive = true;
    life->registration = {"lua.functionsHeld", diag::Bound::ownedByScript(),
                          [&ids = life->ownedIds](const diag::CacheContext&) {
                              return diag::CacheSize{.entries = ids.size()};
                          }};
    void* memory = lua::newuserdata(state, sizeof(Token));
    std::construct_at(static_cast<Token*>(memory), Token{&lifeTag, life});
    lua::insert(state, -2);
    lua::setmetatable(state, -2);
    lua::setfield(state, lua::registryIndex, lifeKey);
    cache = {std::move(life)};
    return cache.life;
}

std::uint64_t& LuaFunction::currentOwner() {
    thread_local std::uint64_t owner = 0;
    return owner;
}

LuaFunction::Owner::Owner(std::uint64_t objectId) : m_previous{std::exchange(currentOwner(), objectId)} {}
LuaFunction::Owner::~Owner() { currentOwner() = m_previous; }

LuaFunction::LuaFunction(lua::State* state, int idx) {
    if (!lua::isfunction(state, idx)) return;
    idx = lua::absindex(state, idx);
    const std::shared_ptr<Life>& life = lifeOf(state);
    if (!life->alive) return;
    make(state, idx, life, currentOwner(), true);
}

LuaFunction::LuaFunction(lua::State* state, int idx, Weak) {
    if (!lua::isfunction(state, idx)) return;
    idx = lua::absindex(state, idx);
    const std::shared_ptr<Life>& life = lifeOf(state);
    if (!life->alive) return;
    make(state, idx, life, 0, false);
}

void LuaFunction::make(lua::State* state, int idx, const std::shared_ptr<Life>& life, std::uint64_t owner, bool keep) {
    const void* identity = lua::topointer(state, idx);
    lua::checkstack(state, 6);
    const int top = lua::gettop(state);
    if (owner != 0 && !pushOwner(state, owner)) owner = 0; // no table (being finalized): kept like any other
    if (owner == 0 && keep) {
        lua::pushvalue(state, idx);
        const int ref = lua::ref(state);
        m_ref = std::make_shared<const Ref>(life, ref, 0, 0, identity);
        return;
    }
    // The entries first (they may raise a memory error), then the Ref, whose destructor clears them. An id whose
    // entries were made but whose Ref wasn't is never used again: they go with the function.
    const lua::Integer id = ++life->lastId;
    if (owner != 0) { // the owner's table is at top + 1
        pushWeakTable(state, ownedKey, "k");
        lua::pushvalue(state, top + 1);
        if (lua::rawget(state, -2) != lua::Type::Table) {
            lua::pop(state);
            lua::newtable(state);
            lua::pushvalue(state, top + 1);
            lua::pushvalue(state, -2);
            lua::rawset(state, -4); // owned[owner's table] = its functions
        }
        lua::pushvalue(state, idx);
        lua::rawseti(state, -2, id);
    }
    pushWeakTable(state, weakKey, "v");
    lua::pushvalue(state, idx);
    lua::rawseti(state, -2, id);
    lua::settop(state, top);
    m_ref = std::make_shared<const Ref>(life, lua::noRef, id, owner, identity);
}

/// releaseOwner's protected part: (table, objectId).
int LuaFunction::releaseOwnerFn(lua::State* state) {
    // The element table is being finalized, so Lua keeps it as a weak key (with what the ephemeron holds for it) until
    // the next collection.
    if (lua::getfield(state, lua::registryIndex, ownedKey) != lua::Type::Table) return 0; // 3
    lua::pushvalue(state, 1);
    if (lua::rawget(state, 3) != lua::Type::Table) return 0; // 4: the element's functions
    // Only those a handle still holds: one that died after Lua cleared the element's link couldn't remove its own.
    const Life& life = *lifeOf(state);
    bool held = false;
    lua::pushnil(state);
    while (lua::next(state, 4)) {
        lua::pop(state);
        if (life.ownedIds.contains(lua::tointeger(state, 5))) {
            held = true;
        } else {
            lua::pushvalue(state, 5);
            lua::pushnil(state);
            lua::rawset(state, 4); // clearing a field during the traversal is allowed
        }
    }
    if (held) {
        pushRegistryTable(state, orphansKey); // 5
        lua::pushvalue(state, 4);
        lua::rawseti(state, 5, lua::tointeger(state, 2)); // orphans[objectId] = functions
    }
    lua::pushvalue(state, 1);
    lua::pushnil(state);
    lua::rawset(state, 3); // owned[table] = nil
    return 0;
}

void LuaFunction::releaseOwner(lua::State* state, int table, std::uint64_t objectId) {
    table = lua::absindex(state, table);
    // A protected call of its own (with the table as its argument): a memory error must not unwind the finalizer that
    // calls this.
    if (!lua::checkstack(state, 8)) return;
    lua::pushcfunction(state, &releaseOwnerFn);
    lua::pushvalue(state, table);
    lua::pushinteger(state, static_cast<lua::Integer>(objectId));
    if (lua::pcall(state, 2, 0, 0) != lua::ok) {
        luaui::reportError("LuaFunction: " +
                           std::string{lua::isstring(state, -1) ? lua::tostring(state, -1) : "error"});
        lua::pop(state);
    }
}

bool LuaFunction::expired() const { return !m_ref || !m_ref->life->alive || !m_ref->present(); }

lua::State* LuaFunction::liveState() const { return !m_ref || !m_ref->life->alive ? nullptr : m_ref->life->state; }

bool LuaFunction::pushFunction(lua::State* state) const {
    m_ref->push(state);
    return !lua::isnil(state, -1);
}

bool LuaFunction::push(lua::State* state) const {
    if (!m_ref || !m_ref->life->alive || lua::mainthread(state) != m_ref->life->state) {
        lua::pushnil(state);
        return false;
    }
    return pushFunction(state);
}

bool LuaFunction::operator==(const LuaFunction& other) const {
    if (!m_ref || !other.m_ref) return !m_ref && !other.m_ref;
    if (m_ref == other.m_ref) return true;
    // Two handles of one function, while it is there: a collected function's address may be reused by another one.
    return m_ref->life == other.m_ref->life && m_ref->identity == other.m_ref->identity &&
           (!m_ref->life->alive || (m_ref->present() && other.m_ref->present()));
}

bool LuaFunction::refersTo(lua::State* state, int idx) const {
    return lua::isfunction(state, idx) && m_ref && m_ref->life->alive &&
           lua::mainthread(state) == m_ref->life->state && lua::topointer(state, idx) == m_ref->identity &&
           m_ref->present();
}

void LuaFunction::reportBadResult(std::string_view why) {
    std::string msg = "LuaFunction: bad result (";
    msg += why;
    msg += ")";
    luaui::reportError(std::move(msg));
}

void LuaConvert<LuaFunction>::push(lua::State* s, const LuaFunction& f) { f.push(s); }
bool LuaConvert<LuaFunction>::check(lua::State* s, int idx) { return lua::isfunction(s, idx); }
LuaFunction LuaConvert<LuaFunction>::get(lua::State* s, int idx) { return LuaFunction{s, idx}; }
bool LuaConvert<LuaFunction>::equals(lua::State* s, int idx, const LuaFunction& f) { return f.refersTo(s, idx); }

namespace {

// The cache registry (imlui.diag.cache_registry): its size and bound.
/// The Lua side of LuaFunction handles: the functions elements keep (an ephemeron by element table), the ones whose
/// element died (until their last copy goes), the weak handles, and the element links.
const bool registeredTables =
    diag::registerLuaTable("lua.functionsOwned", ownedKey, diag::Bound::ownedByElement()) &&
    diag::registerLuaTable("lua.functionsOrphaned", orphansKey, diag::Bound::ownedByScript()) &&
    diag::registerLuaTable("lua.functionsWeak", weakKey, diag::Bound::ownedByScript()) &&
    diag::registerLuaTable("lua.functionsLife", lifeKey, diag::Bound::ownedByScript()) &&
    diag::registerLuaTable("lua.objects", functionLinksKey, diag::Bound::ownedByElement());

} // namespace

} // namespace imlui