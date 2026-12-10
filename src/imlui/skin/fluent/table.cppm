// Fluent table cells: Fluent 2's TableHeaderCell and TableCell. A header cell in body text (TableHeaderCell's
// fontWeightRegular, 14dp) in neutralForeground1, a body cell in body text (bodyMedium) in neutralForeground1 (or
// `color`: the selected row's), the disabled text color inside a disabled table. Both are vertically centered in `rowH`
// and take their text's width (widgets::tableText), like Skin::tableHeaderCell and Skin::tableCell. The table's rules,
// selection fill, padding and header height are its chrome (fluent::tableChrome).
export module imlui.skin.fluent.table;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.skin.fluent.common;
import imlui.theme.typography;
import imlui.widgets.common;
import imlui.widgets.table;

export namespace imlui::fluent {

/// A header cell (Skin::tableHeaderCell's parameters).
void tableHeaderCell(const Look& look, std::string_view text, float rowH, const TableHeaderOptions& o);
/// A body cell (Skin::tableCell's parameters).
void tableCell(const Look& look, std::string_view text, float rowH, std::optional<Color> color, float align);

/// The header cells' text style (body1: v9's header cells are Regular).
inline constexpr TextStyle tableHeaderStyle = TextStyle::BodyMedium;

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

void tableHeaderCell(const Look& look, std::string_view text, float rowH, const TableHeaderOptions& o) {
    const auto& c = look.colors;
    widgets::tableText(text, rowH,
                       {.style = tableHeaderStyle,
                        .color = c.neutralForeground1,
                        .disabled = c.neutralForegroundDisabled,
                        .align = o.align,
                        .descending = o.descending,
                        .ascendingIcon = "arrow_up",
                        .descendingIcon = "arrow_down"});
}

void tableCell(const Look& look, std::string_view text, float rowH, std::optional<Color> color, float align) {
    const auto& c = look.colors;
    widgets::tableText(text, rowH,
                       {.style = bodyStyle,
                        .color = color.value_or(c.neutralForeground1),
                        .disabled = c.neutralForegroundDisabled,
                        .align = align});
}

} // namespace imlui::fluent
