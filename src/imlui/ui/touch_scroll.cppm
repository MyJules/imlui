// Touch-driven scrolling: which scroll view a touch drag belongs to, and the fling after it.
//
// ImGui tells touch from mouse (io.MouseSource) but scrolls only with the wheel and the scrollbars. A finger pressed
// on a scroll view's content goes to whatever item is under it, as a mouse press would: a button, a slider, a text
// field. Here a touch press is held undecided until it moves past the touch slop or lifts:
//
//   - The scroll views under the press offer themselves on the press frame (offer(), in render order, so the
//     innermost one last). Meanwhile pressHeld() is true and drag widgets (Slider) wait instead of following the
//     finger, so a vertical drag doesn't move a slider sideways by the finger's jitter.
//   - Moved past the slop: the innermost offered view that scrolls along the drag's main axis takes it. The item
//     under the finger loses the press (ImGui's active item is cleared, so a button doesn't click on release and a text
//     field stops selecting), and the view follows the finger (scrollDelta()) until it lifts. No view scrolls that
//     way (a horizontal drag on a slider in a vertical list): the press stays the item's, which now follows it.
//   - Lifted before that: a tap. The item gets it as usual; heldTap() tells a held widget to apply it now.
//   - Lifted while scrolling, fast enough: a fling, which keeps scrolling the view and slows down (scrollDelta()
//     each frame, frames requested) until it stops, hits the end, or a new press or the wheel stops it.
//
// A widget that wants the finger for itself (a Canvas with pointer handlers) claims the press (claimPress()): no view
// takes it. The pen and the mouse never scroll this way: they select and drag like a mouse.
// Main thread only.
export module imlui.ui.touch_scroll;

import std;

import imgui;
import imlui.theme.dpi;
import imlui.ui.frame_request;

export namespace imlui::touch {

/// How far a touch moves (dp) before a scroll view takes it.
inline constexpr float slopDp = 8.0f;
/// The slowest release (dp per second) that flings.
inline constexpr float minFlingDp = 50.0f;
/// A fling stops below this speed (dp per second).
inline constexpr float stopFlingDp = 10.0f;
/// A fling's speed falls by e every 1 / flingDecay seconds.
inline constexpr float flingDecay = 3.0f;

/// The scroll view `view` (its window's ID) before its window begins, on its first render of a frame: how much to
/// scroll it now (pixels; add to its scroll), {0, 0} when no touch scrolls it. Asks for the next frame while it
/// flings.
[[nodiscard]] ImVec2 scrollDelta(ImGuiID view);
/// Inside the scroll view's window, after it began: offers the view to a touch press made this frame that is over it
/// (`hovered`), along the axes it can scroll. A press on its scrollbar stays the scrollbar's.
void offer(ImGuiID view, bool hovered, bool canScrollX, bool canScrollY);
/// The view owning the touch, inside its window: keeps ImGui's active item on the view, so the items under the
/// moving finger don't hover or take the press.
void holdActive(ImGuiID view);
/// The view scrolled `got` of the `wanted` scrollDelta(): a fling that hit an end stops.
void scrolled(ImGuiID view, ImVec2 wanted, ImVec2 got);

/// A touch press that a scroll view may still take is held: drag widgets don't follow the finger yet.
[[nodiscard]] bool pressHeld();
/// A held touch press lifted this frame without becoming a scroll: a held widget applies the tap now.
[[nodiscard]] bool heldTap();
/// The current touch press is the caller's: no scroll view takes it.
void claimPress();
/// A scroll view follows a finger or flings.
[[nodiscard]] bool scrolling();
/// The view that follows a finger or flings (0: none).
[[nodiscard]] ImGuiID owner();

/// Forgets the gesture (tests).
void reset();

} // namespace imlui::touch

module :private;

namespace imlui::touch {

namespace {

enum class Phase { Idle, Pending, Declined, Dragging, Fling };

struct Candidate {
    ImGuiID view;
    bool x, y;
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
    int tapFrame = -1;
    ImGuiID owner = 0;
    bool axisX = false, axisY = false; ///< the owner scrolls along these
    int ownerSeen = -1;                ///< the last frame the owner asked for its delta
    ImVec2 delta{0.0f, 0.0f};          ///< this frame's scroll for the owner
    ImVec2 velocity{0.0f, 0.0f};       ///< a fling's, pixels per second of finger motion
    std::deque<Sample> history;        ///< the finger's recent positions while dragging
};

Gesture gesture;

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

void stop() {
    gesture.phase = Phase::Idle;
    gesture.owner = 0;
    gesture.velocity = {0.0f, 0.0f};
    gesture.history.clear();
}

/// Moves the gesture on, once a frame (the first call of a frame).
Gesture& update() {
    Gesture& g = gesture;
    if (!ImGui::GetCurrentContext()) return g;
    const int frame = ImGui::GetFrameCount();
    if (frame == g.frame) return g;
    g.frame = frame;
    g.delta = {0.0f, 0.0f};
    const ImGuiIO& io = ImGui::GetIO();
    const bool touch = io.MouseSource == ImGuiMouseSource_TouchScreen;

    if (io.MouseClicked[0]) {
        stop(); // a press stops a fling
        if (touch) {
            g.phase = Phase::Pending;
            g.pressFrame = frame;
            g.start = io.MouseClickedPos[0];
            g.candidates.clear();
            g.claimed = false;
        }
        return g;
    }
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
        const auto it = std::find_if(g.candidates.rbegin(), g.candidates.rend(),
                                     [&](const Candidate& c) { return vertical ? c.y : c.x; });
        if (it == g.candidates.rend()) {
            g.phase = Phase::Declined;
            break;
        }
        // The item under the finger lets go: no click on release, no text selection, no slider drag.
        ImGui::ClearActiveID();
        g.phase = Phase::Dragging;
        g.owner = it->view;
        g.axisX = it->x;
        g.axisY = it->y;
        g.ownerSeen = frame - 1;
        g.history.clear();
        g.history.push_back({ImGui::GetTime(), io.MousePos});
        break;
    }
    case Phase::Declined:
        if (!io.MouseDown[0]) stop();
        break;
    case Phase::Dragging: {
        if (g.ownerSeen < frame - 1) { // the view is gone (or not rendered): nothing scrolls
            g.phase = io.MouseDown[0] ? Phase::Declined : Phase::Idle;
            g.owner = 0;
            break;
        }
        const ImVec2 move = io.MouseDelta;
        g.delta = {g.axisX ? -move.x : 0.0f, g.axisY ? -move.y : 0.0f};
        g.history.push_back({ImGui::GetTime(), io.MousePos});
        while (g.history.size() > 2 && g.history.back().time - g.history.front().time > 0.2)
            g.history.pop_front();
        if (!io.MouseDown[0]) {
            const ImVec2 v = releaseVelocity(g.history);
            g.velocity = {g.axisX ? v.x : 0.0f, g.axisY ? v.y : 0.0f};
            g.history.clear();
            if (length(g.velocity) >= dp(minFlingDp)) {
                g.phase = Phase::Fling;
            } else {
                g.phase = Phase::Idle;
                g.owner = 0;
            }
        }
        break;
    }
    case Phase::Fling: {
        if (g.ownerSeen < frame - 1 || io.MouseWheel != 0.0f || io.MouseWheelH != 0.0f) {
            stop();
            break;
        }
        const float dt = io.DeltaTime;
        g.delta = {-g.velocity.x * dt, -g.velocity.y * dt};
        const float k = std::exp(-flingDecay * dt);
        g.velocity = {g.velocity.x * k, g.velocity.y * k};
        if (length(g.velocity) < dp(stopFlingDp)) stop();
        break;
    }
    }
    return g;
}

} // namespace

ImVec2 scrollDelta(ImGuiID view) {
    Gesture& g = update();
    if (view == 0 || view != g.owner) return {0.0f, 0.0f};
    g.ownerSeen = g.frame;
    if (g.phase == Phase::Fling) requestFrame();
    return g.delta;
}

void offer(ImGuiID view, bool hovered, bool canScrollX, bool canScrollY) {
    Gesture& g = update();
    if (g.phase != Phase::Pending || g.pressFrame != g.frame || !hovered) return;
    // A press on this view's scrollbar: the scrollbar drags, nothing else takes the touch.
    if (ImGuiWindow* window = ImGui::GetCurrentWindow()) {
        const ImGuiID active = ImGui::GetActiveID();
        if (active != 0 && (active == ImGui::GetWindowScrollbarID(window, ImGuiAxis_X) ||
                            active == ImGui::GetWindowScrollbarID(window, ImGuiAxis_Y))) {
            g.claimed = true;
            return;
        }
    }
    if (canScrollX || canScrollY) g.candidates.push_back({view, canScrollX, canScrollY});
}

void holdActive(ImGuiID view) {
    const Gesture& g = update();
    if (g.phase != Phase::Dragging || view != g.owner) return;
    const ImGuiID id = ImGui::GetID("##touchScroll");
    if (ImGui::GetActiveID() != id) ImGui::SetActiveID(id, ImGui::GetCurrentWindow());
    ImGui::KeepAliveID(id);
}

void scrolled(ImGuiID view, ImVec2 wanted, ImVec2 got) {
    Gesture& g = update();
    if (g.phase != Phase::Fling || view != g.owner) return;
    // An axis that moved less than half of what it should have hit its end.
    const auto blocked = [](float w, float m) { return std::abs(w) > 0.5f && std::abs(m) < std::abs(w) * 0.5f; };
    if (blocked(wanted.x, got.x)) g.velocity.x = 0.0f;
    if (blocked(wanted.y, got.y)) g.velocity.y = 0.0f;
    if (length(g.velocity) < dp(stopFlingDp)) stop();
}

bool pressHeld() {
    const Gesture& g = update();
    return g.phase == Phase::Pending && !g.claimed && !g.candidates.empty();
}

bool heldTap() { return update().tapFrame == gesture.frame; }

void claimPress() {
    Gesture& g = update();
    g.claimed = true;
    if (g.phase == Phase::Pending && g.pressFrame != g.frame) g.phase = Phase::Declined;
}

bool scrolling() {
    const Gesture& g = update();
    return g.phase == Phase::Dragging || g.phase == Phase::Fling;
}

ImGuiID owner() { return update().owner; }

void reset() { gesture = Gesture{}; }

} // namespace imlui::touch
