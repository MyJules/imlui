// Fluent motion: Fluent 2's duration and curve tokens (Fluent UI React v9's packages/tokens/src/global/durations.ts
// and curves.ts), the state fade of its controls, and the enter and exit motion of its surfaces.
//
// What moves, as v9 moves it (microsoft/fluentui at 8382188946052f341180ac87c0ad8884322b00c8):
//   buttons, toggle buttons, icon buttons, tags, segments, the drop-down's box: background, border and color over
//                 durationFaster (100ms) along curveEasyEase (react-button's transition)
//   switch:       the track's colors and the thumb's slide, durationNormal (200ms) along curveEasyEase
//   checkbox, radio: no transition (v9's indicators change at once)
//   an input's underline: in over durationNormal along curveDecelerateMid, out over durationUltraFast along
//                 curveAccelerateMid
//   TabList:      the indicator slides over durationSlow (300ms) along curveDecelerateMax
//   menus, flyouts, a combo box's list: enter only, a fade and a 10px slide from the anchor's side over
//                 durationSlower (400ms) along curveDecelerateMid (MenuSurfaceMotion, PopoverSurfaceMotion); no exit
//   dialog:       enter a fade and a scale from 0.85 over durationGentle (250ms) along curveDecelerateMid, exit
//                 back to them over durationGentle along curveAccelerateMin (DialogSurfaceMotion, a Scale variant);
//                 its backdrop fades in and out over durationGentle along curveEasyEase (DialogBackdropMotion,
//                 FadeRelaxed)
//   drawer:       slides and fades in over durationGentle along curveDecelerateMid, out along curveAccelerateMin
//                 (OverlayDrawerMotion, size small)
//   toast:        CollapseDelayed's fade, 400ms in and out along curveEasyEase (its room opening and closing in the
//                 stack, 200ms each, is left out: a lone floating toast pushes nothing)
//
// The surfaces move after they are drawn: their window's vertices are faded, moved and scaled
// (imlui.runtime.draw_transform) when they end; their layout and hit testing stay where they are. An exiting surface
// (beginSurfaceExit) is still drawn, and takes no input, until its exit ends.
export module imlui.skin.fluent.motion;

import std;

import imgui;
import imlui.color;
import imlui.skin.fluent.control_colors;
import imlui.skin.fluent.state;
import imlui.runtime.draw_transform;
import imlui.runtime.animation;
import imlui.diag.cache_registry;
import imlui.widgets.theme_access;

export namespace imlui::fluent {

/// Fluent 2's motion tokens: durations in seconds, curves as CSS cubic-beziers.
namespace motion {

inline constexpr float durationUltraFast = 0.05f;
inline constexpr float durationFaster = 0.1f;
inline constexpr float durationFast = 0.15f;
inline constexpr float durationNormal = 0.2f;
inline constexpr float durationGentle = 0.25f;
inline constexpr float durationSlow = 0.3f;
inline constexpr float durationSlower = 0.4f;
inline constexpr float durationUltraSlow = 0.5f;

inline constexpr imlui::motion::CubicBezier curveAccelerateMax{0.9f, 0.1f, 1.0f, 0.2f};
inline constexpr imlui::motion::CubicBezier curveAccelerateMid{1.0f, 0.0f, 1.0f, 1.0f};
inline constexpr imlui::motion::CubicBezier curveAccelerateMin{0.8f, 0.0f, 0.78f, 1.0f};
inline constexpr imlui::motion::CubicBezier curveDecelerateMax{0.1f, 0.9f, 0.2f, 1.0f};
inline constexpr imlui::motion::CubicBezier curveDecelerateMid{0.0f, 0.0f, 0.0f, 1.0f};
inline constexpr imlui::motion::CubicBezier curveDecelerateMin{0.33f, 0.0f, 0.1f, 1.0f};
inline constexpr imlui::motion::CubicBezier curveEasyEaseMax{0.8f, 0.0f, 0.2f, 1.0f};
inline constexpr imlui::motion::CubicBezier curveEasyEase{0.33f, 0.0f, 0.67f, 1.0f};
inline constexpr imlui::motion::CubicBezier curveLinear{0.0f, 0.0f, 1.0f, 1.0f};

/// How far a menu or flyout slides in from its anchor's side, dp (v9's `distance`, 10px).
inline constexpr float flyoutSlide = 10.0f;
/// The scale a dialog grows from and shrinks back to (DialogSurfaceMotion's outScale).
inline constexpr float dialogOutScale = 0.85f;
/// The toast's fade, in and out (CollapseDelayed's opacity), seconds.
inline constexpr float toastFade = durationSlower;

} // namespace motion

/// A control's hover and press, faded: each 0..1, moving over `seconds` along `curve` when the state changes. Disabled
/// is at rest at once.
struct StateFade {
    float hover = 0;   ///< towards 1 while hovered or pressed
    float pressed = 0; ///< towards 1 while pressed
};
[[nodiscard]] StateFade fadeState(ImGuiID id, State state, float seconds = motion::durationFaster,
                                  const imlui::motion::CubicBezier& curve = motion::curveEasyEase);
/// `rest` blended towards `hover` by `f.hover`, then towards `pressed` by `f.pressed`.
[[nodiscard]] Color blend(Color rest, Color hover, Color pressed, StateFade f);
[[nodiscard]] ControlColors blend(const ControlColors& rest, const ControlColors& hover, const ControlColors& pressed,
                                  StateFade f);
/// The colors `colorsOf(state)` gives, faded between states as v9's buttons are (fadeState(), durationFaster along
/// curveEasyEase). Disabled colors at once. `id` is the item's.
template <class ColorsOf>
[[nodiscard]] auto fadedColors(ImGuiID id, State state, ColorsOf&& colorsOf) {
    const StateFade f = fadeState(id, state);
    if (state == State::Disabled) return colorsOf(State::Disabled);
    return blend(colorsOf(State::Rest), colorsOf(State::Hover), colorsOf(State::Pressed), f);
}

/// A surface's enter motion: from `opacity` 0, `offset` pixels away and `scale` of its size to where it is, over
/// `seconds` along `curve`.
struct EnterMotion {
    float seconds = motion::durationSlower;
    imlui::motion::CubicBezier curve = motion::curveDecelerateMid;
    ImVec2 offset{};    ///< where it starts, from its place, pixels
    float scale = 1.0f; ///< the scale it starts at, about its center
};
/// A surface's exit motion: back to where its enter starts (EnterMotion's opacity 0, offset and scale), over
/// `seconds` along `curve`.
struct ExitMotion {
    float seconds = motion::durationGentle;
    imlui::motion::CubicBezier curve = motion::curveAccelerateMin;
};
/// Starts the enter motion of the current window (call right after the popup or window began, before it draws): from
/// the frame it appears, its progress runs to 1 (requesting frames). endSurfaceMotion() applies it to what the window
/// drew; call it before the window ends. Pairs nest (a submenu in a menu).
void beginSurfaceMotion(const EnterMotion& m);
/// beginSurfaceMotion() for a window that is leaving: its progress runs from where it is (1, or where its enter got
/// to) back to 0 along `exit`, and its items take no input meanwhile (widgets::beginInert, ended by
/// endSurfaceMotion()). Once surfaceProgress() is 0 the exit has ended: the caller closes the window instead of drawing
/// it. A surface that enters again (beginSurfaceMotion) moves back from where its exit got to.
void beginSurfaceExit(const EnterMotion& m, const ExitMotion& exit);
void endSurfaceMotion();
/// The progress of the current window's enter (or exit) motion, 0..1 (1 once it has entered, 0 once it has left):
/// its fade.
[[nodiscard]] float surfaceProgress();
/// Where a flyout placed next to the anchor [a, b] slides in from (v9: from the anchor's side, `distance` px): a list
/// below its anchor starts above its place, one above it below, a submenu right of its row starts left of its place.
[[nodiscard]] ImVec2 flyoutSlideOffset(ImVec2 windowMin, ImVec2 windowMax, ImVec2 a, ImVec2 b, float distance);

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

struct PendingMotion {
    ImGuiWindow* window = nullptr;
    int frame = -1;
    float progress = 1.0f;
    draw::DrawMark mark;
    EnterMotion motion;
    bool inert = false; ///< an exit: widgets::beginInert() until endSurfaceMotion()
};
std::vector<PendingMotion> pending; // main thread only, like all ImGui code

ImGuiID motionKey(const ImGuiWindow* window) { return window->ID ^ 0x6D6F7469u; } // "moti"

} // namespace

StateFade fadeState(ImGuiID id, State state, float seconds, const imlui::motion::CubicBezier& curve) {
    if (state == State::Disabled) {
        imlui::motion::jumpTo(id + 0x46A1, 0.0f);
        imlui::motion::jumpTo(id + 0x46A2, 0.0f);
        return {};
    }
    const bool hover = state == State::Hover || state == State::Pressed;
    return {imlui::motion::tween(id + 0x46A1, hover ? 1.0f : 0.0f, seconds, curve),
            imlui::motion::tween(id + 0x46A2, state == State::Pressed ? 1.0f : 0.0f, seconds, curve)};
}

Color blend(Color rest, Color hover, Color pressed, StateFade f) {
    Color c = f.hover > 0.0f ? mix(rest, hover, std::min(f.hover, 1.0f)) : rest;
    return f.pressed > 0.0f ? mix(c, pressed, std::min(f.pressed, 1.0f)) : c;
}

ControlColors blend(const ControlColors& rest, const ControlColors& hover, const ControlColors& pressed, StateFade f) {
    if (f.hover <= 0.0f && f.pressed <= 0.0f) return rest;
    return {blend(rest.fill, hover.fill, pressed.fill, f), blend(rest.stroke, hover.stroke, pressed.stroke, f),
            blend(rest.bottomStroke, hover.bottomStroke, pressed.bottomStroke, f),
            blend(rest.text, hover.text, pressed.text, f)};
}

namespace {

/// beginSurfaceMotion() and beginSurfaceExit(): `exit` set for a surface that leaves.
void beginMotion(const EnterMotion& m, const ExitMotion* exit) {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    const int frame = ImGui::GetFrameCount();
    // Entries left by a render an error cut short (no end call) belong to earlier frames.
    std::erase_if(pending, [frame](const PendingMotion& p) { return p.frame != frame; });
    const ImGuiID key = motionKey(window);
    if (ImGui::IsWindowAppearing())
        imlui::motion::jumpTo(key, exit ? 1.0f : 0.0f); // (an exit with nothing shown yet: from 1)
    const float t = exit ? imlui::motion::tween(key, 0.0f, exit->seconds, exit->curve)
                         : imlui::motion::tween(key, 1.0f, m.seconds, m.curve);
    PendingMotion p{.window = window, .frame = frame, .progress = t, .mark = {}, .motion = m, .inert = exit != nullptr};
    if (p.inert) widgets::beginInert();
    if (t < 1.0f) {
        // The whole window: its background (drawn as it began) and its child windows, cut to the viewport (a shadow
        // lies outside the window).
        const ImGuiViewport* vp = window->Viewport;
        p.mark = {.window = window,
                  .vertices = 0,
                  .commands = 0,
                  .children = 0,
                  .bound = {vp->Pos.x, vp->Pos.y, vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y},
                  .foreground = nullptr,
                  .foregroundVertices = 0,
                  .indexChannel = 0,
                  .widened = 0};
    }
    pending.push_back(p);
}

} // namespace

void beginSurfaceMotion(const EnterMotion& m) { beginMotion(m, nullptr); }
void beginSurfaceExit(const EnterMotion& m, const ExitMotion& exit) { beginMotion(m, &exit); }

void endSurfaceMotion() {
    if (pending.empty()) return;
    const PendingMotion p = pending.back();
    if (p.window != ImGui::GetCurrentWindow() || p.frame != ImGui::GetFrameCount()) return;
    pending.pop_back();
    if (p.inert) widgets::endInert();
    if (!p.mark.window) return;
    const float t = std::clamp(p.progress, 0.0f, 1.0f);
    const ImGuiWindow& w = *p.window;
    const float s = p.motion.scale + (1.0f - p.motion.scale) * t;
    draw::transform(p.mark, {.opacity = t,
                             .offset = {p.motion.offset.x * (1.0f - t), p.motion.offset.y * (1.0f - t)},
                             .scale = {s, s},
                             .center = {w.Pos.x + w.Size.x * 0.5f, w.Pos.y + w.Size.y * 0.5f}});
}

float surfaceProgress() {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    for (auto it = pending.rbegin(); it != pending.rend(); ++it)
        if (it->window == window && it->frame == ImGui::GetFrameCount()) return std::clamp(it->progress, 0.0f, 1.0f);
    return 1.0f;
}

ImVec2 flyoutSlideOffset(ImVec2 windowMin, ImVec2 windowMax, ImVec2 a, ImVec2 b, float distance) {
    constexpr float slack = 1.0f;
    if (windowMin.y >= b.y - slack) return {0.0f, -distance}; // below the anchor: from above
    if (windowMax.y <= a.y + slack) return {0.0f, distance};  // above it: from below
    if (windowMin.x >= b.x - slack) return {-distance, 0.0f}; // right of it: from the left
    if (windowMax.x <= a.x + slack) return {distance, 0.0f};  // left of it: from the right
    return {0.0f, -distance};
}

namespace {

// The cache registry (imlui.diag.cache_registry): its size and bound.
const bool registeredPending =
    diag::registerCache("fluent.pendingMotion", diag::Bound::drained(),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = pending.size()}; });

} // namespace

} // namespace imlui::fluent
