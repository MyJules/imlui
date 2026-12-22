// Snackbar: brief message bar at the bottom of the main viewport.
export module imlui.widgets.snackbar;

import std;

import imgui;
import imlui.runtime.owned_windows;
import imlui.color;
import imlui.controls;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.text.shaping;
import imlui.widgets.common;
import imlui.widgets.surface;

export namespace imlui::widgets {

/// The snackbar's width for `content` pixels (the message, the actions and the padding) on a viewport
/// `viewportWidth` wide: within 344-672dp, and at most the viewport less 16dp on each side, which wins.
[[nodiscard]] float snackbarWidth(float content, float viewportWidth);

/// The lines `message` takes in a snackbar with `width` pixels for it (word-wrapped, and at each newline), in `style`.
[[nodiscard]] std::vector<std::string_view> snackbarLines(std::string_view message, float width,
                                                          TextStyle style = TextStyle::BodyMedium);

} // namespace imlui::widgets

module :private;

namespace imlui::widgets {

std::vector<std::string_view> snackbarLines(std::string_view message, float width, TextStyle style) {
    std::vector<std::string_view> lines;
    ImFont* f = font(style);
    const float size = fontPixels(style);
    const char* p = message.data();
    const char* const end = p + message.size();
    // Who wraps a paragraph, decided at its start for all its lines: asking at each line would scan its rest again.
    const char* paragraphEnd = nullptr;
    text::Shaping how = text::Shaping::Auto;
    while (p < end) {
        const char* const lineEnd = std::find(p, end, '\n');
        if (lineEnd != paragraphEnd) {
            paragraphEnd = lineEnd;
            how = text::shapes(f, {p, static_cast<std::size_t>(lineEnd - p)}) ? text::Shaping::Always
                                                                              : text::Shaping::Never;
        }
        const char* e =
            f ? text::wordWrapPosition(f, size, {p, static_cast<std::size_t>(lineEnd - p)}, std::max(1.0f, width), how)
              : lineEnd;
        if (e <= p || e > lineEnd) e = lineEnd; // nothing fits (no font): the rest of the line
        const char* last = e;
        while (last > p && (last[-1] == ' ' || last[-1] == '\t'))
            --last;
        lines.emplace_back(p, static_cast<std::size_t>(last - p));
        p = e;
        while (p < lineEnd && (*p == ' ' || *p == '\t'))
            ++p;                          // a wrapped line doesn't start with a blank
        if (p == lineEnd && p < end) ++p; // the newline
    }
    if (lines.empty()) lines.emplace_back();
    return lines;
}

float snackbarWidth(float content, float viewportWidth) {
    const float most = std::min(dp(672), viewportWidth - dp(32));
    return std::max(1.0f, std::min(most, std::max(dp(344), content)));
}

} // namespace imlui::widgets
