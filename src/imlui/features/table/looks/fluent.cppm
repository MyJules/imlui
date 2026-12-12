// Fluent's table look (imlui_feature_look(table fluent)): linked into a program that has both the table and the Fluent
// skin, or a skin built on it (BASE fluent). Fluent 2's Table / DataGrid (size medium): neutralStroke2 rules, the
// selected row in subtleBackgroundSelected with neutralForeground1 text, 8dp cell padding, a header as tall as a
// control, rows a control's height and 12dp (TableCell's medium height) unless the Table sets `rowHeight`; a header
// cell in body text (TableHeaderCell's fontWeightRegular) in neutralForeground1 with Fluent's arrow_up / arrow_down,
// a body cell in body text in neutralForeground1 (or `color`: the selected row's), the disabled text color inside a
// disabled table. Drawn with the active FluentSkin's colors and tokens (a subclass's included), else with the theme's
// Fluent ones.
export module imlui.features.table.looks.fluent;

import std;

import imgui;
import imlui.color;
import imlui.features.linked;
import imlui.features.table.look;
import imlui.features.table.text;
import imlui.skin;
import imlui.skin.fluent;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.theme.typography;

export namespace imlui::table {

/// Fluent 2's table (see above).
class FluentTableLook : public TableLook {
public:
    [[nodiscard]] TableChrome chrome() const override;
    void headerCell(std::string_view text, float rowH, const TableHeaderOptions& o) const override;
    void cell(std::string_view text, float rowH, std::optional<Color> color, float align) const override;
};

} // namespace imlui::table

export namespace imlui::table::looks::fluent {

[[nodiscard]] std::unique_ptr<FeatureLook> make();

/// The look in a program's generated list of looks (linkedLooks()).
inline constexpr LinkedLook linkedLook{.feature = "table", .skin = "fluent", .make = &make};

} // namespace imlui::table::looks::fluent

module :private;

namespace imlui::table {

namespace {

/// The cells' horizontal padding and the extra height of a row over a control's, dp (TableCell's medium size).
constexpr float cellPadding = 8.0f;
constexpr float rowExtra = 12.0f;
/// The header cells' text style (body1: v9's header cells are Regular).
constexpr TextStyle headerStyle = TextStyle::BodyMedium;

/// The active skin's Fluent look: a FluentSkin's (its subclass's colors and tokens), else the theme's Fluent ones (a
/// skin built on Fluent's looks that isn't a FluentSkin).
imlui::fluent::Look activeFluentLook() {
    if (const auto* fluentSkin = dynamic_cast<const FluentSkin*>(&skin())) return fluentSkin->look();
    return {imlui::fluent::themeTokens(), imlui::fluent::themeColors()};
}

} // namespace

TableChrome FluentTableLook::chrome() const {
    const imlui::fluent::Look look = activeFluentLook();
    const imlui::fluent::Colors& c = look.colors;
    const float control = imlui::fluent::controlHeight(look);
    return {.border = c.neutralStroke2,
            .header = c.subtleBackgroundSelected,
            .selectedText = c.neutralForeground1,
            .cellPaddingX = dp(cellPadding),
            .headerHeight = control,
            .headerHovered = c.subtleBackgroundHover,
            .headerPressed = c.subtleBackgroundPressed,
            .rowHeight = control + dp(rowExtra * look.tokens.density)};
}

void FluentTableLook::headerCell(std::string_view text, float rowH, const TableHeaderOptions& o) const {
    const imlui::fluent::Colors& c = activeFluentLook().colors;
    tableText(text, rowH,
              {.style = headerStyle,
               .color = c.neutralForeground1,
               .disabled = c.neutralForegroundDisabled,
               .align = o.align,
               .descending = o.descending,
               .ascendingIcon = "arrow_up",
               .descendingIcon = "arrow_down"});
}

void FluentTableLook::cell(std::string_view text, float rowH, std::optional<Color> color, float align) const {
    const imlui::fluent::Colors& c = activeFluentLook().colors;
    tableText(text, rowH,
              {.style = imlui::fluent::bodyStyle,
               .color = color.value_or(c.neutralForeground1),
               .disabled = c.neutralForegroundDisabled,
               .align = align});
}

} // namespace imlui::table

namespace imlui::table::looks::fluent {

std::unique_ptr<FeatureLook> make() { return std::make_unique<FluentTableLook>(); }

} // namespace imlui::table::looks::fluent
