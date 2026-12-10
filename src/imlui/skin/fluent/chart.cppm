// Fluent chart: Skin::chart's line and bar chart (the same axis, geometry, gaps for non-finite values and hover
// readout) in Fluent's colors. The series in the accent (or `color`), the gridlines in the divider color (the base
// line in the strong stroke), the axis labels in the secondary text color, the title in body-strong text (titleSmall)
// in the primary text color; bars have the control radius at the top; the hover readout is a flyout.
export module imlui.skin.fluent.chart;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.theme.typography;
import imlui.widgets.chart;
import imlui.widgets.common;
import imlui.widgets.surface;

export namespace imlui::fluent {

/// Draws a chart (Skin::chart's parameters).
void chart(const Look& look, const char* id, const std::vector<float>& values, const ChartOptions& o);
/// The size of chart() with the same options: widgets::chartSize (320dp x 160dp natural).
[[nodiscard]] ImVec2 chartSize(const Look& look, const ChartOptions& o);

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

ImVec2 chartSize(const Look&, const ChartOptions& o) { return widgets::chartSize(o); }

void chart(const Look& look, const char* id, const std::vector<float>& values, const ChartOptions& o) {
    const Colors& cs = look.colors;
    const Color c = o.color.value_or(cs.brandBackground);
    widgets::ChartPalette palette;
    palette.series = c;
    palette.title = cs.neutralForeground1;
    palette.label = cs.neutralForeground2;
    palette.baseLine = cs.neutralStrokeAccessible;
    palette.gridLine = cs.neutralStroke2;
    palette.hoverLine = cs.neutralStrokeAccessible;
    // Hover: Fluent's accent hover (slightly translucent), as an accent button's.
    palette.barHover = c.withAlpha(c.a * 0.9f);
    palette.areaAlpha = 0.24f;
    palette.barRadius = controlRadius(look);
    palette.readoutStyle = TextStyle::BodySmall;
    palette.readoutText = cs.neutralForeground1;
    palette.readoutBackground = [&look](ImDrawList* dl, ImVec2 a, ImVec2 b) {
        drawFlyout(dl, a, b, controlRadius(look), look);
    };
    widgets::drawChart(id, values, o, palette);
}

} // namespace imlui::fluent
