// Fluent progress: Fluent UI React v9's ProgressBar and Spinner, for Skin::progress and Skin::circularProgress (same
// parameters: `fraction` < 0 is indeterminate).
//
//   progress         -> a 2dp neutralBackground6 track (v9's medium thickness) with the compoundBrandBackground bar
//                       over it, both with round ends, 240dp natural width; indeterminate: a third of the width
//                       sweeping from -33% to 100% in 3 s, its ends fading into the track (v9's gradient)
//   circularProgress -> v9's Spinner: a brandStroke2 (brandStroke2Contrast) track ring with a brandStroke1 arc
//                       `thickness` dp wide, 32dp across unless `diameter` sets it; determinate the arc runs clockwise
//                       from the top; indeterminate v9's motion: the ring turns once in 1.5 s while the arc grows from
//                       30 to 255 degrees and back (the tail's ease-in-out keyframes)
//   refreshIndicator -> (ScrollView's pull-to-refresh; Fluent 2 web has none) v9's tiny Spinner (20dp, 2dp stroke) on
//                       a 36dp neutralBackground1 disc with shadow8, the "floating" look of Fluent's Spinner on a
//                       surface; pulled, the brandStroke1 arc grows clockwise with the pull over the brandStroke2
//                       track, at half opacity until the pull reaches the threshold; refreshing, v9's indeterminate
//                       motion
export module imlui.skin.fluent.progress;

import std;

import imgui;
import imlui.color;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.runtime.frame_request;
import imlui.widgets.common;

export namespace imlui::fluent {

/// A progress bar (Skin::progress's parameters).
void progress(const Look& look, float fraction, float width);
/// The size progress() takes with `width` (0: the natural 240dp).
[[nodiscard]] ImVec2 progressSize(const Look& look, float width);
/// A progress ring (Skin::circularProgress's parameters; `thickness` in dp).
/// `thickness` in dp; 0 or less (a CircularProgress or BusyIndicator without one): spinnerThicknessDp.
void circularProgress(const Look& look, float fraction, float diameter, float thickness);
/// The size circularProgress() takes with `diameter` (0 or less: 32dp).
[[nodiscard]] ImVec2 circularProgressSize(const Look& look, float diameter);

/// ScrollView's pull-to-refresh indicator (Skin::refreshIndicator's parameters).
void refreshIndicator(const Look& look, ImDrawList* dl, ImVec2 center, float progress, bool spinning);
/// The refresh indicator's disc, pixels: 36dp.
[[nodiscard]] float refreshIndicatorSize(const Look& look);

/// The ring's stroke when none is given, dp (v9's medium Spinner: strokeWidthThicker).
inline constexpr float spinnerThicknessDp = 3.0f;
/// The bar's height, dp (v9's medium thickness).
inline constexpr float progressBarDp = 2.0f;
/// The ring's diameter when none is given, dp (v9's medium Spinner).
inline constexpr float progressRingDp = 32.0f;

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

constexpr float naturalWidthDp = 240.0f;

/// v9's Spinner ring around `center` (radius `r`, stroke `th`, pixels): the brandStroke2 track and the brandStroke1
/// arc, `fraction` of a turn clockwise from the top, or v9's indeterminate motion for a `fraction` < 0 (asks for the
/// next frame). `alpha` scales the arc's opacity.
void spinnerRing(const Look& look, ImDrawList* dl, ImVec2 center, float r, float th, float fraction,
                 float alpha = 1.0f) {
    const float top = -draw::pi * 0.5f;
    const Color accent = look.colors.brandStroke1.withAlpha(look.colors.brandStroke1.a * alpha);
    draw::strokeCircle(dl, center, r, look.colors.brandStroke2, th);
    const auto arc = [&](float a0, float a1) {
        if (a1 - a0 >= 0.01f) draw::strokeArc(dl, center, r, a0, a1, accent, th);
    };
    if (fraction >= 0.0f) {
        arc(top, top + std::clamp(fraction, 0.0f, 1.0f) * 2 * draw::pi);
        return;
    }
    requestFrame();
    // v9's Spinner (react-spinner): the whole turns once per 1.5 s, linear; the tail turns -135 -> 0 -> 225 degrees
    // and the arc's head 0 -> 225 -> 0 past its 135 degree wedge, each half ease-in-out; the tail's mask hides its
    // first 105 degrees. So the arc runs from 105 to 135 + head degrees in the tail's frame.
    // The periodic math in double: a float time loses the sub-frame precision after a few hours.
    const auto t = static_cast<float>(std::fmod(ImGui::GetTime() / 1.5, 1.0));
    const bool first = t < 0.5f;
    const float e = imlui::motion::ease(imlui::motion::Easing::InOutCubic, first ? 2.0f * t : 2.0f * t - 1.0f);
    const float tail = first ? -135.0f + 135.0f * e : 225.0f * e;
    const float head = first ? 225.0f * e : 225.0f * (1.0f - e);
    constexpr float degree = draw::pi / 180.0f;
    const float frame = top + (360.0f * t + tail) * degree;
    arc(frame + 105.0f * degree, frame + (135.0f + head) * degree);
}

} // namespace

ImVec2 progressSize([[maybe_unused]] const Look& look, float width) {
    return {layout::itemWidth(width, dp(naturalWidthDp)), dp(progressBarDp)};
}

ImVec2 circularProgressSize([[maybe_unused]] const Look& look, float diameter) {
    const float d = diameter > 0 ? diameter : dp(progressRingDp);
    return {d, d};
}

void progress(const Look& look, float fraction, float width) {
    const Colors& c = look.colors;
    const ImVec2 size = progressSize(look, width);
    const float w = size.x, h = size.y;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float x1 = p.x + w;
    draw::fillRoundRect(dl, p, {x1, p.y + h}, h * 0.5f, c.neutralBackground6);
    if (fraction >= 0.0f) {
        const float b = p.x + w * std::clamp(fraction, 0.0f, 1.0f);
        if (b - p.x > 0.5f) draw::fillRoundRect(dl, p, {b, p.y + h}, h * 0.5f, c.compoundBrandBackground);
        return;
    }
    requestFrame(); // indeterminate: animates continuously
    // v9: a bar a third of the width, its left edge from -33% to 100% in 3 s, linear; its ends fade into the track
    // (a gradient neutralBackground6 -> brand -> neutralBackground6).
    const auto t = static_cast<float>(std::fmod(ImGui::GetTime() / 3.0, 1.0));
    const float bw = w / 3.0f;
    const float a = p.x - bw + (w + bw) * t;
    const float mid = a + bw * 0.5f;
    dl->PushClipRect(p, {x1, p.y + h}, true);
    const ImU32 track = c.neutralBackground6.u32(), brand = c.compoundBrandBackground.u32();
    dl->AddRectFilledMultiColor({a, p.y}, {mid, p.y + h}, track, brand, brand, track);
    dl->AddRectFilledMultiColor({mid, p.y}, {a + bw, p.y + h}, brand, track, track, brand);
    dl->PopClipRect();
}

void circularProgress(const Look& look, float fraction, float diameter, float thickness) {
    const ImVec2 size = circularProgressSize(look, diameter);
    const float d = size.x;
    const float th = dp(thickness > 0.0f ? thickness : spinnerThicknessDp);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 center{p.x + d * 0.5f, p.y + d * 0.5f};
    const float r = d * 0.5f - th * 0.5f;
    if (r <= 0) return;
    spinnerRing(look, dl, center, r, th, fraction);
}

float refreshIndicatorSize([[maybe_unused]] const Look& look) { return dp(36); }

void refreshIndicator(const Look& look, ImDrawList* dl, ImVec2 center, float progress, bool spinning) {
    const float radius = refreshIndicatorSize(look) * 0.5f;
    drawShadow(dl, {center.x - radius, center.y - radius}, {center.x + radius, center.y + radius}, radius,
               look.colors.shadow8);
    draw::fillCircle(dl, center, radius, look.colors.neutralBackground1);
    // v9's tiny Spinner: 20dp across, a 2dp stroke (strokeWidthThick).
    const float th = dp(2.0f), r = dp(10.0f) - th * 0.5f;
    if (spinning)
        spinnerRing(look, dl, center, r, th, -1.0f);
    else
        spinnerRing(look, dl, center, r, th, std::clamp(progress, 0.0f, 1.0f), progress >= 1.0f ? 1.0f : 0.5f);
}

} // namespace imlui::fluent
