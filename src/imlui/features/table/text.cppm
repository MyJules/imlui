// The text of a table's cells (inside ImGui::BeginTable), shared by the table looks: the header's and the body's, cut
// with an ellipsis when the column is too narrow.
export module imlui.features.table.text;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.theme.dpi;
import imlui.theme.typography;
import imlui.widgets.common;

export namespace imlui::table {

/// How a table's cell shows its text: shared by the header and body cells of every skin.
struct TableCellText {
    TextStyle style;
    Color color;
    Color disabled;                                ///< instead of `color` while the cell is disabled
    float align = 0.0f;                            ///< 0 start, 0.5 center, 1 end of the cell
    std::optional<bool> descending = std::nullopt; ///< draws the sort arrow after the text (a header's)
    /// The sort arrows' icon names, the skin's pack's (Material Icons' by default).
    std::string_view ascendingIcon = "arrow_upward";
    std::string_view descendingIcon = "arrow_downward";
};
/// Draws `text` in the current table cell, vertically centered in `rowH`, cut with an ellipsis when the column is too
/// narrow for it. The item it submits is as wide as the whole text (what fitting the column to its content measures).
void tableText(std::string_view text, float rowH, const TableCellText& look);

} // namespace imlui::table

module :private;

namespace imlui::table {

namespace {
constexpr float sortIconSize = 16.0f;
constexpr float sortIconGap = 4.0f;
} // namespace

void tableText(std::string_view text, float rowH, const TableCellText& look) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float room = std::max(0.0f, ImGui::GetContentRegionAvail().x);
    const ImVec2 ts = draw::measure(look.style, text);
    const float icon = look.descending ? dp(sortIconSize + sortIconGap) : 0.0f;
    ImGui::Dummy({ts.x + icon, rowH});
    // The text yields to the arrow, and starts at the cell's start when it doesn't fit.
    const float shown = std::min(ts.x, std::max(0.0f, room - icon));
    const float x = p.x + std::floor(std::max(0.0f, room - shown - icon) * look.align);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const Color color = widgets::itemDisabled() ? look.disabled : look.color; // of the item just submitted
    const ImVec2 at{x, p.y + (rowH - ts.y) * 0.5f};
    if (shown < ts.x)
        draw::drawTextFit(dl, look.style, at, shown, color, text);
    else
        draw::drawText(dl, look.style, at, color, text);
    if (look.descending)
        draw::drawIcon(dl, *look.descending ? look.descendingIcon : look.ascendingIcon,
                       {x + shown + dp(sortIconGap + sortIconSize * 0.5f), p.y + rowH * 0.5f}, sortIconSize, color);
}

} // namespace imlui::table
