// TypeRegistry: owns the registered C++ types and singletons and binds them to Lua.
//
// install(state) runs for every new Lua state (each hot reload) before the DSL loads, and sets up:
//
//  * `require("imlui.types")`: { names(), isType(name), attach(element), build(props, name, linkChild),
//    plainPathKeys(), meta(name), tick(now), ticking(out), listen(target, signal), setDispatch(fn),
//    keepUiState(element, key), checkedBuild(props, name, linkChild), checkProps(element, extra), setPropReporter(fn),
//    parents }. The DSL's constructors call build()
//    for most elements (a fresh table: it attaches the instance and links the positional children in one call) and
//    attach() for the others of registered types,
//    which creates the C++ instance right away and stores it in the element table as `__native`, a full userdata that
//    holds the instance itself (constructed in place after the Box: one allocation for both) and whose __gc destroys
//    it. The table gets the metatable all elements of its type share (meta(name)): its __index
//    finds the type's methods, so `element:reset()` works, and `element.parent` in `parents` (weak keys and values,
//    filled by the DSL). The instance holds only a weak link back to the table, so collecting the table destroys the
//    instance. The userdata lives exactly as long as its table: an ephemeron table (weak keys) holds it too, so a
//    script that drops `__native` can't get it collected while the table, and C++ code that uses the instance (a sync,
//    a method, a render, a tick: all run with the table on the stack), still needs it; the next query puts it back.
//    A box knows its table (Box::table, kept alive by the box's user value), and `__native` counts only when it holds
//    the table's own box: one a script copied from another element (`a.__native = b.__native`) is replaced by the
//    table's own at the next query too, so two tables never share an instance.
//    Its metatable is hidden (`__metatable = false`), so `getmetatable(el.__native).__gc` can't reach the finalizer,
//    and a finalizer that a script calls anyway (debug.getmetatable) on an instance in use does nothing.
//  * in dev builds, the check of a constructor's props (imlui.types.prop_check): the DSL's constructors call
//    checkedBuild() in build()'s place and checkProps() on the general path, which report each key of the element's
//    table its type doesn't take to the DSL's function setPropReporter() gave (it says where and logs it). A shipped
//    build calls neither, so build() has no check in it.
//  * one global per singleton: a userdata whose __index reads properties (getters) and methods, and
//    whose __newindex writes properties (setters) and stores `on*` signal handlers.
//  * a sentinel whose __gc detaches the singletons when the state closes.
//
// Before it links the singletons to the new state, install() calls ScriptObject::scriptReloading() on each one an
// earlier state had: a new script is about to replace the one it served.
//
// Signal listeners (the DSL's `connect`, imlui.lua.listeners) live in Lua; listen(target, signal) checks the target and
// the signal and marks the object (ScriptObject::noteConnection), setDispatch(fn) stores the DSL's dispatch function.
//
// One C++ type may be registered under several names (aliases: registerType<Gauge>("Gauge") and
// registerType<Gauge>("Meter")). Each name is its own type to Lua; an instance belongs to the name it was
// created for.
//
// The registry is what the Renderer dispatches to (RenderHost::Types): rendering an element of a registered
// type syncs the declared properties from the element table into the instance (setters run only on a changed
// value; nil resets a property to its default), and then calls Element::render(). Elements that aren't rendered are
// synced lazily: before a method called from Lua runs on them (unless it was declared TypeBuilder::unsynced(), and the
// element was synced before), and when a parent or another element asks for them
// (sync(), Frame::Child::as<T>()). componentComplete() runs once, right after the first sync. Ticking
// elements (Element::setTicking) are synced and ticked at the start of every frame by tick(now), which
// ui.__tick calls, rendered or not. How often a sync reads the table, and how the element's `transition` eases what it
// writes: imlui.types.property_sync.
//
// An element's identity is its instance's ScriptObject::objectId() (elementId()): the renderer's ImGui ID scope and
// layout cache key, never reused, unlike the table's address. It is also what keys the element's animated props
// (imlui.types.transition, which finds it through the hook the registry installs).
//
// The implementation is split over modules internal to the registry (namespace imlui::registry_detail; `import
// imlui;` doesn't export them): imlui.types.instance_box (the Box behind `__native` and a singleton global),
// imlui.types.property_sync (the property sync), imlui.types.instances (the boxes' metamethods, the element tables'
// shared metatable, attachInstance) and imlui.types.ticking (tick(now), ticking(out)).
// Main thread only.
export module imlui.types.registry;

import std;

import lua;
import imgui;
import imlui.lua.errors;
import imlui.lua.listeners;
import imlui.lua.node;
import imlui.runtime.layout_box;
import imlui.runtime.owned_windows;
import imlui.types.props;
import imlui.types.render_host;
import imlui.types.transition;
import imlui.types.script_object;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.lua_convert;
import imlui.types.type_info;
import imlui.types.type_builder;
import imlui.types.instance_box;
import imlui.types.property_sync;
import imlui.types.instances;
import imlui.types.ticking;
import imlui.types.carried_ui_states;
import imlui.types.prop_check;
import imlui.diag.cache_registry;

export namespace imlui {

class TypeRegistry final : public RenderHost::Types {
public:
    TypeRegistry();
    TypeRegistry(const TypeRegistry&) = delete;
    TypeRegistry& operator=(const TypeRegistry&) = delete;

    /// Registers element type T as `name` (replacing an earlier type of that name). T derives from
    /// Element, is default-constructible, and may have `static void declare(TypeBuilder<T>&)`.
    /// Takes effect right away, in installed Lua states too: elements created from then on get the new type
    /// (an element that already has an instance keeps it, with the type it was created as).
    template <class T>
        requires std::derived_from<T, Element> && std::default_initializable<T>
    TypeInfo& registerType(std::string name) {
        refuseReserved("registerType", name);
        auto info = std::make_unique<TypeInfo>(std::move(name));
        info->setFactory(TypeInfo::factoryOf<T>());
        declareType<T>(*info);
        return addType(std::move(info));
    }

    /// Exposes `object` to Lua as the global `name` (replacing an earlier singleton of that name). The object isn't
    /// owned: it should outlive every Lua state the registry installs into (in practice: the Engine's run()); if it
    /// dies first, Lua access to the global raises "singleton '<name>' was destroyed". Prefer the shared_ptr
    /// overload when the object has no natural owner that outlives the engine. An object takes one name: throws
    /// std::invalid_argument when it is registered under another one (a value singleton, such as a list model, may be).
    template <class T>
        requires std::derived_from<T, ScriptObject>
    TypeInfo& registerSingleton(std::string name, T& object) {
        auto info = std::make_unique<TypeInfo>(name);
        declareType<T>(*info);
        // Before the call: its arguments are evaluated in no set order, and one of them moves `info` away.
        ValuePusher push = valuePusher<T>(*info);
        return addSingleton(std::move(name), object, std::move(info), nullptr, std::move(push));
    }

    /// Exposes `object` to Lua as the global `name` and keeps it alive as long as the registry (the Engine)
    /// exists, so it outlives every Lua state. Throws std::invalid_argument for a null pointer,
    /// and for an object registered under another name (see above).
    template <class T>
        requires std::derived_from<T, ScriptObject>
    TypeInfo& registerSingleton(std::string name, std::shared_ptr<T> object) {
        if (!object) throw std::invalid_argument{"registerSingleton(\"" + name + "\"): null object"};
        auto info = std::make_unique<TypeInfo>(name);
        declareType<T>(*info);
        ScriptObject& ref = *object;
        ValuePusher push = valuePusher<T>(*info);
        return addSingleton(std::move(name), ref, std::move(info), std::shared_ptr<ScriptObject>{std::move(object)},
                            std::move(push));
    }

    /// Exposes `object` to Lua as one of imlui's own names (the `window` object): a singleton like registerSingleton's,
    /// by reference, but with no global. The DSL gives it to scripts as `ui.<name>` (it finds it in
    /// `require("imlui.types").own`), so a global of the app's of that name (its own singleton) hides it for the bare
    /// name only, as for any of imlui's names (docs/lua-api.md, "Names"). An app's singleton of the same name doesn't
    /// replace it. Not in singletonTypes(): the prelude's definitions declare it.
    template <class T>
        requires std::derived_from<T, ScriptObject>
    TypeInfo& registerOwnSingleton(std::string name, T& object) {
        auto info = std::make_unique<TypeInfo>(name);
        declareType<T>(*info);
        return addSingleton(std::move(name), object, std::move(info), nullptr, nullptr, true);
    }

    /// Reserves the Lua name `name` for the linked feature `feature` (registerLinkedFeatureTypes(), after the features
    /// registered their types): registerType then throws std::invalid_argument for it, naming the feature. Element
    /// types are one set of names (an element table is built by its type's name), so an app's type would replace the
    /// feature's for every script, the feature's own code included. A singleton of the name is allowed: it is a global,
    /// which scripts' bare name finds before the feature's, and `ui.<name>` stays the feature's (docs/lua-api.md,
    /// "Names"). A name of a feature the program doesn't link is the app's to take.
    void reserveName(std::string name, std::string feature);
    /// Forgets every reserved name (before the features register their types again).
    void releaseNames();

    /// Installs the types and singletons into a new Lua state (before src/resources/imlui.lua is loaded). First calls
    /// ScriptObject::scriptReloading() on every live singleton an earlier install() linked (an exception is reported).
    void install(lua::State* state);
    /// Points the singletons back at `state`, which was installed before (after a failed reload).
    void activate(lua::State* state);
    /// Detaches the singletons linked to `state`, which must be a main thread (what lua::newstate returned). Runs
    /// automatically when an installed state closes. `state` is only compared, never touched, so it may be a state
    /// that was closed already (the engine calls it after closing a state whose script failed to load).
    void detachState(lua::State* state);

    [[nodiscard]] const TypeInfo* find(std::string_view name) const;
    /// Registered element type names, sorted (what `ui.types()` returns).
    [[nodiscard]] std::vector<std::string> typeNames() const;
    /// The singletons: their global names and types, sorted by name (for the Lua definitions). Not imlui's own
    /// (registerOwnSingleton).
    [[nodiscard]] std::vector<std::pair<std::string, const TypeInfo*>> singletonTypes() const;

    // RenderHost::Types: the Renderer renders every element through these.
    [[nodiscard]] Kind kind(const luaui::Node& node) const override;
    [[nodiscard]] VisualKeys prepareRender(const luaui::Node& node) override;
    void renderElement(RenderHost& renderer, const luaui::Node& node, bool synced) override;
    [[nodiscard]] bool fillsWidth(RenderHost& renderer, const luaui::Node& node) override;
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(RenderHost& renderer, const luaui::Node& node,
                                                      float maxWidth) override;
    [[nodiscard]] std::uint64_t elementId(const luaui::Node& node) override;
    [[nodiscard]] Identity identity(const luaui::Node& node) override;
    [[nodiscard]] bool declaresOnClicked(const luaui::Node& node) const override;

    /// The instance of the element table `node`, created now if the table has none yet. Then syncs
    /// the declared properties into it (and calls componentComplete() after the first sync). nullptr if
    /// `node` isn't a registered type.
    Element* sync(const luaui::Node& node) const;

private:
    /// Runs T::declare. A T whose only declare() is inherited from a base (it takes TypeBuilder<Base>&) would
    /// silently lose its members, so that is an error: give T its own declare() that calls
    /// `type.extends<Base>()`.
    template <class T>
    static void declareType(TypeInfo& info) {
        if constexpr (requires(TypeBuilder<T>& b) { T::declare(b); }) {
            TypeBuilder<T> builder{info};
            T::declare(builder);
        } else {
            static_assert(
                !requires { &T::declare; },
                "T::declare must take TypeBuilder<T>&; a subclass declares its own and calls "
                "type.extends<Base>() in it");
        }
    }

    /// Pushes a singleton that is a value (see valuePusher) as its global.
    using ValuePusher = std::function<void(lua::State*, ScriptObject&)>;

    /// A singleton whose type has a LuaConvert (a ListModel: imlui.types.list_model) is that value in Lua, its global
    /// what LuaConvert<T>::push pushes, instead of an object with members. Records its Lua type for the definitions.
    template <class T>
    static ValuePusher valuePusher(TypeInfo& info) {
        if constexpr (LuaPushable<T>) {
            info.setValueType(luaTypeDescriber<T>());
            return [](lua::State* state, ScriptObject& object) { LuaConvert<T>::push(state, static_cast<T&>(object)); };
        } else {
            return nullptr;
        }
    }

    struct Singleton {
        std::string name;
        ScriptObject* object;
        const TypeInfo* type;
        std::shared_ptr<ScriptObject> owner;                ///< set by the shared_ptr overload
        std::shared_ptr<const TypeInfo::Defaults> defaults; ///< captured at registration
        /// Whether `object` still lives: a by-reference singleton may be destroyed while registered.
        ScriptObject::Handle life;
        /// An install() linked it: the next install() calls its scriptReloading().
        bool installed = false;
        /// Set for a value singleton (valuePusher): its global is this value, not a box, and it is never linked.
        ValuePusher pushValue;
        /// Cleared when another registration replaces this one: the globals installed for it (Box::registered) go
        /// dead, like a destroyed object's, although the object may live on.
        std::shared_ptr<bool> registered = std::make_shared<bool>(true);
        /// imlui's own (registerOwnSingleton): no global, `require("imlui.types").own[name]` instead.
        bool own = false;
    };

    /// sync() while rendering: an element already synced this frame isn't synced again while nothing that could
    /// change its table ran since (luaui::changes()).
    Element* renderSync(const luaui::Node& node) const;

    /// Throws std::invalid_argument when `name` is reserveName()'s.
    void refuseReserved(std::string_view call, std::string_view name) const;

    TypeInfo& addType(std::unique_ptr<TypeInfo> info);
    TypeInfo& addSingleton(std::string name, ScriptObject& object, std::unique_ptr<TypeInfo> info,
                           std::shared_ptr<ScriptObject> owner, ValuePusher pushValue, bool own = false);

    /// What Frames use to resolve typed children (Frame::Child::as): renderSync(node).
    Frame::InstanceLookup m_instances;
    /// The element table prepareRender() last synced, and its box (a Box, private to the implementation): the
    /// renderElement() right after it, with nothing run in between, takes the box from here instead of `__native`.
    const void* m_preparedTable = nullptr;
    void* m_preparedBox = nullptr;
    /// Never shrinks: Lua states hold raw pointers to these until they close.
    std::vector<std::unique_ptr<TypeInfo>> m_infos;
    /// The current element types by name (a re-registration replaces).
    std::map<std::string, const TypeInfo*, std::less<>> m_types;
    /// find()'s last answers by the address of the name's characters: the names it is asked are mostly Lua strings
    /// (an element's `__type`, a constructor's name), the same few objects again and again. An entry is taken only when
    /// its type's name equals the name asked (an address reused by another string is a miss); a registration empties it.
    struct FoundType {
        const char* data = nullptr;
        const TypeInfo* info = nullptr;
    };
    mutable std::array<FoundType, 64> m_found{};
    std::vector<Singleton> m_singletons;
    /// The Lua names of the features the program links: name -> feature (reserveName()).
    std::map<std::string, std::string, std::less<>> m_reserved;
};

} // namespace imlui

module :private;

namespace imlui {

using luaui::Node;
using namespace registry_detail;

namespace {

int sentinelGc(lua::State* state) {
    auto* registry = static_cast<TypeRegistry*>(lua::touserdata(state, lua::upvalueindex(1)));
    // lua_close runs it on the main thread, but its state is alive here, so the main thread is cheap to make sure of
    // (detachState only compares, and the singletons hold main threads).
    registry->detachState(lua::mainthread(state));
    return 0;
}

TypeRegistry* upvalueRegistry(lua::State* state) {
    return static_cast<TypeRegistry*>(lua::touserdata(state, lua::upvalueindex(1)));
}

int libNames(lua::State* state) {
    return luaui::catchCxx(
        state,
        [&] {
            const std::vector<std::string> names = upvalueRegistry(state)->typeNames();
            lua::createtable(state, static_cast<int>(names.size()), 0);
            lua::Integer i = 0;
            for (const auto& n : names) {
                lua::pushstring(state, n);
                lua::rawseti(state, -2, ++i);
            }
            return 1;
        },
        "imlui.types.names");
}

/// meta(name): the metatable every element table of type `name` shares (nil for an unknown type), for element
/// tables that get their instance later (the Lua-side containers).
int libMeta(lua::State* state) {
    return luaui::catchCxx(
        state,
        [&] {
            const TypeInfo* info =
                lua::isstring(state, 1) ? upvalueRegistry(state)->find(lua::tostring(state, 1)) : nullptr;
            if (info)
                pushTypeMeta(state, *info);
            else
                lua::pushnil(state);
            return 1;
        },
        "imlui.types.meta");
}

int libIsType(lua::State* state) {
    lua::pushboolean(state, lua::isstring(state, 1) && upvalueRegistry(state)->find(lua::tostring(state, 1)));
    return 1;
}

/// attach()'s work on the element table at `tbl` (absolute), with the type name at `name` (absolute; 0: none). Leaves
/// the stack as it was.
void attachElement(lua::State* state, const TypeRegistry& registry, int tbl, int name) {
    const bool named = name != 0 && lua::isstring(state, name);
    if (named) {
        lua::reservehash(state, tbl, 2);
        lua::pushcstring(state, "__type");
        lua::pushvalue(state, name);
        lua::rawset(state, tbl);
    }
    // With `name`, `__type` is that string (just set raw); else the field is read as a script would.
    if (!named) lua::getfield(state, tbl, "__type");
    const int typeIdx = named ? name : lua::gettop(state);
    const TypeInfo* info = lua::isstring(state, typeIdx) ? registry.find(lua::tostring(state, typeIdx)) : nullptr;
    if (!named) lua::pop(state);
    if (info) attachInstance(state, tbl, *info);
    // With `name`, the table gets the type's metatable even without an instance (no factory, a constructor that
    // failed), as the DSL's shareMeta would give it.
    if (info && named) {
        if (lua::getmetatable(state, tbl) == 0) {
            pushTypeMeta(state, *info);
            lua::setmetatable(state, tbl);
        } else {
            lua::pop(state);
        }
    }
}

/// attach(element [, name]): creates the C++ instance of a registered element table. Returns the table. With `name`,
/// first sets `element.__type = name` (a raw set), the hash part sized once for it and `__native`: the DSL's
/// constructors pass it for a table without a metatable, so building an element resizes its table once, not twice;
/// the table then always gets the type's metatable.
int libAttach(lua::State* state) {
    return luaui::catchCxx(
        state,
        [&] {
            if (lua::istable(state, 1)) attachElement(state, *upvalueRegistry(state), 1, lua::gettop(state) >= 2 ? 2 : 0);
            lua::settop(state, 1);
            return 1;
        },
        "imlui.types.attach");
}

// The keys that make ui.element's constructors take their general path (`parent`, `__list`, `__box`, `__inline` and
// the DSL's CHILD_KEYS and LIST_CHILD_KEYS in src/resources/imlui/_dsl/elements.lua). The DSL checks when it loads that this list is
// exactly those (plainPathKeys(), ui.__checkPlainPathKeys), and fails to load otherwise.
const std::array<lua::Key, 11> notPlainKeys{lua::Key{"parent"},    lua::Key{"__list"},    lua::Key{"__box"},
                                            lua::Key{"__inline"},  lua::Key{"otherwise"}, lua::Key{"menuBar"},
                                            lua::Key{"header"},    lua::Key{"content"},   lua::Key{"menu"},
                                            lua::Key{"contextMenu"}, lua::Key{"actions"}};
const lua::Key idKey{"id"};
const lua::Key inlineKey{"__inline"};

/// plainPathKeys() -> { name... }: notPlainKeys, for the DSL's check at load.
int libPlainPathKeys(lua::State* state) {
    lua::createtable(state, static_cast<int>(notPlainKeys.size()), 0);
    lua::Integer i = 0;
    for (const lua::Key& key : notPlainKeys) {
        lua::pushstring(state, key.name());
        lua::rawseti(state, -2, ++i);
    }
    return 1;
}
const lua::Key parentsSlot{parentsKey};

/// Where setPropReporter() keeps the DSL's function, in the Lua registry.
constexpr const char* propReporterKey = "imlui.propReporter";
/// { [TypeInfo*] = { [name] = true } }, in the Lua registry: pushPropNames()'s sets.
const lua::Key propNamesSlot{"imlui.propNames"};

/// Pushes the names an element of `info` takes (knownProps) as a set, { [name] = true }, made at the type's first check
/// in this state and kept by its TypeInfo's address: a type's members don't change once it is registered, and the
/// registry keeps every TypeInfo it made while its states live. A lookup in it is a rawget of the key, a Lua string
/// whose hash Lua keeps: no hashing of the name.
void pushPropNames(lua::State* state, const TypeInfo& info) {
    pushRegistryTable(state, propNamesSlot);
    if (lua::rawgetp(state, -1, &info) != lua::Type::Table) {
        lua::pop(state);
        const PropNames names = knownProps(info);
        lua::createtable(state, 0, static_cast<int>(names.size()));
        for (const std::string& name : names) {
            lua::pushstring(state, name);
            lua::pushboolean(state, true);
            lua::rawset(state, -3);
        }
        lua::pushvalue(state, -1);
        lua::rawsetp(state, -3, &info);
    }
    lua::remove(state, -2);
}

/// Whether the table at `set` (absolute) has the key on top of the stack (raw).
bool setHasTop(lua::State* state, int set) {
    lua::pushvalue(state, -1);
    const bool has = lua::rawget(state, set) != lua::Type::Nil;
    lua::pop(state);
    return has;
}

/// The dev builds' check of a constructor's props (imlui.types.prop_check): calls the DSL's reporter
/// (setPropReporter) as report(typeName, key, closest) for each string key of the element table at `tbl` (absolute)
/// that isn't an internal `__*` field, a name an element of `info` takes or a key of the table at `extra` (absolute;
/// 0: none). `closest` is the name it most likely meant, or nil. Positional children and other keys that aren't strings
/// aren't looked at. Nothing is reported without a reporter. Per key: a raw lookup in the type's set (pushPropNames).
void checkElementProps(lua::State* state, int tbl, const TypeInfo& info, int extra) {
    lua::checkstack(state, 6);
    pushPropNames(state, info);
    const int names = lua::gettop(state);
    std::vector<std::string> unknown; // reported after the walk: the reporter runs Lua
    lua::pushnil(state);
    while (lua::next(state, tbl) != 0) {
        lua::pop(state); // the value
        if (lua::type(state, -1) != lua::Type::String || setHasTop(state, names)) continue;
        const std::string_view key = lua::tostring(state, -1); // a string already: no conversion, `next` goes on
        if (key.starts_with("__") || (extra != 0 && setHasTop(state, extra))) continue;
        unknown.emplace_back(key);
    }
    lua::settop(state, names - 1);
    if (unknown.empty()) return;
    PropNames all = knownProps(info); // the closest name may be one of `extra`'s too
    if (extra != 0) {
        lua::pushnil(state);
        while (lua::next(state, extra) != 0) {
            lua::pop(state);
            if (lua::type(state, -1) == lua::Type::String) all.emplace(lua::tostring(state, -1));
        }
    }
    for (const std::string& key : unknown) {
        const std::string closest = closestProp(all, key);
        if (lua::getfield(state, lua::registryIndex, propReporterKey) != lua::Type::Function) {
            lua::pop(state);
            return;
        }
        lua::pushstring(state, info.name());
        lua::pushstring(state, key);
        if (closest.empty())
            lua::pushnil(state);
        else
            lua::pushstring(state, closest);
        lua::call(state, 3, 0);
    }
}

/// Links the element table `child` (absolute) to its parent `parent` (absolute) as the DSL's linkChild does, for the
/// common case: a child that isn't the parent, has no metatable or a shared one (an element type's, which has no
/// __eq, so `==` is raw equality) and isn't an inline container, of a registered type when it has no metatable yet,
/// with no parent or this one. Returns false, having changed nothing, for any other child (the DSL's linkChild
/// handles it). `parents` (absolute): the parents table.
bool linkPlainChild(lua::State* state, const TypeRegistry& registry, int child, int parent, int parents) {
    if (lua::rawequal(state, child, parent)) return true; // linkChild: `child == parent` (no __eq: see above)
    lua::rawget(state, child, inlineKey);
    const bool isInline = lua::toboolean(state, -1);
    lua::pop(state);
    if (isInline) return false;
    const TypeInfo* info = nullptr; // set when the child gets its type's metatable
    if (lua::getmetatable(state, child) != 0) {
        const bool shared = lua::rawget(state, -1, luaui::keys::sharedMeta) == lua::Type::Boolean &&
                            lua::toboolean(state, -1);
        lua::pop(state, 2);
        if (!shared) return false; // its own metatable: `==` may call its __eq
    } else {
        lua::rawget(state, child, luaui::keys::type);
        info = lua::type(state, -1) == lua::Type::String ? registry.find(lua::tostring(state, -1)) : nullptr;
        lua::pop(state);
        if (!info) return false; // not a registered type: the DSL's PLAIN_META
    }
    lua::pushvalue(state, child);
    const lua::Type old = lua::rawget(state, parents);
    const bool same = lua::rawequal(state, -1, parent);
    lua::pop(state);
    if (old != lua::Type::Nil && !same) return false; // another parent: `==` may call its __eq
    if (info) { // shareMeta
        pushTypeMeta(state, *info);
        lua::setmetatable(state, child);
    }
    if (same) return true;
    lua::pushvalue(state, child);
    lua::pushvalue(state, parent);
    lua::rawset(state, parents);
    return true;
}

/// build(props, name, linkChild) -> true, id | false: what ui.element's constructor of the registered type `name`
/// does for the common case, a table `props` without a metatable and without any of notPlainKeys (most elements: a
/// fresh table with props and positional children), in one call: reads `props.id`, attaches the instance (attach(props,
/// name)) and links the positional children (up to lastIndex) that are elements to `props` (`parents`, their type's
/// metatable), each one linkPlainChild can't with `linkChild(child, props)`. Returns true and the id; the DSL then
/// registers it and the scope. For any other `props`, false, having changed nothing: the DSL takes its general path.
/// `checked`: checkedBuild(), which first reports the keys of `props` its type doesn't take (checkElementProps).
template <bool checked>
int buildElement(lua::State* state) {
    return luaui::catchCxx(
        state,
        [&] {
            lua::settop(state, 3);
            if (!lua::istable(state, 1) || lua::getmetatable(state, 1) != 0) {
                lua::pushboolean(state, false);
                return 1;
            }
            for (const lua::Key& key : notPlainKeys) {
                const bool absent = lua::rawget(state, 1, key) == lua::Type::Nil;
                lua::pop(state);
                if (!absent) {
                    lua::pushboolean(state, false);
                    return 1;
                }
            }
            const TypeRegistry& registry = *upvalueRegistry(state);
            if constexpr (checked) {
                if (const TypeInfo* info = lua::isstring(state, 2) ? registry.find(lua::tostring(state, 2)) : nullptr)
                    checkElementProps(state, 1, *info, 0);
            }
            const lua::Integer n = lua::lastIndex(state, 1);
            lua::rawget(state, 1, idKey); // 4: the id, read before the instance is attached (as the DSL read it)
            attachElement(state, registry, 1, 2);
            if (n > 0) {
                lua::checkstack(state, 8);
                if (lua::rawget(state, lua::registryIndex, parentsSlot) != lua::Type::Table) {
                    lua::pop(state);
                    pushParents(state);
                }
                const int parents = lua::gettop(state);
                for (lua::Integer i = 1; i <= n; ++i) {
                    // Raw: the table has its type's metatable now, whose __index has no integer keys.
                    if (lua::rawgeti(state, 1, i) == lua::Type::Table &&
                        lua::rawget(state, -1, luaui::keys::type) == lua::Type::String) { // isElement
                        lua::pop(state);
                        const int child = lua::gettop(state);
                        if (!linkPlainChild(state, registry, child, 1, parents)) {
                            lua::pushvalue(state, 3);
                            lua::pushvalue(state, child);
                            lua::pushvalue(state, 1);
                            lua::call(state, 2, 0);
                        }
                    }
                    lua::settop(state, parents);
                }
                lua::settop(state, 4);
            }
            lua::pushboolean(state, true);
            lua::pushvalue(state, 4);
            return 2;
        },
        "imlui.types.attach");
}

int libBuild(lua::State* state) { return buildElement<false>(state); }

/// checkedBuild(props, name, linkChild) -> true, id | false: build() with the dev builds' check of the props.
int libCheckedBuild(lua::State* state) { return buildElement<true>(state); }

/// checkProps(element [, extra]): the dev builds' check of the props of `element`, an element table of a registered
/// type (its `__type`; nothing for another value), on the constructors' general path, once the constructor's own
/// fields are set (`__*`). `extra`: a table whose keys are more names it takes (a Lua-side container's own props).
int libCheckProps(lua::State* state) {
    return luaui::catchCxx(
        state,
        [&] {
            lua::settop(state, 2);
            if (!lua::istable(state, 1)) return 0;
            const TypeRegistry& registry = *upvalueRegistry(state);
            lua::rawget(state, 1, luaui::keys::type);
            const TypeInfo* info = lua::isstring(state, -1) ? registry.find(lua::tostring(state, -1)) : nullptr;
            lua::pop(state);
            if (info) checkElementProps(state, 1, *info, lua::istable(state, 2) ? 2 : 0);
            return 0;
        },
        "imlui.types.checkProps");
}

/// setPropReporter(fn): the DSL's function that checkedBuild() and checkProps() call as fn(typeName, key, closest) for
/// each key an element's type doesn't take (`closest`: the name it most likely meant, or nil). Set in dev builds only.
int libSetPropReporter(lua::State* state) {
    if (!lua::isfunction(state, 1)) lua::error(state, "imlui.types.setPropReporter: function expected");
    lua::settop(state, 1);
    lua::setfield(state, lua::registryIndex, propReporterKey);
    return 0;
}

/// Whether `signal` is the change signal of a property of `info` (what notify() emits): "onValueChanged".
bool isChangeSignal(const TypeInfo& info, std::string_view signal) {
    if (!signal.starts_with("on") || !signal.ends_with("Changed")) return false;
    return std::ranges::any_of(info.properties(),
                               [&](const TypeInfo::Property& p) { return luaui::changedSignal(p.name) == signal; });
}

/// listen(target, signal) -> true | false, why: the DSL's connect() calls it before it adds a listener. `target` is an
/// element table of a registered type (its instance is created now if it has none yet) or a singleton global, and
/// `signal` one of its declared signals or a property's change signal. Then the object calls its listeners from now on
/// (ScriptObject::noteConnection).
int libListen(lua::State* state) {
    return luaui::catchCxx(
        state,
        [&] {
            const auto fail = [&](const std::string& why) {
                lua::pushboolean(state, false);
                lua::pushstring(state, why);
                return 2;
            };
            Box* b = nullptr;
            if (lua::istable(state, 1)) {
                b = selfBox(state, 1);
                if (!b) {
                    lua::rawgetfield(state, 1, "__type");
                    const TypeInfo* info =
                        lua::isstring(state, -1) ? upvalueRegistry(state)->find(lua::tostring(state, -1)) : nullptr;
                    lua::pop(state);
                    if (info) b = attachInstance(state, 1, *info);
                }
            } else {
                b = boxAt(state, 1);
            }
            ScriptObject* object = b ? liveObject(*b) : nullptr;
            if (!object || !b->type || object->luaState() != lua::mainthread(state))
                return fail("the target is not an element of a C++ type or a singleton");
            const std::string_view signal = lua::tostring(state, 2);
            if (!b->type->hasSignal(signal) && !isChangeSignal(*b->type, signal))
                return fail(b->type->name() + " has no signal '" + std::string{signal} + "'");
            object->noteConnection();
            lua::pushboolean(state, true);
            return 1;
        },
        "imlui.types.listen");
}

/// setDispatch(fn): the DSL's dispatch function, which ScriptObject::emit and notify call for the listeners.
int libSetDispatch(lua::State* state) {
    if (!lua::isfunction(state, 1)) lua::error(state, "imlui.types.setDispatch: function expected");
    luaui::setListenerDispatch(state, 1);
    return 0;
}

/// The instance box of the element table `node`, created now when the table has none yet and its `__type` is a
/// registered type (a table built without the constructor, `{ __type = "Gauge" }`, like at its first sync). nullptr
/// otherwise. Once there is a box, its type is the element's: the type it was created as (also after its name was
/// registered again), found without reading `__type` (a string) and looking it up, which the render path would do
/// several times per element and frame.
Box* instanceBox(const TypeRegistry& registry, const Node& node) {
    lua::State* state = node.state();
    if (Box* b = selfBox(state, node.index())) return b->element ? b : nullptr;
    const TypeInfo* info = registry.find(node.type());
    return info ? attachInstance(state, node.index(), *info) : nullptr;
}

/// keepUiState(element, key): the element table `element` keeps its UI state over a hot reload under `key` (the DSL's
/// stable key: imlui.types.carried_ui_states). Its instance (created now if it has none yet) gets the state the element
/// that had the key in the script the reload replaced saved, when that one was of the same type.
int libKeepUiState(lua::State* state) {
    return luaui::catchCxx(
        state,
        [&] {
            if (!lua::istable(state, 1) || lua::type(state, 2) != lua::Type::String) return 0;
            const Box* b = instanceBox(*upvalueRegistry(state), Node{state, 1});
            if (b && b->element && b->type) CarriedUiStates::restore(*b->element, b->type->name(), lua::tostring(state, 2));
            return 0;
        },
        "imlui.types.keepUiState");
}

/// The identity of the element table `node` (its instance's objectId()), 0 without an instance: the hook that keys
/// its animated props (transition::setElementKeyOf). Reads only `__native`, so it serves every registry.
std::uint64_t elementKeyOf(const Node& node) {
    const Box* b = selfBox(node.state(), node.index());
    return b && b->element ? b->element->objectId() : 0;
}

/// instanceBox(), synced.
Box* syncBox(const TypeRegistry& registry, const Node& node, Sync mode) {
    Box* b = instanceBox(registry, node);
    if (!b) return nullptr;
    syncInstance(node.state(), node.index(), *b, mode);
    return b->element ? b : nullptr;
}

} // namespace

TypeRegistry::TypeRegistry() : m_instances{[this](const Node& node) -> ScriptObject* { return renderSync(node); }} {
    transition::setElementKeyOf(&elementKeyOf);
}

void TypeRegistry::reserveName(std::string name, std::string feature) {
    m_reserved.insert_or_assign(std::move(name), std::move(feature));
}

void TypeRegistry::releaseNames() { m_reserved.clear(); }

void TypeRegistry::refuseReserved(std::string_view call, std::string_view name) const {
    const auto it = m_reserved.find(name);
    if (it == m_reserved.end()) return;
    throw std::invalid_argument{std::format(
        "{}(\"{}\"): {} is the {} feature's, which this program links (FEATURES {}): element types share one set of "
        "names, so give yours another name, or leave {} out of the program's FEATURES",
        call, name, name, it->second, it->second, it->second)};
}

TypeInfo& TypeRegistry::addType(std::unique_ptr<TypeInfo> info) {
    TypeInfo& ref = *info;
    m_infos.push_back(std::move(info));
    m_types.insert_or_assign(ref.name(), &ref); // the last registration of a name wins
    m_found = {};
    return ref;
}

TypeInfo& TypeRegistry::addSingleton(std::string name, ScriptObject& object, std::unique_ptr<TypeInfo> info,
                                     std::shared_ptr<ScriptObject> owner, ValuePusher pushValue, bool own) {
    // An object links to one global (its signals, its detach when replaced): a second one would take the link from the
    // first. A value singleton is never linked.
    for (const Singleton& s : m_singletons)
        if (s.object == &object && s.name != name && s.life.alive() && !pushValue && !s.pushValue)
            throw std::invalid_argument{"registerSingleton(\"" + name + "\"): the object is the singleton '" + s.name +
                                        "' already"};
    TypeInfo& ref = *info;
    m_infos.push_back(std::move(info));
    // The singleton this one replaces leaves the installed states: unlinked if it lives on (its notify() no longer
    // reaches them, and it can't be left pointing at a state that closes later), and destroyed here if the registry
    // owned it. Their global sees that through its box (Box::registered, Box::life) and raises on access either way.
    // The same object again keeps its globals, its reload hook (Singleton::installed), and its owner: re-registering a
    // registry-owned object by reference mustn't destroy it when the old entry is erased below.
    std::shared_ptr<bool> registered = std::make_shared<bool>(true);
    bool installed = false;
    for (const Singleton& s : m_singletons) {
        if (s.name != name || s.own != own) continue;
        if (s.object == &object) {
            registered = s.registered;
            installed = s.installed;
            if (!owner) owner = s.owner;
            continue;
        }
        *s.registered = false;
        if (s.life.alive()) s.object->detach();
    }
    std::erase_if(m_singletons, [&](const Singleton& s) { return s.name == name && s.own == own; });
    auto defaults = std::make_shared<const TypeInfo::Defaults>(ref.captureDefaults(object));
    ScriptObject::Handle life = object.handle();
    m_singletons.push_back({std::move(name), &object, &ref, std::move(owner), std::move(defaults), std::move(life),
                            installed, std::move(pushValue), std::move(registered), own});
    return ref;
}

const TypeInfo* TypeRegistry::find(std::string_view name) const {
    FoundType& found =
        m_found[(std::bit_cast<std::uintptr_t>(name.data()) >> 3) * 0x9E3779B97F4A7C15ull >> 58]; // 64 slots
    if (found.data == name.data() && found.info && found.info->name() == name) return found.info;
    const auto it = m_types.find(name);
    if (it == m_types.end()) return nullptr;
    found = {name.data(), it->second};
    return it->second;
}

std::vector<std::string> TypeRegistry::typeNames() const {
    std::vector<std::string> out;
    out.reserve(m_types.size());
    for (const auto& [name, info] : m_types)
        out.push_back(name);
    return out;
}

std::vector<std::pair<std::string, const TypeInfo*>> TypeRegistry::singletonTypes() const {
    std::vector<std::pair<std::string, const TypeInfo*>> out;
    out.reserve(m_singletons.size());
    for (const Singleton& s : m_singletons)
        if (!s.own) out.emplace_back(s.name, s.type);
    std::ranges::sort(out, {}, &std::pair<std::string, const TypeInfo*>::first);
    return out;
}

TypeRegistry::Kind TypeRegistry::kind(const Node& node) const {
    // An element with an instance is of its instance's type (see instanceBox), found without reading `__type`.
    const Box* b = selfBox(node.state(), node.index());
    const TypeInfo* info = b && b->element && b->type ? b->type : find(node.type());
    if (!info) return Kind::Unknown;
    return info->visual() ? Kind::Visual : Kind::NonVisual;
}

VisualKeys TypeRegistry::prepareRender(const Node& node) {
    m_preparedTable = nullptr;
    Box* b = instanceBox(*this, node);
    if (!b) return allVisualKeys;
    VisualKeys keys = allVisualKeys;
    syncInstance(node.state(), node.index(), *b, Sync::OncePerFrame, &keys);
    if (b->element) {
        m_preparedTable = node.ptr();
        m_preparedBox = b;
    }
    return keys;
}

void TypeRegistry::renderElement(RenderHost& renderer, const Node& node, bool synced) {
    // `synced`: prepareRender() synced it, and nothing ran since: its sync holds, as the check below would find, and
    // its box is the one it found (no second stamp of the table, no `__native` lookup). Unless componentComplete()'s
    // handlers counted a change after the sync.
    Box* b = nullptr;
    if (synced && m_preparedTable && m_preparedTable == node.ptr()) {
        b = static_cast<Box*>(m_preparedBox);
        const int frame = currentFrame();
        if (!b->element || frame < 0 || b->syncedFrame != frame || b->syncedChanges != luaui::changes()) b = nullptr;
    }
    m_preparedTable = nullptr;
    if (!b) b = syncBox(*this, node, Sync::OncePerFrame);
    if (!b) return;
    const InUse inUse{*b}; // (the table, `node`, keeps the box alive)
    Frame frame{renderer, node, &m_instances, b->type->fillsWidth(b->element)};
    const windows::Scope owned{b->element->ownedState()}; // what it opens in ImGui is its own
    b->element->render(frame);
}

std::optional<ImVec2> TypeRegistry::intrinsicSize(RenderHost& renderer, const Node& node, float maxWidth) {
    Box* b = instanceBox(*this, node);
    // No instance because its constructor threw: it renders nothing, so its size is known, zero. A layout that waited
    // for it to have a size (a Row's first frame, rendered unseen) would wait, and ask for frames, forever.
    if (!b) return constructionFailed(node.state(), node.index()) ? std::optional{ImVec2{}} : std::nullopt;
    if (!b->type->visual()) return std::nullopt;
    const TypeInfo* info = b->type;
    syncInstance(node.state(), node.index(), *b, Sync::OncePerFrame);
    if (!b->element) return std::nullopt;
    const bool shrink = layout::shrinkToFit();
    if (const auto* known = freshMemo(*b).find(maxWidth, shrink)) return known->size();
    const std::uint64_t changes = luaui::changes();
    const InUse inUse{*b};
    const Frame frame{renderer, node, &m_instances, info->fillsWidth(b->element)};
    std::optional<ImVec2> size = b->element->intrinsicSize(frame, maxWidth);
    // Kept unless something reset the memo meanwhile (a sync of this element again, Lua that may change tables).
    if (b->element && b->memo.frame >= 0 && b->memo.changes == changes) b->memo.add(maxWidth, shrink, size);
    return size;
}

bool TypeRegistry::fillsWidth(RenderHost& renderer, const Node& node) {
    Box* b = syncBox(*this, node, Sync::OncePerFrame);
    if (!b) {
        const TypeInfo* info = find(node.type()); // no instance (its constructor failed): what the type says
        return info && info->fillsWidth(nullptr);
    }
    if (b->type->fillsWidth(b->element)) return true;
    Box::LayoutMemo& memo = freshMemo(*b);
    if (memo.fills) return *memo.fills;
    const std::uint64_t changes = luaui::changes();
    const InUse inUse{*b};
    const Frame frame{renderer, node, &m_instances, false};
    const bool fills = b->element->contentFillsWidth(frame);
    if (b->element && b->memo.frame >= 0 && b->memo.changes == changes) b->memo.fills = fills;
    return fills;
}

std::uint64_t TypeRegistry::elementId(const Node& node) {
    lua::checkstack(node.state(), 4);
    const Box* b = instanceBox(*this, node);
    return b ? b->element->objectId() : 0;
}

// elementId() and kind() with one lookup of the instance: Frame::Child asks for both on every pass over the children.
RenderHost::Types::Identity TypeRegistry::identity(const Node& node) {
    lua::checkstack(node.state(), 4);
    const Box* b = instanceBox(*this, node);
    if (!b || !b->type) return {0, kind(node)};
    return {b->element->objectId(), b->type->visual() ? Kind::Visual : Kind::NonVisual};
}

bool TypeRegistry::declaresOnClicked(const Node& node) const {
    const Box* b = selfBox(node.state(), node.index());
    const TypeInfo* info = b && b->element && b->type ? b->type : find(node.type());
    return info && info->declaresOnClicked();
}

Element* TypeRegistry::sync(const Node& node) const {
    Box* b = syncBox(*this, node, Sync::Always);
    return b ? b->element : nullptr;
}

Element* TypeRegistry::renderSync(const Node& node) const {
    Box* b = syncBox(*this, node, Sync::OncePerFrame);
    return b ? b->element : nullptr;
}

void TypeRegistry::install(lua::State* state) {
    // First: the singletons are still linked to the previous script's state (if it is open), and nothing of the new
    // state exists yet. From a copy of the list: a hook may register a singleton (m_singletons reallocates) or
    // destroy one (its handle then reads dead).
    struct Reloading {
        std::string name;
        ScriptObject* object;
        ScriptObject::Handle life;
    };
    std::vector<Reloading> reloading;
    for (const Singleton& s : m_singletons)
        if (s.installed && s.life.alive()) reloading.push_back({s.name, s.object, s.life});
    for (const Reloading& r : reloading) {
        if (!r.life.alive()) continue;
        ScriptObject* object = r.object;
        luaui::reportCxx([object] { object->scriptReloading(); }, r.name, ".scriptReloading()");
    }

    lua::checkstack(state, 16);
    const int top = lua::gettop(state);

    // Box metatables. Hidden from getmetatable (`__metatable = false`): their finalizers destroy what C++ code may be
    // using, and scripts have no use for them.
    lua::createtable(state, 0, 4);
    lua::pushcfunction(state, &instanceGc);
    lua::setfield(state, -2, "__gc");
    lua::pushstring(state, "imlui.instance");
    lua::setfield(state, -2, "__name");
    lua::pushboolean(state, false);
    lua::setfield(state, -2, "__metatable");
    lua::setfield(state, lua::registryIndex, instanceMetaKey);

    lua::createtable(state, 0, 7);
    lua::pushcfunction(state, &singletonGc);
    lua::setfield(state, -2, "__gc");
    lua::pushcfunction(state, &singletonIndex);
    lua::setfield(state, -2, "__index");
    lua::pushcfunction(state, &singletonNewIndex);
    lua::setfield(state, -2, "__newindex");
    lua::pushcfunction(state, &singletonToString);
    lua::setfield(state, -2, "__tostring");
    lua::pushboolean(state, false);
    lua::setfield(state, -2, "__metatable");
    lua::setfield(state, lua::registryIndex, singletonMetaKey);

    // Per-type methods tables, and element-table metatables that fall back to them. (A type registered later
    // gets them on first use.)
    for (const auto& [name, t] : m_types) {
        pushTypeMeta(state, *t);
        lua::pop(state);
    }

    // require("imlui.types")
    lua::createtable(state, 0, 16);
    const lua::CFunction lib[] = {&libNames, &libIsType,  &libAttach, &libBuild,   &libPlainPathKeys,
                                  &libMeta,  &libTick,    &libTicking, &libDropped, &libListen,
                                  &libSetDispatch, &libKeepUiState, &libCheckedBuild, &libCheckProps,
                                  &libSetPropReporter};
    const char* libNamesList[] = {"names", "isType", "attach",  "build",   "plainPathKeys",
                                  "meta",  "tick",   "ticking", "dropped", "listen",
                                  "setDispatch", "keepUiState", "checkedBuild", "checkProps",
                                  "setPropReporter"};
    for (std::size_t i = 0; i < std::size(lib); ++i) {
        lua::pushlightuserdata(state, this);
        lua::pushcclosure(state, lib[i], 1);
        lua::setfield(state, -2, libNamesList[i]);
    }
    pushParents(state);
    lua::setfield(state, -2, "parents");
    lua::newtable(state); // imlui's own singletons, filled below
    lua::setfield(state, -2, "own");
    lua::getglobal(state, "package");
    lua::getfield(state, -1, "loaded");
    lua::pushvalue(state, -3);
    lua::setfield(state, -2, "imlui.types");
    lua::settop(state, top);

    // Singletons: a global userdata each, kept alive by the registry as well.
    pushRegistryTable(state, singletonsKey);
    for (Singleton& s : m_singletons) {
        s.installed = true;
        if (s.pushValue) {
            // A value singleton: its global is the value (a model's, which tracks the object's life itself).
            if (s.life.alive())
                s.pushValue(state, *s.object);
            else
                lua::pushnil(state);
            lua::pushvalue(state, -1);
            lua::setfield(state, top + 1, s.name.c_str());
            lua::setglobal(state, s.name.c_str());
            continue;
        }
        Box* b = newBox(state, 2);
        const bool alive = s.life.alive(); // a by-reference singleton destroyed already: its global raises on access
        b->object = alive ? s.object : nullptr;
        b->type = s.type;
        b->singleton = std::make_unique<Box::SingletonLife>(s.defaults, s.life, s.registered);
        b->defaults = s.defaults.get();
        lua::getfield(state, lua::registryIndex, singletonMetaKey);
        lua::setmetatable(state, -2);
        lua::newtable(state); // signal handlers
        lua::setiuservalue(state, -2, 1);
        pushMethodsTable(state, *s.type); // what singletonIndex finds the methods in
        lua::setiuservalue(state, -2, 2);
        lua::pushvalue(state, -1);
        if (s.own) {
            lua::getglobal(state, "package");
            lua::getfield(state, -1, "loaded");
            lua::getfield(state, -1, "imlui.types");
            lua::getfield(state, -1, "own");
            lua::pushvalue(state, -5);
            lua::setfield(state, -2, s.name.c_str());
            lua::pop(state, 4);
        } else {
            lua::pushvalue(state, -1);
            lua::setglobal(state, s.name.c_str());
        }
        lua::setfield(state, top + 1, s.name.c_str());
        if (alive) s.object->attach(state, -1, true, s.type, &pushProperty);
        lua::pop(state);
    }
    lua::settop(state, top);

    // Detach the singletons when this state closes.
    lua::newuserdata(state, 1);
    lua::createtable(state, 0, 2);
    lua::pushlightuserdata(state, this);
    lua::pushcclosure(state, &sentinelGc, 1);
    lua::setfield(state, -2, "__gc");
    lua::pushboolean(state, false);
    lua::setfield(state, -2, "__metatable");
    lua::setmetatable(state, -2);
    lua::setfield(state, lua::registryIndex, sentinelKey);
    lua::settop(state, top);
}

void TypeRegistry::activate(lua::State* state) {
    for (const Singleton& s : m_singletons)
        if (s.life.alive() && !s.pushValue) s.object->relink(state);
}

void TypeRegistry::detachState(lua::State* state) {
    // Compares only: `state` may be closed already (Engine::reload closes a failed state, then calls this), and
    // lua::mainthread reads the state's registry. Callers pass the main thread, which is what ScriptObject keeps.
    for (const Singleton& s : m_singletons)
        if (s.life.alive() && s.object->luaState() == state) s.object->detach();
}

namespace {

// The cache registry (imlui.diag.cache_registry): its size and bound.
/// The weak side tables of every element (compacted once per collector cycle: compactSideTables).
const bool registeredSideTables = diag::registerLuaTable("lua.anchors", anchorsKey, diag::Bound::ownedByElement()) &&
                                  diag::registerLuaTable("lua.parents", parentsKey, diag::Bound::ownedByElement());
/// The dev builds' sets of the names each element type takes (pushPropNames): one per type checked.
const bool registeredPropNames = diag::registerLuaTable("lua.propNames", "imlui.propNames", diag::Bound::perState());

} // namespace

} // namespace imlui
