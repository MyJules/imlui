// Material slider, on the core's slider logic (imlui.widgets.slider).
export module imlui.skin.material.slider;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.diag.cache_registry;
import imlui.lua.errors;
import imlui.runtime.touch_scroll;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.skin.material.common;
import imlui.widgets.slider;
import imlui.widgets.value_format;

export namespace imlui::md {

/// Material slider. `step` <= 0 means continuous. A printf `valueFormat` is checked with isValidFloatFormat(); an
/// invalid one is reported once and replaced by defaultValueFormat. Returns true when the user changed the value; `*v`
/// is written only then, so a value the user didn't touch keeps its exact double (0.1 stays 0.1). A stepped value
/// is `vmin + k * step` without binary noise (0.1 * 3 gives 0.3, not 0.30000000000000004), and no more than the
/// last whole step in the range (range 1, step 0.4: at most 0.8). A range that isn't finite (an infinite or NaN
/// bound, or bounds too far apart for a double) is empty, like vmin >= vmax: the value is left alone. A step that
/// isn't finite is continuous. `width` follows resolveSize (itemWidth): 0 is the natural 200dp, -1 fills (the
/// Slider element passes -1 when unset).
bool slider(const char* id, double* v, double vmin, double vmax, double step = 0.0, float width = 0.0f,
            const ValueFormat& valueFormat = "%.2f");
/// The size of slider() with `width` (resolved like itemWidth(): 0 is the natural 200dp).
[[nodiscard]] ImVec2 sliderSize(float width);

} // namespace imlui::md

module :private;

namespace imlui::md {

ImVec2 sliderSize(float width) { return {layout::itemWidth(width, dp(200)), dp(44)}; }

bool slider(const char* id, double* v, double vmin, double vmax, double step, float width,
            const ValueFormat& valueFormat) {
    const Scheme& s = widgets::scheme();
    const ImVec2 size = sliderSize(width);
    const float w = size.x, h = size.y;
    ImVec2 p = ImGui::GetCursorScreenPos();
    widgets::navButton(id, size);
    const bool dis = widgets::itemDisabled();
    ImGuiID iid = ImGui::GetItemID();
    bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const bool focused = widgets::focusVisible();
    // Held with the mouse it drags; a keyboard activation (Space, Enter) leaves the value alone, the keys step it.
    const std::optional<float> pointerX = widgets::sliderPointerX(act);
    const bool dragging = pointerX && act;

    const float r = dp(10);
    const float x0 = p.x + r, x1 = p.x + w - r;
    const widgets::SliderRange range = widgets::sliderRange(vmin, vmax, step);
    const bool keyed = widgets::sliderKeys(v, range);
    const bool changed = (pointerX && widgets::sliderDragTo(v, range, *pointerX, x0, x1)) || keyed;
    const float t = widgets::sliderFraction(*v, range);
    float tv = motion::animate(iid + 2, t, 30.0f);

    Color active = dis ? disabledContent() : s.primary;
    Color inactive = dis ? disabledContainer() : s.secondaryContainer;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float cy = p.y + h * 0.5f, th = dp(4);
    const float hx = x0 + (x1 - x0) * tv;
    draw::fillRoundRect(dl, {x0, cy - th * 0.5f}, {x1, cy + th * 0.5f}, th * 0.5f, inactive);
    if (hx > x0) draw::fillRoundRect(dl, {x0, cy - th * 0.5f}, {hx, cy + th * 0.5f}, th * 0.5f, active);
    for (int i = 0, stops = widgets::sliderStops(range, x1 - x0); i <= stops; ++i) {
        const float sx = x0 + (x1 - x0) * widgets::sliderStopAt(range, i);
        draw::fillCircle(dl, {sx, cy}, dp(1),
                         sx <= hx ? s.onPrimary.withAlpha(0.7f) : s.onSecondaryContainer.withAlpha(0.7f));
    }
    float layer = dis ? 0.0f : stateLayer(iid, hov, act);
    if (layer > 0) draw::fillCircle(dl, {hx, cy}, dp(20), s.primary.withAlpha(layer * 1.5f));
    draw::fillCircle(dl, {hx, cy}, r * (dragging ? 1.1f : 1.0f), active);
    if (focused) focusRing(dl, {hx - r, cy - r}, {hx + r, cy + r}, r);

    if (const std::string label = dragging ? widgets::sliderLabel(valueFormat, *v) : std::string{}; !label.empty()) {
        ImVec2 ts = draw::measure(TextStyle::LabelMedium, label);
        // The window's own viewport: a window dragged out of the main one draws there.
        ImDrawList* fg = ImGui::GetForegroundDrawList(ImGui::GetWindowViewport());
        float bw = std::max(ts.x + dp(16), dp(28)), bh = dp(28);
        ImVec2 ba{hx - bw * 0.5f, cy - r - dp(8) - bh};
        draw::fillRoundRect(fg, ba, {ba.x + bw, ba.y + bh}, bh * 0.5f, s.inverseSurface);
        draw::drawText(fg, TextStyle::LabelMedium,
                       {hx - ts.x * 0.5f, draw::textTop(TextStyle::LabelMedium, ba.y + bh * 0.5f)}, s.inverseOnSurface,
                       label);
    }
    return changed;
}

} // namespace imlui::md
