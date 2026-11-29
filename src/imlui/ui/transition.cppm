// The common `transition` prop: an element's table of the props that animate to whatever value they resolve to, and
// how (a tween's duration and easing, or a spring).
//
//     Card { width = function() return s.open and 400 or 200 end,
//            transition = { width = 200, opacity = { duration = 150, easing = "outCubic" }, offsetY = { spring = true } } }
//
// The readers of the animatable props ease what they read through transitioned(): the visual props and `width` /
// `height` (imlui.ui.props), and a typed element's float and double properties (the property sync,
// imlui.types.registry). Each value is an md::tween() or md::spring() of the animation store, keyed by propId(): the
// element's identity (its instance's objectId(), not the ImGui ID stack, which the sync runs outside of) hashed with
// the prop's name. The store steps a value once a frame, so the several passes of a layout see one value.
//
// The parsed table is cached per element table for the frame while luaui::changes() stands still, and kept across
// frames while the raw field is the same plain table and nothing ran that may have changed it. So an element costs one
// raw lookup of `transition` a frame, with or without one, and a hash map find for each animatable prop it sets. A
// binding is called once a frame; its new spec applies from the frame that reads it.
export module imlui.ui.transition;

import std;

import lua;
import imgui;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.lua.value;
import imlui.widgets.animation;

export namespace imlui::transition {

/// How a prop moves to a new value: a tween of `duration` seconds along `easing`, or a spring.
struct Spec {
    enum class Kind : std::uint8_t { Tween, Spring };
    Kind kind = Kind::Tween;
    float duration = 0.2f; ///< seconds (a tween)
    md::Easing easing = md::Easing::Standard;
    float stiffness = 170.0f; ///< a spring's, as md::spring() takes them
    float damping = 1.0f;
};

/// A tween's duration when an entry gives none, in milliseconds.
inline constexpr double defaultDurationMs = 200.0;

/// An element's parsed `transition` table.
struct Transitions {
    std::uint64_t element = 0; ///< the element's identity (ScriptObject::objectId())
    /// The props it names, and their specs: none for a prop given `false`.
    std::vector<std::pair<std::string, std::optional<Spec>>> props;
    std::optional<Spec> fallback; ///< `default`: every animatable prop it doesn't name

    /// The spec of prop `name`: its own entry, else `default`; null for none.
    [[nodiscard]] const Spec* find(std::string_view name) const;
};

/// The element's transitions, or null when it has no `transition` (or no instance). Valid until the next frame.
/// A `transition` that isn't a table, or an entry that isn't a number, a table or `false`, an easing that isn't one of
/// md::easingNames, is reported (luaui::reportError, so once) and ignored.
[[nodiscard]] const Transitions* transitionsOf(const luaui::Node& node);

/// transitionsOf() for an element looked up before (its table is in the cache), else null without reading the table:
/// for a reader that only needs to know of an animation already stored (a size that left its fixed values drops it).
[[nodiscard]] const Transitions* knownTransitionsOf(const luaui::Node& node);

/// The id of prop `name` of the element `element` in the animation store.
[[nodiscard]] ImGuiID propId(std::uint64_t element, std::string_view name);

/// `target` eased by spec to this frame's value, for prop `name` of the element of `t`. `epsilon` is a spring's
/// settling distance (md::fractionEpsilon, md::pixelEpsilon).
[[nodiscard]] float animateTo(const Transitions& t, std::string_view name, const Spec& spec, float target,
                              float epsilon);

/// `target` eased for prop `name` when `t` (null: none) has a spec for it; else `target` itself.
[[nodiscard]] float transitioned(const Transitions* t, std::string_view name, float target, float epsilon);

/// How transitionsOf() finds an element's identity: the type registry installs it (the instance is the registry's).
using ElementKeyOf = std::uint64_t (*)(const luaui::Node& node);
void setElementKeyOf(ElementKeyOf keyOf);

/// How many element tables the cache holds (tests: it doesn't grow while elements come and go).
[[nodiscard]] std::size_t cacheEntries();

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
    Transitions transitions;
};

/// Tables are dropped when the cache has grown to twice its size after the last sweep (at least this many).
constexpr std::size_t minSweep = 1024;

struct Cache {
    ImGuiContext* context = nullptr;
    std::unordered_map<const void*, Entry> byTable;
    std::size_t sweepAt = minSweep;
};
Cache cache; // main thread only, like all rendering
ElementKeyOf elementKeyOf = nullptr;

/// "'linear'|'inQuad'|...": the easing names, as a mismatch lists an enum's names.
std::string easingList() {
    std::string names;
    for (const auto& [easing, name] : md::easingNames) {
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

/// The number at `idx` as a duration in seconds from milliseconds, or none (reported) when it isn't a finite number
/// of at least 0.
std::optional<float> durationAt(lua::State* state, int idx, const luaui::Node& node, const std::string& path) {
    const double ms = lua::tonumber(state, idx);
    if (!std::isfinite(ms) || ms < 0.0) {
        reportBad(node, path, "a duration in ms (a finite number >= 0) expected");
        return std::nullopt;
    }
    return luaui::toFloat(ms / 1000.0);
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
    spec.duration = luaui::toFloat(defaultDurationMs / 1000.0);
    bool spring = false;
    bool ok = true;
    // The fields, raw (a spec is a plain table): `duration`, `easing`, `spring`, `stiffness`, `damping`.
    const auto number = [&](const char* field, float& out, bool& seen) {
        const lua::Type t = lua::rawgetfield(state, idx, field);
        if (t == lua::Type::Number) {
            const double v = lua::tonumber(state, -1);
            if (std::isfinite(v) && v >= 0.0) {
                out = luaui::toFloat(v);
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
    float durationMs = 0.0f;
    number("duration", durationMs, hasDuration);
    number("stiffness", spec.stiffness, hasStiffness);
    number("damping", spec.damping, hasDamping);
    if (hasDuration) spec.duration = durationMs / 1000.0f;
    switch (lua::rawgetfield(state, idx, "spring")) {
    case lua::Type::Nil: spring = hasStiffness || hasDamping; break;
    case lua::Type::Boolean: spring = lua::toboolean(state, -1) || hasStiffness || hasDamping; break;
    default:
        reportBad(node, path + ".spring", std::string{"boolean expected, got "} + lua::typeName(state, -1));
        ok = false;
        break;
    }
    lua::pop(state);
    switch (lua::rawgetfield(state, idx, "easing")) {
    case lua::Type::Nil: break;
    case lua::Type::String:
        if (const std::optional<md::Easing> e = md::easingByName(lua::tostring(state, -1))) {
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
    spec.kind = spring ? Spec::Kind::Spring : Spec::Kind::Tween;
    return spec;
}

/// Parses the `transition` table at the stack's top into `out`. A key that isn't a string is reported and skipped.
void parse(lua::State* state, const luaui::Node& node, Transitions& out) {
    out.props.clear();
    out.fallback.reset();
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
        if (name == "default")
            out.fallback = spec;
        else
            out.props.emplace_back(std::move(name), spec);
    }
}

/// Drops the tables not looked up on `frame`: what this frame returned stays valid.
void sweep(int frame) {
    std::erase_if(cache.byTable, [&](const auto& e) { return e.second.frame != frame; });
    cache.sweepAt = std::max(minSweep, cache.byTable.size() * 2);
}

} // namespace

const Spec* Transitions::find(std::string_view name) const {
    for (const auto& [prop, spec] : props)
        if (prop == name) return spec ? &*spec : nullptr;
    return fallback ? &*fallback : nullptr;
}

const Transitions* transitionsOf(const luaui::Node& node) {
    ImGuiContext* context = ImGui::GetCurrentContext();
    if (!context || !elementKeyOf) return nullptr; // outside a frame nothing animates
    lua::State* state = node.state();
    if (cache.context != context) {
        cache.byTable.clear();
        cache.context = context;
        cache.sweepAt = minSweep;
    }
    const int frame = ImGui::GetFrameCount();
    const std::uint64_t changes = luaui::changes();
    const void* table = node.ptr();
    if (const auto it = cache.byTable.find(table); it != cache.byTable.end()) {
        const Entry& e = it->second;
        if (e.frame == frame && e.changes == changes) return e.present ? &e.transitions : nullptr;
    }
    if (cache.byTable.size() >= cache.sweepAt) sweep(frame);
    Entry& e = cache.byTable[table];
    const lua::Type raw = node.pushRaw(luaui::keys::transition);
    if (raw == lua::Type::Nil) { // the common case: remembered as none for the frame, so the next prop reads no field
        lua::pop(state);
        e.frame = frame;
        e.changes = changes;
        e.raw = nullptr;
        e.parsed = e.present = false;
        return nullptr;
    }
    const bool binding = raw == lua::Type::Function || (raw == lua::Type::Table && luaui::isBind(state, -1));
    const void* source = binding ? nullptr : lua::topointer(state, -1);
    // The same plain table, and nothing ran since it was parsed that may have changed it: the parse holds.
    const bool reuse = source && e.raw == source && e.changes == changes && e.frame >= 0;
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

const Transitions* knownTransitionsOf(const luaui::Node& node) {
    if (cache.context != ImGui::GetCurrentContext() || !cache.byTable.contains(node.ptr())) return nullptr;
    return transitionsOf(node);
}

ImGuiID propId(std::uint64_t element, std::string_view name) {
    // The seed folds the 64-bit id in: elements created apart (ids far apart) still seed differently.
    const auto seed = static_cast<ImGuiID>(element ^ (element >> 32)) * 0x9E3779B1u;
    return ImHashStr(name.data(), name.size(), seed);
}

float animateTo(const Transitions& t, std::string_view name, const Spec& spec, float target, float epsilon) {
    const ImGuiID id = propId(t.element, name);
    if (spec.kind == Spec::Kind::Spring) return md::spring(id, target, spec.stiffness, spec.damping, epsilon);
    return md::tween(id, target, spec.duration, spec.easing);
}

float transitioned(const Transitions* t, std::string_view name, float target, float epsilon) {
    if (!t) return target;
    const Spec* spec = t->find(name);
    return spec ? animateTo(*t, name, *spec, target, epsilon) : target;
}

void setElementKeyOf(ElementKeyOf keyOf) { elementKeyOf = keyOf; }

std::size_t cacheEntries() { return cache.byTable.size(); }

} // namespace imlui::transition
