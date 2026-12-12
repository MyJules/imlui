// Material's table look (imlui_feature_look(table material)): linked into a program that has both the table and the
// Material skin, or a skin built on it (BASE material). Material 3's data table: outlineVariant rules, the selected row
// in secondaryContainer (onSecondaryContainer text), 16dp cell padding, a header as tall as a 16dp-padded control, its
// cells in Title Small onSurfaceVariant (a sorting one's state layer in onSurface), body cells in Body Medium
// onSurface. Drawn with the active MaterialSkin's tokens (a subclass's included), else with the theme's Material ones.
// A skin built on Material that draws tables its own way derives from MaterialTableLook and registers its own
// (registerLook()).
export module imlui.features.table.looks.material;

import std;

import imgui;
import imlui.color;
import imlui.features.linked;
import imlui.features.table.look;
import imlui.features.table.text;
import imlui.skin;
import imlui.skin.material.common;
import imlui.skin.material.design;
import imlui.skin.material.material_skin;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;

export namespace imlui::table {

/// Material 3's data table (see above).
class MaterialTableLook : public TableLook {
public:
    [[nodiscard]] TableChrome chrome() const override;
    void headerCell(std::string_view text, float rowH, const TableHeaderOptions& o) const override;
    void cell(std::string_view text, float rowH, std::optional<Color> color, float align) const override;
};

} // namespace imlui::table

export namespace imlui::table::looks::material {

[[nodiscard]] std::unique_ptr<FeatureLook> make();

/// The look in a program's generated list of looks (linkedLooks()).
inline constexpr LinkedLook linkedLook{.feature = "table", .skin = "material", .make = &make};

} // namespace imlui::table::looks::material

module :private;

namespace imlui::table {

namespace {

/// Makes the active skin's Material tokens (a MaterialSkin's, its subclass's included; else the theme's) the ones the
/// md:: helpers read, for its duration.
class MaterialScope {
public:
    MaterialScope() {
        if (const auto* m = dynamic_cast<const MaterialSkin*>(&skin()))
            md::pushTokens(m->tokens(), m->look());
        else
            md::pushTokens(skin().tokens(), imlui::material::themeLook());
    }
    ~MaterialScope() { md::popTokens(); }
    MaterialScope(const MaterialScope&) = delete;
    MaterialScope& operator=(const MaterialScope&) = delete;
};

} // namespace

TableChrome MaterialTableLook::chrome() const {
    const MaterialScope scope;
    const Scheme& s = widgets::scheme();
    return {.border = s.outlineVariant,
            .header = s.secondaryContainer,
            .selectedText = s.onSecondaryContainer,
            .cellPaddingX = md::controlPadding(16),
            .headerHeight = md::controlHeight(16),
            .headerHovered = s.onSurface.withAlpha(md::look().hoverOpacity),
            .headerPressed = s.onSurface.withAlpha(md::look().pressedOpacity)};
}

void MaterialTableLook::headerCell(std::string_view text, float rowH, const TableHeaderOptions& o) const {
    const MaterialScope scope;
    tableText(text, rowH,
              {.style = TextStyle::TitleSmall,
               .color = widgets::scheme().onSurfaceVariant,
               .disabled = md::disabledContent(),
               .align = o.align,
               .descending = o.descending});
}

void MaterialTableLook::cell(std::string_view text, float rowH, std::optional<Color> color, float align) const {
    const MaterialScope scope;
    tableText(text, rowH,
              {.style = TextStyle::BodyMedium,
               .color = color.value_or(widgets::scheme().onSurface),
               .disabled = md::disabledContent(),
               .align = align});
}

} // namespace imlui::table

namespace imlui::table::looks::material {

std::unique_ptr<FeatureLook> make() { return std::make_unique<MaterialTableLook>(); }

} // namespace imlui::table::looks::material
