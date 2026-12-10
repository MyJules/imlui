// Material chart: the core's line and bar chart (imlui.widgets.chart) in Material's colors.
export module imlui.skin.material.chart;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.widgets.chart;
import imlui.skin.material.common;
import imlui.widgets.surface;

export namespace imlui::md {

/// Line / bar chart with grid, gradient area and hover readout.
void chart(const char* id, const std::vector<float>& values, const ChartOptions& o);

} // namespace imlui::md

module :private;

namespace imlui::md {

void chart(const char* id, const std::vector<float>& values, const ChartOptions& o) {
    const Scheme& s = widgets::scheme();
    const Color c = o.color.value_or(s.primary);
    widgets::ChartPalette palette;
    palette.series = c;
    palette.title = s.onSurface;
    palette.label = s.onSurfaceVariant;
    palette.baseLine = s.outlineVariant;
    palette.gridLine = s.outlineVariant.withAlpha(0.5f);
    palette.hoverLine = s.outline.withAlpha(0.6f);
    palette.barHover = mix(c, s.onSurface, 0.15f);
    palette.areaAlpha = 0.28f;
    palette.barRadius = dp(6);
    palette.readoutStyle = TextStyle::LabelMedium;
    palette.readoutText = s.inverseOnSurface;
    palette.readoutBackground = [](ImDrawList* dl, ImVec2 a, ImVec2 b) {
        draw::fillRoundRect(dl, a, b, dp(widgets::shape().extraSmall), widgets::scheme().inverseSurface);
    };
    widgets::drawChart(id, values, o, palette);
}

} // namespace imlui::md
