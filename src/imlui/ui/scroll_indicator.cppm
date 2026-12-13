// How a scrolling window shows that it scrolls (a ScrollView's, a ListView's, the ApplicationWindow's `scrollbars`, and
// the navigation regions that scroll).
//
// "bars" are ImGui's scrollbars: in a gutter of their own (the content is laid out narrower), shown while the content
// overflows, draggable. "overlay" is a phone's: no gutter and nothing at rest; while the view scrolls (a finger, a
// fling, the wheel, a script), a thin thumb shows over its edge, and fades out a moment after it stops. It takes no
// input. "none" shows nothing; the view still scrolls. Unset is the app's: the ApplicationWindow's `scrollbars`, which
// it sets as the default for the frame before its content renders (setDefaultScrollbars); bars when it has none. The
// app picks per platform in Lua (`byPlatform { mobile = "overlay", default = "bars" }`): nothing here knows the OS.
//
// The thumb is drawn on a ViewOverlay (imlui.ui.view_overlay), clipped to the part of the view in sight: over the
// content's own child windows (a Box, a Card, a nested view), which draw after the view's draw list and would cover it
// there, and under the windows above the view (a dialog, a menu, a tooltip), which the viewport's foreground draw list
// it was drawn on before painted it over.
export module imlui.ui.scroll_indicator;

import std;

import imgui;
import imlui.controls;
import imlui.theme.dpi;
import imlui.runtime.animation;
import imlui.runtime.clock;
import imlui.runtime.frame_request;
import imlui.ui.view_overlay;

export namespace imlui {

/// Sets it: the ApplicationWindow, each frame before its content (its own `scrollbars`, unset: Bars).
void setDefaultScrollbars(Scrollbars mode);

/// The window flags `mode` (unset: the default) adds to a scrolling window: none for bars, NoScrollbar otherwise
/// (the window still scrolls, by the wheel too).
[[nodiscard]] ImGuiWindowFlags scrollbarFlags(std::optional<Scrollbars> mode);

/// The overlay thumb of the current window: drawn when `mode` (unset: the default) is Overlay and the window
/// scrolled lately, with the frames its fade needs asked for. Runs inside the window, after its content, once a frame.
/// What it remembers (the last scroll, when it moved) is in the window's own storage, so it goes with the window.
/// `top` is the height (pixels) of what stays at the window's top while the rest scrolls: the thumb is below it.
void drawScrollIndicator(std::optional<Scrollbars> mode, float top = 0.0f);

} // namespace imlui

module :private;

namespace imlui {

/// What a view without `scrollbars` shows (Bars until an ApplicationWindow sets another).
[[nodiscard]] Scrollbars defaultScrollbars();

namespace {

/// Shown fully this long after the scroll stops, then faded out over fadeSeconds (Android's scrollbar fade).
constexpr double holdSeconds = 0.5;
constexpr double fadeSeconds = 0.25;
constexpr float thicknessDp = 4.0f;
constexpr float marginDp = 2.0f;
constexpr float minLengthDp = 24.0f;

/// The thumb along one axis: the track from `lo` to `hi`, the visible part `view` of content `view + max` scrolled by
/// `scroll`. Returns its start and end.
std::pair<float, float> thumbSpan(float lo, float hi, float view, float max, float scroll) {
    const float track = std::max(0.0f, hi - lo);
    const float length = std::min(track, std::max(dp(minLengthDp), track * view / (view + max)));
    const float t = max > 0.0f ? std::clamp(scroll / max, 0.0f, 1.0f) : 0.0f;
    const float start = lo + (track - length) * t;
    return {start, start + length};
}

} // namespace

namespace {
Scrollbars appDefault = Scrollbars::Bars;
} // namespace

Scrollbars defaultScrollbars() { return appDefault; }
void setDefaultScrollbars(Scrollbars mode) { appDefault = mode; }

ImGuiWindowFlags scrollbarFlags(std::optional<Scrollbars> mode) {
    return mode.value_or(defaultScrollbars()) == Scrollbars::Bars ? ImGuiWindowFlags_None
                                                                   : ImGuiWindowFlags_NoScrollbar;
}

void drawScrollIndicator(std::optional<Scrollbars> mode, float top) {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (mode.value_or(defaultScrollbars()) != Scrollbars::Overlay || window->SkipItems) return;
    const ImVec2 scroll = window->Scroll;
    const ImVec2 max = window->ScrollMax;
    const double now = clockTime();
    // A new window (the element rendered elsewhere) starts at rest; a change of scroll after that shows the thumb.
    // The time it moved is two floats (the storage's), high and low parts, so it keeps its precision on a long run.
    static const ImGuiID seenKey = ImHashStr("##scrollIndicator.seen");
    static const ImGuiID xKey = ImHashStr("##scrollIndicator.x");
    static const ImGuiID yKey = ImHashStr("##scrollIndicator.y");
    static const ImGuiID hiKey = ImHashStr("##scrollIndicator.hi");
    static const ImGuiID loKey = ImHashStr("##scrollIndicator.lo");
    ImGuiStorage& st = window->StateStorage;
    if (st.GetBool(seenKey) && (scroll.x != st.GetFloat(xKey) || scroll.y != st.GetFloat(yKey))) {
        const auto hi = static_cast<float>(now);
        st.SetFloat(hiKey, hi);
        st.SetFloat(loKey, static_cast<float>(now - static_cast<double>(hi)));
    }
    st.SetBool(seenKey, true);
    st.SetFloat(xKey, scroll.x);
    st.SetFloat(yKey, scroll.y);
    const double movedAt = static_cast<double>(st.GetFloat(hiKey, -1e9f)) + static_cast<double>(st.GetFloat(loKey));

    const double since = now - movedAt;
    if (since >= holdSeconds + (motion::reduced() ? 0.0 : fadeSeconds) || (max.x <= 0.0f && max.y <= 0.0f)) return;
    if (since < holdSeconds)
        requestFrameAfter(holdSeconds - since);
    else
        requestFrame();
    const float alpha = since < holdSeconds ? 1.0f : static_cast<float>(1.0 - (since - holdSeconds) / fadeSeconds);

    ImRect inner = window->InnerRect;
    inner.Min.y = std::min(inner.Min.y + top, inner.Max.y);
    const float thickness = dp(thicknessDp);
    const float margin = dp(marginDp);
    const bool both = max.x > 0.0f && max.y > 0.0f;
    ImVec4 color = ImGui::GetStyleColorVec4(ImGuiCol_ScrollbarGrabHovered);
    color.w *= alpha;
    const ImU32 col = ImGui::GetColorU32(color);
    const ViewOverlay overlay;
    ImDrawList* dl = overlay.drawList();
    if (!dl) return;
    // Each thumb leaves the corner to the other one when both show.
    if (max.y > 0.0f) {
        const auto [y0, y1] = thumbSpan(inner.Min.y + margin, inner.Max.y - margin - (both ? thickness + margin : 0.0f),
                                        inner.GetHeight(), max.y, scroll.y);
        const float x1 = inner.Max.x - margin;
        dl->AddRectFilled({x1 - thickness, y0}, {x1, y1}, col, thickness * 0.5f);
    }
    if (max.x > 0.0f) {
        const auto [x0, x1] = thumbSpan(inner.Min.x + margin, inner.Max.x - margin - (both ? thickness + margin : 0.0f),
                                        inner.GetWidth(), max.x, scroll.x);
        const float y1 = inner.Max.y - margin;
        dl->AddRectFilled({x0, y1 - thickness}, {x1, y1}, col, thickness * 0.5f);
    }
}

} // namespace imlui
