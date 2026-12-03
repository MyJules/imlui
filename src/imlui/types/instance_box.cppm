// The instance boxes of the type registry (imlui.types.registry): the userdata behind an element table's `__native`
// and behind a singleton global (Box), its layout (a tag, the Box, an element's instance after it), and the box of a
// Lua value (boxAt, selfBox). The registry's module comment tells how a box lives with its element table.
//
// What the render path calls several times per element and frame (boxAt, selfBox, liveObject, freshMemo,
// currentFrame, InUse and the Box's own functions) is `inline`, with its body here: clang inlines no function of
// another module that isn't, and these were inlined while the registry was one file.
//
// Internal to the registry's modules (imlui.types.property_sync, instances, ticking and registry), in namespace
// imlui::registry_detail; `import imlui;` doesn't export it.
// Main thread only.
export module imlui.types.instance_box;

import std;

import lua;
import imgui;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.types.props;
import imlui.types.script_object;
import imlui.types.element;
import imlui.types.type_info;

export namespace imlui::registry_detail {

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

    [[nodiscard]] inline bool animates() const { return animating && !animating->empty(); }
    /// What layouts asked this frame (fillsWidth, intrinsicSize): a container composes its children's sizes, and its
    /// parent asks it too, so each element answers once a frame per question. See LayoutMemo.
    struct LayoutMemo {
        /// One answer of intrinsicSize, packed (16 bytes, not the 20 of a float, a bool and an optional<ImVec2>).
        struct Size {
            ImVec2 value; ///< the size, when `known`
            float maxWidth;
            bool shrinkToFit; ///< asked in an auto-sized window's box (wrapping text measures differently there)
            bool known;       ///< false: the element had no size yet (nullopt)

            [[nodiscard]] inline std::optional<ImVec2> size() const { return known ? std::optional{value} : std::nullopt; }
        };
        int frame = -1;
        std::optional<bool> fills;
        std::uint8_t count = 0;
        std::uint64_t changes = 0;
        std::array<Size, 4> sizes{}; ///< the latest answers, oldest first

        [[nodiscard]] inline const Size* find(float maxWidth, bool shrinkToFit) const {
            for (std::size_t i = 0; i < count; ++i)
                if (sizes[i].maxWidth == maxWidth && sizes[i].shrinkToFit == shrinkToFit) return &sizes[i];
            return nullptr;
        }
        inline void add(float maxWidth, bool shrinkToFit, std::optional<ImVec2> size) {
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
    inline explicit InUse(Box& b) : m_box{b} { ++m_box.busy; }
    inline ~InUse() { --m_box.busy; }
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
std::size_t instanceBytes(const TypeInfo::Factory& factory);

/// Where the instance of the element box `b` lives: right after the Box, aligned to `align`.
void* instanceStorage(Box* b, std::size_t align);

/// Pushes a new box userdata (with `userValues` user values and `extra` bytes after the Box, for an element's
/// instance) and returns its Box.
Box* newBox(lua::State* state, int userValues, std::size_t extra = 0);

/// The memo of `b`, emptied when it is from another frame or Lua that may have changed tables ran since
/// (luaui::changes(), like the sync skip). A sync empties it too (syncInstance).
inline Box::LayoutMemo& freshMemo(Box& b) {
    const int frame = ImGui::GetCurrentContext() ? ImGui::GetFrameCount() : -1;
    if (b.memo.frame != frame || b.memo.changes != luaui::changes()) {
        b.memo = {};
        b.memo.frame = frame;
        b.memo.changes = luaui::changes();
    }
    return b.memo;
}

/// The current ImGui frame, -1 without a context.
inline int currentFrame() { return ImGui::GetCurrentContext() ? ImGui::GetFrameCount() : -1; }

/// Runs the Box destructor and leaves an empty Box in the userdata memory, so a finalized userdata that
/// is still reachable (resurrected by another finalizer) reads as "no object" instead of freed memory.
void clearBox(Box* b);

/// `p` without its const: a light userdata (lua::pushlightuserdata takes a `void*`).
void* asVoid(const void* p);

/// The object of `b`, or nullptr once it is gone: a singleton the host destroyed, or replaced (with another
/// registerSingleton under its name, whether that destroyed it or not), while this state was installed.
inline ScriptObject* liveObject(Box& b) {
    if (b.object && b.singleton && (!b.singleton->life.alive() || !*b.singleton->registered)) b.object = nullptr;
    return b.object;
}

/// Raises the error for a singleton global whose object is gone: "was replaced" while the old object lives on.
[[noreturn]] void raiseDeadSingleton(lua::State* state, const Box* b);

/// The Box at `idx`, or nullptr if the value isn't one of ours. Recognized by its size (an element's box is bigger: its
/// instance follows the Box) and its tag, not by its
/// metatable: Lua code can set a metatable's fields and (`debug.setmetatable`) give any userdata a box's metatable,
/// and a box finalized at lua_close may outlive the state's bookkeeping. It runs several times per element and
/// frame, and reads no table.
inline Box* boxAt(lua::State* state, int idx) {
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
inline Box* selfBox(lua::State* state, int idx) {
    if (lua::istable(state, idx)) {
        lua::rawget(state, idx, luaui::keys::native);
        Box* b = boxAt(state, -1);
        lua::pop(state);
        return b && b->table == lua::topointer(state, idx) ? b : nullptr;
    }
    return boxAt(state, idx);
}

} // namespace imlui::registry_detail

module :private;

namespace imlui::registry_detail {

std::size_t instanceBytes(const TypeInfo::Factory& factory) {
    return factory.size + (factory.align > userdataAlign ? factory.align - userdataAlign : 0);
}

void* instanceStorage(Box* b, std::size_t align) {
    auto* end = reinterpret_cast<std::byte*>(b + 1);
    const auto misalign = reinterpret_cast<std::uintptr_t>(end) % align;
    return misalign == 0 ? end : end + (align - misalign);
}

Box* newBox(lua::State* state, int userValues, std::size_t extra) {
    auto* p = static_cast<std::byte*>(lua::newuserdata(state, boxUserdataSize + extra, userValues));
    const void* tag = &boxTag;
    std::memcpy(p, &tag, sizeof tag);
    return new (p + boxOffset) Box{};
}

void clearBox(Box* b) {
    // The table stays: a finalized box still belongs to it, so its table reads it as "no instance" (one it may get
    // again), not as another table's box. Its user value keeps the table alive as long as the box is reachable.
    const void* table = b->table;
    std::destroy_at(b);
    std::construct_at(b);
    b->table = table;
}

void* asVoid(const void* p) { return const_cast<void*>(p); }

[[noreturn]] void raiseDeadSingleton(lua::State* state, const Box* b) {
    if (!b || !b->type) lua::error(state, "singleton is gone");
    const bool replaced = b->singleton && !*b->singleton->registered && b->singleton->life.alive();
    lua::error(state, "singleton '" + b->type->name() + (replaced ? "' was replaced" : "' was destroyed"));
}

} // namespace imlui::registry_detail
