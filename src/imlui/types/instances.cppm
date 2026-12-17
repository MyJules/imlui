// The Lua side of the type registry's instance boxes (imlui.types.instance_box): the registry tables it keeps in each
// state, the boxes' metamethods (an element's finalizer, a singleton global's __index and __newindex), the methods
// (methodTrampoline) and the metatable every element table of a type shares, and attachInstance(), which creates the
// instance of an element table. The registry's module comment tells how they fit together.
//
// Internal to the registry's modules, in namespace imlui::registry_detail; `import imlui;` doesn't export it.
// Main thread only.
export module imlui.types.instances;

import std;

import lua;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.types.script_object;
import imlui.types.element;
import imlui.types.lua_function;
import imlui.types.type_info;
import imlui.types.instance_box;
import imlui.types.property_sync;

export namespace imlui::registry_detail {

constexpr const char* instanceMetaKey = "imlui.instance";
constexpr const char* singletonMetaKey = "imlui.singleton";
constexpr const char* methodsKey = "imlui.methods";   ///< { [TypeInfo*] = { name = closure } }
constexpr const char* typeMetaKey = "imlui.typemeta"; ///< { [TypeInfo*] = element table metatable }
constexpr const char* parentsKey = "imlui.parents";   ///< { [element] = parent }, weak keys and values
constexpr const char* singletonsKey = "imlui.singletons";
constexpr const char* sentinelKey = "imlui.types.sentinel";
constexpr const char* anchorsKey = "imlui.anchors"; ///< { [element table] = its box }, weak keys (an ephemeron table)

/// Pushes registry[key], a table, creating it on first use.
void pushRegistryTable(lua::State* state, const char* key);
void pushRegistryTable(lua::State* state, const lua::Key& key);

/// __gc of an element's box: destroys its instance (in place, in the userdata).
int instanceGc(lua::State* state);

/// __gc of a singleton's box. The object itself belongs to the host.
int singletonGc(lua::State* state);

/// ScriptObject::PropertyPusher: pushes property `name` of `object`, whose TypeInfo is `type`. ScriptObject::notify
/// reads the current value through it.
bool pushProperty(const void* type, lua::State* state, const ScriptObject& object, std::string_view name);

/// singleton.key
int singletonIndex(lua::State* state);

/// singleton.key = value
int singletonNewIndex(lua::State* state);

/// __tostring of a singleton global: "singleton <type>".
int singletonToString(lua::State* state);

/// Pushes a methods table { name = closure } for `info`.
void pushMethodsTable(lua::State* state, const TypeInfo& info);

/// Pushes the parents table: { [element] = parent }, weak keys and values. The DSL sets the entries (`types.parents`,
/// see src/resources/imlui/_dsl/elements.lua), `element.parent` reads them through the type's metatable (typeIndex).
void pushParents(lua::State* state);

/// Pushes the metatable that every element table of type `info` shares ({ __index = typeIndex }: the type's methods,
/// and `parent`). Made on first use and kept in the registry (with the methods table), so a type registered after
/// the state was installed works too.
void pushTypeMeta(lua::State* state, const TypeInfo& info);

/// Whether the constructor of the element table at `tbl` failed before (attachInstance stored `__native = false`).
bool constructionFailed(lua::State* state, int tbl);

/// Creates the instance for the element table at `tbl`. Returns its box (nullptr on failure). A constructor that
/// threw is remembered in the table (`__native = false`): the element isn't constructed again (and the failure
/// reported again) at every query, every frame.
Box* attachInstance(lua::State* state, int tbl, const TypeInfo& info);

} // namespace imlui::registry_detail

module :private;

namespace imlui::registry_detail {

/// Pushes registry[key][info] (nil if absent).
void pushPerType(lua::State* state, const lua::Key& key, const TypeInfo* info);

namespace {

// The registry tables that every element's construction reads (attachInstance), read through the state's key cache:
// no hashing or lookup of their names.
const lua::Key instanceMetaSlot{instanceMetaKey};
const lua::Key typeMetaSlot{typeMetaKey};
const lua::Key anchorsSlot{anchorsKey};

} // namespace

void pushRegistryTable(lua::State* state, const char* key) {
    if (lua::getfield(state, lua::registryIndex, key) == lua::Type::Table) return;
    lua::pop(state);
    lua::newtable(state);
    lua::pushvalue(state, -1);
    lua::setfield(state, lua::registryIndex, key);
}

void pushRegistryTable(lua::State* state, const lua::Key& key) {
    if (lua::rawget(state, lua::registryIndex, key) == lua::Type::Table) return;
    lua::pop(state);
    lua::newtable(state);
    lua::pushvalue(state, -1);
    lua::setfield(state, lua::registryIndex, key.name().c_str());
}

void pushPerType(lua::State* state, const lua::Key& key, const TypeInfo* info) {
    pushRegistryTable(state, key);
    lua::rawgetp(state, -1, info);
    lua::remove(state, -2);
}

// ------------------------------------------------------------ metamethods

int instanceGc(lua::State* state) {
    Box* b = boxAt(state, 1);
    // In use: a script's call (debug.getmetatable), not the collector's (see Box::busy). Destroying the instance now
    // would pull it from under the C++ code that runs it.
    if (!b || b->busy > 0) return 0;
    Element* e = b->owned ? b->element : nullptr;
    const TypeInfo* type = b->type;
    // The instance's bytes in the userdata (attachInstance), taken before the Box is cleared.
    void* storage = e ? instanceStorage(b, type->factory().align) : nullptr;
    clearBox(b);
    if (!e) return 0;
    // The functions the instance's handles hold were kept with its table: the handles that outlive it (and those that
    // destroyed() calls) find them in the registry from now on.
    if (lua::getiuservalue(state, 1, 1) == lua::Type::Table) LuaFunction::releaseOwner(state, -1, e->objectId());
    lua::pop(state);
    // A finalizer must not raise: an exception from destroyed() is reported, and the instance is destroyed anyway.
    luaui::reportCxx(
        [e] {
            e->detach();
            e->cancelHandles(); // workers see the cancellation during destroyed() and the destructors
            e->destroyed();
        },
        type ? std::string_view{type->name()} : std::string_view{"element"}, ".destroyed()");
    // Destroyed in place: Lua frees the userdata after this finalizer (later, when another finalizer resurrected it:
    // the cleared Box then reads as "no instance", so nothing reaches the bytes left, which ASan checks).
    std::destroy_at(e);
    lua::poisonUserdata(state, storage, type->factory().size);
    return 0;
}

int singletonGc(lua::State* state) {
    // The object itself belongs to the host. In use (a method running): a script's call, ignored (see Box::busy).
    if (Box* b = boxAt(state, 1); b && b->busy == 0) clearBox(b);
    return 0;
}

bool pushProperty(const void* type, lua::State* state, const ScriptObject& object, std::string_view name) {
    const auto& info = *static_cast<const TypeInfo*>(type);
    const TypeInfo::Property* p = info.findProperty(name);
    if (!p) {
        luaui::reportError(info.name() + " has no property '" + std::string{name} + "' (notify)");
        return false;
    }
    p->push(state, object);
    return true;
}

namespace {

Box* restoreBox(lua::State* state, int tbl);

/// Upvalues: TypeInfo*, method index. Arg 1 is the element table or singleton userdata.
int methodTrampoline(lua::State* state) {
    const auto* info = static_cast<const TypeInfo*>(lua::touserdata(state, lua::upvalueindex(1)));
    const auto index = static_cast<std::size_t>(lua::tointeger(state, lua::upvalueindex(2)));
    Box* b = selfBox(state, 1);
    if (!b && lua::istable(state, 1)) b = restoreBox(state, 1); // a script dropped or replaced `__native`
    if (!b || b->type != info) lua::error(state, "method called without its object (use obj:method())");
    if (!liveObject(*b)) {
        if (b->singleton) raiseDeadSingleton(state, b);
        lua::error(state, "method called on a destroyed object");
    }
    const TypeInfo::Method& method = info->methods()[index];
    // An element's table (arg 1) keeps its box alive during the call; a singleton's box is arg 1 itself.
    const InUse inUse{*b};
    return luaui::catchCxx(
        state,
        [&] {
            // An element that hasn't rendered yet (or not since its props changed) gets its current values first.
            // Called from a binding (a read), it reuses this frame's sync like a layout's questions do: nothing that
            // could change the table ran since. Called from anything else (a handler, a script), it syncs: Lua code
            // there may have changed what the bindings read without luaui::changes() seeing it. A method declared
            // unsynced (TypeBuilder::unsynced: it reads no property) skips it, once the element was synced at all.
            if (b->element && lua::istable(state, 1) && (method.syncs || !b->complete))
                syncInstance(state, 1, *b, luaui::reading() ? Sync::OncePerFrame : Sync::Always);
            if (!b->object) lua::error(state, "method called on a destroyed object");
            // The functions an element's method keeps (its arguments, a future's link) are kept with the element; a
            // singleton's in the registry.
            const LuaFunction::Owner owner{b->element ? b->object->objectId() : 0};
            return method.call(state, *b->object, 2);
        },
        info->name(), " method"); // (TypeBuilder methods report their own exceptions, with the method name)
}

/// element:focus(), which every element type has (Element::focus).
int focusElement(lua::State* state) {
    Box* b = selfBox(state, 1);
    if (!b && lua::istable(state, 1)) b = restoreBox(state, 1);
    if (!b || !b->element) lua::error(state, "focus called without its element (use element:focus())");
    b->element->focus();
    return 0;
}

} // namespace

int singletonIndex(lua::State* state) {
    Box* b = boxAt(state, 1);
    if (!b || !liveObject(*b)) raiseDeadSingleton(state, b);
    const std::string_view key = lua::tostring(state, 2);
    if (const TypeInfo::Property* p = b->type->findProperty(key)) {
        p->push(state, *b->object);
        return 1;
    }
    lua::getiuservalue(state, 1, 2); // the methods
    lua::pushvalue(state, 2);
    if (lua::rawget(state, -2) != lua::Type::Nil) return 1;
    // Any other name is a signal handler's (nil while none is set), or a mistake.
    if (!key.starts_with("on"))
        lua::error(state, b->type->name() + " has no property or method '" + std::string{key} + "'");
    lua::getiuservalue(state, 1, 1); // signal handlers
    lua::pushvalue(state, 2);
    lua::rawget(state, -2);
    return 1;
}

int singletonNewIndex(lua::State* state) {
    Box* b = boxAt(state, 1);
    if (!b || !liveObject(*b)) raiseDeadSingleton(state, b);
    if (lua::type(state, 2) != lua::Type::String) lua::error(state, "singleton keys are strings");
    // A view of the key (arg 2 keeps the string alive): a property write is a lookup, the strings are for the errors.
    const std::string_view key = lua::tostring(state, 2);
    if (const TypeInfo::Property* p = b->type->findProperty(key)) {
        if (!p->writable()) lua::error(state, b->type->name() + "." + std::string{key} + " is read-only");
        const LuaFunction::Owner noOwner{0}; // a singleton keeps its functions in the registry
        if (lua::isnil(state, 3) && !p->nullable)
            resetProperty(*b, static_cast<std::size_t>(p - b->type->properties().data()));
        else if (p->assign(state, 3, *b->object) == TypeInfo::Assign::TypeMismatch)
            lua::error(state, mismatchMessage(state, 3, *b->type, *p));
        return 0;
    }
    if (!key.starts_with("on") || !(lua::isfunction(state, 3) || lua::isnil(state, 3)))
        lua::error(state, b->type->name() + " has no property '" + std::string{key} + "'" +
                              (key.starts_with("on") ? " (signal handlers must be functions)" : ""));
    lua::getiuservalue(state, 1, 1); // signal handlers
    lua::pushvalue(state, 2);
    lua::pushvalue(state, 3);
    lua::rawset(state, -3);
    return 0;
}

int singletonToString(lua::State* state) {
    Box* b = boxAt(state, 1);
    lua::pushstring(state, b && b->type ? "singleton " + b->type->name() : std::string{"singleton"});
    return 1;
}

// ------------------------------------------------------------ instances

void pushMethodsTable(lua::State* state, const TypeInfo& info) {
    lua::createtable(state, 0, static_cast<int>(info.methods().size()));
    for (std::size_t i = 0; i < info.methods().size(); ++i) {
        lua::pushlightuserdata(state, asVoid(&info));
        lua::pushinteger(state, static_cast<lua::Integer>(i));
        lua::pushcclosure(state, &methodTrampoline, 2);
        lua::setfield(state, -2, info.methods()[i].name.c_str());
    }
}

void pushParents(lua::State* state) {
    if (lua::getfield(state, lua::registryIndex, parentsKey) == lua::Type::Table) return;
    lua::pop(state);
    lua::newtable(state);
    lua::createtable(state, 0, 1);
    lua::pushstring(state, "kv");
    lua::setfield(state, -2, "__mode");
    lua::setmetatable(state, -2);
    lua::pushvalue(state, -1);
    lua::setfield(state, lua::registryIndex, parentsKey);
}

namespace {

/// __index of element tables (t, k): `parent` from the parents table, anything else from the methods table.
/// Upvalues: the methods table, the parents table, the string "parent".
int typeIndex(lua::State* state) {
    if (lua::rawequal(state, 2, lua::upvalueindex(3))) {
        lua::pushvalue(state, 1);
        lua::rawget(state, lua::upvalueindex(2));
    } else {
        lua::pushvalue(state, 2);
        lua::rawget(state, lua::upvalueindex(1));
    }
    return 1;
}

} // namespace

void pushTypeMeta(lua::State* state, const TypeInfo& info) {
    pushPerType(state, typeMetaSlot, &info);
    if (!lua::isnil(state, -1)) return;
    lua::pop(state);
    pushMethodsTable(state, info);        // methods
    if (!info.findMethod("focus")) {
        lua::pushcfunction(state, &focusElement);
        lua::setfield(state, -2, "focus");
    }
    pushRegistryTable(state, methodsKey); // methods, M
    lua::pushvalue(state, -2);
    lua::rawsetp(state, -2, &info); // M[info] = methods
    lua::pop(state);                // methods
    pushParents(state);             // methods, parents
    lua::pushstring(state, "parent");
    lua::pushcclosure(state, &typeIndex, 3); // index
    lua::createtable(state, 0, 2);           // index, meta
    lua::insert(state, -2);                  // meta, index
    lua::setfield(state, -2, "__index");     // meta
    lua::pushboolean(state, true);
    lua::setfield(state, -2, luaui::sharedMetaMarker); // property reads skip it (Node::pushRaw)
    pushRegistryTable(state, typeMetaSlot);
    lua::pushvalue(state, -2);
    lua::rawsetp(state, -2, &info); // registry[typeMetaKey][info] = meta
    lua::pop(state);                // meta
}

bool constructionFailed(lua::State* state, int tbl) {
    lua::rawget(state, tbl, luaui::keys::native);
    const bool failed = lua::isboolean(state, -1) && !lua::toboolean(state, -1);
    lua::pop(state);
    return failed;
}

namespace {

/// Pushes the anchors table ({ [element table] = box }, weak keys), creating it on first use.
void pushAnchors(lua::State* state) {
    if (lua::rawget(state, lua::registryIndex, anchorsSlot) == lua::Type::Table) return;
    lua::pop(state);
    lua::newtable(state);
    lua::createtable(state, 0, 1);
    lua::pushstring(state, "k");
    lua::setfield(state, -2, "__mode");
    lua::setmetatable(state, -2);
    lua::pushvalue(state, -1);
    lua::setfield(state, lua::registryIndex, anchorsKey);
}

/// The box anchored to the element table at `tbl` (absolute), put back as its `__native`: a script dropped or replaced
/// the field. nullptr when the table never had one, or its instance is gone (a finalizer a script called: the table may
/// get a new one).
/// With the anchors table at `anchors` (absolute; pushAnchors).
Box* restoreBox(lua::State* state, int tbl, int anchors) {
    lua::pushvalue(state, tbl);
    lua::rawget(state, anchors);
    Box* b = boxAt(state, -1);
    if (b && !b->element) b = nullptr;
    if (b) {
        lua::pushkey(state, luaui::keys::native);
        lua::pushvalue(state, -2);
        lua::rawset(state, tbl);
    }
    lua::pop(state);
    return b;
}

Box* restoreBox(lua::State* state, int tbl) {
    pushAnchors(state);
    Box* b = restoreBox(state, tbl, lua::gettop(state));
    lua::pop(state);
    return b;
}

} // namespace

Box* attachInstance(lua::State* state, int tbl, const TypeInfo& info) {
    tbl = lua::absindex(state, tbl);
    lua::checkstack(state, 8);
    // One read of `__native` for both questions (selfBox, constructionFailed): this runs for every element built.
    lua::rawget(state, tbl, luaui::keys::native);
    Box* existing = lua::isnil(state, -1) ? nullptr : boxAt(state, -1);
    if (existing && existing->table != lua::topointer(state, tbl)) existing = nullptr; // another table's (selfBox)
    const bool failed = lua::isboolean(state, -1) && !lua::toboolean(state, -1);
    lua::pop(state);
    if (existing) return existing;
    // The anchors table stays on the stack below what follows: read for the table's box, then written with the new one.
    pushAnchors(state);
    const int anchors = lua::gettop(state);
    // Not a box, though the table had one: a script dropped or replaced `__native`. The instance is still the table's
    // (the anchor kept it), so it comes back instead of a second one.
    Box* restored = restoreBox(state, tbl, anchors);
    if (restored || !info.factory() || failed) {
        lua::pop(state); // anchors
        return restored;
    }

    // The userdata first, with the instance's memory after the Box: one allocation for both, and a Lua memory error
    // can't leak a constructed instance. Its finalizer destroys the instance in place (instanceGc).
    const TypeInfo::Factory& factory = info.factory();
    Box* b = newBox(state, 1, instanceBytes(factory)); // user value 1: the table (Box::table)
    const int ud = lua::gettop(state);
    lua::rawget(state, lua::registryIndex, instanceMetaSlot);
    lua::setmetatable(state, ud);
    // An instance constructed before what follows it threw (sharedDefaults) is destroyed again. (A constructor that
    // throws constructed nothing.)
    const auto discard = [&] {
        if (b->element) std::destroy_at(b->element);
        b->element = nullptr;
    };
    try {
        b->element = factory.construct(instanceStorage(b, factory.align));
        // Right after construction: what nil resets each property to.
        b->defaults = info.sharedDefaults(*b->element).get();
    } catch (const lua::Raised&) {
        discard(); // a Lua error (a constructor that called into Lua): not ours to report, it propagates
        throw;
    } catch (const std::exception& e) {
        luaui::reportError(info.name() + ": constructor failed: " + e.what());
        discard();
    } catch (...) {
        luaui::reportError(info.name() + ": constructor failed: unknown C++ exception");
        discard();
    }
    if (!b->element) {
        lua::pop(state, 2); // ud, anchors
        lua::pushkey(state, luaui::keys::native);
        lua::pushboolean(state, false);
        lua::rawset(state, tbl);
        return nullptr;
    }
    b->object = b->element;
    b->type = &info;
    b->owned = true;
    b->table = lua::topointer(state, tbl);
    lua::pushvalue(state, tbl); // the box keeps its table: Box::table names no other while the box lives
    lua::setiuservalue(state, ud, 1);

    lua::pushkey(state, luaui::keys::native);
    lua::pushvalue(state, ud);
    lua::rawset(state, tbl);
    lua::pushvalue(state, tbl); // the box lives as long as the table, whatever happens to `__native`
    lua::pushvalue(state, ud);
    lua::rawset(state, anchors);
    if (lua::getmetatable(state, tbl) == 0) {
        pushTypeMeta(state, info);
        lua::setmetatable(state, tbl);
    } else {
        lua::pop(state); // the table has its own metatable: keep it (methods unreachable via `:`)
    }
    b->element->attach(state, tbl, false, &info, &pushProperty);
    lua::pop(state, 2); // ud, anchors
    return b;
}

} // namespace imlui::registry_detail
