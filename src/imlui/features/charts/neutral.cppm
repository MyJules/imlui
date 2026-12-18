// The charts' neutral look, and the look a chart draws with (chartLook()). The neutral look is what a skin with no
// chart look of its own and no base that has one draws with (a skin written from scratch, `imlui_skin(<name> ...)`
// without BASE): it draws only through the active skin and the theme, never in a design of its own, so the chart
// looks like the skin's. The hover readout is the skin's own tooltip (Skin::tooltip); the bars' radius the skin's
// control radius and the line its stroke width (the shared tokens of the theme's design); the colors the theme's
// roles: the series in `primary`, the grid in `outlineVariant`, the labels in `onSurfaceVariant`.
export module imlui.features.charts.neutral;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.features.charts.draw;
import imlui.features.charts.look;
import imlui.features.looks;
import imlui.skin;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.skin_tokens;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.widgets.common;

export namespace imlui::charts {

/// The neutral chart look (see above). Final: a skin that wants its own derives from ChartLook, or from another skin's
/// look.
class NeutralChartLook final : public ChartLook {
public:
    void chart(const char* id, const std::vector<float>& values, const ChartOptions& o) const override;
    /// The line in twice the skin's stroke width (at least 1dp), the bars in its control radius, the area at 20%.
    [[nodiscard]] ChartTokens tokenDefaults(const Theme& t) const override;
};

/// The neutral look, one for the program.
[[nodiscard]] const NeutralChartLook& neutralChartLook();

/// The look the charts draw with: the active skin's (its own, else its base's: imlui.features.looks), else the neutral
/// one.
[[nodiscard]] const ChartLook& chartLook();
/// The look the skin registered as `skin` draws charts with (its own, a base's, else the neutral one).
[[nodiscard]] const ChartLook& chartLookOf(std::string_view skin);
/// chartLook(), or in a terminal's cells (`cells`) when that one doesn't draw them, the cell skin's look if it does
/// (cellSkin: a program shown in a terminal with another skin): what a Plot draws with.
[[nodiscard]] const ChartLook& chartLookFor(bool cells);

} // namespace imlui::charts

module :private;

namespace imlui::charts {

ChartTokens NeutralChartLook::tokenDefaults(const Theme& t) const {
    // The shared tokens of the theme's design: what its skin draws its controls with.
    const SkinTokens shared = designTokens(t);
    ChartTokens out;
    out.lineWidth = std::clamp(shared.strokeWidth * 2.0f, 1.0f, 8.0f);
    out.areaOpacity = 0.2f;
    out.barRadius = std::clamp(shared.controlRadius, 0.0f, 32.0f);
    return out;
}

void NeutralChartLook::chart(const char* id, const std::vector<float>& values, const ChartOptions& o) const {
    const Scheme& s = widgets::scheme();
    const ChartTokens& tk = tokens();
    const Color c = o.color.value_or(s.primary);
    ChartPalette palette;
    palette.series = c;
    palette.title = s.onSurface;
    palette.label = s.onSurfaceVariant;
    palette.baseLine = s.outline;
    palette.gridLine = s.outlineVariant;
    palette.hoverLine = s.outline;
    palette.barHover = mix(c, s.onSurface, 0.15f);
    palette.lineWidth = dp(tk.lineWidth);
    palette.areaAlpha = tk.areaOpacity;
    palette.barRadius = dp(tk.barRadius);
    palette.readoutText = s.onSurface;
    // The skin's own tooltip, not a surface drawn here.
    palette.readout = [](std::string_view text) { skin().tooltip(text, TooltipAppearance::Normal); };
    drawChart(id, values, o, palette);
}

const NeutralChartLook& neutralChartLook() {
    static const NeutralChartLook look;
    return look;
}

const ChartLook& chartLook() { return lookOf<ChartLook>(featureName, neutralChartLook()); }

const ChartLook& chartLookOf(std::string_view skin) {
    const auto* look = dynamic_cast<const ChartLook*>(resolveLook(featureName, skin).look);
    return look ? *look : neutralChartLook();
}

const ChartLook& chartLookFor(bool cells) {
    const ChartLook& active = chartLook();
    if (!cells || active.drawsCells()) return active;
    const ChartLook& inCells = chartLookOf(cellSkin);
    return inCells.drawsCells() ? inCells : active;
}

} // namespace imlui::charts
