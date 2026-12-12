// Material's chart look (imlui_feature_look(charts material)): linked into a program that has both the charts and the
// Material skin, or a skin built on it (BASE material). The series in `primary` (or `color`), the grid in
// `outlineVariant`, the labels in `onSurfaceVariant`, the title in `onSurface`; the hover readout an inverse-surface
// plain tooltip (Material 3's), in labelMedium. A skin built on Material that draws charts its own way derives from
// MaterialChartLook and registers its own (registerLook()).
export module imlui.features.charts.looks.material;

import std;

import imgui;
import imlui.color;
import imlui.draw.primitives;
import imlui.features.charts.draw;
import imlui.features.charts.look;
import imlui.features.linked;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.widgets.common;

export namespace imlui::charts {

/// Material 3's chart (see above).
class MaterialChartLook : public ChartLook {
public:
    void chart(const char* id, const std::vector<float>& values, const ChartOptions& o) const override;
    /// A 2dp line, the area at 28%, the bars' far end at 6dp.
    [[nodiscard]] ChartTokens tokenDefaults(const Theme& t) const override;
};

} // namespace imlui::charts

export namespace imlui::charts::looks::material {

[[nodiscard]] std::unique_ptr<FeatureLook> make();

/// The look in a program's generated list of looks (linkedLooks()).
inline constexpr LinkedLook linkedLook{.feature = "charts", .skin = "material", .make = &make};

} // namespace imlui::charts::looks::material

module :private;

namespace imlui::charts {

ChartTokens MaterialChartLook::tokenDefaults(const Theme&) const {
    return {.lineWidth = 2.0f, .areaOpacity = 0.28f, .barRadius = 6.0f};
}

void MaterialChartLook::chart(const char* id, const std::vector<float>& values, const ChartOptions& o) const {
    const Scheme& s = widgets::scheme();
    const ChartTokens& tk = tokens();
    const Color c = o.color.value_or(s.primary);
    ChartPalette palette;
    palette.series = c;
    palette.title = s.onSurface;
    palette.label = s.onSurfaceVariant;
    palette.baseLine = s.outlineVariant;
    palette.gridLine = s.outlineVariant.withAlpha(0.5f);
    palette.hoverLine = s.outline.withAlpha(0.6f);
    palette.barHover = mix(c, s.onSurface, 0.15f);
    palette.lineWidth = dp(tk.lineWidth);
    palette.areaAlpha = tk.areaOpacity;
    palette.barRadius = dp(tk.barRadius);
    palette.readoutStyle = TextStyle::LabelMedium;
    palette.readoutText = s.inverseOnSurface;
    palette.readoutBackground = [](ImDrawList* dl, ImVec2 a, ImVec2 b) {
        draw::fillRoundRect(dl, a, b, dp(widgets::shape().extraSmall), widgets::scheme().inverseSurface);
    };
    drawChart(id, values, o, palette);
}

} // namespace imlui::charts

namespace imlui::charts::looks::material {

std::unique_ptr<FeatureLook> make() { return std::make_unique<MaterialChartLook>(); }

} // namespace imlui::charts::looks::material
