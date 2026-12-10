// The common `transition` prop: an element's table of the props that animate to whatever value they resolve to, and
// how (a tween's duration and easing, or a spring).
//
//     Card { width = function() return s.open and 400 or 200 end,
//            transition = { width = 200, opacity = { duration = 150, easing = "outCubic" }, offsetY = { spring = true }
//            } }
//
// The readers of the animatable props ease what they read through transitioned(): the visual props and `width` /
// `height` (imlui.types.props), and a typed element's float, double and color properties (the property sync,
// imlui.types.registry: a color channel by channel). Each value is an motion::tween() or motion::spring() of the
// animation store, keyed by propId(): the element's identity (its instance's objectId(), not the ImGui ID stack, which
// the sync runs outside of) hashed with the prop's name. The store steps a value once a frame, so the several passes of
// a layout see one value. A declared property is keyed by typedPropId(), apart from the common prop of the same name:
// Window declares a `width` that the sync eases, and the layout reads the table's `width` through sizeProp() too, which
// drops its animation under `fillWidth`; on one id the two readers reset and contested each other's value.
//
// The parsed table is cached per element table for the frame while luaui::changes() stands still, and kept across
// frames while the raw field is the same plain table and nothing ran that may have changed it. An element without a
// `transition` costs one raw lookup of it per read, and has no entry in the cache; one with it a hash map find more. A
// binding is called once a frame; its new spec applies from the frame that reads it. dropSize(), which every auto or
// fill size read calls, costs nothing while no element has eased a size.
export module imlui.types.transition;

import std;

import lua;
import imgui;
import imlui.runtime.context_key;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.lua.value;
import imlui.runtime.animation;
import imlui.diag.cache_registry;

export namespace imlui::transition {

/// How a prop moves to a new value: a tween of `duration` seconds along `easing`, or a spring.
struct Spec {
    enum class Kind : std::uint8_t { Tween, Spring };
    Kind kind = Kind::Tween;
    float duration = 0.2f; ///< seconds (a tween)
    motion::Easing easing = motion::Easing::Standard;
    float stiffness = 170.0f; ///< a spring's, as motion::spring() takes them
    float damping = 1.0f;
};

/// A tween's duration when an entry gives none, in milliseconds.
inline constexpr double defaultDurationMs = 200.0;
/// The longest tween: a longer duration is cut to it (a duration of 1e12 ms would stand still and ask for frames for
/// as long as the app runs).
inline constexpr double maxDurationMs = 60000.0;

/// An element's parsed `transition` table.
struct Transitions {
    std::uint64_t element = 0; ///< the element's identity (ScriptObject::objectId())
    /// The props it names, and their specs: none for a prop given `false`.
    std::vector<std::pair<std::string, std::optional<Spec>>> props;
    std::optional<Spec> fallback; ///< `default`: every animatable prop it doesn't name
    bool fallbackGiven = false;   ///< it has a `default` (a spec, or `false`: none for the props it doesn't name)

    /// The spec of prop `name`: its own entry, else `default`; null for none.
    [[nodiscard]] const Spec* find(std::string_view name) const;
    /// Whether the table has an entry of its own for prop `name` (a spec or `false`), not only `default`.
    [[nodiscard]] bool names(std::string_view name) const;
};

/// The element's transitions, or null when it has no `transition` (or no instance). Valid until the next frame.
/// A `transition` that isn't a table, or an entry that isn't a number, a table or `false`, an easing that isn't one of
/// motion::easingNames, is reported (luaui::reportError, so once) and ignored; so is a spring's `duration`, and a
/// duration over maxDurationMs is cut to it.
[[nodiscard]] const Transitions* transitionsOf(const luaui::Node& node);

/// The id of common prop `name` (a visual prop, `width` / `height`) of the element `element` in the animation store.
[[nodiscard]] ImGuiID propId(std::uint64_t element, std::string_view name);
/// The id of declared property `name` of the element `element`: apart from propId() of the same name.
[[nodiscard]] ImGuiID typedPropId(std::uint64_t element, std::string_view name);

/// `target` eased by `spec` to this frame's value, for the value `id` of the store. `epsilon` is the settling distance
/// (motion::fractionEpsilon, motion::pixelEpsilon).
[[nodiscard]] float animateTo(ImGuiID id, const Spec& spec, float target, float epsilon);

/// `target` eased for common prop `name` when `t` (null: none) has a spec for it; else `target` itself.
[[nodiscard]] float transitioned(const Transitions* t, std::string_view name, float target, float epsilon);

/// Size `name` (`width`, `height`) of the element of `node`, a fixed size `v` in dp, eased by its transition for it;
/// `v` itself without one.
[[nodiscard]] float transitionedSize(const luaui::Node& node, std::string_view name, float v);
/// Drops the animation of size `name` of the element of `node`: it has no fixed size now (fill, fill-minus, auto), so
/// the next fixed one starts there. Reads the table only when an animation of its sizes may be stored (it eased a fixed
/// size before): the cache keeps such a table's entry through its sweeps until the size went back to fill or the
/// store dropped the animation, so the drop never misses one.
void dropSize(const luaui::Node& node, std::string_view name);

/// How transitionsOf() finds an element's identity: the type registry installs it (the instance is the registry's).
using ElementKeyOf = std::uint64_t (*)(const luaui::Node& node);
void setElementKeyOf(ElementKeyOf keyOf);
/// The identity of the element of `node` through that hook: 0 without an instance, or before the hook is installed.
[[nodiscard]] std::uint64_t elementKey(const luaui::Node& node);

/// How many element tables the cache holds (tests: it doesn't grow while elements come and go).
[[nodiscard]] std::size_t cacheEntries();
/// For tests: the cache sweeps once it holds `entries` tables (0: the default, 1024), from its next lookup on.
void setMinSweepForTesting(std::size_t entries);

} // namespace imlui::transition

module :private;

namespace imlui::transition {

namespace {

/// One element table's transitions, as last read.
struct Entry {
    int frame = -1;            ///< the frame they were looked up in
    std::uint64_t changes = 0; ///< luaui::changes() then
    const void* raw = nullptr; ///< the plain table they were parsed from (null: a binding's, parsed again each frame)
    bool parsed = false;       ///< `transition` was a table, parsed into `transitions`
    bool present = false;      ///< parsed, and the element has an identity
    bool sized = false;        ///< a size of transitions.element was eased: the store may hold its animation
    Transitions transitions;
};

/// Tables are dropped when the cache has grown to twice its size after the last sweep (at least this many).
constexpr std::size_t defaultMinSweep = 1024;

struct Cache {
    std::uint64_t context = 0; ///< the key of the ImGui context the tables are of (contextKey())
    std::unordered_map<const void*, Entry> byTable;
    std::size_t sized = 0;                  ///< entries with `sized` set: none, and dropSize() has nothing to look for
    std::size_t minSweep = defaultMinSweep; ///< setMinSweepForTesting()
    std::size_t sweepAt = defaultMinSweep;
};
Cache cache; // main thread only, like all rendering
ElementKeyOf elementKeyOf = nullptr;

/// "'linear'|'inQuad'|...": the easing names, as a mismatch lists an enum's names.
std::string easingList() {
    std::string names;
    for (const auto& [easing, name] : motion::easingNames) {
        if (!names.empty()) names += '|';
        names += '\'';
        names += name;
        names += '\'';
    }
    return names;
}

/// Reports a bad entry: "Card.transition.opacity: <why>".
void reportBad(const luaui::Node& node, std::string_view path, std::string_view why) {
    std::string msg = node.type();
    msg += ".transition";
    msg += path;
    msg += ": ";
    msg += why;
    luaui::reportError(std::move(msg));
}

/// A duration of `ms` milliseconds in seconds, cut to maxDurationMs.
float seconds(double ms) { return luaui::toFloat(std::min(ms, maxDurationMs) / 1000.0); }

/// The number at `idx` as a duration in seconds from milliseconds, or none (reported) when it isn't a finite number
/// of at least 0.
std::optional<float> durationAt(lua::State* state, int idx, const luaui::Node& node, const std::string& path) {
    const double ms = lua::tonumber(state, idx);
    if (!std::isfinite(ms) || ms < 0.0) {
        reportBad(node, path, "a duration in ms (a finite number >= 0) expected");
        return std::nullopt;
    }
    return seconds(ms);
}

/// The entry at the stack's top (a number, a spec table, `false`), for prop path `path`. nullopt: no transition (for
/// `false`, and for a bad entry, which is reported).
std::optional<Spec> parseEntry(lua::State* state, const luaui::Node& node, const std::string& path) {
    const int idx = lua::gettop(state);
    Spec spec;
    switch (lua::type(state, idx)) {
    case lua::Type::Number: {
        const std::optional<float> d = durationAt(state, idx, node, path);
        if (!d) return std::nullopt;
        spec.duration = *d;
        return spec;
    }
    case lua::Type::Boolean:
        if (!lua::toboolean(state, idx)) return std::nullopt;
        reportBad(node, path, "a duration in ms, a spec table or false expected, got true");
        return std::nullopt;
    case lua::Type::Table: break;
    default:
        reportBad(node, path,
                  std::string{"a duration in ms, a spec table or false expected, got "} + lua::typeName(state, idx));
        return std::nullopt;
    }
    spec.duration = seconds(defaultDurationMs);
    bool spring = false;
    bool ok = true;
    // The fields, raw (a spec is a plain table): `duration`, `easing`, `spring`, `stiffness`, `damping`.
    const auto number = [&](const char* field, double& out, bool& seen) {
        const lua::Type t = lua::rawgetfield(state, idx, field);
        if (t == lua::Type::Number) {
            const double v = lua::tonumber(state, -1);
            if (std::isfinite(v) && v >= 0.0) {
                out = v;
                seen = true;
            } else {
                reportBad(node, path + "." + field, "a finite number >= 0 expected");
                ok = false;
            }
        } else if (t != lua::Type::Nil) {
            reportBad(node, path + "." + field, std::string{"number expected, got "} + lua::typeName(state, -1));
            ok = false;
        }
        lua::pop(state);
    };
    bool hasDuration = false, hasStiffness = false, hasDamping = false;
    double durationMs = 0.0, stiffness = 0.0, damping = 0.0;
    number("duration", durationMs, hasDuration);
    number("stiffness", stiffness, hasStiffness);
    number("damping", damping, hasDamping);
    if (hasDuration) spec.duration = seconds(durationMs);
    if (hasStiffness) spec.stiffness = luaui::toFloat(stiffness);
    if (hasDamping) spec.damping = luaui::toFloat(damping);
    // `spring = false` wins: a tween, whatever else the entry gives. Unset, a stiffness or damping makes it a spring.
    switch (lua::rawgetfield(state, idx, "spring")) {
    case lua::Type::Nil: spring = hasStiffness || hasDamping; break;
    case lua::Type::Boolean: spring = lua::toboolean(state, -1); break;
    default:
        reportBad(node, path + ".spring", std::string{"boolean expected, got "} + lua::typeName(state, -1));
        ok = false;
        break;
    }
    lua::pop(state);
    switch (lua::rawgetfield(state, idx, "easing")) {
    case lua::Type::Nil: break;
    case lua::Type::String:
        if (const std::optional<motion::Easing> e = motion::easingByName(lua::tostring(state, -1))) {
            spec.easing = *e;
        } else {
            reportBad(node, path + ".easing",
                      "Easing (" + easingList() + ") expected, got string \"" + std::string{lua::tostring(state, -1)} +
                          "\"");
            ok = false;
        }
        break;
    default:
        reportBad(node, path + ".easing",
                  "Easing (" + easingList() + ") expected, got " + std::string{lua::typeName(state, -1)});
        ok = false;
        break;
    }
    lua::pop(state);
    if (!ok) return std::nullopt;
    // Reported, but the spring still runs: the entry is otherwise sound.
    if (spring && hasDuration)
        reportBad(node, path + ".duration",
                  "a spring has no duration (its stiffness and damping set its pace); ignored. Give `spring = false` "
                  "for a tween");
    spec.kind = spring ? Spec::Kind::Spring : Spec::Kind::Tween;
    return spec;
}

/// Parses the `transition` table at the stack's top into `out`. A key that isn't a string is reported and skipped.
void parse(lua::State* state, const luaui::Node& node, Transitions& out) {
    out.props.clear();
    out.fallback.reset();
    out.fallbackGiven = false;
    const int idx = lua::gettop(state);
    lua::checkstack(state, 4);
    lua::pushnil(state);
    while (lua::next(state, idx) != 0) {
        if (lua::type(state, -2) != lua::Type::String) {
            reportBad(node, "", std::string{"prop names (strings) expected as keys, got "} + lua::typeName(state, -2));
            lua::pop(state);
            continue;
        }
        std::string name{lua::tostring(state, -2)};
        std::optional<Spec> spec = parseEntry(state, node, "." + name);
        lua::pop(state);
        if (name == "default") {
            out.fallback = spec;
            out.fallbackGiven = true;
        } else {
            out.props.emplace_back(std::move(name), spec);
        }
    }
}

/// Whether the store holds an animation of a size of `element`.
bool sizeAnimated(std::uint64_t element) {
    return motion::hasValue(propId(element, "width")) || motion::hasValue(propId(element, "height"));
}

/// Sets e.sized, keeping cache.sized.
void setSized(Entry& e, bool sized) {
    if (e.sized == sized) return;
    e.sized = sized;
    if (sized)
        ++cache.sized;
    else
        --cache.sized;
}

/// Empties the cache (another context).
void clearCache(std::uint64_t context) {
    cache.byTable.clear();
    cache.sized = 0;
    cache.context = context;
    cache.sweepAt = cache.minSweep;
}

/// Drops the tables not looked up on `frame`: what this frame returned stays valid. A table whose element eased a size
/// stays while the store holds that animation: dropSize() must find it when the size goes to fill.
void sweep(int frame) {
    std::erase_if(cache.byTable, [&](const auto& e) {
        const Entry& entry = e.second;
        const bool drop = entry.frame != frame && !(entry.sized && sizeAnimated(entry.transitions.element));
        if (drop && entry.sized) --cache.sized;
        return drop;
    });
    cache.sweepAt = std::max(cache.minSweep, cache.byTable.size() * 2);
}

} // namespace

const Spec* Transitions::find(std::string_view name) const {
    for (const auto& [prop, spec] : props)
        if (prop == name) return spec ? &*spec : nullptr;
    return fallback ? &*fallback : nullptr;
}

bool Transitions::names(std::string_view name) const {
    return std::ranges::any_of(props, [&](const auto& p) { return p.first == name; });
}

const Transitions* transitionsOf(const luaui::Node& node) {
    if (!ImGui::GetCurrentContext() || !elementKeyOf) return nullptr; // outside a frame nothing animates
    lua::State* state = node.state();
    const int frame = ImGui::GetFrameCount();
    if (const std::uint64_t context = contextKey(); cache.context != context) clearCache(context);
    // The common case: no `transition`, one raw lookup, and no entry in the cache (a find costs more than the lookup).
    const lua::Type raw = node.pushRaw(luaui::keys::transition);
    if (raw == lua::Type::Nil) {
        lua::pop(state);
        return nullptr;
    }
    const std::uint64_t changes = luaui::changes();
    const void* table = node.ptr();
    if (const auto it = cache.byTable.find(table); it != cache.byTable.end()) {
        const Entry& e = it->second;
        if (e.frame == frame && e.changes == changes) {
            lua::pop(state);
            return e.present ? &e.transitions : nullptr;
        }
    }
    if (cache.byTable.size() >= cache.sweepAt) sweep(frame);
    Entry& e = cache.byTable[table];
    // Looked up on this frame from here on: a binding that resolveTop() calls below may look up another element's
    // transitions (a method call syncs it), and the sweep that lookup may run must not drop this entry from under `e`.
    // (An insert keeps it where it is: the map's nodes don't move.)
    const bool fresh = e.frame < 0;
    e.frame = frame;
    const bool binding = raw == lua::Type::Function || (raw == lua::Type::Table && luaui::isBind(state, -1));
    const void* source = binding ? nullptr : lua::topointer(state, -1);
    // The same plain table, and nothing ran since it was parsed that may have changed it: the parse holds.
    const bool reuse = source && e.raw == source && e.changes == changes && !fresh;
    if (!reuse) {
        const lua::Type t = node.resolveTop();
        e.parsed = t == lua::Type::Table;
        if (e.parsed) {
            parse(state, node, e.transitions);
        } else if (t != lua::Type::Nil) {
            reportBad(node, "", std::string{"table expected, got "} + lua::typeName(state, -1));
        }
    }
    lua::pop(state);
    // Again each frame: the table may be a new element's at a collected one's address.
    e.transitions.element = elementKeyOf(node);
    e.present = e.parsed && e.transitions.element != 0;
    e.frame = frame;
    e.changes = luaui::changes(); // a binding that wrote (counted): looked up again by the next read
    e.raw = source;
    return e.present ? &e.transitions : nullptr;
}

namespace {

/// The seed of an element's ids: it folds the 64-bit id in, so elements created apart (ids far apart) still seed
/// differently.
ImGuiID elementSeed(std::uint64_t element) { return static_cast<ImGuiID>(element ^ (element >> 32)) * 0x9E3779B1u; }

} // namespace

ImGuiID propId(std::uint64_t element, std::string_view name) {
    return ImHashStr(name.data(), name.size(), elementSeed(element));
}

ImGuiID typedPropId(std::uint64_t element, std::string_view name) {
    // Another seed for the declared properties: a distinct prefix hashed in first.
    constexpr std::string_view prefix = "property.";
    return ImHashStr(name.data(), name.size(), ImHashStr(prefix.data(), prefix.size(), elementSeed(element)));
}

float animateTo(ImGuiID id, const Spec& spec, float target, float epsilon) {
    if (spec.kind == Spec::Kind::Spring) return motion::spring(id, target, spec.stiffness, spec.damping, epsilon);
    return motion::tween(id, target, spec.duration, spec.easing);
}

float transitioned(const Transitions* t, std::string_view name, float target, float epsilon) {
    if (!t) return target;
    const Spec* spec = t->find(name);
    return spec ? animateTo(propId(t->element, name), *spec, target, epsilon) : target;
}

float transitionedSize(const luaui::Node& node, std::string_view name, float v) {
    const Transitions* t = transitionsOf(node);
    const Spec* spec = t ? t->find(name) : nullptr;
    if (!spec) return v;
    setSized(cache.byTable[node.ptr()], true); // (transitionsOf() put it there)
    return animateTo(propId(t->element, name), *spec, v, motion::pixelEpsilon);
}

void dropSize(const luaui::Node& node, std::string_view name) {
    if (cache.sized == 0 || cache.context != contextKey()) return; // no element eased a size
    const auto it = cache.byTable.find(node.ptr());
    if (it == cache.byTable.end() || !it->second.sized) return; // never eased a size: nothing stored to drop
    const std::uint64_t before = it->second.transitions.element;
    motion::forget(propId(before, name));
    // Looked up again: the table may be another element's now (a collected one's address), with an animation of its
    // own. (transitionsOf() may sweep, so `it` isn't used after it.)
    const Transitions* t = transitionsOf(node);
    if (t && t->element != before) motion::forget(propId(t->element, name));
    Entry& e = cache.byTable[node.ptr()];
    setSized(e, sizeAnimated(e.transitions.element));
}

void setElementKeyOf(ElementKeyOf keyOf) { elementKeyOf = keyOf; }

std::uint64_t elementKey(const luaui::Node& node) { return elementKeyOf ? elementKeyOf(node) : 0; }

std::size_t cacheEntries() { return cache.byTable.size(); }

void setMinSweepForTesting(std::size_t entries) {
    cache.minSweep = entries > 0 ? entries : defaultMinSweep;
    cache.sweepAt = cache.minSweep;
}

namespace {

// The cache registry (imlui.diag.cache_registry): its size and bound.
const bool registeredCache =
    diag::registerCache("transition.tables", diag::Bound::swept(defaultMinSweep),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = cacheEntries()}; });

} // namespace

} // namespace imlui::transition
