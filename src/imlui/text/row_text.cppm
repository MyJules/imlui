// How a row's text shares the row with its trailing text: a list item's headline (and supporting line) and its
// trailingText, under every design.
//
// The text gets the room left after the leading and trailing parts and a gap between them, and is cut with an
// ellipsis (fitText) when longer. When the room is tight the trailing text yields first: the text keeps at least
// minRowTextWidth (or its whole width when shorter), the trailing text is cut with an ellipsis to make that room, and
// when that would leave it less than minTrailingWidth it is dropped, gap and all, and the text takes the whole room.
// Icons and badges aren't trailing text: they keep their size, and the text gets what they leave.
export module imlui.text.row_text;

import std;

import imgui;
import imlui.color;
import imlui.controls.styled_line;
import imlui.draw.primitives;
import imlui.theme.dpi;
import imlui.theme.typography;

export namespace imlui::text {

/// The width a row's text keeps before its trailing text yields, dp (about eight characters of body text).
inline constexpr float minRowTextWidth = 64.0f;
/// The narrowest a row's trailing text is cut to, dp; narrower, it is dropped.
inline constexpr float minTrailingWidth = 32.0f;

/// How a row's text and its trailing text share the room between the row's fixed parts, pixels.
struct RowTextFit {
    float text = 0;     ///< the room for the text (headline, supporting line): cut it to this with fitText()
    float trailing = 0; ///< the room for the trailing text, right-aligned; 0 drops it, and the gap with it
};

/// Splits `room` pixels between a row's text, `textWidth` wide (the wider of its lines), and its trailing text,
/// `trailingWidth` wide (0: none), `gap` pixels apart. See the module comment for who yields.
[[nodiscard]] RowTextFit fitRowText(float room, float textWidth, float trailingWidth, float gap);

/// The width of a line of a row's text in `style`, pixels: `spans` when there are (a ListItem's parts), else `plain`.
[[nodiscard]] float rowLineWidth(TextStyle style, std::string_view plain, const StyledLine* spans);
/// Draws a line of a row's text in `style` with its top left at `at`, cut with an ellipsis at `room` pixels: `spans`
/// when there are, the parts without a color of their own in `color`, else `plain` in `color`.
void drawRowLine(ImDrawList* dl, TextStyle style, ImVec2 at, float room, Color color, std::string_view plain,
                 const StyledLine* spans);

} // namespace imlui::text

module :private;

namespace imlui::text {

RowTextFit fitRowText(float room, float textWidth, float trailingWidth, float gap) {
    room = std::max(0.0f, room);
    if (!(trailingWidth > 0.0f)) return {room, 0.0f};
    // The trailing text whole when the text keeps its share beside it, else cut to leave the text that share; the text
    // gets the rest (all of it when both fit).
    const float keep = std::min(textWidth, dp(minRowTextWidth));
    const float trailing = std::min(trailingWidth, room - gap - keep);
    if (trailing >= std::min(trailingWidth, dp(minTrailingWidth))) return {room - gap - trailing, trailing};
    // Too tight: the trailing text is dropped.
    return {room, 0.0f};
}

float rowLineWidth(TextStyle style, std::string_view plain, const StyledLine* spans) {
    return spans ? spans->width(style) : draw::measure(style, plain).x;
}

void drawRowLine(ImDrawList* dl, TextStyle style, ImVec2 at, float room, Color color, std::string_view plain,
                 const StyledLine* spans) {
    if (spans)
        spans->draw(style, at, room, color);
    else
        draw::drawTextFit(dl, style, at, room, color, plain);
}

} // namespace imlui::text
