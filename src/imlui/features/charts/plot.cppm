// Plot: a line or bar chart, as a typed element, the charts feature's (FEATURES charts). Drawn with the active skin's
// chart look (imlui.features.charts.neutral's chartLook()); in a terminal's cells with one that draws them
// (chartLookFor(): the terminal skin's, braille dots and block characters).
export module imlui.features.charts.plot;

import std;

import imgui;
import imlui.color;
import imlui.features.charts.look;
import imlui.features.charts.neutral;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.lua_convert;
import imlui.types.type_builder;

export namespace imlui {

/// A line or bar chart with a hover readout.
///
/// Props:   values = {}, kind = "lines" ("bars"), fill = true, title = "", color = unset (primary), min = unset,
///          max = unset (either one turns off the automatic range)
/// Raw:     width, height
class Plot final : public Element {
public:
    /// What the values are drawn as.
    enum class Kind { Lines, Bars };

    static void declare(TypeBuilder<Plot>& type);

    void render(Frame& frame) override;
    /// Its width (natural 320dp, fixed, or a fill of `maxWidth`) and height (160dp unless set). None for a fill height.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    /// Samples, so a NaN from Lua stays one (a gap) instead of reading as 0 like a float prop.
    [[nodiscard]] const std::vector<Sample>& values() const;
    void setValues(std::vector<Sample> values);
    [[nodiscard]] Kind kind() const;
    void setKind(Kind kind);
    [[nodiscard]] bool fill() const;
    void setFill(bool fill);
    [[nodiscard]] const std::string& title() const;
    void setTitle(std::string title);
    /// Unset uses the theme's primary color.
    [[nodiscard]] const std::optional<Color>& color() const;
    void setColor(std::optional<Color> color);
    [[nodiscard]] const std::optional<double>& min() const;
    void setMin(std::optional<double> min);
    [[nodiscard]] const std::optional<double>& max() const;
    void setMax(std::optional<double> max);
    /// What it keeps of its values from frame to frame (their range, the points drawn); for tests.
    [[nodiscard]] const charts::ChartCache& chartCache() const { return m_chart; }

private:
    std::vector<Sample> m_values;
    std::vector<float> m_floats; // m_values as the chart looks take them
    // Their range and the points drawn, kept from frame to frame: setValues() bumps its `data`, and the property sync
    // calls it only for a list that differs from m_values (Sample's ==), so an unchanged one keeps the cache.
    charts::ChartCache m_chart;
    Kind m_kind = Kind::Lines;
    bool m_fill = true;
    std::string m_title;
    std::optional<Color> m_color;
    std::optional<double> m_min;
    std::optional<double> m_max;
};

} // namespace imlui

template <>
struct imlui::EnumNames<imlui::Plot::Kind> {
    static constexpr std::string_view name = "PlotKind";
    static constexpr std::string_view doc = "What a Plot draws its values as.";
    static constexpr std::pair<imlui::Plot::Kind, std::string_view> values[] = {
        {imlui::Plot::Kind::Lines, "lines"},
        {imlui::Plot::Kind::Bars, "bars"},
    };
};

module :private;

namespace imlui {

void Plot::declare(TypeBuilder<Plot>& type) {
    type.doc("A line or bar chart with a grid, a gradient area and a hover readout.\n"
             "Natural size: fills the available width, 160dp high (raw `width`, `height`).");
    type.fillsWidth(); // an unset width fills
    type.property("values", &Plot::values, &Plot::setValues)
        .doc("The data. A value that isn't finite (`0/0`, `math.huge`, `-math.huge`) is a gap: no point, bar or "
             "readout, and the automatic range ignores it.")
        .property("kind", &Plot::kind, &Plot::setKind)
        .doc("`\"lines\"` (default) or `\"bars\"`.")
        .property("fill", &Plot::fill, &Plot::setFill)
        .doc("A gradient area under the lines (`true`).")
        .property("title", &Plot::title, &Plot::setTitle)
        .doc("The chart title; `\"\"` (default) for none.")
        .property("color", &Plot::color, &Plot::setColor)
        .doc("The series color. Unset: `primary`.")
        .property("min", &Plot::min, &Plot::setMin)
        .doc("The bottom of the range. Setting `min` or `max` fixes the range (the other defaults to 0 or 1); both "
             "unset: an automatic range, which includes 0 for bars.")
        .property("max", &Plot::max, &Plot::setMax)
        .doc("The top of the range. Setting `min` or `max` fixes the range (the other defaults to 0 or 1).");
}

void Plot::render(Frame& frame) {
    charts::ChartOptions o;
    o.bars = m_kind == Kind::Bars;
    o.fill = m_fill;
    o.width = frame.size("width");
    o.height = frame.resolvedHeight(0.0f);
    o.title = m_title;
    o.color = m_color;
    o.cells = frame.characters();
    o.cache = &m_chart;
    if (m_min || m_max) {
        o.autoRange = false;
        o.min = static_cast<float>(m_min.value_or(0.0));
        o.max = static_cast<float>(m_max.value_or(1.0));
    }
    charts::chartLookFor(o.cells).chart("##chart", m_floats, o);
}

const std::vector<Sample>& Plot::values() const { return m_values; }
void Plot::setValues(std::vector<Sample> values) {
    m_values = std::move(values);
    m_floats.resize(m_values.size());
    std::ranges::transform(m_values, m_floats.begin(), &Sample::value);
    ++m_chart.data;
}
Plot::Kind Plot::kind() const { return m_kind; }
void Plot::setKind(Kind kind) { m_kind = kind; }
bool Plot::fill() const { return m_fill; }
void Plot::setFill(bool fill) { m_fill = fill; }
const std::string& Plot::title() const { return m_title; }
void Plot::setTitle(std::string title) { m_title = std::move(title); }
const std::optional<Color>& Plot::color() const { return m_color; }
void Plot::setColor(std::optional<Color> color) { m_color = color; }
const std::optional<double>& Plot::min() const { return m_min; }
void Plot::setMin(std::optional<double> min) { m_min = min; }
const std::optional<double>& Plot::max() const { return m_max; }
void Plot::setMax(std::optional<double> max) { m_max = max; }

std::optional<ImVec2> Plot::intrinsicSize(const Frame& frame, float maxWidth) {
    const float height = frame.size("height");
    if (height < 0) return std::nullopt; // fills a height known only where it renders
    charts::ChartOptions o;
    o.width = frame.widthIn(maxWidth);
    o.height = height;
    o.cells = frame.characters();
    return charts::chartLookFor(o.cells).chartSize(o);
}

} // namespace imlui
