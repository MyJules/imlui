// Header and body cell helpers for Material data tables (inside ImGui::BeginTable).
export module imlui.widgets.table;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.theme.dpi;
import imlui.theme.typography;
import imlui.widgets.common;

export namespace imlui::md {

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

/// Header cell text (titleSmall, onSurfaceVariant; disabledContent() when disabled), vertically centered in `rowH`.
void tableHeaderCell(std::string_view text, float rowH, const TableHeaderOptions& o = {});
/// Body cell text (bodyMedium), vertically centered in `rowH`.
void tableCell(std::string_view text, float rowH, std::optional<Color> color = std::nullopt, float align = 0.0f);

} // namespace imlui::md

module :private;

namespace imlui::md {

namespace {
constexpr float sortIconSize = 16.0f;
constexpr float sortIconGap = 4.0f;
} // namespace

void tableText(std::string_view text, float rowH, const TableCellText& look) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float room = std::max(0.0f, ImGui::GetContentRegionAvail().x);
    const ImVec2 ts = measure(look.style, text);
    const float icon = look.descending ? dp(sortIconSize + sortIconGap) : 0.0f;
    ImGui::Dummy({ts.x + icon, rowH});
    // The text yields to the arrow, and starts at the cell's start when it doesn't fit.
    const float shown = std::min(ts.x, std::max(0.0f, room - icon));
    const float x = p.x + std::floor(std::max(0.0f, room - shown - icon) * look.align);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const Color color = itemDisabled() ? look.disabled : look.color; // of the item just submitted
    const ImVec2 at{x, p.y + (rowH - ts.y) * 0.5f};
    if (shown < ts.x)
        drawTextFit(dl, look.style, at, shown, color, text);
    else
        drawText(dl, look.style, at, color, text);
    if (look.descending)
        drawIcon(dl, *look.descending ? look.descendingIcon : look.ascendingIcon,
                 {x + shown + dp(sortIconGap + sortIconSize * 0.5f), p.y + rowH * 0.5f}, sortIconSize, color);
}

void tableHeaderCell(std::string_view text, float rowH, const TableHeaderOptions& o) {
    tableText(text, rowH,
              {.style = TextStyle::TitleSmall,
               .color = scheme().onSurfaceVariant,
               .disabled = disabledContent(),
               .align = o.align,
               .descending = o.descending});
}

void tableCell(std::string_view text, float rowH, std::optional<Color> color, float align) {
    tableText(text, rowH,
              {.style = TextStyle::BodyMedium,
               .color = color.value_or(scheme().onSurface),
               .disabled = disabledContent(),
               .align = align});
}

} // namespace imlui::md
