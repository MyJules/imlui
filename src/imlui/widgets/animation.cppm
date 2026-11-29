// Per-id animated values (animate(), tween(), spring(), animateColor()) and the Material hover/press state layer made
// of one.
//
// Every function here is called every frame with the value's current target, keyed by an ImGuiID, and returns this
// frame's value: the widget keeps no state of its own, and a target that changes mid-way just bends the motion. They
// share one store per ImGui context, request a frame while a value moves and stop once it has settled, so on-demand
// rendering idles as soon as nothing moves. A value steps once a frame: asked for again in the same frame (a layout
// reads a size on several passes; two widgets share an id), it answers with that frame's value.
export module imlui.widgets.animation;

import std;

import imgui;
import imlui.ui.frame_request;

export namespace imlui::md {

/// The settling distances of animate() and spring(). A fraction (an opacity, a 0..1 progress) needs a fine one to end
/// without a visible step; a length doesn't: with the fraction's, a tab indicator sliding 300px kept requesting frames
/// about 20 frames after it had come within a quarter pixel, where nothing visible moves any more.
inline constexpr float fractionEpsilon = 0.0015f;
inline constexpr float pixelEpsilon = 0.25f;

/// Smoothly moves a per-id stored value towards `target`, exponentially: each second closes the same share of the
/// distance whatever the frame rate. `speed` is tuned for 60 Hz, where a frame closes `speed / 60` of the distance (a
/// speed of 60 or more, or one that isn't positive, jumps to the target).
///
/// Requests another frame while it moves. A non-finite target is ignored (the stored value stays); a non-finite stored
/// value jumps to the target. The first call for an id starts at `target`. Values are kept per ImGui context, in a hash
/// map of imlui's (not the window's ImGuiStorage, a sorted vector: a page showing thousands of widgets for the first
/// time inserted into it in quadratic time); one not asked for in animateKeepFrames frames is dropped (its widget
/// starts at its target again, as if at rest). The value settles on the target (and stops requesting frames) once
/// within `epsilon` of it: the default suits a 0..1 fraction; a value in pixels or dp passes pixelEpsilon.
float animate(ImGuiID id, float target, float speed = 14.0f, float epsilon = fractionEpsilon);

/// tween()'s curves: the progress drawn over the time. The names are the usual ones (easings.net); Standard is
/// Material 3's standard easing, cubic-bezier(0.2, 0, 0, 1).
enum class Easing : std::uint8_t {
    Linear,
    InQuad,
    OutQuad,
    InOutQuad,
    InCubic,
    OutCubic,
    InOutCubic,
    OutBack, ///< overshoots the target by about 10% before it settles
    Standard,
};
/// The easings' names, as a script spells them ("outCubic"). imlui.ui.enum_names's EnumNames<Easing> reads its
/// values from here, so Lua and C++ take the same names.
inline constexpr std::pair<Easing, std::string_view> easingNames[] = {
    {Easing::Linear, "linear"},         {Easing::InQuad, "inQuad"},   {Easing::OutQuad, "outQuad"},
    {Easing::InOutQuad, "inOutQuad"},   {Easing::InCubic, "inCubic"}, {Easing::OutCubic, "outCubic"},
    {Easing::InOutCubic, "inOutCubic"}, {Easing::OutBack, "outBack"}, {Easing::Standard, "standard"},
};
/// The easing named `name` (case-sensitive, one of easingNames), or none.
[[nodiscard]] std::optional<Easing> easingByName(std::string_view name);
/// The eased progress at `t`: 0 at or before 0 (and for NaN), 1 at or after 1. OutBack passes 1 in between.
[[nodiscard]] float ease(Easing easing, float t);

/// Moves a per-id stored value to `target` in `durationSeconds`, along `easing`. A target that changes restarts the
/// move from the current value, for the whole duration again. A duration that isn't positive jumps to the target. Like
/// animate(): requests frames until the duration has passed, the first call starts at `target`, a non-finite target is
/// ignored.
float tween(ImGuiID id, float target, float durationSeconds, Easing easing = Easing::Standard);

/// Moves a per-id stored value to `target` as a spring that keeps its velocity: a target that changes mid-way bends
/// the motion instead of restarting it. `stiffness` is k in a = -k (x - target) - c v; `damping` is the damping ratio
/// (1 critical: the fastest without overshoot; below 1 it overshoots and rings; at least 0.05, so a value can't ring
/// forever). Settles (and stops requesting frames) once both the distance and the velocity per second are within
/// `epsilon`. Like animate(): the first call starts at `target` at rest, a non-finite target is ignored.
float spring(ImGuiID id, float target, float stiffness = 170.0f, float damping = 1.0f, float epsilon = fractionEpsilon);

/// animate() for a color: each channel on its own (0..1 channels, settling within fractionEpsilon).
ImVec4 animateColor(ImGuiID id, ImVec4 target, float speed = 14.0f);

/// Puts the value of `id` at `value`, at rest, as if it had settled there on the previous frame (creating it): the next
/// call, in this frame too, moves on from there. For a value that must not be eased (a widget set it itself and wrote
/// it back), or one to start from that the store dropped. A non-finite `value` does nothing.
void jumpTo(ImGuiID id, float value);
/// Drops the value of `id`: the next call starts at its target, as on its first call.
void forget(ImGuiID id);
/// Whether the store holds a value for `id` (asked for within the last animateKeepFrames frames, in this context).
[[nodiscard]] bool hasValue(ImGuiID id);

/// Frames a value of these functions is kept without being asked for.
inline constexpr int animateKeepFrames = 600;
/// Hover/press state-layer opacity (Material: 8% hover, 10% pressed), animated.
float stateLayer(ImGuiID id, bool hovered, bool active);

} // namespace imlui::md

module :private;

namespace imlui::md {

namespace {

/// Which function moves a value: each keeps its own state in Animated, so an id asked for by another kind starts over
/// from where it is.
enum class Kind : std::uint8_t { Smooth, Tween, Spring };

/// A value of the store: its id, with the state every kind needs.
struct Animated {
    float value;
    float from;     ///< tween: where the current move started
    float target;   ///< where it goes (a tween: a different target restarts it)
    float elapsed;  ///< tween: seconds into the move; infinite when it is done
    float velocity; ///< spring: per second
    int used;       ///< the frame it was last asked for
    Kind kind;
    bool moving; ///< it requested a frame when last asked for
};
struct AnimatedValues {
    ImGuiContext* context = nullptr;
    int swept = 0;
    int lastFrame = 0; ///< the frame of the last call
    std::unordered_map<ImGuiID, Animated> byId;
};
AnimatedValues animated; // main thread only, like all ImGui code

constexpr float done = std::numeric_limits<float>::infinity();

/// The largest step after a value rested. The first frame after an idle wait has a long DeltaTime (all of the wait):
/// capping it keeps a transition that starts then (hover, press) from jumping to its end. A value that was moving on
/// the previous frame asked for this one, so the loop didn't sleep and DeltaTime is real time: there it isn't capped,
/// or steady frames slower than 30 Hz would run the animations in slow motion.
constexpr float idleStepCap = 1.0f / 30.0f;

/// The store of the current context: emptied when the context changed. Drops the values unused for animateKeepFrames
/// frames, looking for them every 64 frames.
std::unordered_map<ImGuiID, Animated>& store() {
    const int frame = ImGui::GetFrameCount();
    // A frame count that went back is a new context too: one created where a destroyed one was (the allocator reuses
    // the address; the tests' harnesses do) would otherwise inherit its values.
    if (animated.context != ImGui::GetCurrentContext() || frame < animated.lastFrame) {
        animated.byId.clear();
        animated.context = ImGui::GetCurrentContext();
        animated.swept = frame;
    }
    animated.lastFrame = frame;
    if (frame - animated.swept >= 64) {
        animated.swept = frame;
        std::erase_if(animated.byId, [&](const auto& e) { return frame - e.second.used >= animateKeepFrames; });
    }
    return animated.byId;
}

/// A value asked for, with this frame's time step. `again`: it was asked for in this frame already, so it doesn't step
/// (dt is 0): a layout that reads a size on each of its passes sees one value a frame, which moves at the frame rate.
struct Step {
    Animated& a;
    float dt;
    bool again;
};

/// The value of `id` for `kind` and this frame's time step. Created at `initial` (at rest) on its first use, and reset
/// to rest where it is when it was another kind's.
Step animatedValue(ImGuiID id, float initial, Kind kind) {
    auto& byId = store();
    const int frame = ImGui::GetFrameCount();
    const auto [it, created] = byId.try_emplace(id, Animated{initial, initial, initial, done, 0.0f, frame, kind, false});
    Animated& a = it->second;
    const bool again = !created && a.used == frame;
    if (!created && a.kind != kind) a = Animated{a.value, a.value, a.value, done, 0.0f, a.used, kind, false};
    float dt = ImGui::GetIO().DeltaTime;
    const bool continuing = a.moving && frame - a.used == 1;
    if (!continuing) dt = std::min(dt, idleStepCap);
    if (!(dt > 0.0f) || again) dt = 0.0f; // NaN too
    a.used = frame;
    return {a, dt, again};
}

/// A call in a frame that stepped the value already: no step, this frame's value. A target that differs (a handler ran
/// in between) is taken for the next frame's step: a tween restarts from here, and the value asks for that frame.
float repeated(Animated& a, float target) {
    if (std::isfinite(target) && target != a.target) {
        if (a.kind == Kind::Tween) {
            a.from = a.value;
            a.elapsed = 0.0f;
        }
        a.target = target;
        a.moving = true;
        requestFrame();
    }
    return std::isfinite(a.value) ? a.value : 0.0f;
}

/// What every function returns for a non-finite target: the value stays (it would never converge and request frames
/// forever, e.g. a Slider value of 0/0).
float ignoreTarget(Animated& a) {
    a.moving = false;
    return std::isfinite(a.value) ? a.value : 0.0f;
}

/// Ends the frame's step: settled on the target, or moving and asking for the next frame.
float settle(Animated& a, float target, bool settled) {
    a.moving = !settled;
    if (settled) {
        a.value = target;
        a.velocity = 0.0f;
    } else {
        requestFrame();
    }
    return a.value;
}

/// animate()'s share of the distance closed in `dt` seconds. The speeds were tuned for the old per-frame step,
/// `dt * speed` (capped at 1), which at 60 Hz closes speed/60 per frame. The exp form's own rate `speed` would close
/// 1 - exp(-speed/60) instead, about 11% less at the usual 14..22 and noticeably slower; so the speed is mapped to the
/// rate that closes exactly speed/60 per 60 Hz frame, and every existing speed feels the same at 60 Hz.
float smoothShare(float speed, float dt) {
    constexpr float tunedRate = 60.0f;
    if (!(speed > 0.0f && speed < tunedRate)) return 1.0f; // the old step jumped there too (a speed <= 0 never ended)
    const float rate = -tunedRate * std::log1p(-speed / tunedRate);
    return 1.0f - std::exp(-rate * dt);
}

/// A cubic-bezier(x1, y1, x2, y2) easing (CSS's timing functions), at `t` in 0..1. The curve's x grows with its
/// parameter (x1 and x2 are in 0..1), so a bisection finds the parameter where x is `t`: 20 halvings are below a
/// float's precision of 0..1.
float cubicBezier(float x1, float y1, float x2, float y2, float t) {
    const auto at = [](float p1, float p2, float u) {
        const float v = 1.0f - u;
        return 3.0f * v * v * u * p1 + 3.0f * v * u * u * p2 + u * u * u;
    };
    float lo = 0.0f, hi = 1.0f;
    for (int i = 0; i < 20; ++i) {
        const float mid = 0.5f * (lo + hi);
        (at(x1, x2, mid) < t ? lo : hi) = mid;
    }
    return at(y1, y2, 0.5f * (lo + hi));
}

/// A key of its own for animateColor()'s channel `c` of `id` (an odd multiplier spreads the ids like ImGui's hashes).
ImGuiID channelId(ImGuiID id, unsigned c) { return (id + c + 1u) * 0x9E3779B1u; }

} // namespace

float animate(ImGuiID id, float target, float speed, float epsilon) {
    auto [a, dt, again] = animatedValue(id, target, Kind::Smooth);
    if (again) return repeated(a, target);
    if (!std::isfinite(target)) return ignoreTarget(a);
    if (!std::isfinite(a.value)) a.value = target;
    a.target = target;
    a.value += (target - a.value) * smoothShare(speed, dt);
    return settle(a, target, std::fabs(a.value - target) < epsilon);
}

std::optional<Easing> easingByName(std::string_view name) {
    for (const auto& [easing, n] : easingNames)
        if (n == name) return easing;
    return std::nullopt;
}

float ease(Easing easing, float t) {
    if (!(t > 0.0f)) return 0.0f;
    if (!(t < 1.0f)) return 1.0f;
    const float r = 1.0f - t; // the time left
    switch (easing) {
    case Easing::Linear: return t;
    case Easing::InQuad: return t * t;
    case Easing::OutQuad: return 1.0f - r * r;
    case Easing::InOutQuad: return t < 0.5f ? 2.0f * t * t : 1.0f - 2.0f * r * r;
    case Easing::InCubic: return t * t * t;
    case Easing::OutCubic: return 1.0f - r * r * r;
    case Easing::InOutCubic: return t < 0.5f ? 4.0f * t * t * t : 1.0f - 4.0f * r * r * r;
    case Easing::OutBack: {
        constexpr float overshoot = 1.70158f; // Penner's constant: a 10% overshoot
        return 1.0f - (overshoot + 1.0f) * r * r * r + overshoot * r * r;
    }
    case Easing::Standard: return cubicBezier(0.2f, 0.0f, 0.0f, 1.0f, t);
    }
    return t;
}

float tween(ImGuiID id, float target, float durationSeconds, Easing easing) {
    auto [a, dt, again] = animatedValue(id, target, Kind::Tween);
    if (again) return repeated(a, target);
    if (!std::isfinite(target)) return ignoreTarget(a);
    if (!std::isfinite(a.value)) a = Animated{target, target, target, done, 0.0f, a.used, Kind::Tween, false};
    if (target != a.target) {
        a.from = a.value;
        a.target = target;
        a.elapsed = 0.0f;
    }
    a.elapsed += dt;
    // Not `elapsed >= duration`: a duration that isn't positive, or is NaN, is done at once too.
    if (!(a.elapsed < durationSeconds)) {
        a.elapsed = done;
        return settle(a, target, true);
    }
    a.value = a.from + (target - a.from) * ease(easing, a.elapsed / durationSeconds);
    return settle(a, target, false);
}

float spring(ImGuiID id, float target, float stiffness, float damping, float epsilon) {
    auto [a, dt, again] = animatedValue(id, target, Kind::Spring);
    if (again) return repeated(a, target);
    if (!std::isfinite(target)) {
        a.velocity = 0.0f;
        return ignoreTarget(a);
    }
    if (!std::isfinite(a.value) || !std::isfinite(a.velocity)) {
        a.value = target;
        a.velocity = 0.0f;
    }
    a.target = target;
    if (!(stiffness > 0.0f) || !std::isfinite(stiffness)) return settle(a, target, true);
    constexpr float minDamping = 0.05f;
    const float ratio = std::isfinite(damping) ? std::max(damping, minDamping) : 1.0f;
    const float omega = std::sqrt(stiffness);
    const float friction = 2.0f * ratio * omega;
    // Semi-implicit Euler (the velocity first, the position from the new velocity) in substeps short enough to be
    // stable for any stiffness and damping: h * (friction + 2 omega) <= 1 keeps h * omega <= 1/2 and h * friction <= 1,
    // inside the method's stability region, and the damping never reverses the velocity. At the 1/240 s ceiling a 60 Hz
    // frame takes 4 substeps; a step longer than maxSubsteps of them (a stall) is cut there, so a frame stays cheap.
    constexpr float maxSubstep = 1.0f / 240.0f;
    constexpr int maxSubsteps = 1000;
    const float hMax = std::min(maxSubstep, 1.0f / (friction + 2.0f * omega));
    const float t = std::min(dt, hMax * static_cast<float>(maxSubsteps));
    const int n = std::max(1, static_cast<int>(std::ceil(t / hMax)));
    const float h = t / static_cast<float>(n);
    for (int i = 0; i < n; ++i) {
        a.velocity += (-stiffness * (a.value - target) - friction * a.velocity) * h;
        a.value += a.velocity * h;
    }
    return settle(a, target, std::fabs(a.value - target) < epsilon && std::fabs(a.velocity) < epsilon);
}

ImVec4 animateColor(ImGuiID id, ImVec4 target, float speed) {
    return {animate(channelId(id, 0), target.x, speed), animate(channelId(id, 1), target.y, speed),
            animate(channelId(id, 2), target.z, speed), animate(channelId(id, 3), target.w, speed)};
}

void jumpTo(ImGuiID id, float value) {
    if (!std::isfinite(value)) return;
    auto& byId = store();
    // Last asked for on the previous frame, at rest: the next call steps (by a first step's capped time), even in this
    // frame. Its kind stays, so the next call of that kind moves on from here without a reset.
    const int previous = ImGui::GetFrameCount() - 1;
    const auto [it, created] =
        byId.try_emplace(id, Animated{value, value, value, done, 0.0f, previous, Kind::Smooth, false});
    if (!created) it->second = Animated{value, value, value, done, 0.0f, previous, it->second.kind, false};
}

void forget(ImGuiID id) { store().erase(id); }

bool hasValue(ImGuiID id) { return store().contains(id); }

float stateLayer(ImGuiID id, bool hovered, bool active) {
    return animate(id + 0x5157, active ? 0.10f : (hovered ? 0.08f : 0.0f), 22.0f);
}

} // namespace imlui::md
