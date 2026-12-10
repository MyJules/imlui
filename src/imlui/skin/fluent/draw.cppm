// Fluent control drawing: a control's background (fill, stroke, an input's bottom edge), an input's accent underline,
// the keyboard focus rectangle, and the icon + label content of a control.
//
// The neutral drawing helpers are the core's (imlui.widgets.common: draw::fillRoundRect, strokeRoundRect, hLine,
// drawText, textTop, drawIcon, measure; layout::itemWidth; widgets::itemDisabled, visibleLabel; motion::animate): they
// decide no look, and they cull to the clip rect. Use them; don't add Fluent copies.
export module imlui.skin.fluent.draw;

import std;

import imgui;
import imlui.color;
import imlui.skin.fluent.control_colors;
import imlui.skin.fluent.look;
import imlui.theme.dpi;
import imlui.theme.icons;
import imlui.theme.typography;
import imlui.draw.primitives;

export namespace imlui::fluent {

/// Draws a control's background in [a, b]: `c.fill` inside the border, the border `stroke` pixels wide in `c.stroke`
/// with its bottom edge in `c.bottomStroke` (an input's neutralStrokeAccessible edge). `radius` in pixels.
void drawControl(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, const ControlColors& c, float stroke);
/// Draws an input's underline: `width` pixels at the bottom of [a, b], inside its rounded corners.
void drawUnderline(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, Color c, float width);
/// Draws the keyboard focus rectangle around the control [a, b] whose corner radius is `radius` (pixels): an outer
/// stroke of `focusStrokeWidth` in `focusOuter` lying `focusOffset` outside the control, and a 1dp inner stroke in
/// `focusInner` inside it. Nothing when focusStrokeWidth is 0.
void drawFocusRect(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, const Look& look);

/// A control's content: an optional leading icon, a gap, a label.
struct Content {
    std::string_view text;
    std::string_view icon; ///< empty when the name isn't an icon
    float iconPx = 0;      ///< the icon's size in pixels (0: none)
    float iconDp = 0;      ///< the same in dp, for draw::drawIcon
    float gap = 0;         ///< between icon and label (0 unless both)
    float width = 0;       ///< icon + gap + label, pixels
};

/// Measures `text` (an ImGui label's visible part) and `icon` in `style`; `iconDp` 0 takes the token's iconSize.
[[nodiscard]] Content content(const Look& look, std::string_view text, std::string_view icon,
                              TextStyle style = bodyStyle, float iconDp = 0);
/// Draws `c` from x, centered vertically on `cy`, in `color`.
void drawContent(ImDrawList* dl, const Content& c, float x, float cy, Color color, TextStyle style = bodyStyle);

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

void drawControl(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, const ControlColors& c, float stroke) {
    const bool bordered = stroke > 0 && (c.stroke.a > 0 || c.bottomStroke.a > 0);
    // The fill lies inside the border (XAML's InnerBorderEdge), so translucent fills and strokes don't add up.
    const float inset = bordered ? stroke : 0.0f;
    if (c.fill.a > 0)
        draw::fillRoundRect(dl, {a.x + inset, a.y + inset}, {b.x - inset, b.y - inset}, std::max(0.0f, radius - inset),
                            c.fill);
    if (!bordered) return;
    draw::strokeRoundRect(dl, a, b, radius, c.stroke, stroke);
    if (c.bottomStroke != c.stroke) {
        // The bottom edge between the corners, over the stroke's: the corners keep the border's color.
        const float r = std::min(radius, (b.x - a.x) * 0.5f);
        draw::hLine(dl, std::round(a.x + r), std::round(b.x - r), std::round(b.y) - stroke, c.bottomStroke, stroke);
    }
}

void drawUnderline(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, Color c, float width) {
    if (width <= 0 || c.a <= 0) return;
    // Clipped to the control's bottom band, then a rounded rect of the control's shape: the line follows the
    // corners' curve like Fluent's (a bottom border inside a rounded border).
    const float w = std::max(1.0f, std::round(width));
    const ImVec2 clipA{a.x, std::round(b.y) - w};
    dl->PushClipRect(clipA, b, true);
    draw::fillRoundRect(dl, a, b, radius, c, ImDrawFlags_RoundBottom);
    dl->PopClipRect();
}

void drawFocusRect(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, const Look& look) {
    if (look.tokens.focusStrokeWidth <= 0) return;
    const float outer = std::max(1.0f, std::round(dp(look.tokens.focusStrokeWidth)));
    const float off = std::round(dp(look.tokens.focusOffset));
    const float inner = std::max(1.0f, std::round(dp(1)));
    draw::strokeRoundRect(dl, {a.x - off, a.y - off}, {b.x + off, b.y + off}, radius + off, look.colors.strokeFocus2,
                          outer);
    const float in = off - outer; // the inner stroke's outer edge
    if (in >= inner)
        draw::strokeRoundRect(dl, {a.x - in, a.y - in}, {b.x + in, b.y + in}, std::max(0.0f, radius + in),
                              look.colors.strokeFocus1, inner);
}

Content content(const Look& look, std::string_view text, std::string_view icon, TextStyle style, float iconDp) {
    Content c;
    c.text = text;
    if (showsIcon(icon)) {
        c.icon = icon;
        c.iconDp = iconDp > 0 ? iconDp : iconSize(look);
        c.iconPx = dp(c.iconDp);
    }
    const float textW = text.empty() ? 0.0f : draw::measure(style, text).x;
    c.gap = c.iconPx > 0 && !text.empty() ? gap(look) : 0.0f;
    c.width = c.iconPx + c.gap + textW;
    return c;
}

void drawContent(ImDrawList* dl, const Content& c, float x, float cy, Color color, TextStyle style) {
    if (c.iconPx > 0) {
        draw::drawIcon(dl, c.icon, {x + c.iconPx * 0.5f, cy}, c.iconDp, color);
        x += c.iconPx + c.gap;
    }
    if (!c.text.empty()) draw::drawText(dl, style, {x, draw::textTop(style, cy)}, color, c.text);
}

} // namespace imlui::fluent
