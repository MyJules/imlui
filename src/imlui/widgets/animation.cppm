// Per-id animated values (animate()) and the Material hover/press state layer made of one.
export module imlui.widgets.animation;

import std;

import imgui;
import imlui.ui.frame_request;

export namespace imlui::md {

/// animate()'s settling distances. A fraction (an opacity, a 0..1 progress) needs a fine one to end without a visible
/// step; a length doesn't: with the fraction's, a tab indicator sliding 300px kept requesting frames about 20 frames
/// after it had come within a quarter pixel, where nothing visible moves any more.
inline constexpr float fractionEpsilon = 0.0015f;
inline constexpr float pixelEpsilon = 0.25f;
/// Smoothly moves a per-id stored value towards `target`. Requests another frame while it moves. A non-finite
/// target is ignored (the stored value stays); a non-finite stored value jumps to the target. The first call for an
/// id starts at `target`. Values are kept per ImGui context, in a hash map of imlui's (not the window's ImGuiStorage,
/// a sorted vector: a page showing thousands of widgets for the first time inserted into it in quadratic time); one
/// not asked for in animateKeepFrames frames is dropped (its widget starts at its target again, as if at rest).
/// The value settles on the target (and stops requesting frames) once within `epsilon` of it: the default suits a
/// 0..1 fraction; a value in pixels or dp passes pixelEpsilon.
float animate(ImGuiID id, float target, float speed = 14.0f, float epsilon = fractionEpsilon);
/// Frames an animate() value is kept without being asked for.
inline constexpr int animateKeepFrames = 600;
/// Hover/press state-layer opacity (Material: 8% hover, 10% pressed), animated.
float stateLayer(ImGuiID id, bool hovered, bool active);

} // namespace imlui::md

module :private;

namespace imlui::md {

namespace {

/// animate()'s values: by id, with the frame each was last asked for, for the current ImGui context.
struct Animated {
    float value;
    int used;
};
struct AnimatedValues {
    ImGuiContext* context = nullptr;
    int swept = 0;
    std::unordered_map<ImGuiID, Animated> byId;
};
AnimatedValues animated; // main thread only, like all ImGui code

/// The value of `id`, created at `initial` on its first use; drops the ones unused for animateKeepFrames frames,
/// looking for them every 64 frames.
float& animatedValue(ImGuiID id, float initial) {
    if (animated.context != ImGui::GetCurrentContext()) {
        animated.byId.clear();
        animated.context = ImGui::GetCurrentContext();
        animated.swept = 0;
    }
    const int frame = ImGui::GetFrameCount();
    if (frame - animated.swept >= 64 || frame < animated.swept) {
        animated.swept = frame;
        std::erase_if(animated.byId, [&](const auto& e) { return frame - e.second.used >= animateKeepFrames; });
    }
    Animated& a = animated.byId.try_emplace(id, Animated{initial, frame}).first->second;
    a.used = frame;
    return a.value;
}

} // namespace

float animate(ImGuiID id, float target, float speed, float epsilon) {
    float* v = &animatedValue(id, target);
    // A NaN target (a Slider value of 0/0) would never converge and request frames forever.
    if (!std::isfinite(target)) return std::isfinite(*v) ? *v : 0.0f;
    if (!std::isfinite(*v)) *v = target;
    // The first frame after an idle wait has a long DeltaTime. Capping it keeps a
    // transition that starts then (hover, press) from jumping to its end.
    float dt = std::min(ImGui::GetIO().DeltaTime, 1.0f / 30.0f);
    *v += (target - *v) * std::min(1.0f, dt * speed);
    if (std::fabs(*v - target) < epsilon)
        *v = target;
    else
        requestFrame();
    return *v;
}

float stateLayer(ImGuiID id, bool hovered, bool active) {
    return animate(id + 0x5157, active ? 0.10f : (hovered ? 0.08f : 0.0f), 22.0f);
}

} // namespace imlui::md
