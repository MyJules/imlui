// The animation core: per-id animated values (animate(), tween(), spring(), animateColor()) in one store.
//
// A runtime service, like the clock and the frame requests it uses: the common props that ease (imlui.types.transition,
// imlui.types.presence, imlui.types.props, the property sync of imlui.types.registry) and the widgets and skins all
// step their motion here (namespace imlui::motion). The Material skin's imlui.skin.material.animation re-exports it
// with its state layer.
//
// Every function here is called every frame with the value's current target, keyed by an ImGuiID, and returns this
// frame's value: the widget keeps no state of its own, and a target that changes mid-way just bends the motion. They
// share one store per ImGui context (an IdMap: a Material control asks it about three times a frame), request a frame
// while a value moves and stop once it has settled, so on-demand rendering idles as soon as nothing moves. A value
// steps once a frame: asked for again in the same frame (a layout reads a size on several passes; two widgets share an
// id), it answers with that frame's value.
//
// Reduced motion (reduced()): every value is at its target at once, so a surface appears, a thumb moves and a handler
// that waits for the end of a transition runs without the time in between. What isn't decoration still moves: a fling
// or a drag, a busy indicator, and what an app draws by the clock (it asks isReducedMotion()).
//
// A value also settles once a frame's step left it where it was: near a large target (a typed prop of 300, a
// position of 1e5) a step closes less than half a float's resolution, so the value would stand a hair off the target
// with a velocity or distance above the epsilon, and ask for frames forever.
export module imlui.runtime.animation;

import std;

import imgui;
import imlui.runtime.context_key;
import imlui.runtime.frame_request;
import imlui.runtime.id_map;
import imlui.theme.system_colors;
import imlui.theme.theme;
import imlui.diag.cache_registry;

export namespace imlui::motion {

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
/// within `epsilon` of it (the default suits a 0..1 fraction; a value in pixels or dp passes pixelEpsilon), or once a
/// frame's step no longer moves it (a large value, where the step is below a float's resolution).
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

/// A CSS cubic-bezier(x1, y1, x2, y2) timing function (a design system's motion curve, Fluent 2's curveEasyEase):
/// x1 and x2 in 0..1, so the curve's time grows with its parameter.
struct CubicBezier {
    float x1 = 0, y1 = 0, x2 = 1, y2 = 1;
    friend bool operator==(const CubicBezier&, const CubicBezier&) = default;
};
/// The eased progress of `curve` at `t`: 0 at or before 0 (and for NaN), 1 at or after 1.
[[nodiscard]] float ease(const CubicBezier& curve, float t);

/// Moves a per-id stored value to `target` in `durationSeconds`, along `easing`. A target that changes while it moves
/// bends the curve towards the new one and keeps its progress: the move still ends when the first one would have, and
/// a target that changes every frame (a progress ramp) is followed at the same pace at any frame rate. Near the curve's
/// end (or past it, OutBack's overshoot), and at rest, a new target starts over from the current value for the whole
/// duration. A duration that isn't positive jumps to the target. Like animate(): requests frames until the duration
/// has passed, the first call starts at `target`, a non-finite target is ignored. For a target that moves all the time
/// spring() suits better: it keeps its velocity, where a tween's curve starts over at rest after each duration.
float tween(ImGuiID id, float target, float durationSeconds, Easing easing = Easing::Standard);
/// tween() along a cubic-bezier `curve`. A move whose curve changes on the way (an exit curve after an enter one)
/// bends from where it is along the new curve, without a jump.
float tween(ImGuiID id, float target, float durationSeconds, const CubicBezier& curve);

/// Moves a per-id stored value to `target` as a spring that keeps its velocity: a target that changes mid-way bends
/// the motion instead of restarting it. `stiffness` is k in a = -k (x - target) - c v; `damping` is the damping ratio
/// (1 critical: the fastest without overshoot; below 1 it overshoots and rings; at least 0.05, so a value can't ring
/// forever, and at most 10, so it can't creep forever). A stiffness above a million, there within a frame or two,
/// counts as a million. Settles (and stops requesting frames) once both the distance and the velocity per second are
/// within `epsilon`, or once a frame's step no longer moves it (a large value, where a substep's move is below a
/// float's resolution). Like animate(): the first call starts at `target` at rest, a non-finite target is ignored.
float spring(ImGuiID id, float target, float stiffness = 170.0f, float damping = 1.0f, float epsilon = fractionEpsilon);

/// animate() for a color: each channel on its own (0..1 channels, settling within fractionEpsilon).
ImVec4 animateColor(ImGuiID id, ImVec4 target, float speed = 14.0f);
/// The id of channel `channel` (0..3: r, g, b, a) of color `id`: animateColor() keeps each under its own. The channel
/// is hashed with `id` as the seed, so adjacent ids' channels don't collide.
[[nodiscard]] ImGuiID channelId(ImGuiID id, unsigned channel);

/// Puts the value of `id` at `value`, at rest, as if it had settled there on the previous frame (creating it): the next
/// call, in this frame too, moves on from there. For a value that must not be eased (a widget set it itself and wrote
/// it back), or one to start from that the store dropped. A non-finite `value` does nothing.
void jumpTo(ImGuiID id, float value);
/// Drops the value of `id`: the next call starts at its target, as on its first call.
void forget(ImGuiID id);
/// Whether the store holds a value for `id` (asked for within the last animateKeepFrames frames, in this context).
[[nodiscard]] bool hasValue(ImGuiID id);
/// The value the store holds for `id` (what the last call returned, or jumpTo() put there), or none.
[[nodiscard]] std::optional<float> valueOf(ImGuiID id);

/// Whether the UI moves without animations: as the theme says (Theme::reducedMotion), else as the OS does.
[[nodiscard]] bool reduced();

/// Frames a value of these functions is kept without being asked for.
inline constexpr int animateKeepFrames = 600;

} // namespace imlui::motion

module :private;

namespace imlui::motion {

namespace {

/// Which function moves a value: each keeps its own state in Animated, so an id asked for by another kind starts over
/// from where it is.
enum class Kind : std::uint8_t { Smooth, Tween, Spring };

constexpr float done = std::numeric_limits<float>::infinity();

/// A value of the store: its id, with the state every kind needs.
struct Animated {
    float value;
    float from = value;    ///< tween: where the current curve starts (solved again when the target changes)
    float target = value;  ///< where it goes
    float elapsed = done;  ///< tween: seconds into the move; infinite when it is done
    float velocity = 0.0f; ///< spring: per second
    float duration = 0.0f; ///< tween: of the current move, in seconds
    int used = 0;          ///< the frame it was last asked for
    int contested = -1;    ///< the last frame a repeated call changed the target (see repeated())
    Kind kind = Kind::Smooth;
    Easing easing = Easing::Linear; ///< tween: of the current move
    bool bezier = false;            ///< tween: the current move follows `curve`, not `easing`
    CubicBezier curve{};            ///< tween: the current move's cubic-bezier, when `bezier`
    bool moving = false;            ///< it requested a frame when last asked for
};

/// A value at rest at `value`, last asked for on frame `used`.
Animated atRest(float value, int used, Kind kind) { return {.value = value, .used = used, .kind = kind}; }
struct AnimatedValues {
    std::uint64_t context = 0; ///< the key of the ImGui context the values are of (contextKey())
    int swept = 0;
    /// Open addressing (imlui.runtime.id_map): an insertion or an erasure may move every value, so a function here
    /// holds at most one Animated& and drops it before the next store() call.
    IdMap<Animated> byId;
};
AnimatedValues animated; // main thread only, like all ImGui code

/// The largest step after a value rested. The first frame after an idle wait has a long DeltaTime (all of the wait):
/// capping it keeps a transition that starts then (hover, press) from jumping to its end. A value that was moving on
/// the previous frame asked for this one, so the loop didn't sleep and DeltaTime is real time: there it isn't capped,
/// or steady frames slower than 30 Hz would run the animations in slow motion.
constexpr float idleStepCap = 1.0f / 30.0f;

/// The store of the current context: emptied when the context changed. Drops the values unused for animateKeepFrames
/// frames, looking for them every 64 frames.
IdMap<Animated>& store() {
    const int frame = ImGui::GetFrameCount();
    if (animated.context != contextKey()) {
        animated.byId.clear();
        animated.context = contextKey();
        animated.swept = frame;
    }
    if (frame - animated.swept >= 64) {
        animated.swept = frame;
        animated.byId.eraseIf([&](std::uint64_t, const Animated& a) { return frame - a.used >= animateKeepFrames; });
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
    Animated* found = byId.find(id);
    const bool created = found == nullptr;
    if (created) {
        found = &byId[id];
        *found = atRest(initial, frame, kind);
    }
    Animated& a = *found;
    const bool again = !created && a.used == frame;
    if (!created && a.kind != kind) a = atRest(a.value, a.used, kind);
    float dt = ImGui::GetIO().DeltaTime;
    const bool continuing = a.moving && frame - a.used == 1;
    if (!continuing) dt = std::min(dt, idleStepCap);
    if (!(dt > 0.0f) || again) dt = 0.0f; // NaN too
    a.used = frame;
    return {a, dt, again};
}

/// A tween's move towards a new `target`, from where it is. Under way, it keeps its progress and the curve bends:
/// `from` is solved so that the curve to the new target passes through the value now (value = from + (target - from)
/// * e, at e = ease(progress)), and value and progress go on without a jump; the move ends when the first one would
/// have. (Restarting on each change made a target that changes every frame lag by how often it changed: a high frame
/// rate restarted the curve's slow start more often, and hardly moved.) Near the curve's end the solved start runs off
/// (1 - e goes to 0, and below it past OutBack's overshoot): there, and at rest, it starts over for a whole duration.
/// A value that is on the new target already rests there.
/// The eased progress of a tween's current move at `t`.
float easeOf(const Animated& a, float t);

void retarget(Animated& a, float target) {
    constexpr float minRemaining = 0.02f;
    if (a.value != target && a.elapsed < a.duration) {
        const float e = easeOf(a, a.elapsed / a.duration);
        if (1.0f - e >= minRemaining) {
            a.from = (a.value - target * e) / (1.0f - e);
            a.target = target;
            return;
        }
    }
    a.from = a.value;
    a.target = target;
    a.elapsed = a.value == target ? done : 0.0f; // already there: nothing to move
}

/// A call in a frame that stepped the value already: no step, this frame's value. A target that differs (a handler ran
/// in between) is taken for the next frame's step (a tween bends towards it, see retarget()), and the value asks for
/// that frame. Two readers that keep disagreeing (each frame's step, then another call with another target) would ask
/// forever: a repeated call that changed the target on the previous frame too still takes its target (the last
/// writer's, for the next frame), but asks for no frame. The value then moves while the step's own target moves it.
float repeated(Animated& a, float target) {
    if (std::isfinite(target) && target != a.target) {
        if (a.kind == Kind::Tween) retarget(a, target);
        a.target = target;
        const int frame = ImGui::GetFrameCount();
        const bool persists = a.contested == frame - 1;
        a.contested = frame;
        if (!persists) {
            a.moving = true;
            requestFrame();
        }
    }
    return std::isfinite(a.value) ? a.value : 0.0f;
}

/// What every function returns for a non-finite target: the value stays (it would never converge and request frames
/// forever, e.g. a Slider value of 0/0).
float ignoreTarget(Animated& a) {
    a.moving = false;
    return std::isfinite(a.value) ? a.value : 0.0f;
}

/// Whether a step of `dt` left the value where it was (`before`), near `target`: closer than a float resolves there, so
/// it can't get any closer. The distance is bounded (about 1e-4 of the target) so that a step that only rounded away
/// because it was minute (a tiny time step) doesn't jump a visible distance.
bool stuck(const Animated& a, float before, float target, float dt, float epsilon) {
    if (!(dt > 0.0f) || a.value != before) return false;
    const float magnitude = std::fabs(target);
    const float ulp = std::nextafter(magnitude, done) - magnitude;
    return std::fabs(a.value - target) <= std::max(epsilon, 1024.0f * ulp);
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

} // namespace

bool reduced() { return theme().reducedMotion.value_or(systemColors().reducedMotion.value_or(false)); }

float animate(ImGuiID id, float target, float speed, float epsilon) {
    auto [a, dt, again] = animatedValue(id, target, Kind::Smooth);
    if (again) return repeated(a, target);
    if (!std::isfinite(target)) return ignoreTarget(a);
    if (!std::isfinite(a.value)) a.value = target;
    a.target = target;
    // At rest on the target (a state layer that isn't hovered, every frame): what the step below would settle on,
    // without its exp and log.
    if ((a.value == target && epsilon > 0.0f) || reduced()) return settle(a, target, true);
    const float before = a.value;
    a.value += (target - a.value) * smoothShare(speed, dt);
    return settle(a, target, std::fabs(a.value - target) < epsilon || stuck(a, before, target, dt, epsilon));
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

namespace {

float easeOf(const Animated& a, float t) { return a.bezier ? ease(a.curve, t) : ease(a.easing, t); }

/// tween()'s step along `easing`, or `curve` when given. The curve is taken before a new target bends the move, so a
/// move that changes curve on the way (an exit after an enter) is solved along the new one: no jump.
float tweenAlong(ImGuiID id, float target, float durationSeconds, Easing easing, const CubicBezier* curve) {
    auto [a, dt, again] = animatedValue(id, target, Kind::Tween);
    if (again) return repeated(a, target);
    if (!std::isfinite(target)) return ignoreTarget(a);
    if (!std::isfinite(a.value)) a = atRest(target, a.used, Kind::Tween);
    a.easing = easing;
    a.bezier = curve != nullptr;
    if (curve) a.curve = *curve;
    if (reduced()) {
        a = atRest(target, a.used, Kind::Tween);
        return settle(a, target, true);
    }
    if (target != a.target) retarget(a, target); // (along the curve the value is on)
    a.duration = durationSeconds;
    if (a.elapsed == done) return settle(a, target, true); // at rest there
    a.elapsed += dt;
    // Not `elapsed >= duration`: a duration that isn't positive, or is NaN, is done at once too.
    if (!(a.elapsed < durationSeconds)) {
        a.elapsed = done;
        return settle(a, target, true);
    }
    a.value = a.from + (target - a.from) * easeOf(a, a.elapsed / durationSeconds);
    return settle(a, target, false);
}

} // namespace

float tween(ImGuiID id, float target, float durationSeconds, Easing easing) {
    return tweenAlong(id, target, durationSeconds, easing, nullptr);
}

float tween(ImGuiID id, float target, float durationSeconds, const CubicBezier& curve) {
    return tweenAlong(id, target, durationSeconds, Easing::Linear, &curve);
}

float ease(const CubicBezier& curve, float t) {
    if (!(t > 0.0f)) return 0.0f;
    if (!(t < 1.0f)) return 1.0f;
    return cubicBezier(curve.x1, curve.y1, curve.x2, curve.y2, t);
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
    if (!(stiffness > 0.0f) || !std::isfinite(stiffness) || reduced()) return settle(a, target, true);
    // The caps keep the friction finite and the spring able to settle. Overdamped, a substep (below) closes only about
    // 1 / (4 ratio^2) of the distance: the higher the ratio, the farther from the target that is less than a float
    // there resolves, and the value stops. With a ratio of 10 it gets as near as stuck() takes for arrived. The
    // stiffness cap lets maxSubsteps cover a frame.
    constexpr float minDamping = 0.05f, maxDamping = 10.0f;
    constexpr float maxStiffness = 1e6f;
    const float ratio = std::isfinite(damping) ? std::clamp(damping, minDamping, maxDamping) : 1.0f;
    stiffness = std::min(stiffness, maxStiffness);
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
    const float before = a.value;
    for (int i = 0; i < n; ++i) {
        a.velocity += (-stiffness * (a.value - target) - friction * a.velocity) * h;
        a.value += a.velocity * h;
    }
    return settle(a, target,
                  (std::fabs(a.value - target) < epsilon && std::fabs(a.velocity) < epsilon) ||
                      stuck(a, before, target, dt, epsilon));
}

ImGuiID channelId(ImGuiID id, unsigned channel) {
    // Not ImHashData(&channel, 4, id): a CRC-32 of 4 bytes depends only on the seed XOR the data, so channel c + 1 of
    // `id` was channel c of `id ^ 1` again. Each channel offsets `id` by its own multiple of the golden ratio, and the
    // offset id goes through MurmurHash3's finalizer, a bijection: two (id, channel) pairs collide only when their ids
    // differ by a multiple of 0x9E3779B9 of at most 3, never adjacent ids.
    ImGuiID h = id + 0x9E3779B9u * (channel + 1u);
    h ^= h >> 16;
    h *= 0x85EBCA6Bu;
    h ^= h >> 13;
    h *= 0xC2B2AE35u;
    h ^= h >> 16;
    return h;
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
    if (Animated* a = byId.find(id))
        *a = atRest(value, previous, a->kind);
    else
        byId[id] = atRest(value, previous, Kind::Smooth);
}

void forget(ImGuiID id) { store().erase(id); }

bool hasValue(ImGuiID id) { return store().find(id) != nullptr; }

std::optional<float> valueOf(ImGuiID id) {
    const Animated* a = store().find(id);
    return a ? std::optional{a->value} : std::nullopt;
}

namespace {

// The cache registry (imlui.diag.cache_registry): its size and bound.
/// The animated values of both skins (motion::animate, motion::tween, motion::spring; Fluent's motion and state fades).
const bool registeredValues =
    diag::registerCache("animation.values", diag::Bound::age(animateKeepFrames),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = animated.byId.size()}; });

} // namespace

} // namespace imlui::motion
