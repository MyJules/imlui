// Touch-driven scrolling: which scroll views a touch drag belongs to, the fling after it, the overscroll at a view's
// ends, and which view a two-finger pinch zooms.
//
// ImGui tells touch from mouse (io.MouseSource) but scrolls only with the wheel and the scrollbars. A finger pressed
// on a scroll view's content goes to whatever item is under it, as a mouse press would: a button, a slider, a text
// field. Here a touch press is held undecided until it moves past the touch slop or lifts:
//
//   - The scroll views under the press offer themselves on the press frame (offer(), in render order, so the
//     innermost one last). Meanwhile pressHeld() is true and drag widgets (Slider) wait instead of following the
//     finger, so a vertical drag doesn't move a slider sideways by the finger's jitter.
//   - Moved past the slop: the innermost offered view that scrolls along the drag's main axis takes it (the owner),
//     with the offered views around it that scroll along that axis too (the chain, innermost first). The item under
//     the finger loses the press (ImGui's active item is cleared, so a button doesn't click on release and a text
//     field stops selecting), and the views follow the finger (scrollDelta()) until it lifts. No view scrolls that
//     way (a horizontal drag on a slider in a vertical list): the press stays the item's, which now follows it.
//   - Lifted before that: a tap. The item gets it as usual; heldTap() tells a held widget to apply it now.
//   - Lifted while scrolling, fast enough: a fling, which keeps scrolling and slows down (scrollDelta() each frame,
//     frames requested) until it stops, or a new press or the wheel stops it.
//
// Nested scrolling: each frame's move (the finger's, or the fling's) goes to the owner first, as far as its range
// goes (its scroll and range as it reported them last frame, scrolled()), and what is left to the next view of the
// chain, and so on outwards: an inner list at its end hands the rest of the drag, and of the fling, to the page around
// it. Dragged back, the owner takes the move first again.
//
// Overscroll: what no view of the chain can take pulls the owner past its end. While the finger holds it, the pull is
// rubber-banded (the further, the less it gives) and bounded by overscrollLimit(); released, it springs back
// (critically damped). A fling that reaches the end of the chain hands its speed to the same spring, a short bounce.
// overscroll() is how far the view is pulled; the view draws it (a stretch or a shift: ScrollView's `overscroll`).
// Only touch overscrolls: the wheel and the scrollbars stop at the ends, as they do everywhere on a desktop.
//
// Pulls: a view may offer itself as pullable (offer()'s `pullable`: a ScrollView with onRefresh, a BottomSheet's
// content). It then takes a vertical drag even when it doesn't scroll, and a finger pulling the chain down past its top
// pulls the outermost pullable view of the chain instead of overscrolling the owner: pull() is how far the finger has
// travelled past the top (pixels, not rubber-banded: the view damps or bounds it as it likes), whether the finger still
// holds it, and on the frame it lifts, that it was released and how fast it moved. Dragged back up, the pull gives
// first. A fling never pulls (it bounces as before). The view decides what a pull does (refresh, drag a sheet down).
//
// Zoom: the innermost offered view that zooms (offer()'s `zoomable`) is the press's zoomView(); while two fingers are
// down it may take the press (takePress()), which stops a drag and holds the active item like one.
//
// Ctrl + the mouse wheel zooms a zoomable view about the mouse (wheelZoom()), the innermost one under it
// (claimWheelZoom()); what is left goes to the app's Shortcut { "Ctrl+WheelUp" } and its like (wheelNotches()). ImGui
// itself never scrolls with Ctrl held.
//
// The plain mouse wheel over a view that scrolls only sideways (a row of cards, chips, hours) scrolls it sideways
// (routeWheel()): ImGui would hand the wheel to the view around it, and only Shift + the wheel or a touchpad's sideways
// swipe would move the row, which a mouse user doesn't find. At the row's end in the wheel's direction the wheel is
// left as it is, and goes on to the page once ImGui lets go of the row (it keeps the wheel on the window it scrolled
// for a moment, or until the mouse moves); a wheel already scrolling another window (the page, the row sliding under
// the mouse) stays that window's.
//
// A widget that wants the finger for itself (a Canvas with pointer handlers) claims the press (claimPress()): no view
// takes it, scrolls with it or zooms with it. The pen and the mouse never scroll this way: they select and drag like a
// mouse. Main thread only.
export module imlui.runtime.touch_scroll;

import std;

import imgui;
import imlui.runtime.context_key;
import imlui.theme.dpi;
import imlui.runtime.frame_request;
import imlui.diag.cache_registry;

export namespace imlui::touch {

/// How far a touch moves (dp) before a scroll view takes it.
inline constexpr float slopDp = 8.0f;
/// How long a finger rests on text (seconds) before it selects the word under it: selectable text, a text field.
inline constexpr float longPress = 0.5f;
/// The slowest release (dp per second) that flings.
inline constexpr float minFlingDp = 50.0f;
/// A fling stops below this speed (dp per second).
inline constexpr float stopFlingDp = 10.0f;
/// A fling's speed falls by e every 1 / flingDecay seconds.
inline constexpr float flingDecay = 3.0f;
/// The farthest a view is pulled past its end (dp), at most overscrollFraction of its size along that axis.
inline constexpr float overscrollDp = 48.0f;
inline constexpr float overscrollFraction = 0.15f;
/// The rubber band's stiffness: a pull of x (well below the limit) shows as about x * overscrollResistance.
inline constexpr float overscrollResistance = 0.55f;
/// How much one notch of Ctrl + the mouse wheel zooms a zoomable view (a factor).
inline constexpr float wheelZoomStep = 1.2f;
/// The spring back's natural frequency (radians per second; critically damped: settles in about 0.3 s).
inline constexpr float springOmega = 15.0f;

/// The scroll view `view` (its window's ID) before its window begins, on its first render of a frame: how much to
/// scroll it now (pixels; add to its scroll), {0, 0} when no touch scrolls it. Asks for the next frame while it
/// flings.
[[nodiscard]] ImVec2 scrollDelta(ImGuiID view);
/// Inside the scroll view's window, after it began: offers the view to a touch press made this frame that is over it
/// (`hovered`), along the axes it can scroll, and as the press's zoomView() when it is `zoomable`. A `pullable` view is
/// offered along y even when it doesn't scroll, and takes a pull down past the chain's top (pull()). A press on its
/// scrollbar stays the scrollbar's.
void offer(ImGuiID view, bool hovered, bool canScrollX, bool canScrollY, bool zoomable = false, bool pullable = false);
/// The view owning the touch (dragging or zooming), inside its window: keeps ImGui's active item on the view, so the
/// items under the moving finger don't hover or take the press.
void holdActive(ImGuiID view);
/// Inside the scroll view's window, after it began, on its first render of a frame: where it is scrolled (`scroll`),
/// how far it scrolls (`scrollMax`) and its size (pixels). A view of the gesture's chain must report every frame.
void scrolled(ImGuiID view, ImVec2 scroll, ImVec2 scrollMax, ImVec2 size);
/// How far the view is pulled past its ends now (pixels, per axis: negative past the start, positive past the end),
/// {0, 0} when it isn't. Asks for the next frame while it springs back.
[[nodiscard]] ImVec2 overscroll(ImGuiID view);
/// A pullable view's pull down past its top (see the top of this file).
struct Pull {
    float distance = 0.0f; ///< how far the finger travelled past the top, pixels (0: no pull)
    bool held = false;     ///< the finger still holds it
    bool released = false; ///< the finger let go of it on this frame (`distance` is where it was)
    float velocity = 0.0f; ///< on release: the finger's speed down, pixels per second (negative: moving up)
};
/// The pull of `view` (offered as pullable) this frame; {} when it isn't pulled. A view of the gesture must ask on
/// every frame it renders, as it does for overscroll(); the release is seen on its frame only.
[[nodiscard]] Pull pull(ImGuiID view);
/// The farthest a view of `size` (pixels) is pulled past its end along an axis of that size (pixels).
[[nodiscard]] float overscrollLimit(float size);

/// A touch press that a scroll view may still take is held: drag widgets don't follow the finger yet.
[[nodiscard]] bool pressHeld();
/// A held touch press lifted this frame without becoming a scroll: a held widget applies the tap now.
[[nodiscard]] bool heldTap();
/// The current touch press is the caller's: no scroll view takes, scrolls or zooms with it.
void claimPress();
/// The view that zooms with the current touch press (the innermost zoomable view it landed on), 0 for none.
[[nodiscard]] ImGuiID zoomView();
/// The zoom view takes the current touch press (a second finger landed): a drag or fling of it stops, the item under
/// the finger lets go, and no view scrolls with the press any more.
void takePress(ImGuiID view);
/// This frame's system pinch (a trackpad's) is the caller's: the innermost element under the mouse that handles it
/// takes it (a Canvas with onGesture, a zoomable view), and the views around it, which ask after their content
/// rendered, leave it.
void claimPinch();
/// Whether something took this frame's system pinch (claimPinch()).
[[nodiscard]] bool pinchClaimed();
/// How much Ctrl + the mouse wheel zooms on this frame (a factor; 1: no zoom): wheelZoomStep per notch up, its
/// inverse per notch down, a fraction of a notch (a high-resolution wheel, a touchpad) as that power of it. 1 without
/// Ctrl, or with Alt too (Ctrl + Alt is AltGr on many layouts).
[[nodiscard]] float wheelZoom();
/// This frame's Ctrl + wheel zoom is the caller's: the innermost zoomable view under the mouse takes it, the views
/// around it (which ask after their content rendered) and the app's shortcuts (wheelNotches()) leave it.
void claimWheelZoom();
/// Whether something took this frame's Ctrl + wheel zoom (claimWheelZoom()).
[[nodiscard]] bool wheelZoomClaimed();
/// The whole notches the mouse wheel turned with exactly `modifiers` held (ImGuiMod_ bits), up positive, for the app's
/// wheel shortcuts. It is the frame before's wheel, as only its whole tree tells whether a view took it
/// (claimWheelZoom()); a wheel seen on this frame asks for the next one. Fractions of a notch (a touchpad) add up while
/// the modifiers stay.
[[nodiscard]] int wheelNotches(ImGuiKeyChord modifiers);
/// How far one notch of the wheel turned sideways (routeWheel()) moves a row, against ImGui's own sideways notch: as
/// far as a notch scrolls a page down.
inline constexpr float sidewaysWheelFactor = 2.5f;
/// Inside a scrollable view's window, after it began, on each frame: the window (its ImGuiWindow::ID), whether the
/// mouse is over it, where it is scrolled and how far it scrolls (pixels). The innermost hovered one is the wheel's
/// for routeWheel().
void wheelOver(ImGuiID window, bool hovered, ImVec2 scroll, ImVec2 scrollMax);
/// Call before ImGui::NewFrame(): the mouse wheel queued over a view that scrolls only sideways (last frame's
/// wheelOver()) turns sideways, while the view can still move that way (see the top of this file). Not with Ctrl
/// (zoom) or Shift (ImGui's own sideways wheel), nor a touch screen's or a pen's wheel.
void routeWheel();
/// The scroll view `view` was scrolled by the app (a script setting its position): a fling of a chain it is part of
/// stops, and moves none of its views on this frame. A finger dragging it keeps dragging.
void stopFling(ImGuiID view);
/// A scroll view follows a finger or flings.
[[nodiscard]] bool scrolling();
/// The view that follows a finger, flings or zooms (0: none).
[[nodiscard]] ImGuiID owner();

/// Forgets the gesture and the overscroll (tests).
void reset();

} // namespace imlui::touch

module :private;

namespace imlui::touch {

namespace {

enum class Phase { Idle, Pending, Declined, Dragging, Fling, Zooming };

struct Candidate {
    ImGuiID view;
    bool x, y;
    bool pull; ///< pullable (offer()'s `pullable`)
};

/// A view of the chain a drag scrolls, innermost first.
struct Link {
    ImGuiID view = 0;
    bool axis[2] = {false, false}; ///< it scrolls along x, y
    bool pull = false;             ///< pullable: a pull past the chain's top goes to the outermost such view
    float scroll[2] = {0.0f, 0.0f};
    float max[2] = {0.0f, 0.0f};
    float size[2] = {0.0f, 0.0f};
    int seen = -1;            ///< the last frame it asked for its delta
    ImVec2 delta{0.0f, 0.0f}; ///< this frame's scroll for it
};

struct Sample {
    double time;
    ImVec2 pos;
};

struct Gesture {
    int frame = -1;
    Phase phase = Phase::Idle;
    int pressFrame = -1;
    ImVec2 start{0.0f, 0.0f};
    std::vector<Candidate> candidates;
    bool claimed = false;
    ImGuiID zoomView = 0;
    int tapFrame = -1;
    ImGuiID owner = 0;
    std::vector<Link> chain;     ///< while dragging or flinging: the owner first, then the views around it
    ImVec2 velocity{0.0f, 0.0f}; ///< a fling's, pixels per second of finger motion
    std::deque<Sample> history;  ///< the finger's recent positions while dragging
};

/// A view pulled past its ends (one at a time).
struct Overscroll {
    ImGuiID view = 0;
    float raw[2] = {0.0f, 0.0f};      ///< while held: the pull, before the rubber band
    float shown[2] = {0.0f, 0.0f};    ///< how far it is pulled
    float velocity[2] = {0.0f, 0.0f}; ///< while it springs back, of `shown`
    float limit[2] = {0.0f, 0.0f};
    int seen = -1; ///< the last frame the view asked
};

/// A pullable view pulled down past its top (one at a time; see pull()).
struct PullState {
    ImGuiID view = 0;
    float raw = 0.0f;       ///< the finger's travel past the top, pixels
    bool held = false;      ///< the finger still holds it
    int releaseFrame = -1;  ///< the frame the finger let go of it
    float velocity = 0.0f;  ///< the finger's speed down at that release, pixels per second
    int seen = -1;          ///< the last frame the view asked
};

Gesture gesture;
Overscroll over;
PullState pulling;
int pinchClaimFrame = -1; ///< the frame whose system pinch was taken
int wheelClaimFrame = -1; ///< the frame whose Ctrl + wheel zoom was taken

/// The most notches one frame's wheel gives the app's shortcuts (a broken driver's huge wheel calls no more).
constexpr float maxWheelNotches = 16.0f;
/// wheelNotches()' state.
struct WheelTurn {
    int frame = -1;                   ///< the frame `wheel` and `modifiers` were read on
    float wheel = 0.0f;               ///< the wheel of `frame`
    ImGuiKeyChord modifiers = 0;      ///< the modifiers held on it
    float rest = 0.0f;                ///< the fraction of a notch not given yet
    int notches = 0;                  ///< the whole notches given on `frame`
    ImGuiKeyChord notchModifiers = 0; ///< the modifiers they were turned with
};
WheelTurn wheelTurn;

/// The innermost scrollable view under the mouse (wheelOver()).
struct WheelView {
    std::uint64_t context = 0; ///< the key of the ImGui context it was seen in (contextKey(): a test makes a new one)
    ImGuiID window = 0;
    ImVec2 scroll{0.0f, 0.0f};
    ImVec2 max{0.0f, 0.0f};
    int frame = -1; ///< ImGui's frame it was seen in
};
WheelView wheelView;

/// The finger's velocity over the last tenth of a second of `history` (pixels per second).
ImVec2 releaseVelocity(const std::deque<Sample>& history) {
    if (history.size() < 2) return {0.0f, 0.0f};
    const Sample& last = history.back();
    const Sample* first = &history.front();
    for (const Sample& s : history)
        if (last.time - s.time <= 0.1) {
            first = &s;
            break;
        }
    const double dt = last.time - first->time;
    if (dt <= 1e-6) return {0.0f, 0.0f};
    return {static_cast<float>(static_cast<double>(last.pos.x - first->pos.x) / dt),
            static_cast<float>(static_cast<double>(last.pos.y - first->pos.y) / dt)};
}

float length(ImVec2 v) { return std::sqrt(v.x * v.x + v.y * v.y); }
float& at(ImVec2& v, int axis) { return axis == 0 ? v.x : v.y; }

/// The rubber band: a pull of `raw` shows as this, below `limit`.
float band(float raw, float limit) {
    if (limit <= 0.0f) return 0.0f;
    const float shown = limit * (1.0f - 1.0f / (std::abs(raw) * overscrollResistance / limit + 1.0f));
    return std::copysign(shown, raw);
}

/// The pull that shows as `shown`.
float unband(float shown, float limit) {
    if (limit <= 0.0f) return 0.0f;
    const float s = std::min(std::abs(shown), limit * 0.999f);
    return std::copysign(limit / overscrollResistance * (1.0f / (1.0f - s / limit) - 1.0f), shown);
}

bool overscrolled() { return over.shown[0] != 0.0f || over.shown[1] != 0.0f; }

/// Takes the overscroll for `link`'s view, dropping another view's.
void overscrollFor(const Link& link) {
    if (over.view == link.view) return;
    over = Overscroll{};
    over.view = link.view;
    over.seen = gesture.frame;
    for (int a = 0; a < 2; ++a)
        over.limit[a] = overscrollLimit(link.size[a]);
}

/// Whether the overscroll is held by a finger (it springs back otherwise).
bool held(const Gesture& g) { return g.phase == Phase::Dragging && over.view != 0 && over.view == g.owner; }

void stop() {
    if (gesture.phase == Phase::Dragging && over.view == gesture.owner) // let go: it springs back
        for (float& v : over.velocity)
            v = 0.0f;
    if (pulling.held) { // let go of a pull: released on this frame
        pulling.held = false;
        pulling.releaseFrame = gesture.frame;
    }
    gesture.phase = Phase::Idle;
    gesture.owner = 0; // the chain stays for this frame: its views still take the frame's deltas
    gesture.velocity = {0.0f, 0.0f};
    gesture.history.clear();
}

/// Shares `move` (scroll pixels) out along the chain, innermost first; what is left pulls the owner past its end
/// (`fling`: bounces it, and that axis of the fling stops).
void distribute(Gesture& g, ImVec2 move, bool fling) {
    if (g.chain.empty()) return;
    for (int a = 0; a < 2; ++a) {
        float want = at(move, a);
        if (want == 0.0f) continue;
        // Pulled down past the top and dragged back up: the pull gives first.
        if (!fling && a == 1 && pulling.held && want > 0.0f) {
            const float take = std::min(want, pulling.raw);
            pulling.raw -= take;
            want -= take;
            if (want == 0.0f) continue;
        }
        // Pulled past an end and dragged back: the pull gives first.
        if (!fling && over.view != 0 && over.raw[a] * want < 0.0f &&
            std::ranges::any_of(g.chain, [](const Link& l) { return l.view == over.view; })) {
            const float take = std::copysign(std::min(std::abs(want), std::abs(over.raw[a])), want);
            over.raw[a] += take;
            over.shown[a] = band(over.raw[a], over.limit[a]);
            want -= take;
        }
        for (Link& link : g.chain) {
            if (want == 0.0f) break;
            if (!link.axis[a]) continue;
            const float room =
                want > 0.0f ? std::max(0.0f, link.max[a] - link.scroll[a]) : -std::max(0.0f, link.scroll[a]);
            const float share = want > 0.0f ? std::min(want, room) : std::max(want, room);
            at(link.delta, a) += share;
            link.scroll[a] += share;
            want -= share;
        }
        if (std::abs(want) < 1e-3f) continue;
        if (!fling && a == 1 && want < 0.0f) {
            // Pulled down past the top of every view: the outermost pullable one takes it, if any.
            const auto puller = std::ranges::find_if(g.chain.rbegin(), g.chain.rend(), &Link::pull);
            if (puller != g.chain.rend()) {
                if (pulling.view != puller->view || !pulling.held) pulling = PullState{.view = puller->view};
                pulling.held = true;
                pulling.seen = g.frame;
                pulling.raw -= want;
                continue;
            }
        }
        // What is left stretches (or bounces) the innermost view that scrolls along this axis. A view in the chain
        // only because it is pullable (its content fits) has nothing to stretch: past its bottom nothing happens, as
        // on Android, where content that doesn't scroll doesn't stretch.
        const auto stretched =
            std::ranges::find_if(g.chain, [a](const Link& l) { return l.axis[a] && l.max[a] > 0.0f; });
        if (stretched == g.chain.end()) {
            if (fling) at(g.velocity, a) = 0.0f;
            continue;
        }
        const Link& owner = *stretched;
        if (fling) {
            // The fling reached the end of every view: its speed bounces the owner, as high as half the limit.
            overscrollFor(owner);
            const float speed = std::abs(at(g.velocity, a));
            const float cap = over.limit[a] * 0.5f * springOmega * std::numbers::e_v<float>;
            over.velocity[a] = std::copysign(std::min(speed, cap), want);
            at(g.velocity, a) = 0.0f;
        } else {
            overscrollFor(owner);
            over.raw[a] += want;
            over.shown[a] = band(over.raw[a], over.limit[a]);
        }
    }
}

/// The overscroll springs back by `dt` seconds (critically damped, toward 0).
void spring(float dt) {
    if (over.view == 0) return;
    const float k = std::exp(-springOmega * dt);
    bool moving = false;
    for (int a = 0; a < 2; ++a) {
        const float x0 = over.shown[a], v0 = over.velocity[a];
        if (x0 == 0.0f && v0 == 0.0f) continue;
        const float c = v0 + springOmega * x0;
        float x = (x0 + c * dt) * k;
        float v = (v0 - springOmega * c * dt) * k;
        x = std::clamp(x, -over.limit[a], over.limit[a]);
        if (std::abs(x) < 0.25f && std::abs(v) < 4.0f) x = v = 0.0f;
        over.shown[a] = x;
        over.velocity[a] = v;
        over.raw[a] = 0.0f;
        moving = moving || x != 0.0f || v != 0.0f;
    }
    if (!moving) over = Overscroll{};
}

/// Starts a drag of the chain whose owner is `owner` among the candidates (`vertical`: along y).
void beginDrag(Gesture& g, std::vector<Candidate>::const_reverse_iterator owner, bool vertical) {
    g.chain.clear();
    for (auto it = owner; it != g.candidates.crend(); ++it) {
        if (!(vertical ? it->y : it->x)) continue;
        Link link;
        link.view = it->view;
        link.axis[0] = it->x;
        link.axis[1] = it->y;
        link.pull = it->pull;
        link.seen = g.frame - 1;
        g.chain.push_back(link);
    }
    g.owner = owner->view;
    g.phase = Phase::Dragging;
    if (over.view == g.owner) // caught while springing back: the finger holds it where it is
        for (int a = 0; a < 2; ++a) {
            over.raw[a] = unband(over.shown[a], over.limit[a]);
            over.velocity[a] = 0.0f;
        }
}

/// Drops the views of the chain that weren't rendered last frame; false when the owner is gone.
bool pruneChain(Gesture& g) {
    if (g.chain.empty() || g.chain.front().seen < g.frame - 1) return false;
    std::erase_if(g.chain, [&](const Link& l) { return l.seen < g.frame - 1; });
    for (Link& l : g.chain)
        l.delta = {0.0f, 0.0f};
    return true;
}

/// Moves the gesture on, once a frame (the first call of a frame).
Gesture& update() {
    Gesture& g = gesture;
    if (!ImGui::GetCurrentContext()) return g;
    const int frame = ImGui::GetFrameCount();
    if (frame == g.frame) return g;
    g.frame = frame;
    if (g.phase != Phase::Dragging && g.phase != Phase::Fling) g.chain.clear(); // stopped last frame
    for (Link& l : g.chain)
        l.delta = {0.0f, 0.0f};
    const ImGuiIO& io = ImGui::GetIO();
    const bool touch = io.MouseSource == ImGuiMouseSource_TouchScreen;

    if (over.view != 0 && over.seen < frame - 1) over = Overscroll{}; // its view is gone
    // A pull let go of (its view saw the release) or whose view is gone.
    if (pulling.view != 0 && ((!pulling.held && pulling.releaseFrame < frame) || pulling.seen < frame - 1))
        pulling = PullState{};

    if (io.MouseClicked[0]) {
        stop(); // a press stops a fling
        if (touch) {
            g.phase = Phase::Pending;
            g.pressFrame = frame;
            g.start = io.MouseClickedPos[0];
            g.candidates.clear();
            g.claimed = false;
            g.zoomView = 0;
        }
    } else {
        switch (g.phase) {
        case Phase::Idle: break;
        case Phase::Pending: {
            if (!io.MouseDown[0]) {
                if (!g.candidates.empty() && !g.claimed) g.tapFrame = frame;
                stop();
                break;
            }
            if (g.claimed || g.candidates.empty()) {
                g.phase = Phase::Declined;
                break;
            }
            const ImVec2 d{io.MousePos.x - g.start.x, io.MousePos.y - g.start.y};
            if (length(d) <= dp(slopDp)) break;
            const bool vertical = std::abs(d.y) >= std::abs(d.x);
            const auto it = std::find_if(g.candidates.crbegin(), g.candidates.crend(),
                                         [&](const Candidate& c) { return vertical ? c.y : c.x; });
            if (it == g.candidates.crend()) {
                g.phase = Phase::Declined;
                break;
            }
            // The item under the finger lets go: no click on release, no text selection, no slider drag.
            ImGui::ClearActiveID();
            beginDrag(g, it, vertical);
            g.history.clear();
            g.history.push_back({ImGui::GetTime(), io.MousePos});
            break;
        }
        case Phase::Declined:
        case Phase::Zooming:
            if (!io.MouseDown[0]) stop();
            break;
        case Phase::Dragging: {
            if (!pruneChain(g)) { // the view is gone (or not rendered): nothing scrolls
                stop();
                if (io.MouseDown[0]) g.phase = Phase::Declined;
                break;
            }
            bool axisX = false, axisY = false;
            for (const Link& l : g.chain) {
                axisX = axisX || l.axis[0];
                axisY = axisY || l.axis[1];
            }
            const ImVec2 move = io.MouseDelta;
            distribute(g, {axisX ? -move.x : 0.0f, axisY ? -move.y : 0.0f}, false);
            g.history.push_back({ImGui::GetTime(), io.MousePos});
            while (g.history.size() > 2 && g.history.back().time - g.history.front().time > 0.2)
                g.history.pop_front();
            if (!io.MouseDown[0]) {
                const ImVec2 v = releaseVelocity(g.history);
                g.velocity = {axisX ? v.x : 0.0f, axisY ? v.y : 0.0f};
                g.history.clear();
                // Released while pulled past the end: it springs back (or the pull is released), it doesn't fling.
                if (pulling.held) pulling.velocity = v.y;
                const bool pulled = (over.view == g.owner && overscrolled()) || (pulling.held && pulling.raw > 0.0f);
                if (!pulled && length(g.velocity) >= dp(minFlingDp)) {
                    g.phase = Phase::Fling;
                    for (float& v0 : over.velocity) // `held` ends: the spring takes over
                        v0 = 0.0f;
                } else {
                    stop();
                }
            }
            break;
        }
        case Phase::Fling: {
            if (!pruneChain(g) || io.MouseWheel != 0.0f || io.MouseWheelH != 0.0f) {
                stop();
                break;
            }
            const float dt = io.DeltaTime;
            distribute(g, {-g.velocity.x * dt, -g.velocity.y * dt}, true);
            const float k = std::exp(-flingDecay * dt);
            g.velocity = {g.velocity.x * k, g.velocity.y * k};
            if (length(g.velocity) < dp(stopFlingDp)) stop();
            break;
        }
        }
    }
    if (!held(g)) spring(io.DeltaTime);
    return g;
}

Link* link(Gesture& g, ImGuiID view) {
    const auto it = std::ranges::find(g.chain, view, &Link::view);
    return it != g.chain.end() ? &*it : nullptr;
}

} // namespace

ImVec2 scrollDelta(ImGuiID view) {
    Gesture& g = update();
    Link* l = view != 0 ? link(g, view) : nullptr;
    if (!l) return {0.0f, 0.0f};
    l->seen = g.frame;
    if (g.phase == Phase::Fling) requestFrame();
    return l->delta;
}

void offer(ImGuiID view, bool hovered, bool canScrollX, bool canScrollY, bool zoomable, bool pullable) {
    Gesture& g = update();
    if (g.phase != Phase::Pending || g.pressFrame != g.frame || !hovered) return;
    // A press on this view's scrollbar: the scrollbar drags, nothing else takes the touch.
    if (ImGuiWindow* window = ImGui::GetCurrentWindow()) {
        const ImGuiID active = ImGui::GetActiveID();
        if (active != 0 && (active == ImGui::GetWindowScrollbarID(window, ImGuiAxis_X) ||
                            active == ImGui::GetWindowScrollbarID(window, ImGuiAxis_Y))) {
            g.claimed = true;
            g.zoomView = 0;
            return;
        }
    }
    if (canScrollX || canScrollY || pullable)
        g.candidates.push_back({view, canScrollX, canScrollY || pullable, pullable});
    if (zoomable && !g.claimed) g.zoomView = view;
}

void holdActive(ImGuiID view) {
    const Gesture& g = update();
    if ((g.phase != Phase::Dragging && g.phase != Phase::Zooming) || view != g.owner) return;
    const ImGuiID id = ImGui::GetID("##touchScroll");
    if (ImGui::GetActiveID() != id) ImGui::SetActiveID(id, ImGui::GetCurrentWindow());
    ImGui::KeepAliveID(id);
}

void scrolled(ImGuiID view, ImVec2 scroll, ImVec2 scrollMax, ImVec2 size) {
    Gesture& g = update();
    if (Link* l = view != 0 ? link(g, view) : nullptr) {
        l->scroll[0] = scroll.x;
        l->scroll[1] = scroll.y;
        l->max[0] = scrollMax.x;
        l->max[1] = scrollMax.y;
        l->size[0] = size.x;
        l->size[1] = size.y;
    }
    if (view != 0 && view == over.view)
        for (int a = 0; a < 2; ++a)
            over.limit[a] = overscrollLimit(a == 0 ? size.x : size.y);
}

ImVec2 overscroll(ImGuiID view) {
    const Gesture& g = update();
    if (view == 0 || view != over.view) return {0.0f, 0.0f};
    over.seen = g.frame;
    if (!held(g) && overscrolled()) requestFrame();
    return {over.shown[0], over.shown[1]};
}

Pull pull(ImGuiID view) {
    const Gesture& g = update();
    if (view == 0 || view != pulling.view) return {};
    pulling.seen = g.frame;
    return {.distance = std::max(0.0f, pulling.raw),
            .held = pulling.held,
            .released = !pulling.held && pulling.releaseFrame == g.frame,
            .velocity = pulling.velocity};
}

float overscrollLimit(float size) { return std::max(0.0f, std::min(dp(overscrollDp), size * overscrollFraction)); }

bool pressHeld() {
    const Gesture& g = update();
    return g.phase == Phase::Pending && !g.claimed && !g.candidates.empty();
}

bool heldTap() { return update().tapFrame == gesture.frame; }

void claimPress() {
    Gesture& g = update();
    g.claimed = true;
    g.zoomView = 0;
    if (g.phase == Phase::Pending && g.pressFrame != g.frame) g.phase = Phase::Declined;
}

ImGuiID zoomView() {
    const Gesture& g = update();
    return g.phase != Phase::Idle && !g.claimed ? g.zoomView : 0;
}

void takePress(ImGuiID view) {
    Gesture& g = update();
    if (view == 0 || view != g.zoomView || g.claimed || g.phase == Phase::Zooming) return;
    if (!ImGui::GetIO().MouseDown[0]) return;
    const bool dragging = g.phase == Phase::Dragging;
    pulling = PullState{}; // a second finger: not a pull's release
    stop();
    // The item under the finger lets go (a drag cleared it already; the view's own hold is replaced).
    if (!dragging || ImGui::GetActiveID() != 0) ImGui::ClearActiveID();
    g.phase = Phase::Zooming;
    g.owner = view;
}

void claimPinch() { pinchClaimFrame = update().frame; }

bool pinchClaimed() { return pinchClaimFrame == update().frame; }

float wheelZoom() {
    if (!ImGui::GetCurrentContext()) return 1.0f;
    const ImGuiIO& io = ImGui::GetIO();
    if (!io.KeyCtrl || io.KeyAlt || io.MouseWheel == 0.0f || !std::isfinite(io.MouseWheel)) return 1.0f;
    return std::pow(wheelZoomStep, io.MouseWheel);
}

void claimWheelZoom() { wheelClaimFrame = update().frame; }

bool wheelZoomClaimed() { return wheelClaimFrame == update().frame; }

int wheelNotches(ImGuiKeyChord modifiers) {
    if (!ImGui::GetCurrentContext()) return 0;
    WheelTurn& w = wheelTurn;
    if (const int frame = ImGui::GetFrameCount(); w.frame != frame) {
        const ImGuiIO& io = ImGui::GetIO();
        const bool left = w.frame == frame - 1 && wheelClaimFrame != w.frame; // no view took the last frame's
        const float turned = left ? w.rest + w.wheel : 0.0f;
        w.notches = static_cast<int>(std::trunc(std::clamp(turned, -maxWheelNotches, maxWheelNotches)));
        w.rest = std::abs(turned) < maxWheelNotches ? turned - static_cast<float>(w.notches) : 0.0f;
        w.notchModifiers = w.modifiers;
        w.frame = frame;
        w.wheel = std::isfinite(io.MouseWheel) ? io.MouseWheel : 0.0f;
        if (io.KeyMods != w.modifiers) w.rest = 0.0f;
        w.modifiers = io.KeyMods;
        if (w.wheel != 0.0f && w.modifiers != 0) requestFrame();
    }
    return w.notchModifiers == modifiers ? w.notches : 0;
}

void wheelOver(ImGuiID window, bool hovered, ImVec2 scroll, ImVec2 scrollMax) {
    if (!hovered) return;
    // Render order: a view inside another reports after it, so the last one of a frame is the innermost.
    wheelView = {contextKey(), window, scroll, scrollMax, ImGui::GetFrameCount()};
}

void routeWheel() {
    ImGuiContext* g = ImGui::GetCurrentContext();
    if (!g) return;
    const WheelView v = wheelView;
    // Before NewFrame the frame count is still last frame's: the view was under the mouse then.
    if (v.window == 0 || v.context != contextKey() || v.frame != g->FrameCount) return;
    const ImGuiWindow* w = ImGui::FindWindowByID(v.window);
    if (w == nullptr || w->LastFrameActive != g->FrameCount) return; // gone since
    if (!(v.max.y <= 0.0f && v.max.x > 0.0f)) return; // it doesn't scroll only sideways
    if (g->IO.KeyCtrl || g->IO.KeyShift) return;
    if (g->WheelingWindow != nullptr && g->WheelingWindow->ID != v.window) return; // another window has the wheel
    for (ImGuiInputEvent& e : g->InputEventsQueue) {
        if (e.Type != ImGuiInputEventType_MouseWheel || e.MouseWheel.MouseSource != ImGuiMouseSource_Mouse) continue;
        const float y = e.MouseWheel.WheelY;
        if (y == 0.0f || !std::isfinite(y)) continue;
        // ImGui's wheel is positive up, and its sideways wheel positive to the left: up scrolls towards the start.
        const bool canMove = y > 0.0f ? v.scroll.x > 0.5f : v.scroll.x < v.max.x - 0.5f;
        if (!canMove) continue;
        e.MouseWheel.WheelX += y * sidewaysWheelFactor;
        e.MouseWheel.WheelY = 0.0f;
    }
}

void stopFling(ImGuiID view) {
    Gesture& g = update();
    if (g.phase != Phase::Fling || view == 0 || !link(g, view)) return;
    stop();
    for (Link& l : g.chain)
        l.delta = {0.0f, 0.0f};
}

bool scrolling() {
    const Gesture& g = update();
    return g.phase == Phase::Dragging || g.phase == Phase::Fling;
}

ImGuiID owner() { return update().owner; }

void reset() {
    gesture = Gesture{};
    over = Overscroll{};
    pulling = PullState{};
    pinchClaimFrame = -1;
    wheelClaimFrame = -1;
    wheelTurn = WheelTurn{};
    wheelView = WheelView{};
}

namespace {

// The cache registry (imlui.diag.cache_registry): its size and bound.
/// The current gesture's candidates, scroll chain and finger history: replaced by the next gesture.
const bool registeredGesture =
    diag::registerCache("touch.gesture", diag::Bound::drained(), [](const diag::CacheContext&) {
        return diag::CacheSize{.entries = gesture.candidates.size() + gesture.chain.size() + gesture.history.size()};
    });

} // namespace

} // namespace imlui::touch
