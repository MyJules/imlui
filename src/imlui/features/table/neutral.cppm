// The table's neutral look, and the look a Table draws with (tableLook()). The neutral look is what a skin with no
// table look of its own and no base that has one draws with (a skin written from scratch, `imlui_skin(<name> ...)`
// without BASE): it draws only through the skin's core controls, the theme and the shared tokens of the theme's design,
// never in a design of its own, so the table looks like the skin's controls: rows as tall as its one-line list rows
// (Skin::listItemSize), cells padded as its controls are (`paddingX`), the header as tall as a control; the rules in
// `outlineVariant`, the selected row in the shared `selectedFill` (its text `selectedContent`), a hovered sorting header
// in the `hoverFill` layer (pressed: pressedFill(), a stronger alpha); the tokens' defaults are the scheme's
// `secondaryContainer`, `onSecondaryContainer` and `onSurface` at 8%; header text in Title Small `onSurfaceVariant`, body text in Body Medium `onSurface`, disabled text in
// `onSurface` at 38%. The card around an outlined Table is the skin's own (Skin::beginCard).
export module imlui.features.table.neutral;

import std;

import imlui.color;
import imlui.controls;
import imlui.features.looks;
import imlui.features.table.look;
import imlui.features.table.text;
import imlui.skin;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.skin_tokens;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.widgets.common;

export namespace imlui::table {

/// The neutral table look (see above). Final: a skin that wants its own derives from TableLook, or from another skin's
/// look.
class NeutralTableLook final : public TableLook {
public:
    [[nodiscard]] TableChrome chrome() const override;
    void headerCell(std::string_view text, float rowH, const TableHeaderOptions& o) const override;
    void cell(std::string_view text, float rowH, std::optional<Color> color, float align) const override;
};

/// The neutral look, one for the program.
[[nodiscard]] const NeutralTableLook& neutralTableLook();

/// The look Tables draw with: the active skin's (its own, else its base's: imlui.features.looks), else the neutral one.
[[nodiscard]] const TableLook& tableLook();
/// The look the skin registered as `skin` draws Tables with (its own, a base's, else the neutral one).
[[nodiscard]] const TableLook& tableLookOf(std::string_view skin);

} // namespace imlui::table

module :private;

namespace imlui::table {

namespace {

/// The disabled text of the neutral look: onSurface at 38% (the disabled content of every control).
Color disabledText(const Scheme& s) { return s.onSurface.withAlpha(0.38f); }

/// The height of the skin's one-line list rows.
float rowHeight() {
    ListItemOptions row;
    row.headline = "Ag";
    row.width = dp(200);
    return skin().listItemSize(row).y;
}

} // namespace

TableChrome NeutralTableLook::chrome() const {
    const Scheme& s = widgets::scheme();
    const SkinTokens tk = designTokens(theme());
    const float density = tk.density > 0.0f ? tk.density : 1.0f;
    return {.border = s.outlineVariant,
            .header = tk.selectedFill,
            .selectedText = tk.selectedContent,
            .cellPaddingX = dp(tk.paddingX * density),
            .headerHeight = dp(tk.controlHeight * density),
            .headerHovered = tk.hoverFill,
            .headerPressed = pressedFill(tk.hoverFill, tk.pressedAlphaScale),
            .rowHeight = rowHeight()};
}

void NeutralTableLook::headerCell(std::string_view text, float rowH, const TableHeaderOptions& o) const {
    const Scheme& s = widgets::scheme();
    tableText(text, rowH,
              {.style = TextStyle::TitleSmall,
               .color = s.onSurfaceVariant,
               .disabled = disabledText(s),
               .align = o.align,
               .descending = o.descending});
}

void NeutralTableLook::cell(std::string_view text, float rowH, std::optional<Color> color, float align) const {
    const Scheme& s = widgets::scheme();
    tableText(text, rowH,
              {.style = TextStyle::BodyMedium,
               .color = color.value_or(s.onSurface),
               .disabled = disabledText(s),
               .align = align});
}

const NeutralTableLook& neutralTableLook() {
    static const NeutralTableLook look;
    return look;
}

const TableLook& tableLook() { return lookOf<TableLook>(featureName, neutralTableLook()); }

const TableLook& tableLookOf(std::string_view skin) {
    const auto* look = dynamic_cast<const TableLook*>(resolveLook(featureName, skin).look);
    return look ? *look : neutralTableLook();
}

} // namespace imlui::table
