// The property sync of the type registry (imlui.types.registry): syncInstance() writes the declared properties of an
// element table into its instance (setters run only on a changed value; nil resets a property to its default).
//
// While a frame renders, an element is synced once: a layout's questions about a child (fillsWidth, intrinsicSize,
// Frame::Child::as), its render and its methods called from bindings share the sync, unless Lua code that may have
// changed tables ran in between (luaui::changes(): a handler, a write-back), or the element's own declared fields
// changed since (a fingerprint of their raw values, which catches a write that bypassed the count: a raw
// lua_setfield from C++, a binding that writes), which syncs it again. The fingerprint is taken again only when the
// table's stamp (lua::tableStamp: one scan of its hash part, no lookups) moved since it was last taken. A debug build
// reports such a bypass. The render's sync (prepareRender) also answers which of the fields the visual props read the
// table holds (imlui::visualKeys), kept with the stamp they were taken at: the renderer looks up none of them on a
// steady frame. Across frames, a sync reads only the dynamic properties (bindings, binds, tables) again while the
// fingerprint and the theme are what they were at the last full sync: the static ones (plain values) would convert to
// what the instance holds already.
//
// The element's `transition` eases the declared float, double and color properties it names: the sync converts this
// frame's eased value instead of the one the table resolves to (the table, and a bind's source, keep the target: only
// what C++ reads is eased). A value the instance holds already (a widget set it and wrote it back) is taken at once,
// and a move starts from what the instance holds when that isn't what the sync assigned last. Colors jump on the
// first sync after a theme change. A static property that is moving is synced on every frame until it settles,
// although the static ones are skipped otherwise.
//
// Internal to the registry's modules, in namespace imlui::registry_detail; `import imlui;` doesn't export it.
// Main thread only.
export module imlui.types.property_sync;

import std;

import lua;
import imgui;
import imlui.color;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.lua.value;
import imlui.theme.theme;
import imlui.types.props;
import imlui.types.transition;
import imlui.runtime.animation;
import imlui.types.script_object;
import imlui.types.element;
import imlui.types.lua_convert;
import imlui.types.lua_function;
import imlui.types.type_info;
import imlui.types.instance_box;

export namespace imlui::registry_detail {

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

/// Resets property `index` of the object in `b` to its default. Unchanged when it has none.
void resetProperty(const Box& b, std::size_t index);

/// "Gauge.value: number expected, got string", "Plot.points[2].x: number expected, got string": why the value at `idx`
/// didn't convert to property `p` of `info`.
std::string mismatchMessage(lua::State* state, int idx, const TypeInfo& info, const TypeInfo::Property& p);

/// Syncs the declared properties of the element table at `tbl` into its instance, then calls
/// componentComplete() if this was the first sync. Skipped while a sync of the same element runs.
/// Never raises: an error in the sync (a metamethod of the table, a binding's source, ...) or an exception
/// from componentComplete() is reported.
/// `keys`, when given, gets the table's keysOf() (the render's sync: it stamps the table anyway): as the table was
/// before the sync, or after it when Lua that the sync ran counted a change (luaui::changes()).
void syncInstance(lua::State* state, int tbl, Box& b, Sync mode = Sync::Always, VisualKeys* keys = nullptr);

} // namespace imlui::registry_detail

module :private;

namespace imlui::registry_detail {

using luaui::Node;

namespace {

/// Pushes what the default property takes from the element table at `tbl` when its own field is unset: its positional
/// [1] (`Gauge { 0.5 }`, `Shortcut { { "Up", "K" } }`), unless that is a child element (a table with a `__type`): then
/// nil. Raw reads: it runs no Lua.
lua::Type pushPositionalValue(lua::State* state, int tbl) {
    tbl = lua::absindex(state, tbl);
    const lua::Type t = lua::rawgeti(state, tbl, 1);
    if (t != lua::Type::Table) return t;
    const bool element = lua::rawget(state, -1, luaui::keys::type) != lua::Type::Nil;
    lua::pop(state);
    if (!element) return t;
    lua::pop(state);
    lua::pushnil(state);
    return lua::Type::Nil;
}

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
        if (!p.writable()) continue;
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
        if (!p.writable()) continue;
        const lua::Type t = lua::rawget(state, tbl, *p.key);
        lua::pop(state);
        bool dynamic = false;
        switch (t) {
        case lua::Type::Boolean:
        case lua::Type::Number:
        case lua::Type::String: break;
        // (The default property's positional [1] is passed on unresolved, by identity: in the fingerprint.)
        // A list there (not a child element) is read again every sync, as the same list in the field would be.
        case lua::Type::Nil:
            dynamic = ownMeta;
            if (!dynamic && info.defaultPropertyIndex() == i) {
                dynamic = pushPositionalValue(state, tbl) == lua::Type::Table;
                lua::pop(state);
            }
            break;
        // A function is a binding, called every sync, unless the property takes functions: then it is the value itself,
        // as static as a string.
        case lua::Type::Function: dynamic = !p.takesFunction; break;
        default: dynamic = true; break; // tables (binds), userdata, threads
        }
        if (dynamic) out.push_back(static_cast<std::uint32_t>(i));
    }
}

} // namespace

void resetProperty(const Box& b, std::size_t index) {
    const TypeInfo::Property& p = b.type->properties()[index];
    if (p.resettable() && b.defaults && index < b.defaults->size() && (*b.defaults)[index])
        p.reset((*b.defaults)[index].get(), *b.object);
}

std::string mismatchMessage(lua::State* state, int idx, const TypeInfo& info, const TypeInfo::Property& p) {
    std::string why;
    if (p.mismatch) {
        why = p.mismatch(state, idx);
    } else {
        why = std::string{p.typeName} + " expected, got " + lua::typeName(state, idx);
    }
    return luaMismatchAt(info.name() + "." + p.name, why);
}

namespace {

/// The settling distance of a declared number property eased to `target`: motion::fractionEpsilon for a 0..1 value, and
/// relative to the target beyond it (a padding of 300 dp needs no 0.0015 precision; a fraction's epsilon there kept
/// frames coming for a move no one sees).
float propertyEpsilon(float target) { return std::max(motion::fractionEpsilon, std::fabs(target) * 1e-4f); }

/// Replaces the number on top of the stack, the value of animatable property `p` of b's element, with this frame's
/// value of its transition `spec`. Returns whether it is still moving (not on the target). An optional number the
/// instance holds unset jumps to the target (and a target that is nil isn't eased: syncProperty).
bool easeTop(lua::State* state, Box& b, const TypeInfo::Property& p, const transition::Transitions& t,
             const transition::Spec& spec) {
    const double target = lua::tonumber(state, -1);
    if (!std::isfinite(target)) return false;
    const float to = luaui::toFloat(target);
    const ImGuiID id = transition::typedPropId(t.element, p.name);
    p.push(state, *b.object);
    const bool unset = lua::isnil(state, -1); // an optional number (Card's `rounding`): no number to ease from
    const double heldNumber = lua::tonumber(state, -1);
    const float held = std::isnan(heldNumber) ? std::numeric_limits<float>::quiet_NaN() : luaui::toFloat(heldNumber);
    lua::pop(state);
    if (unset) {
        motion::jumpTo(id, to);
        return false;
    }
    // The instance holds the target: at rest there, or a widget set it itself and wrote it back (a bind, a plain
    // field): taken at once, never eased.
    if (held == to) {
        motion::jumpTo(id, to);
        return false;
    }
    // The move starts from what the instance holds when that isn't what the sync assigned last (the store's value):
    // a widget set it itself, and the target changed before a sync saw the write-back (a handler that rounds or
    // clamps what the user picked); or the store dropped the animation of a static property, synced only when its
    // field changes. (Not on the first sync: nothing animates on appear.)
    // (Not a value held at 0 while the move overshoots below it: see below.)
    if (b.complete && std::isfinite(held))
        if (const std::optional<float> last = motion::valueOf(id);
            !last || (*last != held && !(held == 0.0f && *last < 0.0f && to >= 0.0f)))
            motion::jumpTo(id, held);
    const float v = transition::animateTo(id, spec, to, propertyEpsilon(to));
    if (v == to) return false; // settled: the target itself, not its float
    if (!std::isfinite(v)) {   // a distance or a speed beyond a float's range, near its largest values: no move
        motion::jumpTo(id, to);
        return false;
    }
    lua::pop(state);
    // An overshoot (`outBack`, a spring that rings) doesn't carry a value from >= 0 to a target >= 0 below 0: a
    // spacing, a padding, a size or a radius eased down to a small value would go negative for a few frames, which
    // the element reports or clamps (a `Grid`'s spacing from 100 to 4 by `outBack` reached -5.6). The element holds
    // 0 meanwhile; the move goes on below it and comes back.
    lua::pushnumber(state, static_cast<double>(to >= 0.0f && held >= 0.0f && v < 0.0f ? 0.0f : v));
    return true;
}

/// Replaces the color on top of the stack, the value of animatable color property `p` of b's element, with this
/// frame's color of its transition `spec`: each channel eased on its own (motion::channelId of the property's id), and
/// pushed as an exact {r, g, b, a} table. Returns whether it is still moving. A color the instance holds already is
/// taken at once, like a number (and one it doesn't hold, unset: no color to ease from); so is every color after a
/// theme change (`themeChanged`): the roles all resolve to the new theme's colors at once, and easing them all would
/// fade the whole UI over to it, frame by frame, for no reason.
bool easeColorTop(lua::State* state, Box& b, const TypeInfo::Property& p, const transition::Transitions& t,
                  const transition::Spec& spec, bool themeChanged) {
    const std::optional<Color> resolved = LuaConvert<Color>::tryGet(state, -1); // a role looked up once
    if (!resolved) return false;                                                // reported by the assign
    const Color to = *resolved;
    const std::array<float, 4> target{to.r, to.g, to.b, to.a};
    const ImGuiID id = transition::typedPropId(t.element, p.name);
    std::array<ImGuiID, 4> ids{};
    for (unsigned c = 0; c < 4; ++c)
        ids[c] = motion::channelId(id, c);
    const std::optional<Color> held = p.heldColor(*b.object);
    const auto jump = [&](const std::array<float, 4>& to4) {
        for (std::size_t c = 0; c < 4; ++c)
            motion::jumpTo(ids[c], to4[c]);
    };
    if (!b.complete || themeChanged || !held || *held == to) {
        jump(target);
        return false;
    }
    // From what the instance holds when that isn't what the sync assigned last (see easeTop).
    const std::array<float, 4> from{held->r, held->g, held->b, held->a};
    for (std::size_t c = 0; c < 4; ++c) {
        if (const std::optional<float> last = motion::valueOf(ids[c]); !last || *last != from[c]) {
            jump(from);
            break;
        }
    }
    std::array<float, 4> eased{};
    bool moving = false;
    for (std::size_t c = 0; c < 4; ++c) {
        eased[c] = clampUnit(transition::animateTo(ids[c], spec, target[c], motion::fractionEpsilon));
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
        if (p && p->writable() && !p->animatable)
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
        pushPositionalValue(state, node.index()); // `Gauge { 0.5 }`: a positional value that isn't a child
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
        if (properties[i].writable()) syncProperty(state, node, b, i, t, themeChanged);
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

} // namespace

void syncInstance(lua::State* state, int tbl, Box& b, Sync mode, VisualKeys* keys) {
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

} // namespace imlui::registry_detail
