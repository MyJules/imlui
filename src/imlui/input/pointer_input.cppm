// Pen and touch input beyond what ImGui's mouse carries: the pen's pressure, tilt, eraser and barrel button, every
// finger on a touch screen, and the system's pinch gesture (trackpads on macOS, Wayland, Android).
//
// The platform (imlui.platform.pointer_events, from SDL's events) and the test tooling (native.injectPen,
// native.injectTouch) feed it at any time, between frames or during one. What they feed is seen from the next ImGui
// frame on, like ImGui's own input queue: an event queued while frame N is current (rendering, or between frames N
// and N + 1) belongs to frame N + 1. The first query of a frame takes the events that belong to it; the frame's
// samples (penSamples(), touchSamples()) are what arrived for it, the states (pen(), fingers()) what they left.
// Nothing queries while no Canvas or zoomable view is on screen: the events of those frames then only leave their
// state, so an element that comes into view gets no input from before it was there. An element that was hidden during a
// stroke tells by the press's number (PenState::press, Finger::press) whether the pen or finger down now is still the
// one it followed.
//
// Positions are in window coordinates (ImGui's units, the main viewport's origin at 0, 0); toImGui() adds the main
// viewport's position, which is where the window is with multi-viewports on.
// Main thread only.
export module imlui.input.pointer_input;

import std;

import imgui;
import imlui.diag.cache_registry;

export namespace imlui::pointer {

/// A pen axis, as SDL numbers them (SDL_PenAxis): pressure 0..1, tilts -90..90 degrees, distance 0..1, barrel
/// rotation -180..180 degrees, slider 0..1, tangential pressure 0..1.
enum class PenAxis { Pressure, TiltX, TiltY, Distance, Rotation, Slider, TangentialPressure };

/// The pen as the events so far left it.
struct PenState {
    bool inProximity = false;  ///< near enough to the tablet to be tracked
    bool down = false;         ///< the tip (or the eraser) touches
    std::uint64_t press = 0;   ///< the number of the last contact (a lift keeps it): another one is another stroke
    bool eraser = false;       ///< the eraser end is the one in use
    std::uint32_t buttons = 0; ///< bit n - 1 for button n held (1: the barrel button)
    float x = 0.0f, y = 0.0f;  ///< window coordinates
    float pressure = 0.0f;
    float tiltX = 0.0f, tiltY = 0.0f;
    float rotation = 0.0f;
    float distance = 0.0f;
    float slider = 0.0f;
    float tangentialPressure = 0.0f;
    bool operator==(const PenState&) const = default;
};

/// What a pen sample is: the tip going down, moving while down, going up, or the pen moving (or an axis or button
/// changing) while it hovers in range without touching.
enum class PenPhase { Down, Move, Up, Hover };

/// One pen update, with the whole state after it.
struct PenSample {
    PenPhase phase = PenPhase::Move;
    PenState state;
};

/// What a touch sample is (SDL's finger events).
enum class TouchPhase { Down, Move, Up, Cancel };

/// One finger's event.
struct TouchSample {
    TouchPhase phase = TouchPhase::Move;
    std::uint64_t id = 0;     ///< the finger, unique while it touches
    float x = 0.0f, y = 0.0f; ///< window coordinates
    float pressure = 1.0f;
    std::uint64_t press = 0; ///< as Finger::press
};

/// A finger on the screen.
struct Finger {
    std::uint64_t id = 0;
    float x = 0.0f, y = 0.0f;
    float pressure = 1.0f;
    std::uint64_t press = 0; ///< this touch's own number: an id is used again after the finger lifted, this isn't
};

// ---- feeding (the platform, the test tooling)

/// The pen came near (or left). Leaving also lifts it.
void penProximity(bool in);
/// The pen moved (window coordinates).
void penMotion(float x, float y, std::uint64_t time);
/// The tip touched (`down`) or lifted; `eraser`: the eraser end. `time`: the event's, as for the others (a hover change
/// of the same update is the Down's own).
void penTouch(bool down, bool eraser, std::uint64_t time);
/// Pen button `button` (1..32; 1 is the barrel button) went down or up.
void penButton(int button, bool down, std::uint64_t time);
/// A pen axis changed.
void penAxis(PenAxis axis, float value, std::uint64_t time);
/// A finger went down, moved, lifted or was canceled (the OS took it over).
void touch(TouchPhase phase, std::uint64_t id, float x, float y, float pressure);
/// The system's pinch gesture changed the scale by `scale` (> 1 spreads, < 1 pinches).
void pinch(float scale);

// ---- per frame (widgets)

/// This frame's pen samples, oldest first.
[[nodiscard]] std::span<const PenSample> penSamples();
/// The pen after this frame's events.
[[nodiscard]] const PenState& pen();
/// The last Down sample (of this frame or an earlier one): where the current stroke started.
[[nodiscard]] const PenState& lastPenDown();
/// This frame's finger events, oldest first.
[[nodiscard]] std::span<const TouchSample> touchSamples();
/// The fingers down after this frame's events, in the order they went down.
[[nodiscard]] std::span<const Finger> fingers();
/// The system pinch's scale change this frame (1 without one).
[[nodiscard]] float pinchScale();

/// A window position in ImGui's coordinates.
[[nodiscard]] ImVec2 toImGui(float x, float y);

/// Forgets everything (tests).
void reset();

/// At most this many samples wait for a frame, of each kind; older ones are dropped (a minimized app that doesn't
/// render while a pen moves).
inline constexpr std::size_t maxPending = 4096;

} // namespace imlui::pointer

module :private;

namespace imlui::pointer {

namespace {

template <class T>
struct Stamped {
    int frame; ///< the frame it belongs to
    T value;
};

/// The frame an event fed now belongs to: the next one (see the module comment).
int nextFrame() { return ImGui::GetCurrentContext() ? ImGui::GetFrameCount() + 1 : 0; }

struct Input {
    // fed
    std::uint64_t presses = 0;      ///< the last number given to a contact (PenState::press, Finger::press)
    PenState penLive;               ///< the pen after every event fed so far
    bool penDirty = false;          ///< penLive changed since the last sample: a Move (or Hover) to emit
    std::uint64_t penDirtyTime = 0; ///< the event time of that change (events of one update share theirs)
    int penDirtyFrame = 0;
    std::vector<Finger> fingersLive; ///< the fingers down after every event fed so far
    std::deque<Stamped<PenSample>> penPending;
    std::deque<Stamped<TouchSample>> touchPending;
    std::deque<Stamped<float>> pinchPending;
    // this frame's
    int frame = -1;
    std::vector<PenSample> penFrame;
    std::vector<TouchSample> touchFrame;
    std::vector<Finger> fingersNow;
    PenState penNow;
    PenState penDown;
    float pinchNow = 1.0f;
};

Input& input() {
    static Input in;
    return in;
}

template <class T>
void push(std::deque<Stamped<T>>& queue, T value, int frame) {
    if (queue.size() >= maxPending) queue.pop_front();
    queue.push_back({frame, std::move(value)});
}

/// Emits the pending Move of a pen that changed while down, or Hover while up.
void flushPen(Input& in) {
    if (!in.penDirty) return;
    in.penDirty = false;
    push(in.penPending, PenSample{in.penLive.down ? PenPhase::Move : PenPhase::Hover, in.penLive}, in.penDirtyFrame);
}

/// A change from an event at `time`: a change of another update emits the last one's sample first.
void penChanged(Input& in, std::uint64_t time) {
    if (in.penDirty && time != in.penDirtyTime) flushPen(in);
    if (!in.penLive.down && !in.penLive.inProximity) return;
    if (!in.penDirty) in.penDirtyFrame = nextFrame();
    in.penDirty = true;
    in.penDirtyTime = time;
}

/// Follows a finger's event in `fingers`.
void apply(std::vector<Finger>& fingers, const TouchSample& s) {
    const auto it = std::ranges::find(fingers, s.id, &Finger::id);
    if (s.phase == TouchPhase::Down || s.phase == TouchPhase::Move) {
        if (it == fingers.end()) {
            fingers.push_back({s.id, s.x, s.y, s.pressure, s.press});
        } else {
            *it = {s.id, s.x, s.y, s.pressure, s.press};
        }
    } else if (it != fingers.end()) {
        fingers.erase(it);
    }
}

/// Takes the events that belong to the current frame, once a frame. Those of earlier frames, on which nothing asked,
/// only leave their state: they aren't this frame's samples.
Input& current() {
    Input& in = input();
    const int frame = ImGui::GetCurrentContext() ? ImGui::GetFrameCount() : 0;
    if (frame == in.frame) return in;
    in.frame = frame;
    // A pen change still waiting for the next event of its update belongs to the frame it was fed for.
    if (in.penDirty && in.penDirtyFrame <= frame) flushPen(in);
    in.penFrame.clear();
    while (!in.penPending.empty() && in.penPending.front().frame <= frame) {
        const auto& [sampleFrame, s] = in.penPending.front();
        if (sampleFrame == frame) in.penFrame.push_back(s);
        if (s.phase == PenPhase::Down) in.penDown = s.state;
        in.penNow = s.state;
        in.penPending.pop_front();
    }
    // The state: the last sample's, or with nothing left waiting the live one, which has the proximity changes too.
    if (in.penPending.empty() && !in.penDirty) in.penNow = in.penLive;
    in.touchFrame.clear();
    while (!in.touchPending.empty() && in.touchPending.front().frame <= frame) {
        const auto& [sampleFrame, s] = in.touchPending.front();
        if (sampleFrame == frame) in.touchFrame.push_back(s);
        apply(in.fingersNow, s);
        in.touchPending.pop_front();
    }
    // Likewise the fingers: the live ones also know the events a full queue dropped (a lift among them).
    if (in.touchPending.empty()) in.fingersNow = in.fingersLive;
    in.pinchNow = 1.0f;
    while (!in.pinchPending.empty() && in.pinchPending.front().frame <= frame) {
        if (in.pinchPending.front().frame == frame) in.pinchNow *= in.pinchPending.front().value;
        in.pinchPending.pop_front();
    }
    return in;
}

} // namespace

void penProximity(bool in) {
    Input& s = input();
    if (!in && s.penLive.down) penTouch(false, s.penLive.eraser, s.penDirtyTime);
    flushPen(s);
    s.penLive.inProximity = in;
}

void penMotion(float x, float y, std::uint64_t time) {
    Input& s = input();
    if (s.penLive.x == x && s.penLive.y == y) return;
    s.penLive.x = x;
    s.penLive.y = y;
    s.penLive.inProximity = true;
    penChanged(s, time);
}

void penTouch(bool down, bool eraser, std::uint64_t time) {
    Input& s = input();
    if (s.penLive.down == down && s.penLive.eraser == eraser) return;
    // The changes of its own update come before it (SDL sends a contact last, after the motion and axes): a Down shows
    // them, so they aren't a Hover of their own, but an earlier update's are. An Up comes first, so what is pending is
    // the update before it.
    if (!down || s.penDirtyTime != time) flushPen(s);
    s.penDirty = false;
    if (down && !s.penLive.down) s.penLive.press = ++s.presses;
    s.penLive.down = down;
    s.penLive.eraser = eraser;
    s.penLive.inProximity = true;
    if (!down) s.penLive.pressure = 0.0f;
    push(s.penPending, PenSample{down ? PenPhase::Down : PenPhase::Up, s.penLive}, nextFrame());
}

void penButton(int button, bool down, std::uint64_t time) {
    if (button < 1 || button > 32) return;
    Input& s = input();
    const std::uint32_t bit = 1u << static_cast<unsigned>(button - 1);
    const std::uint32_t buttons = down ? s.penLive.buttons | bit : s.penLive.buttons & ~bit;
    if (buttons == s.penLive.buttons) return;
    s.penLive.buttons = buttons;
    penChanged(s, time);
}

void penAxis(PenAxis axis, float value, std::uint64_t time) {
    Input& s = input();
    float* field = nullptr;
    switch (axis) {
    case PenAxis::Pressure: field = &s.penLive.pressure; break;
    case PenAxis::TiltX: field = &s.penLive.tiltX; break;
    case PenAxis::TiltY: field = &s.penLive.tiltY; break;
    case PenAxis::Distance: field = &s.penLive.distance; break;
    case PenAxis::Rotation: field = &s.penLive.rotation; break;
    case PenAxis::Slider: field = &s.penLive.slider; break;
    case PenAxis::TangentialPressure: field = &s.penLive.tangentialPressure; break;
    }
    if (!field || *field == value || !std::isfinite(value)) return;
    *field = value;
    penChanged(s, time);
}

void touch(TouchPhase phase, std::uint64_t id, float x, float y, float pressure) {
    Input& in = input();
    const auto held = std::ranges::find(in.fingersLive, id, &Finger::id);
    const std::uint64_t press = held != in.fingersLive.end() ? held->press : ++in.presses;
    const TouchSample sample{phase, id, x, y, std::isfinite(pressure) ? pressure : 1.0f, press};
    apply(in.fingersLive, sample);
    push(in.touchPending, sample, nextFrame());
}

void pinch(float scale) {
    if (!(scale > 0.0f) || !std::isfinite(scale)) return;
    push(input().pinchPending, scale, nextFrame());
}

std::span<const PenSample> penSamples() { return current().penFrame; }
const PenState& pen() { return current().penNow; }
const PenState& lastPenDown() { return current().penDown; }
std::span<const TouchSample> touchSamples() { return current().touchFrame; }
std::span<const Finger> fingers() { return current().fingersNow; }
float pinchScale() { return current().pinchNow; }

ImVec2 toImGui(float x, float y) {
    const ImGuiViewport* vp = ImGui::GetCurrentContext() ? ImGui::GetMainViewport() : nullptr;
    return vp ? ImVec2{vp->Pos.x + x, vp->Pos.y + y} : ImVec2{x, y};
}

void reset() {
    const std::uint64_t presses = input().presses; // these go on: an element may still hold one
    input() = Input{};
    input().presses = presses;
}

namespace {

// The cache registry (imlui.diag.cache_registry): its size and bound.
/// The pen, touch and pinch events fed and not taken yet (each queue capped at maxPending), and this frame's.
const bool registeredInput =
    diag::registerCache("pointer.pending", diag::Bound::cap(6 * maxPending), [](const diag::CacheContext&) {
        const Input& in = input();
        return diag::CacheSize{.entries = in.penPending.size() + in.touchPending.size() + in.pinchPending.size() +
                                          in.penFrame.size() + in.touchFrame.size() + in.fingersNow.size()};
    });

} // namespace

} // namespace imlui::pointer
