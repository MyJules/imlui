// Linear and circular progress indicators (determinate and indeterminate).
export module imlui.skin.material.progress;

import std;

import imgui;
import imlui.color;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.skin.material.common;
import imlui.runtime.frame_request;

export namespace imlui::md {

/// Linear progress (M3 2024: gap + stop indicator). `fraction` < 0 = indeterminate.
void progress(float fraction, float width = -1.0f);
/// The size of progress() with `width` (resolved like itemWidth(): 0 is the natural 240dp).
[[nodiscard]] ImVec2 progressSize(float width = -1.0f);

/// Circular progress. `fraction` < 0 = indeterminate.
void circularProgress(float fraction, float diameter = 0.0f, float thickness = 4.0f);
/// The size of circularProgress() with `diameter` (0 or less: 48dp).
[[nodiscard]] ImVec2 circularProgressSize(float diameter = 0.0f);

/// The indeterminate arc of circularProgress(), on `dl` around `c` (radius `r`, stroke `th`, pixels), in `color`;
/// asks for the next frame.
void spinnerArc(ImDrawList* dl, ImVec2 c, float r, float th, Color color);

/// Material 3's pull-to-refresh indicator (Compose's PullToRefreshDefaults.Indicator), centered at `center`: a
/// refreshIndicatorSize() surfaceContainerHigh disc at elevation 2 with a primary arc, 2.5dp wide on a 5.5dp radius
/// (as Compose's, scaled to the disc). While pulled (`spinning` false) the arc grows with `progress` (the pull's
/// fraction of the threshold) up to 80% of a turn, at 30% opacity until `progress` reaches 1; while refreshing it
/// spins (indeterminate).
void refreshIndicator(ImDrawList* dl, ImVec2 center, float progress, bool spinning);
/// The disc's diameter, pixels: 40dp.
[[nodiscard]] float refreshIndicatorSize();

} // namespace imlui::md

module :private;

namespace imlui::md {

ImVec2 progressSize(float width) { return {layout::itemWidth(width, dp(240)), dp(4) + dp(8)}; }

ImVec2 circularProgressSize(float diameter) {
    const float d = diameter > 0 ? diameter : dp(48);
    return {d, d};
}

void progress(float fraction, float width) {
    const Scheme& s = widgets::scheme();
    const float w = progressSize(width).x, h = dp(4), gap = dp(4);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(progressSize(width));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float y = p.y + dp(4), x1 = p.x + w;
    auto seg = [&](float a, float b, Color c) {
        if (b - a > 0.5f) draw::fillRoundRect(dl, {a, y}, {b, y + h}, h * 0.5f, c);
    };
    if (fraction >= 0.0f) {
        float ax = p.x + w * std::clamp(fraction, 0.0f, 1.0f);
        seg(p.x, ax, s.primary);
        seg(fraction > 0.0f ? ax + gap : p.x, x1, s.secondaryContainer);
        if (fraction < 1.0f) draw::fillCircle(dl, {x1 - h * 0.5f, y + h * 0.5f}, h * 0.5f, s.primary);
    } else {
        requestFrame(); // indeterminate: animates continuously
        float t = static_cast<float>(std::fmod(ImGui::GetTime() * 0.55, 1.0));
        auto ease = [](float x) {
            x = std::clamp(x, 0.0f, 1.0f);
            return x * x * (3 - 2 * x);
        };
        float a1 = ease(t * 1.4f - 0.1f), b1 = ease(t * 1.4f + 0.25f);
        float a2 = ease(t * 1.6f - 0.9f), b2 = ease(t * 1.6f - 0.55f);
        float xa1 = p.x + w * a1, xb1 = p.x + w * b1, xa2 = p.x + w * a2, xb2 = p.x + w * b2;
        // track pieces around the two moving segments
        seg(p.x, std::min(xa2, xa1) - gap, s.secondaryContainer);
        seg(xb2 + gap, xa1 - gap, s.secondaryContainer);
        seg(xb1 + gap, x1, s.secondaryContainer);
        seg(xa1, xb1, s.primary);
        seg(xa2, xb2, s.primary);
    }
}

void circularProgress(float fraction, float diameter, float thickness) {
    const Scheme& s = widgets::scheme();
    const float d = circularProgressSize(diameter).x;
    const float th = dp(thickness);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(circularProgressSize(diameter));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 c{p.x + d * 0.5f, p.y + d * 0.5f};
    const float r = d * 0.5f - th * 0.5f - dp(2);
    const float gapA = (th + dp(4)) / r;
    const float top = -draw::pi * 0.5f;
    auto arc = [&](float a0, float a1, Color cl) {
        if (a1 - a0 < 0.01f) return;
        draw::strokeArc(dl, c, r, a0, a1, cl, th);
    };
    if (fraction >= 0.0f) {
        float f = std::clamp(fraction, 0.0f, 1.0f);
        float end = top + f * 2 * draw::pi;
        arc(top, end, s.primary);
        if (f < 1.0f) arc(end + gapA, top + 2 * draw::pi - (f > 0 ? gapA : 0.0f), s.secondaryContainer);
    } else {
        spinnerArc(dl, c, r, th, s.primary);
    }
}

void spinnerArc(ImDrawList* dl, ImVec2 c, float r, float th, Color color) {
    requestFrame();
    // The periodic math in double: a float time loses the sub-frame precision after a few hours.
    constexpr double turn = 2.0 * std::numbers::pi;
    const double t = ImGui::GetTime();
    const auto a0 = static_cast<float>(std::fmod(t * 5.0, turn));
    const auto wave = static_cast<float>(std::sin(std::fmod(t * 2.6, turn)));
    const float span = 0.35f + 0.5f * (1.0f + wave) * draw::pi * 0.65f;
    draw::strokeArc(dl, c, r, a0, a0 + span, color, th);
}

float refreshIndicatorSize() { return dp(40); }

void refreshIndicator(ImDrawList* dl, ImVec2 center, float progress, bool spinning) {
    const Scheme& s = widgets::scheme();
    const float radius = refreshIndicatorSize() * 0.5f;
    draw::drawShadow(dl, {center.x - radius, center.y - radius}, {center.x + radius, center.y + radius}, radius, 2.0f);
    draw::fillCircle(dl, center, radius, s.surfaceContainerHigh);
    // Compose's spinner: a 16dp box, the arc 2.5dp wide on a 5.5dp radius, centered (its 24dp drawn at 40dp).
    const float th = dp(2.5f), r = dp(8.0f) - th * 0.5f;
    if (spinning) {
        spinnerArc(dl, center, r, th, s.primary);
        return;
    }
    const float p = std::clamp(progress, 0.0f, 1.0f);
    // Compose: the arc's end follows the pull (to 80% of a turn), and the whole turns a little past the threshold.
    const float extra = std::max(0.0f, std::min(progress, 2.0f) - 1.0f);
    const float start = -draw::pi * 0.5f + (p * 0.4f + extra * 0.5f) * draw::pi;
    const float sweep = p * 0.8f * 2.0f * draw::pi;
    if (sweep > 0.01f)
        draw::strokeArc(dl, center, r, start, start + sweep, s.primary.withAlpha(progress >= 1.0f ? 1.0f : 0.3f), th);
}

} // namespace imlui::md
