// Shared property readers for element handlers.
//
// `visible`, `width` and `height` are read on every pass a layout makes over its children (a Row: which
// children fill, their sizes, the render; the parent stack's own passes, an intrinsic size its parent asks for), so a
// binding among them is memoized: it runs once a frame, like the property sync (TypeRegistry). The memo is per element
// table and binding, and holds while the ImGui frame and luaui::changes() stand still: a handler, a write-back or a
// script between frames makes the next read run the binding again. A plain value is read directly.
//
// They are also where the common `transition` prop (imlui.types.transition) eases the visual props and `width` /
// `height`: what a reader gets is this frame's eased value, the same on every pass (the animation store steps once a
// frame). And where `enter` and `exit` (imlui.types.presence) act: shown() keeps an element that exits rendering after
// its `visible` went false, and visualProps() starts an enter from the `enter` values and moves an exit to the `exit`
// ones.
//
// The renderer reads the visual props of every visual element on every frame, and most set none of them: it passes
// visualProps() the VisualKeys the type registry keeps by the table's stamp, and fields known to be absent aren't
// looked up.
export module imlui.types.props;

import std;

import lua;
import imgui;
import imlui.runtime.context_key;
import imlui.theme.dpi;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.lua.value;
import imlui.types.presence;
import imlui.types.transition;
import imlui.runtime.animation;
import imlui.diag.cache_registry;

export namespace imlui {

/// Reads a size property in dp and returns pixels: > 0 a fixed size, -1 for `"fill"`, 0 auto. A negative number is
/// reported, and fills. A binding of `width` or `height` runs once a frame (see above). With a `transition` for it,
/// `width` or `height` eases between two fixed sizes; a change to or from fill or auto jumps. At most 1e7 pixels
/// (`math.huge`).
[[nodiscard]] float sizeProp(const luaui::Node& node, const char* key);

/// The element's `visible` (true when unset): whether it renders. A binding runs once a frame (see above). Also true
/// while an element whose `visible` went false plays its `exit` (presence::exiting(): two raw lookups more on the
/// hidden path, for an element without `enter` or `exit`).
[[nodiscard]] bool shown(const luaui::Node& node);

/// How many tables the per-frame memo of shown() and sizeProp() holds (tests: it doesn't grow while elements come and
/// go).
[[nodiscard]] std::size_t propMemoEntries();

/// "Label###id": the visible text may change every frame without changing the ImGui ID.
[[nodiscard]] std::string labelId(std::string_view text, const char* id);

/// Where a stack places each child across its width (a Column's, a Window's `align`), and a Text its line: its Lua
/// names ("start", "center", "end") are in imlui.ui.enum_names.
enum class Align { Start, Center, End };

/// The direction a layout runs in: a RadioGroup's options, a Divider's rule, a KeyHints' hints. Its Lua names
/// ("horizontal", "vertical") are in imlui.ui.enum_names.
enum class Orientation { Horizontal, Vertical };

/// Start -> 0, Center -> 0.5, End -> 1: the share of the free space before the item.
[[nodiscard]] float alignFactor(Align align);

/// A 1-based index prop as an int that is safe to do arithmetic on: values below 1, NaN and -infinity become 0
/// (none), values past the int range (and +infinity) become the largest int.
[[nodiscard]] int indexValue(double index);
[[nodiscard]] int indexValue(int index);

/// A progress fraction for the widgets: clamped to [0, 1], 0 when not finite (`done / total` with total == 0).
[[nodiscard]] float progressFraction(double value);

/// The common visual props of every visual element, which change how it is drawn but not its layout (the
/// renderer's per-element wrapper applies them, imlui.runtime.draw_transform).
enum class VisualProp : std::uint8_t { Opacity, OffsetX, OffsetY, Scale, ScaleX, ScaleY };

/// An element's visual props together, as the renderer applies them.
struct VisualProps {
    float opacity = 1.0f; ///< 0..1, multiplies the alpha of everything the element draws
    float offsetX = 0.0f; ///< dp, moves the drawing right
    float offsetY = 0.0f; ///< dp, moves the drawing down
    float scaleX = 1.0f;  ///< `scale` x `scaleX`, about the element's center
    float scaleY = 1.0f;  ///< `scale` x `scaleY`
    bool exiting = false; ///< it plays its `exit`: it takes no input (the renderer makes it inert)
    /// It has an `enter`: the renderer renders its children in a presence::EnterScope, entering when it appeared on
    /// this frame with an enter playing (its children then don't play their own).
    bool enterScope = false;
    bool entering = false;

    [[nodiscard]] bool fades() const { return opacity != 1.0f; }
    [[nodiscard]] bool moves() const { return offsetX != 0.0f || offsetY != 0.0f || scaleX != 1.0f || scaleY != 1.0f; }
};

/// Which of the fields visualProps() reads an element table holds: a bit per VisualProp (`1 << prop`), and enterKey,
/// exitKey; and pointerKeys, whether it holds one of the fields the renderer's pointer tracking reads after the
/// element's group (`hovered`, `onHoveredChanged`, `pressed`, `onPressedChanged`, `onClicked`, `windowDrag`); and
/// dragKeys, whether it holds one that makes it take part in drag and drop (`dragValue`, `onDropped`); menuKeys,
/// whether it holds a `contextMenu`; focusKeys, whether it asks for focus tracking (`focused`, `onFocusedChanged`).
/// allVisualKeys says "not known": every field is read.
using VisualKeys = std::uint16_t;
inline constexpr VisualKeys enterKey = 1u << 6;
inline constexpr VisualKeys exitKey = 1u << 7;
inline constexpr VisualKeys pointerKeys = 1u << 8;
inline constexpr VisualKeys dragKeys = 1u << 9;
/// Whether it holds a `contextMenu`.
inline constexpr VisualKeys menuKeys = 1u << 10;
/// Whether it holds `focused` or `onFocusedChanged`.
inline constexpr VisualKeys focusKeys = 1u << 11;
/// The keys visualProps() reads (all but pointerKeys and dragKeys).
inline constexpr VisualKeys lookKeys = 0xFF;
inline constexpr VisualKeys allVisualKeys = 0xFFFF;

/// The VisualKeys of the element table at `tbl`, by its own fields (raw lookups, which run no Lua): what visualProps()
/// may skip while the table holds what it holds now (the type registry keeps the answer while the table's stamp
/// stands, see lua::tableStamp). A table with a metatable of its own, a script's whose __index may answer any of them
/// (also from a prototype that changes later, which the table's stamp doesn't see), gets allVisualKeys; a metatable
/// shared by a type's elements holds no properties (luaui::sharedMetaMarker, as Node::pushRaw skips it).
/// `ownClick`: the element's type declares its own `onClicked` (a Button), which then doesn't count for pointerKeys:
/// the renderer leaves it to the type.
[[nodiscard]] VisualKeys visualKeys(lua::State* state, int tbl, bool ownClick = false);

/// The visual props of `node`, and whether it exits. Each, a plain value or a binding, is its default (opacity and the
/// scales 1, the offsets 0) when unset, not a number or not finite; `opacity` clamped to [0, 1], a scale to +-1e4 and an
/// offset to +-1e6 (where the vertices they move stay finite); the offsets in dp; `scale` multiplied into `scaleX` and
/// `scaleY` (the product clamped to +-1e4 again). The one place these props are read: a set one is eased here when the
/// element's `transition` names it (an unset one is its default at once), and one its `enter` or `exit` names, set or
/// not, while that plays (imlui.types.presence). An element with none of them set, and no `enter` or `exit`, costs
/// eight raw lookups (and `transition` isn't read).
[[nodiscard]] VisualProps visualProps(const luaui::Node& node);
/// visualProps() reading only the fields `keys` says the table may hold: the others read as unset, without a lookup.
/// No keys (the common case, known from the table's stamp) cost nothing at all.
[[nodiscard]] VisualProps visualProps(const luaui::Node& node, VisualKeys keys);

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// The memoized props, by their place in a Memo.
enum class Slot : std::uint8_t { Visible, Width, Height };
constexpr std::size_t slotCount = 3;

/// A binding's value on a frame.
struct Memoized {
    const void* source = nullptr; ///< the binding (a function or a bind object) it is the value of
    int frame = -1;
    std::uint64_t changes = 0; ///< luaui::changes() when it ran
    double value = 0.0;
};
using Memo = std::array<Memoized, slotCount>;

/// Tables are dropped when the memo has grown to twice its size after the last sweep (at least this many): a sweep
/// walks it all, so it is amortized over as many new tables.
constexpr std::size_t minSweep = 1024;

/// The largest scale and offset (dp) a visual prop takes: a vertex 1e4 px from the center of an element scaled by 1e4
/// is 1e8 px away, far from a float's limit (a finite 3e38 would put it at infinity).
constexpr double maxVisualScale = 1e4;
constexpr double maxVisualOffset = 1e6;

/// The smallest size an eased `width` or `height` takes (dp): it stays a fixed size.
constexpr float minEasedSize = 0.01f;

struct Memos {
    std::uint64_t context = 0; ///< the key of the ImGui context the memos are of (contextKey())
    std::unordered_map<const void*, Memo> byTable;
    std::size_t sweepAt = minSweep;
};
Memos memos; // main thread only, like all rendering

/// Drops the tables none of whose bindings ran on `frame`.
void sweep(int frame) {
    std::erase_if(memos.byTable, [&](const auto& e) {
        return std::ranges::none_of(e.second, [&](const Memoized& m) { return m.frame == frame; });
    });
    memos.sweepAt = std::max(minSweep, memos.byTable.size() * 2);
}

/// Property `key` of `node` through `convert` (the resolved value on top of the stack, of the type it is given ->
/// the result). A binding's result is memoized in `slot` for the frame while luaui::changes() stands still; outside a
/// frame (no ImGui context) nothing is.
template <class Convert>
double read(const luaui::Node& node, const lua::Key& key, Slot slot, Convert convert) {
    lua::State* state = node.state();
    const lua::Type raw = node.pushRaw(key);
    const std::uint64_t context = contextKey();
    const bool binding = raw == lua::Type::Function || (raw == lua::Type::Table && luaui::isBind(state, -1));
    if (!binding || context == 0) {
        const double v = convert(node.resolveTop());
        lua::pop(state);
        return v;
    }
    if (memos.context != context) {
        memos.byTable.clear();
        memos.context = context;
        memos.sweepAt = minSweep;
    }
    const void* source = lua::topointer(state, -1);
    const void* table = node.ptr();
    const int frame = ImGui::GetFrameCount();
    const std::uint64_t changes = luaui::changes();
    const auto i = static_cast<std::size_t>(slot);
    if (const auto it = memos.byTable.find(table); it != memos.byTable.end()) {
        const Memoized& m = it->second[i];
        if (m.frame == frame && m.changes == changes && m.source == source) {
            lua::pop(state);
            return m.value;
        }
    }
    const double v = convert(node.resolveTop());
    lua::pop(state);
    // A binding that wrote what it reads (counted) gets no memo: the next read runs it again, as the sync would.
    if (luaui::changes() != changes) return v;
    if (memos.byTable.size() >= memos.sweepAt) sweep(frame);
    memos.byTable[table][i] = {source, frame, changes, v};
    return v;
}

double readBoolean(const luaui::Node& node, const lua::Key& key, Slot slot, bool def) {
    lua::State* state = node.state();
    return read(node, key, slot,
                [&](lua::Type t) { return (t == lua::Type::Nil ? def : lua::toboolean(state, -1)) ? 1.0 : 0.0; });
}

/// The size on top of the stack, of type `t`: a number from 0 up, or -1 for "fill". Anything else is reported.
double sizeValue(const luaui::Node& node, std::string_view key, lua::Type t) {
    lua::State* state = node.state();
    if (t == lua::Type::Nil) return 0.0;
    if (t == lua::Type::Number || lua::isnumber(state, -1)) {
        const double v = lua::tonumber(state, -1);
        if (!(v < 0.0)) return v;
        luaui::reportError(std::format("{}.{}: {} is not a size. Use \"fill\" for all the space that's left.", node.type(),
                                       key, v));
        return -1.0;
    }
    if (t == lua::Type::String) {
        const std::string_view name = lua::tostring(state, -1);
        if (name == "fill") return -1.0;
        luaui::reportError(std::format("{}.{}: a number or \"fill\" expected, got \"{}\"", node.type(), key, name));
    } else {
        luaui::reportError(
            std::format("{}.{}: a number or \"fill\" expected, got {}", node.type(), key, lua::typeName(state, -1)));
    }
    return 0.0;
}

float readSize(const luaui::Node& node, const lua::Key& key, Slot slot) {
    return luaui::toFloat(read(node, key, slot, [&](lua::Type t) { return sizeValue(node, key.name(), t); }));
}

/// An element's transitions, looked up on the first prop that needs them.
class Lookup {
public:
    explicit Lookup(const luaui::Node& node) : m_node{node} {}
    [[nodiscard]] const transition::Transitions* get() {
        if (!m_looked) m_transitions = transition::transitionsOf(m_node);
        m_looked = true;
        return m_transitions;
    }

private:
    const luaui::Node& m_node;
    const transition::Transitions* m_transitions = nullptr;
    bool m_looked = false;
};

/// The spec that moves prop `name` while `enter` or `exit` names it: its `transition` entry (none for `false`), else
/// the table's `default` (none for `default = false`), else presence::defaultSpec().
const transition::Spec* presenceSpec(const transition::Transitions* t, std::string_view name) {
    if (t && (t->names(name) || t->fallbackGiven)) return t->find(name);
    return &presence::defaultSpec();
}

/// One visual prop of `node`, as visualProps() reads it, with the element's transitions looked up (once) through
/// `transitions`, and its `enter` / `exit` motion `motion` (which it notes what it reached in).
float readVisual(const luaui::Node& node, VisualProp prop, Lookup& transitions, presence::Motion& motion,
                 VisualKeys keys) {
    const lua::Key* key = &luaui::keys::opacity;
    switch (prop) {
    case VisualProp::Opacity: break;
    case VisualProp::OffsetX: key = &luaui::keys::offsetX; break;
    case VisualProp::OffsetY: key = &luaui::keys::offsetY; break;
    case VisualProp::Scale: key = &luaui::keys::scale; break;
    case VisualProp::ScaleX: key = &luaui::keys::scaleX; break;
    case VisualProp::ScaleY: key = &luaui::keys::scaleY; break;
    }
    const bool offset = prop == VisualProp::OffsetX || prop == VisualProp::OffsetY;
    const float def = offset ? 0.0f : 1.0f;
    const auto index = static_cast<std::size_t>(prop);
    const auto bit = static_cast<std::uint8_t>(1u << index);
    const bool moved = (motion.eased & bit) != 0; // its enter or exit plays
    lua::State* state = node.state();
    float target = def;
    const bool held = (keys & bit) != 0; // the table may hold it (else it is known to be unset: no lookup)
    if (!held || node.pushRaw(*key) == lua::Type::Nil) { // the common case: no binding to resolve
        if (held) lua::pop(state);
        if (!moved) return def;
    } else {
        const lua::Type t = node.resolveTop();
        double v = static_cast<double>(def);
        if (t == lua::Type::Number || lua::isnumber(state, -1)) v = lua::tonumber(state, -1);
        lua::pop(state);
        if (std::isfinite(v)) {
            const double limit = prop == VisualProp::Opacity ? 1.0 : offset ? maxVisualOffset : maxVisualScale;
            target = static_cast<float>(std::clamp(v, prop == VisualProp::Opacity ? 0.0 : -limit, limit));
        }
    }
    const float epsilon = offset ? motion::pixelEpsilon : motion::fractionEpsilon;
    float eased = target;
    if (moved) {
        const float goal = (motion.toExit & bit) != 0 ? motion.exit[index] : target;
        eased = goal;
        if (const transition::Spec* spec = presenceSpec(transitions.get(), key->name())) {
            const ImGuiID id = transition::propId(motion.element, key->name());
            // An exit starts where the prop is, also when the store dropped its value (it wasn't eased lately).
            if (!motion::hasValue(id)) motion::jumpTo(id, target);
            eased = transition::animateTo(id, *spec, goal, epsilon);
            if (spec->kind == transition::Spec::Kind::Tween) motion.longest = std::max(motion.longest, spec->duration);
        }
        if (eased == goal) motion.reached = static_cast<std::uint8_t>(motion.reached | bit);
    } else {
        eased = transition::transitioned(transitions.get(), key->name(), target, epsilon);
    }
    return prop == VisualProp::Opacity ? std::clamp(eased, 0.0f, 1.0f) : eased; // (an easing that overshoots)
}

/// The largest size in pixels: ImGui casts positions to int, which is undefined for an infinite size (or a few absurd
/// ones stacked).
constexpr float maxSizePixels = 1e7f;

/// A `width` or `height` of `v` (dp, or the fill and auto values), eased by the element's transition for it when it
/// is a fixed size. Any other value is taken at once and drops the animation, so the next fixed size starts there:
/// fill and auto have no size to ease from (transition::dropSize reads the table only for an element that eased a
/// size before).
float easedSize(const luaui::Node& node, std::string_view name, float v) {
    if (v > 0.0f) {
        const float target = std::min(v, maxSizePixels / dp(1.0f)); // an infinite target can't be eased to
        const float eased = transition::transitionedSize(node, name, target);
        return eased == target ? v : std::max(eased, minEasedSize); // an overshoot below 0 would read as auto or fill
    }
    transition::dropSize(node, name);
    return v;
}

} // namespace

bool shown(const luaui::Node& node) {
    if (readBoolean(node, luaui::keys::visible, Slot::Visible, true) != 0.0) return true;
    return presence::exiting(node);
}

std::size_t propMemoEntries() { return memos.byTable.size(); }

float sizeProp(const luaui::Node& node, const char* key) {
    float v = 0.0f;
    // `width` and `height` are read for every child a layout places, every frame: through their lua::Keys, and a
    // binding once a frame.
    if (std::strcmp(key, "width") == 0) {
        v = easedSize(node, "width", readSize(node, luaui::keys::width, Slot::Width));
    } else if (std::strcmp(key, "height") == 0) {
        v = easedSize(node, "height", readSize(node, luaui::keys::height, Slot::Height));
    } else {
        v = luaui::toFloat(sizeValue(node, key, node.push(key)));
        lua::pop(node.state());
    }
    return v > 0 ? std::min(dp(v), maxSizePixels) : v;
}

std::string labelId(std::string_view text, const char* id) {
    std::string s{text};
    s += "###";
    s += id;
    return s;
}

float alignFactor(Align align) {
    switch (align) {
    case Align::Center: return 0.5f;
    case Align::End: return 1.0f;
    case Align::Start: break;
    }
    return 0.0f;
}

int indexValue(double index) {
    if (!(index >= 1.0)) return 0; // also NaN
    if (index >= static_cast<double>(std::numeric_limits<int>::max())) return std::numeric_limits<int>::max();
    return static_cast<int>(index);
}

int indexValue(int index) { return std::max(index, 0); }

float progressFraction(double value) {
    if (!std::isfinite(value)) return 0.0f;
    return static_cast<float>(std::clamp(value, 0.0, 1.0));
}

VisualKeys visualKeys(lua::State* state, int tbl, bool ownClick) {
    tbl = lua::absindex(state, tbl);
    lua::checkstack(state, 2);
    if (lua::getmetatable(state, tbl) != 0) {
        const bool shared = lua::rawget(state, -1, luaui::keys::sharedMeta) != lua::Type::Nil;
        lua::pop(state, 2);
        if (!shared) return allVisualKeys; // its own __index may answer any of them
    }
    constexpr std::array<const lua::Key*, 8> fields{&luaui::keys::opacity, &luaui::keys::offsetX, &luaui::keys::offsetY,
                                                    &luaui::keys::scale,   &luaui::keys::scaleX,  &luaui::keys::scaleY,
                                                    &luaui::keys::enter,   &luaui::keys::exit};
    if (lua::rawget(state, tbl, luaui::keys::fillWidth) != lua::Type::Nil)
        luaui::reportError(std::format("{}.fillWidth is gone: use width = \"fill\"", luaui::Node{state, tbl}.type()));
    lua::pop(state);
    VisualKeys keys = 0;
    for (std::size_t i = 0; i < fields.size(); ++i) {
        if (lua::rawget(state, tbl, *fields[i]) != lua::Type::Nil) keys = static_cast<VisualKeys>(keys | (1u << i));
        lua::pop(state);
    }
    constexpr std::array<const lua::Key*, 6> pointer{&luaui::keys::hovered,   &luaui::keys::onHoveredChanged,
                                                     &luaui::keys::pressed,   &luaui::keys::onPressedChanged,
                                                     &luaui::keys::onClicked, &luaui::keys::windowDrag};
    for (const lua::Key* field : pointer) {
        if (ownClick && field == &luaui::keys::onClicked) continue;
        const bool held = lua::rawget(state, tbl, *field) != lua::Type::Nil;
        lua::pop(state);
        if (!held) continue;
        keys = static_cast<VisualKeys>(keys | pointerKeys);
        break;
    }
    constexpr std::array<const lua::Key*, 2> drag{&luaui::keys::dragValue, &luaui::keys::onDropped};
    for (const lua::Key* field : drag) {
        if (lua::rawget(state, tbl, *field) != lua::Type::Nil) keys = static_cast<VisualKeys>(keys | dragKeys);
        lua::pop(state);
    }
    if (lua::rawget(state, tbl, luaui::keys::contextMenu) != lua::Type::Nil)
        keys = static_cast<VisualKeys>(keys | menuKeys);
    lua::pop(state);
    for (const lua::Key* field : {&luaui::keys::focused, &luaui::keys::onFocusedChanged}) {
        if (lua::rawget(state, tbl, *field) != lua::Type::Nil) keys = static_cast<VisualKeys>(keys | focusKeys);
        lua::pop(state);
    }
    return keys;
}

VisualProps visualProps(const luaui::Node& node) { return visualProps(node, allVisualKeys); }

VisualProps visualProps(const luaui::Node& node, VisualKeys keys) {
    if ((keys & lookKeys) == 0) return {}; // none of them: the defaults, nothing read
    Lookup transitions{node};              // `transition` read once for the six, and only if one is set or moved
    // Neither `enter` nor `exit`: presence::motion() would find nothing to do.
    presence::Motion motion = (keys & (enterKey | exitKey)) != 0 ? presence::motion(node) : presence::Motion{};
    const float scale = readVisual(node, VisualProp::Scale, transitions, motion, keys);
    const auto scaled = [&](VisualProp prop) {
        constexpr auto limit = static_cast<float>(maxVisualScale);
        return std::clamp(scale * readVisual(node, prop, transitions, motion, keys), -limit, limit);
    };
    VisualProps look;
    look.opacity = readVisual(node, VisualProp::Opacity, transitions, motion, keys);
    look.offsetX = readVisual(node, VisualProp::OffsetX, transitions, motion, keys);
    look.offsetY = readVisual(node, VisualProp::OffsetY, transitions, motion, keys);
    look.scaleX = scaled(VisualProp::ScaleX);
    look.scaleY = scaled(VisualProp::ScaleY);
    look.exiting = motion.exiting;
    look.enterScope = motion.enterScope;
    look.entering = motion.entering;
    if (motion.active()) presence::settle(motion);
    return look;
}

namespace {

// The cache registry (imlui.diag.cache_registry): its size and bound.
const bool registeredMemos =
    diag::registerCache("props.memos", diag::Bound::swept(minSweep),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = memos.byTable.size()}; });

} // namespace

} // namespace imlui
