// A child window's padding on each side. ImGui's WindowPadding has one length per axis, the same on both sides of it:
// a window padded asymmetrically (a Card, a ScrollView with `paddingTop`) takes each axis's smaller side as its
// WindowPadding (windowPadding()), and its content is padded the rest of the way inside it: indented on the left,
// started lower at the top, its region (what fills, aligns and wraps by) narrowed on the right and shortened at the
// bottom, and its extent (what the window fits to or scrolls over) reaching past the content on the right and the
// bottom. A window padded the same on both sides of each axis is ImGui's own, untouched.
export module imlui.widgets.window_padding;

import std;

import imgui;
import imlui.controls;

export namespace imlui::widgets {

/// The WindowPadding of a window padded by `padding` (pixels): the smaller side of each axis.
[[nodiscard]] ImVec2 windowPadding(const Insets& padding);
/// Pads the content of the window just begun (with windowPadding(padding) as its WindowPadding) to `padding` (pixels)
/// where an axis's two sides differ. Pair with endWindowPadding(padding), after the content.
void beginWindowPadding(const Insets& padding);
/// Ends beginWindowPadding(padding): the content's extent reaches the padding on the right and below it.
void endWindowPadding(const Insets& padding);

} // namespace imlui::widgets

module :private;

namespace imlui::widgets {

namespace {

/// What `padding` adds past the window's WindowPadding on each side.
Insets extraPadding(const Insets& padding) {
    const ImVec2 w = windowPadding(padding);
    return {padding.left - w.x, padding.top - w.y, padding.right - w.x, padding.bottom - w.y};
}

} // namespace

ImVec2 windowPadding(const Insets& padding) {
    return {std::min(padding.left, padding.right), std::min(padding.top, padding.bottom)};
}

void beginWindowPadding(const Insets& padding) {
    const Insets extra = extraPadding(padding);
    if (!extra.any()) return;
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (extra.left > 0) ImGui::Indent(extra.left);
    // Not SetCursorScreenPos: no item has to follow to make the window's content reach it (endWindowPadding does).
    window->DC.CursorPos.y += extra.top;
    // The region the content fills: ImGui recomputes it as the window begins on the next frame (its combo preview
    // narrows it the same way).
    window->ContentRegionRect.Max.x -= extra.right;
    window->WorkRect.Max.x -= extra.right;
    window->ContentRegionRect.Max.y -= extra.bottom;
    window->WorkRect.Max.y -= extra.bottom;
}

void endWindowPadding(const Insets& padding) {
    const Insets extra = extraPadding(padding);
    if (!extra.any()) return;
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (extra.left > 0) ImGui::Unindent(extra.left);
    // The content's extent, from the padding's inner corner (an empty window's too) to past the padding on the right
    // and below: ImGui fits an auto-sized window to it and scrolls over it. Both of what ImGui measures by.
    const ImVec2 start = window->DC.CursorStartPos;
    for (ImVec2* max : {&window->DC.CursorMaxPos, &window->DC.IdealMaxPos}) {
        max->x = std::max(max->x, start.x + extra.left) + extra.right;
        max->y = std::max(max->y, start.y + extra.top) + extra.bottom;
    }
}

} // namespace imlui::widgets
