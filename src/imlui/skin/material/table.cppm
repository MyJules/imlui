// Material table cells, drawn with the core's cell text (imlui.widgets.table).
export module imlui.skin.material.table;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.theme.dpi;
import imlui.theme.typography;
import imlui.skin.material.common;
import imlui.widgets.table;

export namespace imlui::md {

/// Header cell text (titleSmall, onSurfaceVariant; disabledContent() when disabled), vertically centered in `rowH`.
void tableHeaderCell(std::string_view text, float rowH, const TableHeaderOptions& o = {});
/// Body cell text (bodyMedium), vertically centered in `rowH`.
void tableCell(std::string_view text, float rowH, std::optional<Color> color = std::nullopt, float align = 0.0f);

} // namespace imlui::md

module :private;

namespace imlui::md {

void tableHeaderCell(std::string_view text, float rowH, const TableHeaderOptions& o) {
    widgets::tableText(text, rowH,
                       {.style = TextStyle::TitleSmall,
                        .color = widgets::scheme().onSurfaceVariant,
                        .disabled = widgets::disabledContent(),
                        .align = o.align,
                        .descending = o.descending});
}

void tableCell(std::string_view text, float rowH, std::optional<Color> color, float align) {
    widgets::tableText(text, rowH,
                       {.style = TextStyle::BodyMedium,
                        .color = color.value_or(widgets::scheme().onSurface),
                        .disabled = widgets::disabledContent(),
                        .align = align});
}

} // namespace imlui::md
