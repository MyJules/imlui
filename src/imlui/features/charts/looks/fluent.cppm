// Fluent's chart look (imlui_feature_look(charts fluent)): linked into a program that has both the charts and the
// Fluent skin, or a skin built on it (BASE fluent). The series in the accent (or `color`), the gridlines in the divider
// color (the base line in the strong stroke), the axis labels in the secondary text color, the title in the primary
// text color; bars have the control radius at their far end; the hover readout is a flyout. Drawn with the active
// FluentSkin's colors and tokens (a subclass's included), else with the theme's Fluent ones.
export module imlui.features.charts.looks.fluent;

import std;

import imgui;
import imlui.color;
import imlui.features.charts.draw;
import imlui.features.charts.look;
import imlui.features.linked;
import imlui.skin;
import imlui.skin.fluent;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;
import imlui.skin.fluent.flyout;
import imlui.theme.dpi;
import imlui.theme.theme;
import imlui.theme.typography;

export namespace imlui::charts {

/// Fluent 2's chart (see above).
class FluentChartLook : public ChartLook {
public:
    void chart(const char* id, const std::vector<float>& values, const ChartOptions& o) const override;
    /// A 2dp line, the area at 24%, the bars' far end at Fluent's control radius.
    [[nodiscard]] ChartTokens tokenDefaults(const Theme& t) const override;
};

} // namespace imlui::charts

export namespace imlui::charts::looks::fluent {

[[nodiscard]] std::unique_ptr<FeatureLook> make();

/// The look in a program's generated list of looks (linkedLooks()).
inline constexpr LinkedLook linkedLook{.feature = "charts", .skin = "fluent", .make = &make};

} // namespace imlui::charts::looks::fluent

module :private;

namespace imlui::charts {

namespace {

/// The active skin's Fluent look: a FluentSkin's (its subclass's colors and tokens), else the theme's Fluent ones (a
/// skin built on Fluent's looks that isn't a FluentSkin).
imlui::fluent::Look activeFluentLook() {
    if (const auto* fluentSkin = dynamic_cast<const FluentSkin*>(&skin())) return fluentSkin->look();
    return {imlui::fluent::themeTokens(), imlui::fluent::themeColors()};
}

} // namespace

ChartTokens FluentChartLook::tokenDefaults(const Theme&) const {
    // controlRadius() is pixels; the token is dp.
    return {.lineWidth = 2.0f, .areaOpacity = 0.24f, .barRadius = activeFluentLook().tokens.controlRadius};
}

void FluentChartLook::chart(const char* id, const std::vector<float>& values, const ChartOptions& o) const {
    const imlui::fluent::Look look = activeFluentLook();
    const imlui::fluent::Colors& cs = look.colors;
    const ChartTokens& tk = tokens();
    const Color c = o.color.value_or(cs.brandBackground);
    ChartPalette palette;
    palette.series = c;
    palette.title = cs.neutralForeground1;
    palette.label = cs.neutralForeground2;
    palette.baseLine = cs.neutralStrokeAccessible;
    palette.gridLine = cs.neutralStroke2;
    palette.hoverLine = cs.neutralStrokeAccessible;
    // Hover: Fluent's accent hover (slightly translucent), as an accent button's.
    palette.barHover = c.withAlpha(c.a * 0.9f);
    palette.lineWidth = dp(tk.lineWidth);
    palette.areaAlpha = tk.areaOpacity;
    palette.barRadius = dp(tk.barRadius);
    palette.readoutStyle = TextStyle::BodySmall;
    palette.readoutText = cs.neutralForeground1;
    palette.readoutBackground = [look](ImDrawList* dl, ImVec2 a, ImVec2 b) {
        imlui::fluent::drawFlyout(dl, a, b, imlui::fluent::controlRadius(look), look);
    };
    drawChart(id, values, o, palette);
}

} // namespace imlui::charts

namespace imlui::charts::looks::fluent {

std::unique_ptr<FeatureLook> make() { return std::make_unique<FluentChartLook>(); }

} // namespace imlui::charts::looks::fluent
