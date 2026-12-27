// Fluent slider: Fluent UI React v9's Slider (medium), for Skin::slider (same parameters, value handling and return
// value; only the look and the metrics are Fluent's).
//
// The rail: sliderRailDp (4dp: (iconSize - 12) / 2, v9's small 2dp at iconSize 16) with round ends, from the thumb's
// radius to the width less it, neutralStrokeAccessible with the value part compoundBrandBackground (Hover, Pressed);
// steps (at most 40, at least 4dp apart) cut 1dp neutralBackground1 notches into it. The thumb: sliderThumbDp
// (iconSize, 20dp) across, a neutralBackground1 ring a fifth of it wide around a compoundBrandBackground dot (12dp),
// inside a neutralStroke1 border a twentieth of it wide; it never comes closer to a rail end than the dot's radius.
// Disabled: the rail neutralBackgroundDisabled, the value, the dot and the border neutralForegroundDisabled. While
// dragging, the value shows in a tooltip above the thumb (imlui's). Height: controlHeight (at least the thumb).
// Width: 200dp natural, `width` resolved like layout::itemWidth. Keyboard focus: the focus rectangle 4dp x 2dp
// inside the item (v9's offsets).
//
// The thumb follows the mouse only when the press came from the mouse: the slider takes keyboard focus (and shows the
// focus rectangle) like every Fluent control, and a keyboard activation leaves the value alone. While focused, the
// keys step it (widgets::sliderKeys: Left/Right, PageUp/PageDown, Home/End), as WinUI's Slider.
export module imlui.skin.fluent.slider;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.theme.typography;
import imlui.widgets.common;
import imlui.widgets.slider;

export namespace imlui::fluent {

/// A slider (Skin::slider's parameters and rules: `step` <= 0 or not finite is continuous, an empty or non-finite range
/// leaves `*v` alone, `*v` is written only when the user changed it, stepped values carry no binary noise); returns
/// whether the user changed the value.
bool slider(const Look& look, const char* id, double* v, double vmin, double vmax, double step, float width,
            const ValueFormat& valueFormat);
/// The size slider() takes with `width` (0: the natural 200dp).
[[nodiscard]] ImVec2 sliderSize(const Look& look, float width);

/// The thumb's diameter, dp: iconSize (v9's 20dp at medium, 16dp small).
[[nodiscard]] float sliderThumbDp(const Look& look);
/// The rail's thickness, dp: (iconSize - 12) / 2, at least 1 (v9's 4dp at medium, 2dp small).
[[nodiscard]] float sliderRailDp(const Look& look);

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

constexpr float sliderNaturalWidthDp = 200.0f;

/// The value tooltip above the thumb at (x, top), on the foreground: a flyout with the value's `label`.
void drawValueTip(const Look& look, float x, float top, const std::string& label) {
    constexpr TextStyle style = TextStyle::BodySmall;
    const ImVec2 ts = draw::measure(style, label);
    const float bw = ts.x + 2.0f * dp(8), bh = ts.y + dp(12);
    const ImVec2 a{std::round(x - bw * 0.5f), std::round(top - dp(8) - bh)}, b{a.x + bw, a.y + bh};
    // The window's own viewport: a window dragged out of the main one draws there.
    ImDrawList* fg = ImGui::GetForegroundDrawList(ImGui::GetWindowViewport());
    drawFlyout(fg, a, b, controlRadius(look), look);
    draw::drawText(fg, style, {x - ts.x * 0.5f, draw::textTop(style, (a.y + b.y) * 0.5f)},
                   look.colors.neutralForeground1, label);
}

} // namespace

float sliderThumbDp(const Look& look) { return look.tokens.iconSize; }
float sliderRailDp(const Look& look) { return std::max(1.0f, (look.tokens.iconSize - 12.0f) * 0.5f); }

ImVec2 sliderSize(const Look& look, float width) {
    return {layout::itemWidth(width, dp(sliderNaturalWidthDp)), std::max(controlHeight(look), dp(sliderThumbDp(look)))};
}

bool slider(const Look& look, const char* id, double* v, double vmin, double vmax, double step, float width,
            const ValueFormat& valueFormat) {
    const ImVec2 size = sliderSize(look, width);
    const float w = size.x, h = size.y;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    invisibleButton(id, size);
    const ItemState item = itemState();
    const State state = stateOf(item);
    // Held with the mouse it drags; a keyboard activation (Space, Enter) only focuses.
    const std::optional<float> pointerX = widgets::sliderPointerX(item.pressed);
    const bool dragging = pointerX && item.pressed;

    const float thumb = dp(sliderThumbDp(look));
    const float r = thumb * 0.5f;
    const float x0 = p.x + r, x1 = p.x + w - r;
    const widgets::SliderRange range = widgets::sliderRange(vmin, vmax, step);
    const bool keyed = widgets::sliderKeys(v, range);
    const bool changed = (pointerX && widgets::sliderDragTo(v, range, *pointerX, x0, x1)) || keyed;
    const float t = widgets::sliderFraction(*v, range);
    const float tv = t; // v9's slider has no transition: the thumb follows the value at once

    const Colors& c = look.colors;
    const bool disabled = state == State::Disabled;
    const State shown = dragging ? State::Pressed : state;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float cy = std::round(p.y + h * 0.5f), th = dp(sliderRailDp(look));
    const float hx = x0 + (x1 - x0) * tv;
    const Color value = disabled ? c.neutralForegroundDisabled : accentToggleFill(look, shown);
    const Color rail = disabled ? c.neutralBackgroundDisabled : c.neutralStrokeAccessible;
    const ImVec2 ra{x0, cy - th * 0.5f}, rb{x1, cy + th * 0.5f};
    draw::fillRoundRect(dl, ra, rb, th * 0.5f, rail);
    if (hx > x0) draw::fillRoundRect(dl, ra, {hx, rb.y}, th * 0.5f, value);
    // The steps: 1dp notches of the background across the rail, at whole steps inside the range (range 1, step 0.4:
    // 0.4, 0.8), as v9's repeating gradient.
    const int stops = widgets::sliderStops(range, x1 - x0);
    if (stops > 0) {
        const float tw = std::max(1.0f, std::round(dp(1)));
        for (int i = 1; i <= stops; ++i) {
            const float at = widgets::sliderStopAt(range, i);
            if (at <= 0.0f || at >= 1.0f) continue;
            draw::vLine(dl, std::round(x0 + (x1 - x0) * at - tw * 0.5f), ra.y, rb.y, c.neutralBackground1, tw);
        }
    }

    // The thumb: the background ring, the dot, the border; kept the dot's radius inside the rail's ends.
    const float dotR = thumb * 0.3f;
    // A rail narrower than the dot (a slider a few dp wide) has no room: the dot sits in its middle.
    const float lo = std::min(x0 + dotR, x1), hi = std::max(x1 - dotR, x0);
    const float tx = lo <= hi ? std::clamp(hx, lo, hi) : (x0 + x1) * 0.5f;
    const float border = std::max(1.0f, std::round(thumb * 0.05f));
    draw::fillCircle(dl, {tx, cy}, r, c.neutralBackground1);
    draw::fillCircle(dl, {tx, cy}, dotR, value);
    draw::strokeCircle(dl, {tx, cy}, r - border * 0.5f, disabled ? c.neutralForegroundDisabled : c.neutralStroke1,
                       border);
    if (item.focused) {
        const float fx = dp(4), fy = dp(2);
        drawFocusRect(dl, {p.x + fx, p.y + fy}, {p.x + w - fx, p.y + h - fy}, controlRadius(look), look);
    }

    if (const std::string label = dragging ? widgets::sliderLabel(valueFormat, *v) : std::string{}; !label.empty())
        drawValueTip(look, tx, cy - r, label);
    return changed;
}

} // namespace imlui::fluent
