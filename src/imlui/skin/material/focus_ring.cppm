// Material 3's focus indicator: the ring around a control with the keyboard focus.
export module imlui.skin.material.focus_ring;

import std;

import imgui;
import imlui.skin.material.tokens;
import imlui.draw.primitives;
import imlui.widgets.theme_access;

export namespace imlui::md {

/// Material 3's focus indicator around the control [a, b] whose corner radius is `radius` (pixels): a ring in
/// `secondary`, focusRingWidth() wide (3dp), focusRingOffset() outside the control (2dp); none when the width is 0.
/// `corners`: the rounded ones (a segment of a segmented button).
void focusRing(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, ImDrawFlags corners = ImDrawFlags_RoundAll);

} // namespace imlui::md

module :private;

namespace imlui::md {

void focusRing(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, ImDrawFlags corners) {
    const float thickness = focusRingWidth(), off = focusRingOffset();
    if (thickness <= 0.0f) return;
    const float out = off + thickness;
    draw::strokeRoundRect(dl, {a.x - out, a.y - out}, {b.x + out, b.y + out}, radius + out, widgets::scheme().secondary,
                          thickness, corners);
}

} // namespace imlui::md
