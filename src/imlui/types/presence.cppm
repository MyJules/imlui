// Enter and exit transitions: the common `enter` and `exit` props of a visual element, the values its visual props
// start from when it appears and move to before it goes.
//
//     Card { visible = function() return s.open end,
//            enter = { opacity = 0, offsetY = 12 }, exit = { opacity = 0, scale = 0.95 },
//            transition = { opacity = 150, offsetY = { spring = true } } }
//
// Each element with an `enter` or `exit` has a State here, by its identity (transition::elementKey: its instance's
// objectId()), from its first frame until its instance dies (Element's destructor calls forget()). Its phase:
//  * New: not seen yet. Its first frame plays its enter (unless `enterOnStart = false` and it is the tree's first
//    frame, see noteTreeFrame()).
//  * Shown: rendered. An enter that plays puts each prop it names at its `enter` value (motion::jumpTo), and from there
//  the
//    prop eases to what it resolves to, by its `transition` entry or defaultSpec(), until it settles.
//  * Exiting: its `visible` went false (exiting()) or its container took it out of its children (leave(), the
//    Lua-side If, Loader and Repeater): it keeps rendering in its slot, without input, while the props `exit` names
//    ease to their `exit` values, and ends the frame after they all settled (or after maxExitSeconds). Shown again
//    meanwhile (visible, or back in its container), it turns around from where its props are.
//  * Hidden: not rendered, the next appearance plays its enter.
// An element that appears together with its nearest ancestor that has an `enter`, while that ancestor's enter plays (or
// is carried by its own ancestor's), doesn't play its own: the ancestor's enter brings it in. The renderer opens an
// EnterScope around the children of each element with an `enter`, so motion() can tell. This holds however both
// appear: a first frame, `visible`, an If, a Loader or a Repeater. (A child that was shown before its parent was hidden
// is still Shown when the parent comes back, so it doesn't play its own either.)
//
// The readers are imlui::shown() (exiting(), on the `visible = false` path only) and imlui::visualProps() (motion(),
// settle()). An element with neither prop pays two raw lookups in exiting(), and none in visualProps() when the
// renderer knows its table holds neither (imlui::visualKeys()): nothing here runs for it.
export module imlui.types.presence;

import std;

import lua;
import imgui;
import imlui.runtime.context_key;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.lua.value;
import imlui.platform.leak_report;
import imlui.runtime.clock;
import imlui.runtime.frame_request;
import imlui.runtime.id_map;
import imlui.types.transition;
import imlui.runtime.animation;
import imlui.diag.cache_registry;

export namespace imlui::presence {

/// The props `enter` and `exit` may name: the visual props, in imlui::VisualProp's order.
inline constexpr std::size_t propCount = 6;
inline constexpr std::array<std::string_view, propCount> propNames{"opacity", "offsetX", "offsetY",
                                                                   "scale",   "scaleX",  "scaleY"};

/// The longest an exit lasts, in seconds, unless one of its tweens is longer (then that, and a little): a spring that
/// rings, or an exit that never settles, ends then, so an exiting element doesn't keep the app rendering.
inline constexpr double maxExitSeconds = 2.0;

/// What the visual props of an element do on this frame because of its `enter` and `exit` (motion()); the reader fills
/// in `reached` and `longest` for settle().
struct Motion {
    std::uint64_t element = 0;           ///< its identity (0: nothing to do)
    std::uint8_t eased = 0;              ///< props eased, set or not: a bit per prop, by propNames' order
    std::uint8_t toExit = 0;             ///< props whose target is their `exit` value
    std::array<float, propCount> exit{}; ///< the `exit` values (offsets in dp)
    bool exiting = false;                ///< it exits: it takes no input
    bool enterScope = false;             ///< it has an `enter`: the renderer opens an EnterScope for its children
    bool entering = false;               ///< it appeared on this frame with an enter playing (its own or an ancestor's)
    std::uint8_t reached = 0;            ///< eased props on their target this frame (the reader sets them)
    float longest = 0.0f;                ///< the longest tween among them, in seconds (the reader sets it)

    [[nodiscard]] bool active() const { return eased != 0 || exiting; }
};

/// The motion of the visual element of `node` on this frame. Moves it into its phase: an appearance plays its enter, a
/// return mid-exit turns around. Called again in the same frame, it answers the same. Two raw lookups and nothing else
/// for an element without `enter` or `exit`.
[[nodiscard]] Motion motion(const luaui::Node& node);
/// Open while the children of an element with an `enter` render (Motion::enterScope), so motion() knows whether the
/// nearest such ancestor is entering on this frame (Motion::entering): an element that appears with it doesn't play
/// its own enter. Closed with its scopes inside when an error unwinds the render.
class EnterScope {
public:
    explicit EnterScope(bool entering);
    ~EnterScope();
    EnterScope(const EnterScope&) = delete;
    EnterScope& operator=(const EnterScope&) = delete;
    EnterScope(EnterScope&&) = delete;
    EnterScope& operator=(EnterScope&&) = delete;

private:
    std::size_t m_depth; ///< the scopes open below this one
};

/// After the props were read with `m`: an exit whose props all reached their `exit` values (or past its time) ends,
/// from the next frame on (a frame is requested for it); an enter whose props all settled stops easing them.
void settle(const Motion& m);

/// For an element whose `visible` is false: whether it still renders, exiting. Starts its exit when it was shown on
/// the last frame and has an `exit`. Two raw lookups for an element without `enter` or `exit`.
[[nodiscard]] bool exiting(const luaui::Node& node);

/// Its container (If, Loader, Repeater) took the element of `node` out of its children: true when it exits (shown on
/// the last frame, with an `exit`), so the container keeps it until gone(); false when it is gone now (its next
/// appearance plays its enter).
bool leave(const luaui::Node& node);
/// Whether an element that leave() kept is gone: its exit ended (or it wasn't rendered since it began). The container
/// asks on every frame it renders, which keeps the element exiting on it, also past its exit's end (a sibling it
/// leaves with still exits), until comeBack().
[[nodiscard]] bool gone(const luaui::Node& node);
/// The element is back in its container's children: an exit under way turns around, and one that ended has the next
/// frame play its enter.
void comeBack(const luaui::Node& node);

/// The renderer calls it on every frame with the state of the tree it renders: the first frame it does is the tree's
/// first (the app's start, a hot reload's new state), where `enterOnStart = false` skips an element's enter. One
/// registry lookup.
void noteTreeFrame(lua::State* state);

/// The element `element` died: its state goes.
void forget(std::uint64_t element);
/// How many elements have a state (tests: it doesn't grow while elements come and go).
[[nodiscard]] std::size_t entries();

/// The spec of a prop that `enter` or `exit` names and `transition` doesn't (nor its `default`): a 200 ms tween.
[[nodiscard]] const transition::Spec& defaultSpec();

} // namespace imlui::presence

module :private;

namespace imlui::presence {

namespace {

enum class Phase : std::uint8_t { New, Shown, Exiting, Hidden };

struct State {
    Phase phase = Phase::New;
    bool away = false;   ///< its container took it out (leave()), until comeBack()
    bool easing = false; ///< an enter or a turnaround under way: `easedMask` is eased until it settles
    std::uint8_t easedMask = 0;
    int rendered = -1;      ///< the last frame its visual props were read (motion())
    int hiddenAt = -1;      ///< the last frame exiting(), or its container (leave(), gone()), kept it rendering
    int doneAt = -1;        ///< the frame its exit ended: it renders on it, and is gone from the next
    int enteredAt = -1;     ///< the frame it appeared with an enter playing (its own or an ancestor's)
    double exitStart = 0.0; ///< clockTime() when its exit began
};

struct Store {
    std::uint64_t context = 0; ///< the key of the ImGui context the states are of (contextKey())
    /// Looked up for every element with an `enter` or `exit` rendered. Each State in a node of its own: a pointer to
    /// one is kept across Lua calls (parse() reads bindings), where a collected element's ~Element may forget() another
    /// one, and an IdMap erase moves its values.
    IdMap<std::unique_ptr<State>> byId;
};
/// Main thread only, like all rendering. Never deleted: ~Element forgets its state here, also from a Lua state closed
/// during static destruction (a host keeping an Engine in static storage).
Store& store() {
    static auto* const s = platform::newUntilExit<Store>(); // never deleted; emptied before the exit leak report
    return *s;
}

/// Its address is the registry key of a state's first rendered frame (noteTreeFrame). Not const: identical const
/// objects may be folded into one address.
char treeFrameKey = 0;

/// The open EnterScopes, innermost last: whether each one's element is entering on this frame. Main thread only.
std::vector<bool> enterScopes;

/// The states of the current context: emptied when the context changed, as their frames are another context's.
IdMap<std::unique_ptr<State>>& states() {
    Store& s = store();
    if (s.context != contextKey()) {
        s.byId.clear();
        s.context = contextKey();
    }
    return s.byId;
}

/// An element's `enter` or `exit` values.
struct Values {
    std::uint8_t mask = 0;
    std::array<float, propCount> v{};
};

/// "Card.enter.width: <why>", reported once (luaui::reportError).
void reportBad(const luaui::Node& node, std::string_view prop, std::string_view path, std::string_view why) {
    std::string msg = node.type();
    msg += '.';
    msg += prop;
    msg += path;
    msg += ": ";
    msg += why;
    luaui::reportError(std::move(msg));
}

/// The largest offset (dp) and scale a value takes, as the visual props clamp them (imlui.types.props).
constexpr double maxOffset = 1e6;
constexpr double maxScale = 1e4;

/// The values of prop `key` (`enter`, `exit`) of `node`: a table of visual prop values (a binding's too). Anything
/// else, a name that isn't a visual prop and a value that isn't a finite number are reported and left out.
Values parse(const luaui::Node& node, const lua::Key& key) {
    Values out;
    lua::State* state = node.state();
    lua::checkstack(state, 4);
    if (node.push(key) != lua::Type::Table) {
        if (lua::type(state, -1) != lua::Type::Nil)
            reportBad(node, key.name(), "",
                      std::string{"a table of visual prop values expected, got "} + lua::typeName(state, -1));
        lua::pop(state);
        return out;
    }
    const int idx = lua::gettop(state);
    lua::pushnil(state);
    while (lua::next(state, idx) != 0) {
        if (lua::type(state, -2) != lua::Type::String) {
            reportBad(node, key.name(), "",
                      std::string{"visual prop names (strings) expected as keys, got "} + lua::typeName(state, -2));
            lua::pop(state);
            continue;
        }
        const std::string name{lua::tostring(state, -2)};
        const auto it = std::ranges::find(propNames, name);
        if (it == propNames.end()) {
            reportBad(node, key.name(), "." + name,
                      "only the visual props (opacity, offsetX, offsetY, scale, scaleX, scaleY) enter and exit");
            lua::pop(state);
            continue;
        }
        const double v = lua::isnumber(state, -1) ? lua::tonumber(state, -1) : std::numeric_limits<double>::quiet_NaN();
        if (!std::isfinite(v)) {
            reportBad(node, key.name(), "." + name,
                      lua::isnumber(state, -1) ? std::string{"a finite number expected"}
                                               : std::string{"number expected, got "} + lua::typeName(state, -1));
            lua::pop(state);
            continue;
        }
        const auto i = static_cast<std::size_t>(it - propNames.begin());
        const bool offset = i == 1 || i == 2;
        const double limit = i == 0 ? 1.0 : offset ? maxOffset : maxScale;
        out.v[i] = static_cast<float>(std::clamp(v, i == 0 ? 0.0 : -limit, limit));
        out.mask = static_cast<std::uint8_t>(out.mask | (1u << i));
        lua::pop(state);
    }
    lua::pop(state);
    return out;
}

/// Whether the `exit` of `node` names a prop to move (a bad one, reported, or an empty one doesn't: the element goes at
/// once, without an inert frame).
bool exitPlays(const luaui::Node& node) { return parse(node, luaui::keys::exit).mask != 0; }

/// Whether `node` has field `key` (raw: the table's own, as every common prop is read).
bool hasRaw(const luaui::Node& node, const lua::Key& key) {
    const bool has = node.pushRaw(key) != lua::Type::Nil;
    lua::pop(node.state());
    return has;
}

/// The state of element `id`, created when it has none.
State& stateFor(std::uint64_t id) {
    std::unique_ptr<State>& st = states()[id];
    if (!st) st = std::make_unique<State>();
    return *st;
}

/// The state of the element of `node`, created when it has none; null outside a frame or without an instance.
State* stateOf(const luaui::Node& node) {
    if (!ImGui::GetCurrentContext()) return nullptr;
    const std::uint64_t id = transition::elementKey(node);
    if (id == 0) return nullptr;
    return &stateFor(id);
}

/// The state of the element of `node` if it has one.
State* findState(const luaui::Node& node) {
    if (!ImGui::GetCurrentContext()) return nullptr;
    const std::uint64_t id = transition::elementKey(node);
    if (id == 0) return nullptr;
    const std::unique_ptr<State>* st = states().find(id);
    return st ? st->get() : nullptr;
}

/// Starts an exit on this frame.
void beginExit(State& st, int frame) {
    st.phase = Phase::Exiting;
    st.exitStart = clockTime();
    st.doneAt = -1;
    st.hiddenAt = frame;
}

/// Whether an exit is over on `frame`: it settled on an earlier frame, or the element wasn't rendered on the last one
/// (culled, its parent hidden: nothing showed it, so nothing waits for it).
bool exitOver(const State& st, int frame) { return (st.doneAt >= 0 && st.doneAt < frame) || st.rendered < frame - 1; }

/// Whether the tree of `state` renders its first frame now.
bool treeStarting(lua::State* state) {
    lua::checkstack(state, 2);
    const bool first = lua::rawgetp(state, lua::registryIndex, &treeFrameKey) == lua::Type::Number &&
                       lua::tointeger(state, -1) == static_cast<lua::Integer>(ImGui::GetFrameCount());
    lua::pop(state);
    return first;
}

/// The bits of `mask`, as indices of propNames.
template <class F>
void forEachBit(std::uint8_t mask, F&& f) {
    for (std::size_t i = 0; i < propCount; ++i)
        if ((mask & (1u << i)) != 0) f(i);
}

} // namespace

Motion motion(const luaui::Node& node) {
    const bool hasEnter = hasRaw(node, luaui::keys::enter);
    const bool hasExit = hasRaw(node, luaui::keys::exit);
    if (!hasEnter && !hasExit) return {};
    const std::uint64_t id = ImGui::GetCurrentContext() ? transition::elementKey(node) : 0;
    if (id == 0) return {};
    State* st = &stateFor(id);
    const int frame = ImGui::GetFrameCount();
    Motion m;
    m.element = id;
    // Taken out by a container that didn't keep it on this frame (it stopped rendering mid-exit): shown elsewhere.
    if (st->phase == Phase::Exiting && st->away && st->hiddenAt != frame) comeBack(node);
    // Exiting while its container or exiting() kept it on this frame; else it is shown, as itself.
    if (st->phase == Phase::Exiting && st->hiddenAt == frame) {
        const Values exit = hasExit ? parse(node, luaui::keys::exit) : Values{};
        m.exiting = true;
        m.toExit = exit.mask;
        m.eased = exit.mask;
        m.exit = exit.v;
    } else if (!st->away) {
        if (st->phase == Phase::Exiting) {
            // Shown again mid-exit: its props turn around from where they are, to what they resolve to.
            st->phase = Phase::Shown;
            st->doneAt = -1;
            st->easing = true;
            st->easedMask = static_cast<std::uint8_t>((hasEnter ? parse(node, luaui::keys::enter).mask : 0) |
                                                      (hasExit ? parse(node, luaui::keys::exit).mask : 0));
        } else if (st->phase != Phase::Shown) {
            // It appears (its first frame, or after it was hidden or gone): its enter plays from the `enter` values.
            const Values enter = hasEnter ? parse(node, luaui::keys::enter) : Values{};
            const Values exit = hasExit ? parse(node, luaui::keys::exit) : Values{};
            // Brought in by the nearest ancestor with an enter, entering now: its own doesn't play.
            const bool carried = !enterScopes.empty() && enterScopes.back();
            bool play = enter.mask != 0 && !carried;
            if (play && st->phase == Phase::New && treeStarting(node.state()) &&
                !node.boolean(luaui::keys::enterOnStart, true))
                play = false;
            if (play || carried) st->enteredAt = frame;
            const std::uint8_t entering = play ? enter.mask : 0;
            // A prop its last exit left at its `exit` value (stored, as its transition keeps it) starts where it
            // resolves to: the enter, or no motion at all, decides how it appears.
            forEachBit(static_cast<std::uint8_t>(exit.mask & ~entering),
                       [&](std::size_t i) { motion::forget(transition::propId(id, propNames[i])); });
            forEachBit(entering,
                       [&](std::size_t i) { motion::jumpTo(transition::propId(id, propNames[i]), enter.v[i]); });
            st->phase = Phase::Shown;
            st->easing = entering != 0;
            st->easedMask = entering;
        }
        if (st->easing) m.eased = st->easedMask;
    }
    m.enterScope = hasEnter;
    m.entering = st->enteredAt == frame;
    st->rendered = frame;
    return m;
}

EnterScope::EnterScope(bool entering) : m_depth{enterScopes.size()} { enterScopes.push_back(entering); }

EnterScope::~EnterScope() {
    if (enterScopes.size() > m_depth) enterScopes.resize(m_depth);
}

void settle(const Motion& m) {
    if (m.element == 0 || !ImGui::GetCurrentContext()) return;
    const std::unique_ptr<State>* found = states().find(m.element);
    if (!found) return;
    State& st = **found;
    if (m.exiting) {
        if (st.doneAt >= 0) return;
        const bool there = (m.reached & m.toExit) == m.toExit;
        const double limit = std::max(maxExitSeconds, static_cast<double>(m.longest) + 0.25);
        if (there || clockTime() - st.exitStart > limit) {
            st.doneAt = ImGui::GetFrameCount();
            requestFrame(); // the frame without it
        }
    } else if (st.easing && (m.reached & st.easedMask) == st.easedMask) {
        st.easing = false;
        // Settled: the store's values go. A prop `transition` doesn't name isn't stepped from here on, so its value
        // would stay as it is now while the prop moves (a drag), and an exit or a turnaround would start from there;
        // without one, they start where the prop is (readVisual's jumpTo). A prop `transition` names starts again at
        // its target, where it is.
        forEachBit(st.easedMask, [&](std::size_t i) { motion::forget(transition::propId(m.element, propNames[i])); });
    }
}

bool exiting(const luaui::Node& node) {
    const bool hasExit = hasRaw(node, luaui::keys::exit);
    if (!hasExit && !hasRaw(node, luaui::keys::enter)) return false;
    State* st = stateOf(node);
    if (!st) return false;
    const int frame = ImGui::GetFrameCount();
    switch (st->phase) {
    case Phase::Shown:
        if (hasExit && st->rendered >= frame - 1 && exitPlays(node)) {
            beginExit(*st, frame);
            return true;
        }
        st->phase = Phase::Hidden;
        return false;
    case Phase::Exiting:
        if (exitOver(*st, frame)) {
            st->phase = Phase::Hidden;
            return false;
        }
        st->hiddenAt = frame;
        return true;
    case Phase::New: st->phase = Phase::Hidden; return false;
    case Phase::Hidden: break;
    }
    return false;
}

bool leave(const luaui::Node& node) {
    const bool hasExit = hasRaw(node, luaui::keys::exit);
    if (!hasExit && !hasRaw(node, luaui::keys::enter)) return false;
    State* st = stateOf(node);
    if (!st) return false;
    const int frame = ImGui::GetFrameCount();
    st->away = true;
    if (st->phase == Phase::Exiting && !exitOver(*st, frame)) { // its `visible` went false already
        st->hiddenAt = frame;
        return true;
    }
    if (st->phase == Phase::Shown && hasExit && st->rendered >= frame - 1 && exitPlays(node)) {
        beginExit(*st, frame);
        return true;
    }
    st->phase = Phase::Hidden;
    return false;
}

bool gone(const luaui::Node& node) {
    State* st = findState(node);
    if (!st || st->phase != Phase::Exiting) return true;
    st->hiddenAt = ImGui::GetFrameCount();
    return exitOver(*st, st->hiddenAt);
}

void comeBack(const luaui::Node& node) {
    State* st = findState(node);
    if (!st) return;
    st->away = false;
    if (st->phase != Phase::Exiting) return;
    // Taken out and back in the same frame: not exiting on it (its props turn around). An exit that ended already
    // (its container hadn't asked gone() yet) is over: it appears again, with its enter.
    st->hiddenAt = -1;
    if (exitOver(*st, ImGui::GetFrameCount())) st->phase = Phase::Hidden;
}

void noteTreeFrame(lua::State* state) {
    if (!ImGui::GetCurrentContext()) return;
    lua::checkstack(state, 2);
    if (lua::rawgetp(state, lua::registryIndex, &treeFrameKey) == lua::Type::Nil) {
        lua::pushinteger(state, static_cast<lua::Integer>(ImGui::GetFrameCount()));
        lua::rawsetp(state, lua::registryIndex, &treeFrameKey);
    }
    lua::pop(state);
}

void forget(std::uint64_t element) {
    if (auto& byId = store().byId; !byId.empty()) byId.erase(element);
}

std::size_t entries() { return store().byId.size(); }

const transition::Spec& defaultSpec() {
    static const transition::Spec spec{.duration = static_cast<float>(transition::defaultDurationMs / 1000.0)};
    return spec;
}

namespace {

// The cache registry (imlui.diag.cache_registry): its size and bound.
const bool registeredStates =
    diag::registerCache("presence.states", diag::Bound::ownedByElement(), [](const diag::CacheContext&) {
        return diag::CacheSize{.entries = entries(), .bytes = store().byId.bytes()};
    });

} // namespace

} // namespace imlui::presence
