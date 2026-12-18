// StyledLine: a line of text in parts with a look of their own, which the element that shows it lays out and a skin
// places where it would draw a plain label (a ListItem's `spans`: ListItemOptions::headlineSpans). The interface only:
// the parts are TextSpans, which the element's text::SpanLine (imlui.text.span_line) draws, so a skin needs nothing of
// rich text to draw them.
export module imlui.controls.styled_line;

import std;

import imgui;
import imlui.color;
import imlui.theme.typography;

export namespace imlui {

/// A line of text in parts with looks of their own, kept by the element that shows it. A skin measures it and draws it
/// in place of the plain text it was given with it, in the style and the color it draws that text in.
class StyledLine {
public:
    virtual ~StyledLine() = default;

    /// Its width in `style` (the parts' own fonts and sizes kept), pixels.
    [[nodiscard]] virtual float width(TextStyle style) const = 0;
    /// Draws it in the current window: `style` text whose line's top left is `at` (where a plain label's would be),
    /// cut with an ellipsis at `room` pixels. `color` is the color of the parts without one of their own.
    virtual void draw(TextStyle style, ImVec2 at, float room, Color color) const = 0;
};

} // namespace imlui
