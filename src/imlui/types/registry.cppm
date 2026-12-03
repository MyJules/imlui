// TypeRegistry: owns the registered C++ types and singletons and binds them to Lua.
//
// install(state) runs for every new Lua state (each hot reload) before the DSL loads, and sets up:
//
//  * `require("imlui.types")`: { names(), isType(name), attach(element), build(props, name, linkChild),
//    plainPathKeys(), meta(name), tick(now), ticking(out), listen(target, signal), setDispatch(fn), parents }. The DSL's constructors call build()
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
// One C++ type may be registered under several names (aliases: registerType<Column>("Column") and
// registerType<Column>("Item")). Each name is its own type to Lua; an instance belongs to the name it was
// created for.
//
// The registry is what the Renderer dispatches to (RenderHost::Types): rendering an element of a registered
// type syncs the declared properties from the element table into the instance (setters run only on a changed
// value; nil resets a property to its default), and then calls Element::render(). Elements that aren't rendered are
// synced lazily: before a method called from Lua runs on them (unless it was declared TypeBuilder::unsynced(), and the
// element was synced before), and when a parent or another element asks for them
// (sync(), Frame::Child::as<T>()). componentComplete() runs once, right after the first sync. Ticking
// elements (Element::setTicking) are synced and ticked at the start of every frame by tick(now), which
// ui.__tick calls, rendered or not. While a frame renders, an element is synced once: a layout's questions about a
// child (fillsWidth, intrinsicSize, Frame::Child::as), its render and its methods called from bindings share the
// sync, unless Lua code that may have
// changed tables ran in between (luaui::changes(): a handler, a write-back), or the element's own declared fields
// changed since (a fingerprint of their raw values, which catches a write that bypassed the count: a raw
// lua_setfield from C++, a binding that writes), which syncs it again. The fingerprint is taken again only when the
// table's stamp (lua::tableStamp: one scan of its hash part, no lookups) moved since it was last taken. A debug build reports such a bypass.
// The render's sync (prepareRender) also answers which of the fields the visual props read the table holds
// (imlui::visualKeys), kept with the stamp they were taken at: the renderer looks up none of them on a steady frame.
// Across frames, a sync reads only the dynamic properties (bindings, binds, tables) again while the fingerprint and
// the theme are what they were at the last full sync: the static ones (plain values) would convert to what the
// instance holds already.
//
// An element's identity is its instance's ScriptObject::objectId() (elementId()): the renderer's ImGui ID scope and
// layout cache key, never reused, unlike the table's address. It is also what keys the element's animated props
// (imlui.types.transition, which finds it through the hook the registry installs).
//
// The element's `transition` eases the declared float, double and color properties it names: the sync converts this
// frame's eased value instead of the one the table resolves to (the table, and a bind's source, keep the target: only
// what C++ reads is eased). A value the instance holds already (a widget set it and wrote it back) is taken at once,
// and a move starts from what the instance holds when that isn't what the sync assigned last. Colors jump on the
// first sync after a theme change. A static property that is moving is synced on every frame until it settles,
// although the static ones are skipped otherwise.
// Main thread only.
export module imlui.types.registry;

import std;

import lua;
import imgui;
import imlui.color;
import imlui.lua.errors;
import imlui.lua.listeners;
import imlui.lua.node;
import imlui.theme.theme;
import imlui.runtime.layout_box;
import imlui.runtime.owned_windows;
import imlui.types.props;
import imlui.types.render_host;
import imlui.types.transition;
import imlui.runtime.animation;
import imlui.types.script_object;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.lua_convert;
import imlui.types.lua_function;
import imlui.types.type_info;
import imlui.types.type_builder;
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
        auto info = std::make_unique<TypeInfo>(std::move(name));
        info->setFactory(TypeInfo::factoryOf<T>());
        declareType<T>(*info);
        return addType(std::move(info));
    }

    /// Exposes `object` to Lua as the global `name` (replacing an earlier singleton of that name). The object isn't
    /// owned: it should outlive every Lua state the registry installs into (in practice: the Engine's run()); if it
    /// dies first, Lua access to the global raises "singleton '<name>' was destroyed". Prefer the shared_ptr
    /// overload when the object has no natural owner that outlives the engine.
    template <class T>
        requires std::derived_from<T, ScriptObject>
    TypeInfo& registerSingleton(std::string name, T& object) {
        auto info = std::make_unique<TypeInfo>(name);
        declareType<T>(*info);
        return addSingleton(std::move(name), object, std::move(info), nullptr, valuePusher<T>(*info));
    }

    /// Exposes `object` to Lua as the global `name` and keeps it alive as long as the registry (the Engine)
    /// exists, so it outlives every Lua state. Throws std::invalid_argument for a null pointer.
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
    /// The singletons: their global names and types, sorted by name (for the Lua definitions).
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
    };

    /// sync() while rendering: an element already synced this frame isn't synced again while nothing that could
    /// change its table ran since (luaui::changes()).
    Element* renderSync(const luaui::Node& node) const;

    TypeInfo& addType(std::unique_ptr<TypeInfo> info);
    TypeInfo& addSingleton(std::string name, ScriptObject& object, std::unique_ptr<TypeInfo> info,
                           std::shared_ptr<ScriptObject> owner, ValuePusher pushValue);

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
};

} // namespace imlui

module :private;

namespace imlui {

using luaui::Node;

namespace {

constexpr const char* instanceMetaKey = "imlui.instance";
constexpr const char* singletonMetaKey = "imlui.singleton";
constexpr const char* methodsKey = "imlui.methods";   ///< { [TypeInfo*] = { name = closure } }
constexpr const char* typeMetaKey = "imlui.typemeta"; ///< { [TypeInfo*] = element table metatable }
constexpr const char* parentsKey = "imlui.parents";   ///< { [element] = parent }, weak keys and values
constexpr const char* singletonsKey = "imlui.singletons";
constexpr const char* sentinelKey = "imlui.types.sentinel";
constexpr const char* anchorsKey = "imlui.anchors"; ///< { [element table] = its box }, weak keys (an ephemeron table)
// The registry tables that every element's construction reads (attachInstance), read through the state's key cache:
// no hashing or lookup of their names.
const lua::Key instanceMetaSlot{instanceMetaKey};
const lua::Key typeMetaSlot{typeMetaKey};
const lua::Key anchorsSlot{anchorsKey};

/// What a box userdata starts with: the address of this constant, ahead of the Box. boxAt() checks it, so no Lua code
/// can make a foreign userdata pass for a box: it can't write raw bytes into a userdata, and `debug.setmetatable` can
/// give one a box's metatable, but not this address. (A marker in the metatable, even under a light-userdata key,
/// would not do: `pairs` reads it, and the metatable is reachable with getmetatable.)
constexpr char boxTag = 0;

/// The userdata behind `__native` and behind a singleton global. Its __gc destroys it (and, for an owned
/// element, the instance).
struct Box {
    ScriptObject* object = nullptr;
    Element* element = nullptr; ///< set for owned element instances
    const TypeInfo* type = nullptr;
    /// An element box's: its element table (lua::topointer), which its user value keeps alive, so the address can't
    /// name another table. selfBox() takes the box from `__native` only for this table: a script can copy another
    /// element's box there (`a.__native = b.__native`), and the two tables would share b's instance.
    const void* table = nullptr;
    /// What nil resets each property to: the type's (TypeInfo::sharedDefaults, which lives as long as the TypeInfo,
    /// so as long as `type`), a singleton's own (held by `singleton`). Null: none.
    const TypeInfo::Defaults* defaults = nullptr;
    /// What only a singleton's box holds, out of line: an element's box (there are thousands) doesn't pay for it.
    struct SingletonLife {
        std::shared_ptr<const TypeInfo::Defaults> defaults;
        /// Whether `object` (which the host owns) still lives. liveObject() reads it.
        ScriptObject::Handle life;
        /// False once its registration was replaced (Singleton::registered). liveObject() reads it.
        std::shared_ptr<const bool> registered;
    };
    std::unique_ptr<SingletonLife> singleton; ///< set for a singleton's box only
    /// Which of the fields the visual props read the table held when it stamped `keysStamp` (imlui::visualKeys()):
    /// the renderer skips the others' lookups (all of them, mostly) while the table stamps the same.
    VisualKeys visualKeys = allVisualKeys;
    bool owned = false;
    bool complete = false; ///< componentComplete() was called
    bool syncing = false;  ///< a sync is running (a binding that calls a method of its own element)
    // What a sync may skip (see syncInstance): the instance holds every static property of the table as it was at
    // syncedFields (`staticSynced`: the last full sync ran to its end), resolved under theme generation
    // `syncedTheme`. Only the properties in `dynamicFields` (their raw value may resolve to something else with no
    // write to the table: a binding, a bind, a table) are read again while that holds.
    bool staticSynced = false;
    /// C++ code is using the instance (InUse): a sync, a method, a render, a tick. The collector never finalizes the box
    /// meanwhile (its table, on the stack, keeps it alive), so a finalizer call then comes from a script and is ignored.
    int busy = 0;
    // When the last sync ended: an ImGui frame (-1 outside one) and luaui::changes(), and what the declared fields
    // of the element table held when it started (fingerprint()). See Sync::OncePerFrame.
    int syncedFrame = -1;
    std::uint64_t syncedChanges = 0;
    std::uint64_t syncedFields = 0;
    /// lua::tableStamp() of a state of the element table whose fingerprint() is syncedFields (0: none). While the table
    /// stamps the same, its fingerprint is syncedFields, so the check of a sync skip reads no field (see fieldsOf).
    std::uint64_t syncedStamp = 0;
    /// lua::tableStamp() of the table when `visualKeys` was taken (0: never).
    std::uint64_t keysStamp = 0;
    std::uint64_t syncedTheme = 0;
    /// Indices into TypeInfo::properties(); null when there are none (most elements: plain values only). Out of line,
    /// so that an empty Box allocates nothing: clearBox() leaves one in a finalized userdata, which Lua frees without
    /// running a destructor (a std::vector member allocates its container proxy under the MSVC STL's debug iterators,
    /// 16 bytes leaked per element).
    std::unique_ptr<std::vector<std::uint32_t>> dynamicFields;
    /// The properties a transition was moving at the last sync (indices into TypeInfo::properties()): synced again
    /// until they settle, static or not. Allocated by the first one that moves: most elements never animate one, and
    /// an empty vector in every box would take three words.
    std::unique_ptr<std::vector<std::uint32_t>> animating;

    [[nodiscard]] bool animates() const { return animating && !animating->empty(); }
    /// What layouts asked this frame (fillsWidth, intrinsicSize): a container composes its children's sizes, and its
    /// parent asks it too, so each element answers once a frame per question. See LayoutMemo.
    struct LayoutMemo {
        /// One answer of intrinsicSize, packed (16 bytes, not the 20 of a float, a bool and an optional<ImVec2>).
        struct Size {
            ImVec2 value; ///< the size, when `known`
            float maxWidth;
            bool shrinkToFit; ///< asked in an auto-sized window's box (wrapping text measures differently there)
            bool known;       ///< false: the element had no size yet (nullopt)

            [[nodiscard]] std::optional<ImVec2> size() const { return known ? std::optional{value} : std::nullopt; }
        };
        int frame = -1;
        std::optional<bool> fills;
        std::uint8_t count = 0;
        std::uint64_t changes = 0;
        std::array<Size, 4> sizes{}; ///< the latest answers, oldest first

        [[nodiscard]] const Size* find(float maxWidth, bool shrinkToFit) const {
            for (std::size_t i = 0; i < count; ++i)
                if (sizes[i].maxWidth == maxWidth && sizes[i].shrinkToFit == shrinkToFit) return &sizes[i];
            return nullptr;
        }
        void add(float maxWidth, bool shrinkToFit, std::optional<ImVec2> size) {
            if (count == sizes.size())
                std::shift_left(sizes.begin(), sizes.end(), 1);
            else
                ++count;
            sizes[count - 1] = {size.value_or(ImVec2{}), maxWidth, shrinkToFit, size.has_value()};
        }
    } memo;
};

/// A box userdata: the tag (boxTag's address) in its first bytes, the Box at boxOffset.
constexpr std::size_t boxOffset = std::max(sizeof(const void*), alignof(Box));
constexpr std::size_t boxUserdataSize = boxOffset + sizeof(Box);
// Lua aligns a userdata's memory for LUAI_MAXALIGN (a double, a pointer, a lua_Integer): 8 bytes.
static_assert(alignof(Box) <= 8 && boxOffset % alignof(Box) == 0);

/// Marks a box in use (Box::busy) while it lives.
class InUse {
public:
    explicit InUse(Box& b) : m_box{b} { ++m_box.busy; }
    ~InUse() { --m_box.busy; }
    InUse(const InUse&) = delete;
    InUse& operator=(const InUse&) = delete;

private:
    Box& m_box;
};

/// An element box holds its instance too, after the Box (instanceStorage): one allocation for both. Lua aligns the
/// Box's end like the Box, for LUAI_MAXALIGN; a type aligned for more gets the padding to align it.
constexpr std::size_t userdataAlign = 8;
static_assert(boxUserdataSize % userdataAlign == 0);

/// The bytes past the Box that an instance of `factory`'s type needs.
std::size_t instanceBytes(const TypeInfo::Factory& factory) {
    return factory.size + (factory.align > userdataAlign ? factory.align - userdataAlign : 0);
}

/// Where the instance of the element box `b` lives: right after the Box, aligned to `align`.
void* instanceStorage(Box* b, std::size_t align) {
    auto* end = reinterpret_cast<std::byte*>(b + 1);
    const auto misalign = reinterpret_cast<std::uintptr_t>(end) % align;
    return misalign == 0 ? end : end + (align - misalign);
}

/// Pushes a new box userdata (with `userValues` user values and `extra` bytes after the Box, for an element's
/// instance) and returns its Box.
Box* newBox(lua::State* state, int userValues, std::size_t extra = 0) {
    auto* p = static_cast<std::byte*>(lua::newuserdata(state, boxUserdataSize + extra, userValues));
    const void* tag = &boxTag;
    std::memcpy(p, &tag, sizeof tag);
    return new (p + boxOffset) Box{};
}

/// The memo of `b`, emptied when it is from another frame or Lua that may have changed tables ran since
/// (luaui::changes(), like the sync skip). A sync empties it too (syncInstance).
Box::LayoutMemo& freshMemo(Box& b) {
    const int frame = ImGui::GetCurrentContext() ? ImGui::GetFrameCount() : -1;
    if (b.memo.frame != frame || b.memo.changes != luaui::changes()) {
        b.memo = {};
        b.memo.frame = frame;
        b.memo.changes = luaui::changes();
    }
    return b.memo;
}

/// Whether syncInstance may skip an element synced earlier in the frame.
enum class Sync {
    Always,
    /// Layouts ask about a child (fillsWidth, intrinsicSize) and then render it, and a Row asks twice: one sync a
    /// frame is enough while nothing that could change its table ran in between (luaui::changes() stood still: a
    /// handler, a write-back or a script between frames moves it) and its declared fields hold what they held at
    /// the sync (fingerprint(): a write that bypassed the count is synced anyway, and reported in debug builds).
    /// Only while rendering a frame.
    OncePerFrame,
};

#ifdef NDEBUG
constexpr bool reportBypassedWrites = false;
#else
/// Debug builds report a declared field that changed while luaui::changes() stood still: the code that wrote it
/// bypassed the count, so its writes to other tables (which bindings may read) aren't seen either.
constexpr bool reportBypassedWrites = true;
#endif

/// Mixes `v` into the hash `h` (splitmix64's finalizer on the sum).
std::uint64_t mix(std::uint64_t h, std::uint64_t v) {
    std::uint64_t z = h + v + 0x9e3779b97f4a7c15ull;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}

/// Mixes the value on top of the stack into `h`: nil, booleans and numbers by value, strings by lua::strid (their
/// object, length and hash), anything else (tables, functions, bind objects, userdata) by identity.
std::uint64_t mixValue(lua::State* state, std::uint64_t h) {
    const lua::Type t = lua::type(state, -1);
    h = mix(h, static_cast<std::uint64_t>(t));
    switch (t) {
    case lua::Type::Nil: return h;
    case lua::Type::Boolean: return mix(h, lua::toboolean(state, -1) ? 1 : 0);
    case lua::Type::Number:
        if (lua::isinteger(state, -1)) return mix(h, static_cast<std::uint64_t>(lua::tointeger(state, -1)));
        return mix(h, std::bit_cast<std::uint64_t>(static_cast<double>(lua::tonumber(state, -1))));
    // Lua's identity of the string (address, length, its hash), not a hash of its bytes on every check: a long
    // static `text` is fingerprinted several times a frame.
    case lua::Type::String: return mix(h, lua::strid(state, -1));
    default: return mix(h, static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(lua::topointer(state, -1))));
    }
}

/// Whether the element table at `tbl` has a metatable of its own (a script's), not the one its type's elements share
/// (luaui::sharedMetaMarker): property reads then go through its __index for a field the table doesn't hold.
bool hasOwnMeta(lua::State* state, int tbl) {
    if (lua::getmetatable(state, tbl) == 0) return false;
    const bool own = lua::rawget(state, -1, luaui::keys::sharedMeta) == lua::Type::Nil;
    lua::pop(state, 2);
    return own;
}

/// A hash of what the property sync reads from the element table at `tbl` before resolving anything: the raw value
/// of every declared, writable property (and the positional [1] the default property may take), and the table's
/// metatable. Raw reads (no metamethods), so it never runs Lua and can't raise. What a binding or a nested table
/// holds isn't in it: a change there is seen through luaui::changes(), and every sync re-reads those properties
/// (dynamicFields).
std::uint64_t fingerprint(lua::State* state, int tbl, const TypeInfo& info) {
    lua::checkstack(state, 2);
    std::uint64_t h = 0;
    for (const TypeInfo::Property& p : info.properties()) {
        if (!p.assign) continue;
        lua::rawget(state, tbl, *p.key);
        h = mixValue(state, h);
        lua::pop(state);
    }
    if (info.defaultPropertyIndex()) {
        lua::rawgeti(state, tbl, 1);
        h = mixValue(state, h);
        lua::pop(state);
    }
    // setmetatable() is no write to a field, but an __index of the table's own answers for the fields it doesn't hold.
    if (lua::getmetatable(state, tbl) != 0) {
        h = mixValue(state, h);
        lua::pop(state);
    }
    return h;
}

/// The largest hash part lua::tableStamp() looks at: an element table holds its type, its instance and the fields a
/// script set (a few, mostly), so a bigger one is fingerprinted field by field.
constexpr int maxStampNodes = 64;

/// fingerprint() of the element table at `tbl`, without reading its fields while it stamps as it did when b's
/// fingerprint was taken (b.syncedStamp). `stamp` gets the table's stamp now. The stamp scans the table's hash part
/// once, where fingerprint() looks up every declared property: an element is asked several times a frame (fillsWidth,
/// intrinsicSize, the render), and most of its declared properties are unset.
std::uint64_t fieldsOf(lua::State* state, int tbl, const Box& b, std::uint64_t& stamp) {
    stamp = lua::tableStamp(state, tbl, maxStampNodes);
    if (stamp != 0 && stamp == b.syncedStamp) return b.syncedFields;
    return fingerprint(state, tbl, *b.type);
}

/// imlui::visualKeys() of the element table at `tbl`, which stamps `stamp` now: b's, while it stamped so when they were
/// taken. A write to the table (rawset too), and a metatable set on it, changes the stamp; a table too big to stamp
/// (0) reads all the fields.
VisualKeys keysOf(lua::State* state, int tbl, Box& b, std::uint64_t stamp) {
    if (stamp == 0) return allVisualKeys;
    if (stamp != b.keysStamp) {
        b.visualKeys = visualKeys(state, tbl, b.type->declaresOnClicked());
        b.keysStamp = stamp;
    }
    return b.visualKeys;
}

/// Collects into `out` the declared, writable properties of the element table at `tbl` whose raw value may resolve to
/// something else while the table itself doesn't change, so that a sync must read them again although the fingerprint
/// matches: a binding (a function, called every sync), a bind or any other table (a nested table changed in place: a
/// bind's source, a color, a model), a userdata (its contents), and, when the table has a metatable of its own, any
/// field the table doesn't hold (its __index answers). A nil, boolean, number or string, and a function a property
/// takes as its value (LuaFunction), is static: its property converts the same way until the table's field is
/// written, which the fingerprint sees.
void collectDynamicFields(lua::State* state, int tbl, const TypeInfo& info, std::vector<std::uint32_t>& out) {
    out.clear();
    lua::checkstack(state, 2);
    const bool ownMeta = hasOwnMeta(state, tbl);
    const auto& properties = info.properties();
    for (std::size_t i = 0; i < properties.size(); ++i) {
        const TypeInfo::Property& p = properties[i];
        if (!p.assign) continue;
        const lua::Type t = lua::rawget(state, tbl, *p.key);
        lua::pop(state);
        bool dynamic = false;
        switch (t) {
        case lua::Type::Boolean:
        case lua::Type::Number:
        case lua::Type::String: break;
        // (The default property's positional [1] is passed on unresolved, by identity: in the fingerprint.)
        case lua::Type::Nil: dynamic = ownMeta; break;
        // A function is a binding, called every sync, unless the property takes functions: then it is the value itself,
        // as static as a string.
        case lua::Type::Function: dynamic = !p.takesFunction; break;
        default: dynamic = true; break; // tables (binds), userdata, threads
        }
        if (dynamic) out.push_back(static_cast<std::uint32_t>(i));
    }
}

/// The current ImGui frame, -1 without a context.
int currentFrame() { return ImGui::GetCurrentContext() ? ImGui::GetFrameCount() : -1; }

/// Runs the Box destructor and leaves an empty Box in the userdata memory, so a finalized userdata that
/// is still reachable (resurrected by another finalizer) reads as "no object" instead of freed memory.
void clearBox(Box* b) {
    // The table stays: a finalized box still belongs to it, so its table reads it as "no instance" (one it may get
    // again), not as another table's box. Its user value keeps the table alive as long as the box is reachable.
    const void* table = b->table;
    std::destroy_at(b);
    std::construct_at(b);
    b->table = table;
}

void* asVoid(const void* p) { return const_cast<void*>(p); }

/// The object of `b`, or nullptr once it is gone: a singleton the host destroyed, or replaced (with another
/// registerSingleton under its name, whether that destroyed it or not), while this state was installed.
ScriptObject* liveObject(Box& b) {
    if (b.object && b.singleton && (!b.singleton->life.alive() || !*b.singleton->registered)) b.object = nullptr;
    return b.object;
}

/// Raises the error for a singleton global whose object is gone: "was replaced" while the old object lives on.
[[noreturn]] void raiseDeadSingleton(lua::State* state, const Box* b) {
    if (!b || !b->type) lua::error(state, "singleton is gone");
    const bool replaced = b->singleton && !*b->singleton->registered && b->singleton->life.alive();
    lua::error(state, "singleton '" + b->type->name() + (replaced ? "' was replaced" : "' was destroyed"));
}

/// The Box at `idx`, or nullptr if the value isn't one of ours. Recognized by its size (an element's box is bigger: its
/// instance follows the Box) and its tag, not by its
/// metatable: Lua code can set a metatable's fields and (`debug.setmetatable`) give any userdata a box's metatable,
/// and a box finalized at lua_close may outlive the state's bookkeeping. It runs several times per element and
/// frame, and reads no table.
Box* boxAt(lua::State* state, int idx) {
    if (lua::type(state, idx) != lua::Type::UserData ||
        lua::rawlen(state, idx) < static_cast<lua::Integer>(boxUserdataSize))
        return nullptr;
    auto* p = static_cast<std::byte*>(lua::touserdata(state, idx));
    const void* tag = nullptr;
    std::memcpy(&tag, p, sizeof tag); // a foreign userdata of this size holds anything: read its first bytes as bytes
    return tag == &boxTag ? std::launder(static_cast<Box*>(static_cast<void*>(p + boxOffset))) : nullptr;
}

/// The Box of an element table (`__native`, when it is the table's own: see Box::table) or of a singleton userdata.
/// nullptr for an element table whose `__native` a script dropped or replaced: restoreBox() puts its own back.
Box* selfBox(lua::State* state, int idx) {
    if (lua::istable(state, idx)) {
        lua::rawget(state, idx, luaui::keys::native);
        Box* b = boxAt(state, -1);
        lua::pop(state);
        return b && b->table == lua::topointer(state, idx) ? b : nullptr;
    }
    return boxAt(state, idx);
}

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

/// Pushes registry[key][info] (nil if absent).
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

/// Resets property `index` of the object in `b` to its default. Unchanged when it has none.
void resetProperty(const Box& b, std::size_t index) {
    const TypeInfo::Property& p = b.type->properties()[index];
    if (p.reset && b.defaults && index < b.defaults->size() && (*b.defaults)[index])
        p.reset((*b.defaults)[index].get(), *b.object);
}

/// "Gauge.value: number expected, got string", "Plot.points[2].x: number expected, got string": why the value at `idx`
/// didn't convert to property `p` of `info`.
std::string mismatchMessage(lua::State* state, int idx, const TypeInfo& info, const TypeInfo::Property& p) {
    std::string why;
    if (p.mismatch) {
        why = p.mismatch(state, idx);
    } else {
        why = std::string{p.typeName} + " expected, got " + lua::typeName(state, idx);
    }
    return luaMismatchAt(info.name() + "." + p.name, why);
}

/// The settling distance of a declared number property eased to `target`: md::fractionEpsilon for a 0..1 value, and
/// relative to the target beyond it (a padding of 300 dp needs no 0.0015 precision; a fraction's epsilon there kept
/// frames coming for a move no one sees).
float propertyEpsilon(float target) { return std::max(md::fractionEpsilon, std::fabs(target) * 1e-4f); }

/// Replaces the number on top of the stack, the value of animatable property `p` of b's element, with this frame's
/// value of its transition `spec`. Returns whether it is still moving (not on the target). An optional number the
/// instance holds unset jumps to the target (and a target that is nil isn't eased: syncProperty).
bool easeTop(lua::State* state, Box& b, const TypeInfo::Property& p, const transition::Transitions& t,
             const transition::Spec& spec) {
    const double target = lua::tonumber(state, -1);
    if (!std::isfinite(target)) return false;
    const auto to = static_cast<float>(target);
    const ImGuiID id = transition::typedPropId(t.element, p.name);
    p.push(state, *b.object);
    const bool unset = lua::isnil(state, -1); // an optional number (Card's `rounding`): no number to ease from
    const auto held = static_cast<float>(lua::tonumber(state, -1));
    lua::pop(state);
    if (unset) {
        md::jumpTo(id, to);
        return false;
    }
    // The instance holds the target: at rest there, or a widget set it itself and wrote it back (a bind, a plain
    // field): taken at once, never eased.
    if (held == to) {
        md::jumpTo(id, to);
        return false;
    }
    // The move starts from what the instance holds when that isn't what the sync assigned last (the store's value):
    // a widget set it itself, and the target changed before a sync saw the write-back (a handler that rounds or
    // clamps what the user picked); or the store dropped the animation of a static property, synced only when its
    // field changes. (Not on the first sync: nothing animates on appear.)
    // (Not a value held at 0 while the move overshoots below it: see below.)
    if (b.complete && std::isfinite(held))
        if (const std::optional<float> last = md::valueOf(id);
            !last || (*last != held && !(held == 0.0f && *last < 0.0f && to >= 0.0f)))
            md::jumpTo(id, held);
    const float v = transition::animateTo(id, spec, to, propertyEpsilon(to));
    if (v == to) return false; // settled: the target itself, not its float
    lua::pop(state);
    // An overshoot (`outBack`, a spring that rings) doesn't carry a value from >= 0 to a target >= 0 below 0: a
    // spacing, a padding, a size or a radius eased down to a small value would go negative for a few frames, which
    // the element reports or clamps (a `Grid`'s spacing from 100 to 4 by `outBack` reached -5.6). The element holds
    // 0 meanwhile; the move goes on below it and comes back.
    lua::pushnumber(state, static_cast<double>(to >= 0.0f && held >= 0.0f && v < 0.0f ? 0.0f : v));
    return true;
}

/// Replaces the color on top of the stack, the value of animatable color property `p` of b's element, with this
/// frame's color of its transition `spec`: each channel eased on its own (md::channelId of the property's id), and
/// pushed as an exact {r, g, b, a} table. Returns whether it is still moving. A color the instance holds already is
/// taken at once, like a number (and one it doesn't hold, unset: no color to ease from); so is every color after a
/// theme change (`themeChanged`): the roles all resolve to the new theme's colors at once, and easing them all would
/// fade the whole UI over to it, frame by frame, for no reason.
bool easeColorTop(lua::State* state, Box& b, const TypeInfo::Property& p, const transition::Transitions& t,
                  const transition::Spec& spec, bool themeChanged) {
    if (!LuaConvert<Color>::check(state, -1)) return false; // reported by the assign
    const Color to = LuaConvert<Color>::get(state, -1);
    const std::array<float, 4> target{to.r, to.g, to.b, to.a};
    const ImGuiID id = transition::typedPropId(t.element, p.name);
    std::array<ImGuiID, 4> ids{};
    for (unsigned c = 0; c < 4; ++c)
        ids[c] = md::channelId(id, c);
    const std::optional<Color> held = p.heldColor(*b.object);
    const auto jump = [&](const std::array<float, 4>& to4) {
        for (std::size_t c = 0; c < 4; ++c)
            md::jumpTo(ids[c], to4[c]);
    };
    if (!b.complete || themeChanged || !held || *held == to) {
        jump(target);
        return false;
    }
    // From what the instance holds when that isn't what the sync assigned last (see easeTop).
    const std::array<float, 4> from{held->r, held->g, held->b, held->a};
    for (std::size_t c = 0; c < 4; ++c) {
        if (const std::optional<float> last = md::valueOf(ids[c]); !last || *last != from[c]) {
            jump(from);
            break;
        }
    }
    std::array<float, 4> eased{};
    bool moving = false;
    for (std::size_t c = 0; c < 4; ++c) {
        eased[c] = clampUnit(transition::animateTo(ids[c], spec, target[c], md::fractionEpsilon));
        moving = moving || eased[c] != target[c];
    }
    if (!moving) return false; // settled: the color itself, as the table gives it
    lua::pop(state);
    lua::createtable(state, 4, 0);
    for (std::size_t c = 0; c < 4; ++c) {
        lua::pushnumber(state, static_cast<double>(eased[c]));
        lua::rawseti(state, -2, static_cast<lua::Integer>(c + 1));
    }
    return true;
}

/// Reports the entries of `t` that name a declared property of b's type that doesn't animate (an integer, a choice,
/// one declared animatable(false)): "Slider.transition.from: ...". Luaui::reportError reports each once.
void reportInanimate(const Box& b, const transition::Transitions& t) {
    for (const auto& [name, spec] : t.props) {
        if (!spec) continue;
        const TypeInfo::Property* p = b.type->findProperty(name);
        if (p && p->assign && !p->animatable)
            luaui::reportError(
                b.type->name() + ".transition." + name + ": the property '" + name + "' doesn't animate (" +
                (p->numeric || p->color ? "its type declares it animatable(false)" : std::string{p->typeName}) +
                "); it takes its new value at once");
    }
}

/// Writes declared property `index` of the element table `node` into b's object, eased by `t` (null: none).
/// `themeChanged`: the theme changed since the element's last sync (colors jump).
void syncProperty(lua::State* state, const Node& node, Box& b, std::size_t index,
                  const transition::Transitions* t = nullptr, bool themeChanged = false) {
    const TypeInfo& info = *b.type;
    const TypeInfo::Property& p = info.properties()[index];
    // A property that takes functions (LuaFunction) gets a function field as its value: not called as a binding.
    if (!p.takesFunction || node.pushRaw(*p.key) != lua::Type::Function) {
        if (p.takesFunction) lua::pop(state);
        node.push(*p.key);
    }
    if (lua::isnil(state, -1) && info.defaultPropertyIndex() == index) {
        lua::pop(state);
        lua::rawgeti(state, node.index(), 1); // `Gauge { 0.5 }`: a positional value that isn't a child
        if (lua::istable(state, -1)) {
            lua::pop(state);
            lua::pushnil(state);
        }
    }
    if (lua::isnil(state, -1) && !p.nullable) {
        lua::pop(state); // unset (or a binding that returned nil): back to the default
        resetProperty(b, index);
        return;
    }
    if (t && p.animatable && !lua::isnil(state, -1)) {
        if (const transition::Spec* spec = t->find(p.name)) {
            const bool moving = p.color ? easeColorTop(state, b, p, *t, *spec, themeChanged)
                                        : lua::type(state, -1) == lua::Type::Number && easeTop(state, b, p, *t, *spec);
            if (moving) {
                if (!b.animating) b.animating = std::make_unique<std::vector<std::uint32_t>>();
                b.animating->push_back(static_cast<std::uint32_t>(index));
            }
        }
    }
    // A function the value holds (a LuaFunction property) is kept with the element, not in the registry: one that
    // refers to the element doesn't keep it alive.
    const LuaFunction::Owner owner{b.object->objectId()};
    if (p.assign(state, -1, *b.object) == TypeInfo::Assign::TypeMismatch)
        luaui::reportError(mismatchMessage(state, -1, info, p));
    lua::pop(state);
}

/// The property loop of syncInstance: writes the declared properties of the element table at `tbl` into b's object,
/// all of them (`dynamicOnly` false), or only b.dynamicFields.
/// Stops when the object is gone, which a binding can't make happen (the box is in use: see Box::busy), but checked
/// after each one anyway: the loop must never write to a destroyed instance.
/// The properties that were moving go on syncing until they settle (b.animating is rebuilt as they are synced).
/// `themeChanged`: the theme changed since the last sync (a full one, then).
void syncProperties(lua::State* state, int tbl, Box& b, bool dynamicOnly, bool themeChanged) {
    const Node node{state, tbl};
    // One lookup of `transition` a sync, for a type with a float, double or color property.
    const transition::Transitions* t = b.type->hasAnimatableProperty() ? transition::transitionsOf(node) : nullptr;
    std::vector<std::uint32_t> moving;
    if (b.animating) moving.swap(*b.animating);
    if (dynamicOnly) {
        if (b.dynamicFields)
            for (const std::uint32_t i : *b.dynamicFields) {
                if (!b.object) return;
                syncProperty(state, node, b, i, t, themeChanged);
            }
        for (const std::uint32_t i : moving) {
            if (!b.object) return;
            if (!b.dynamicFields || std::ranges::find(*b.dynamicFields, i) == b.dynamicFields->end())
                syncProperty(state, node, b, i, t, themeChanged);
        }
        return;
    }
    if (t) reportInanimate(b, *t); // on a full sync: the entries change with the table
    const auto& properties = b.type->properties();
    for (std::size_t i = 0; i < properties.size() && b.object; ++i)
        if (properties[i].assign) syncProperty(state, node, b, i, t, themeChanged);
}

/// Arg 1: the Box (light userdata), arg 2: the element table, arg 3: dynamicOnly, arg 4: themeChanged (booleans).
/// syncProperties in a Lua function, so that it runs protected; a C++ exception it throws becomes a Lua error.
int syncPropertiesFn(lua::State* state) {
    Box& b = *static_cast<Box*>(lua::touserdata(state, 1));
    const bool dynamicOnly = lua::toboolean(state, 3);
    const bool themeChanged = lua::toboolean(state, 4);
    luaui::catchCxx(
        state, [&] { syncProperties(state, 2, b, dynamicOnly, themeChanged); }, b.type->name(), " property sync");
    return 0;
}

/// Syncs the declared properties of the element table at `tbl` into its instance, then calls
/// componentComplete() if this was the first sync. Skipped while a sync of the same element runs.
/// Never raises: an error in the sync (a metamethod of the table, a binding's source, ...) or an exception
/// from componentComplete() is reported.
/// `keys`, when given, gets the table's keysOf() (the render's sync: it stamps the table anyway): as the table was
/// before the sync, or after it when Lua that the sync ran counted a change (luaui::changes()).
void syncInstance(lua::State* state, int tbl, Box& b, Sync mode = Sync::Always, VisualKeys* keys = nullptr) {
    if (keys) *keys = allVisualKeys;
    if (b.syncing || !b.element) return;
    const InUse inUse{b};
    tbl = lua::absindex(state, tbl);
    const int frame = currentFrame();
    // Taken before the sync: a binding that writes a declared field of its own element during the sync makes the
    // next query sync again.
    std::uint64_t stamp = 0;
    const std::uint64_t fields = fieldsOf(state, tbl, b, stamp);
    if (keys) *keys = keysOf(state, tbl, b, stamp);
    const std::uint64_t changesBefore = luaui::changes();
    // The keys again after Lua that the sync ran wrote (counted): that write may have been to this table.
    const auto rekey = [&] {
        if (keys && luaui::changes() != changesBefore)
            *keys = keysOf(state, tbl, b, lua::tableStamp(state, tbl, maxStampNodes));
    };
    if (mode == Sync::OncePerFrame && b.complete && frame >= 0 && b.syncedFrame == frame &&
        b.syncedChanges == luaui::changes()) {
        if (fields == b.syncedFields) {
            b.syncedStamp = stamp; // (a write to a field no property reads: the next check reads none again)
            return;
        }
        if constexpr (reportBypassedWrites)
            luaui::reportError(b.type->name() +
                               ": a declared field of the element table changed without luaui::changes() counting "
                               "it (a raw write from C++, or a binding that writes); synced again. Write through "
                               "luaui::Node::set, or call luaui::noteChange() after the write");
    }
    // `parent` is read through the metatable from the parents table, so a raw field (a script assigned it) would
    // shadow it: dropped here. (A script's write counts as a change, so the element syncs again after it.)
    if (lua::rawget(state, tbl, luaui::keys::parent) != lua::Type::Nil) {
        lua::pushcstring(state, "parent");
        lua::pushnil(state);
        lua::rawset(state, tbl);
        if constexpr (reportBypassedWrites)
            luaui::reportError(b.type->name() + ": 'parent' is read-only (its container sets it); the value assigned "
                                                "to it is dropped");
    }
    lua::pop(state);
    // A static property (a plain value) converts to the same value until its field is written, which changes the
    // fingerprint, or the theme changes (a color role). While neither happened since a full sync that ran to its end,
    // the instance holds them all already, and only the dynamic ones (bindings, binds, tables) are read again. (A
    // property the C++ side changed itself without notify() isn't reset to the table's value then: notify() writes
    // the table, so the next sync is full.)
    const std::uint64_t theme = themeGeneration();
    const bool dynamicOnly = b.complete && b.staticSynced && fields == b.syncedFields && theme == b.syncedTheme;
    if (!dynamicOnly) {
        static std::vector<std::uint32_t> scratch; // main thread; collectDynamicFields only reads the table
        collectDynamicFields(state, tbl, *b.type, scratch);
        if (scratch.empty())
            b.dynamicFields.reset();
        else if (b.dynamicFields)
            b.dynamicFields->assign(scratch.begin(), scratch.end());
        else
            b.dynamicFields = std::make_unique<std::vector<std::uint32_t>>(scratch);
    }
    bool ok = true;
    // Nothing to read (every property static and already applied): no protected call. The most common case on a
    // steady frame (plain Text, Icon, Button).
    if (!dynamicOnly || b.dynamicFields || b.animates()) {
        b.staticSynced = false; // until this sync gets to its end
        b.syncing = true;
        // Protected: an error in the loop is reported, not raised, and can't skip the reset below (`syncing` left
        // set would skip every later sync of the element). (The table at `tbl` keeps `b` alive meanwhile.) It only
        // reads the table (and the bindings), so it doesn't count as a change itself.
        lua::checkstack(state, 6);
        lua::pushcfunction(state, &syncPropertiesFn);
        lua::pushlightuserdata(state, &b);
        lua::pushvalue(state, tbl);
        lua::pushboolean(state, dynamicOnly);
        lua::pushboolean(state, b.complete && theme != b.syncedTheme); // a theme change: colors jump
        // An error cut the loop short: some static properties may not be applied, so the next sync is a full one.
        ok = luaui::safeRead(state, 4, 0);
    }
    b.syncing = false;
    b.staticSynced = ok;
    b.syncedTheme = theme;
    b.memo = {}; // its answers may have changed with its properties
    b.syncedFrame = frame;
    b.syncedChanges = luaui::changes(); // before componentComplete(), whose handlers may change the table
    b.syncedFields = fields;
    b.syncedStamp = stamp;
    if (!b.complete && b.element) {
        b.complete = true;
        Element* e = b.element;
        luaui::reportCxx([e] { e->componentComplete(); }, b.type->name(), ".componentComplete()");
    }
    rekey();
}

/// ScriptObject::PropertyPusher: pushes property `name` of `object`, whose TypeInfo is `type`. ScriptObject::notify
/// reads the current value through it.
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

/// singleton.key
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
    lua::getiuservalue(state, 1, 1); // signal handlers
    lua::pushvalue(state, 2);
    lua::rawget(state, -2);
    return 1;
}

/// singleton.key = value
int singletonNewIndex(lua::State* state) {
    Box* b = boxAt(state, 1);
    if (!b || !liveObject(*b)) raiseDeadSingleton(state, b);
    if (lua::type(state, 2) != lua::Type::String) lua::error(state, "singleton keys are strings");
    // A view of the key (arg 2 keeps the string alive): a property write is a lookup, the strings are for the errors.
    const std::string_view key = lua::tostring(state, 2);
    if (const TypeInfo::Property* p = b->type->findProperty(key)) {
        if (!p->assign) lua::error(state, b->type->name() + "." + std::string{key} + " is read-only");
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

int sentinelGc(lua::State* state) {
    auto* registry = static_cast<TypeRegistry*>(lua::touserdata(state, lua::upvalueindex(1)));
    // lua_close runs it on the main thread, but its state is alive here, so the main thread is cheap to make sure of
    // (detachState only compares, and the singletons hold main threads).
    registry->detachState(lua::mainthread(state));
    return 0;
}

// ------------------------------------------------------------ instances

/// Pushes a methods table { name = closure } for `info`.
void pushMethodsTable(lua::State* state, const TypeInfo& info) {
    lua::createtable(state, 0, static_cast<int>(info.methods().size()));
    for (std::size_t i = 0; i < info.methods().size(); ++i) {
        lua::pushlightuserdata(state, asVoid(&info));
        lua::pushinteger(state, static_cast<lua::Integer>(i));
        lua::pushcclosure(state, &methodTrampoline, 2);
        lua::setfield(state, -2, info.methods()[i].name.c_str());
    }
}

/// Pushes the parents table: { [element] = parent }, weak keys and values. The DSL sets the entries (`types.parents`,
/// see src/resources/imlui/_dsl/elements.lua), `element.parent` reads them through the type's metatable (typeIndex).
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

/// Pushes the metatable that every element table of type `info` shares ({ __index = typeIndex }: the type's methods,
/// and `parent`). Made on first use and kept in the registry (with the methods table), so a type registered after
/// the state was installed works too.
void pushTypeMeta(lua::State* state, const TypeInfo& info) {
    pushPerType(state, typeMetaSlot, &info);
    if (!lua::isnil(state, -1)) return;
    lua::pop(state);
    pushMethodsTable(state, info);        // methods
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

/// Whether the constructor of the element table at `tbl` failed before (attachInstance stored `__native = false`).
bool constructionFailed(lua::State* state, int tbl) {
    lua::rawget(state, tbl, luaui::keys::native);
    const bool failed = lua::isboolean(state, -1) && !lua::toboolean(state, -1);
    lua::pop(state);
    return failed;
}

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

/// Creates the instance for the element table at `tbl`. Returns its box (nullptr on failure). A constructor that
/// threw is remembered in the table (`__native = false`): the element isn't constructed again (and the failure
/// reported again) at every query, every frame.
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
// the DSL's CHILD_KEYS in src/resources/imlui/_dsl/elements.lua). The DSL checks when it loads that this list is
// exactly those (plainPathKeys(), ui.__checkPlainPathKeys), and fails to load otherwise.
const std::array<lua::Key, 8> notPlainKeys{lua::Key{"parent"},    lua::Key{"__list"},  lua::Key{"__box"},
                                           lua::Key{"__inline"},  lua::Key{"otherwise"}, lua::Key{"menuBar"},
                                           lua::Key{"header"},    lua::Key{"menu"}};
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
int libBuild(lua::State* state) {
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

/// tick(now): calls Element::tick(now) on the ticking elements of this state, each synced first, so a Timer
/// on a page that isn't rendered still fires and sees its current property values. ui.__tick calls it at
/// the start of every frame.
/// The loop of libTick. An exception from a tick() is reported, and the other elements still tick.
void tickElements(lua::State* state, double now) {
    // The ids are taken once, so an element that starts ticking in this loop ticks from the next frame on. They go into
    // a buffer kept between frames; a nested call (a tick() that runs imlui.types.tick) finds it taken (moved out,
    // empty) and uses its own.
    static std::vector<std::uint64_t> scratch;
    std::vector<std::uint64_t> ids = std::move(scratch);
    Element::tickingElements(ids);
    lua::State* const main = lua::mainthread(state);
    for (const std::uint64_t id : ids) {
        // A handler that ran in this loop may have destroyed this element (or a GC step collected it), and created
        // another one at its address: the id finds only this element, alive and still ticking.
        Element* e = Element::findTicking(id);
        if (!e || e->luaState() != main) continue;
        const int top = lua::gettop(state);
        if (!e->pushSelf()) continue; // the element table is being collected
        // The table is on the stack now, so the element can't be collected while it syncs and ticks.
        Box* b = selfBox(state, top + 1);
        if (b && b->element == e) {
            const InUse inUse{*b};
            syncInstance(state, top + 1, *b);
            if (b->element == e && Element::findTicking(id) == e)
                luaui::reportCxx([e, now] { e->tick(now); }, b->type->name(), ".tick()");
        }
        lua::settop(state, top);
    }
    // Not on an exception (catchCxx reports it): the next frame then allocates a buffer again.
    scratch = std::move(ids);
}

/// Registry key of a weak-valued table whose [1] is a fresh empty table: gone once the collector finished a cycle
/// (it cleared the weak tables' dead entries then). compactSideTables() looks once per cycle.
constexpr const char* cycleSentinelKey = "imlui.gc.cycle";

/// Whether the collector finished a cycle since the last call (true on the first), planting a new sentinel then.
bool collectorCycled(lua::State* state) {
    if (lua::getfield(state, lua::registryIndex, cycleSentinelKey) != lua::Type::Table) {
        lua::pop(state);
        lua::newtable(state);
        lua::createtable(state, 0, 1);
        lua::pushstring(state, "v");
        lua::setfield(state, -2, "__mode");
        lua::setmetatable(state, -2);
        lua::pushvalue(state, -1);
        lua::setfield(state, lua::registryIndex, cycleSentinelKey);
    }
    const bool cycled = lua::rawgeti(state, -1, 1) == lua::Type::Nil;
    lua::pop(state);
    if (cycled) {
        lua::newtable(state);
        lua::rawseti(state, -2, 1);
    }
    lua::pop(state);
    return cycled;
}

/// Shrinks the registry's weak side tables (the element tables' anchors and parents, the objects' links) when their
/// hash parts hold far fewer entries than they have room for. An entry goes when the collector clears it, but Lua
/// shrinks a hash part only when an insertion finds it full: elements made faster than the collector runs (a Loader
/// whose item builds a new page each frame) crowd the table with dead ones, its hash part grows to that crowd, and the
/// next crowd, under a heap made bigger by it, is bigger still. Measured: imlui.anchors at 4096 slots for 4 entries,
/// the Lua heap after a full collection growing by ~12 KB per cycle of the leak suite's popup scenario. Looked at once
/// per collector cycle (right after it cleared the dead entries): a walk over each table's slots, resized only below a
/// quarter full.
void compactSideTables(lua::State* state) {
    if (!collectorCycled(state)) return;
    for (const char* key : {anchorsKey, parentsKey, ScriptObject::linksRegistryKey()}) {
        if (lua::getfield(state, lua::registryIndex, key) == lua::Type::Table) lua::compactHash(state, -1);
        lua::pop(state);
    }
}

int libTick(lua::State* state) {
    const double now = lua::tonumber(state, 1);
    luaui::catchCxx(state, [&] { tickElements(state, now); }, "imlui.types.tick");
    compactSideTables(state);
    return 0;
}

/// ticking(out): puts the tables of this state's ticking elements in `out` (a list: what it held past them is
/// cleared) and returns how many. After a container dropped children, ui.__tick looks for the dropped ones among
/// their ancestors, and collects garbage only when it finds one (a dropped Timer then stops right away).
int libTicking(lua::State* state) {
    if (!lua::istable(state, 1)) lua::error(state, "imlui.types.ticking: table expected");
    static std::vector<std::uint64_t> scratch; // kept between frames, like tickElements'; this one calls no Lua
    Element::tickingElements(scratch);
    lua::State* const main = lua::mainthread(state);
    lua::Integer n = 0;
    for (const std::uint64_t id : scratch) {
        const Element* e = Element::findTicking(id);
        if (!e || e->luaState() != main || !e->pushSelf()) continue;
        lua::rawseti(state, 1, ++n);
    }
    for (lua::Integer i = n + 1; lua::rawgeti(state, 1, i) != lua::Type::Nil; ++i) {
        lua::pop(state);
        lua::pushnil(state);
        lua::rawseti(state, 1, i);
    }
    lua::pop(state);
    lua::pushinteger(state, n);
    return 1;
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

TypeInfo& TypeRegistry::addType(std::unique_ptr<TypeInfo> info) {
    TypeInfo& ref = *info;
    m_infos.push_back(std::move(info));
    m_types.insert_or_assign(ref.name(), &ref); // the last registration of a name wins
    m_found = {};
    return ref;
}

TypeInfo& TypeRegistry::addSingleton(std::string name, ScriptObject& object, std::unique_ptr<TypeInfo> info,
                                     std::shared_ptr<ScriptObject> owner, ValuePusher pushValue) {
    TypeInfo& ref = *info;
    m_infos.push_back(std::move(info));
    // The singleton this one replaces leaves the installed states: unlinked if it lives on (its notify() no longer
    // reaches them, and it can't be left pointing at a state that closes later), and destroyed here if the registry
    // owned it. Their global sees that through its box (Box::registered, Box::life) and raises on access either way.
    // The same object again keeps its globals, and its owner: re-registering a registry-owned object by reference
    // mustn't destroy it when the old entry is erased below.
    std::shared_ptr<bool> registered = std::make_shared<bool>(true);
    for (const Singleton& s : m_singletons) {
        if (s.name != name) continue;
        if (s.object == &object) {
            registered = s.registered;
            if (!owner) owner = s.owner;
            continue;
        }
        *s.registered = false;
        if (s.life.alive()) s.object->detach();
    }
    std::erase_if(m_singletons, [&](const Singleton& s) { return s.name == name; });
    auto defaults = std::make_shared<const TypeInfo::Defaults>(ref.captureDefaults(object));
    ScriptObject::Handle life = object.handle();
    m_singletons.push_back({std::move(name), &object, &ref, std::move(owner), std::move(defaults), std::move(life),
                            false, std::move(pushValue), std::move(registered)});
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
        out.emplace_back(s.name, s.type);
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
    lua::createtable(state, 0, 11);
    const lua::CFunction lib[] = {&libNames, &libIsType,  &libAttach, &libBuild,       &libPlainPathKeys,
                                  &libMeta,  &libTick,    &libTicking, &libListen, &libSetDispatch};
    const char* libNamesList[] = {"names", "isType", "attach",  "build",  "plainPathKeys",
                                  "meta",  "tick",   "ticking", "listen", "setDispatch"};
    for (std::size_t i = 0; i < std::size(lib); ++i) {
        lua::pushlightuserdata(state, this);
        lua::pushcclosure(state, lib[i], 1);
        lua::setfield(state, -2, libNamesList[i]);
    }
    pushParents(state);
    lua::setfield(state, -2, "parents");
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
        lua::setfield(state, top + 1, s.name.c_str());
        lua::pushvalue(state, -1);
        lua::setglobal(state, s.name.c_str());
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

} // namespace

} // namespace imlui
