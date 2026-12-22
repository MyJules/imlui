// The charts' drawing, the same for every look (imlui.features.charts.look): the "nice" axis, the grid, the line and its
// gradient area or the bars, the gaps for non-finite values and the hover readout. A look gives the colors, the
// readout's background and the token values (ChartPalette).
export module imlui.features.charts.draw;

import std;

import imgui;
import imlui.color;
import imlui.features.charts.look;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.widgets.common;
import imlui.widgets.surface;

export namespace imlui::charts {

/// What a skin's chart draws differently: its colors, the bars' radius and the hover readout. drawChart() does the
/// rest, the same for every skin.
struct ChartPalette {
    Color series;           ///< the line, its area and the bars
    Color title;            ///< the title (titleSmall)
    Color label;            ///< the axis labels (labelSmall)
    Color baseLine;         ///< the grid line at the axis' minimum
    Color gridLine;         ///< the other grid lines
    Color hoverLine;        ///< the vertical line through the hovered point of a line chart
    Color barHover;         ///< a hovered bar
    float lineWidth = 2.0f; ///< the line's width, pixels
    float areaAlpha = 0.0f; ///< the area's opacity under the line (it fades to 0 at the bottom)
    float barRadius = 0.0f; ///< the bars' far-end corner radius, pixels (at most half a bar)
    TextStyle readoutStyle = TextStyle::LabelMedium;
    Color readoutText;
    /// Draws the hover readout's background in [a, b].
    std::function<void(ImDrawList* dl, ImVec2 a, ImVec2 b)> readoutBackground;
    /// Shows the hover readout's text itself (the neutral look's: the skin's tooltip), in place of the readout drawn in
    /// the chart (readoutStyle, readoutText, readoutBackground).
    std::function<void(std::string_view text)> readout;
};
/// chart() in `palette`: the layout, the axis (chartAxis()), the gaps for non-finite values and the hover readout of
/// every skin's chart. A line with more points than pixel columns is drawn through each column's lowest and highest
/// point, so its cost follows the chart's width, not the number of values; with `o.cache` the range and the points
/// it picks are kept while the data and the plot's place and width don't change, so such a frame doesn't read every
/// value either.
void drawChart(const char* id, const std::vector<float>& values, const ChartOptions& o, const ChartPalette& palette);
/// The y axis of a chart: its value range (max > min as floats) and how many grid steps divide it.
struct ChartAxis {
    float min, max;
    int divisions;
};
/// The y axis chart() draws for `values` with `o` (another skin's chart uses it too): `o.min`..`o.max`, or with
/// `o.autoRange` a "nice" range around the finite values (including 0 for bars) in steps of 1, 2, 2.5 or 5 x 10^n.
/// The values' range is `o.cache`'s while their data hasn't changed.
[[nodiscard]] ChartAxis chartAxis(const std::vector<float>& values, const ChartOptions& o);
/// The label of grid line `i` (0..divisions) of `axis`: rounded to 3 decimals, or to as many more as tell the lines of
/// a smaller step apart.
[[nodiscard]] std::string chartLabel(const ChartAxis& axis, int i);
/// chartLabel() of every grid line of `axis` (0..divisions): `cache`'s while the axis is the same, else made again
/// (without a cache, in a buffer the next call reuses).
[[nodiscard]] const std::vector<std::string>& chartLabels(const ChartAxis& axis, ChartCache* cache);

} // namespace imlui::charts

module :private;

namespace imlui::charts {

using widgets::col;
using widgets::surfaceColor;

/// Computed in double: for large values a float `max = min + 1` doesn't change max, and the axis math would take
/// log10(0).
ChartAxis chartAxis(const std::vector<float>& values, const ChartOptions& o) {
    double lo = static_cast<double>(o.min), hi = static_cast<double>(o.max);
    if (o.autoRange) {
        std::tie(lo, hi) = finiteRange(values, o.cache);
        if (lo > hi) lo = hi = 0.0; // no finite values
        if (o.bars) {               // bars stand on 0: all-negative bars hang from it, as all-positive ones stand on it
            lo = std::min(lo, 0.0);
            hi = std::max(hi, 0.0);
        }
    }
    if (!std::isfinite(lo) || !std::isfinite(hi)) {
        lo = 0.0;
        hi = 1.0;
    }
    if (hi <= lo) hi = lo + std::max(1.0, std::fabs(lo) * 1e-3);
    // A span below float precision at this magnitude would collapse when the range goes back to float.
    hi = std::max(hi, lo + std::max(std::fabs(lo), std::fabs(hi)) * 1e-5);
    int divisions = 4;
    if (o.autoRange) {
        // "Nice" axis: step of 1, 2, 2.5 or 5 x 10^n, range snapped to whole steps.
        const double raw = (hi - lo) / 4.0;
        const double mag = std::pow(10.0, std::floor(std::log10(raw)));
        const double norm = raw / mag;
        const double step = (norm <= 1 ? 1 : norm <= 2 ? 2 : norm <= 2.5 ? 2.5 : norm <= 5 ? 5 : 10) * mag;
        lo = std::floor(lo / step) * step;
        hi = std::ceil(hi / step) * step;
        if (hi <= lo) hi = lo + step;
        divisions = std::max(1, static_cast<int>(std::lround((hi - lo) / step)));
    }
    constexpr auto floatMax = static_cast<double>(std::numeric_limits<float>::max());
    if (lo < -floatMax || hi > floatMax) return {0.0f, 1.0f, 4}; // beyond float's range
    const auto mn = static_cast<float>(lo), mx = static_cast<float>(hi);
    if (mx <= mn) return {0.0f, 1.0f, 4};
    return {mn, mx, divisions};
}

std::string chartLabel(const ChartAxis& axis, int i) {
    const double lo = static_cast<double>(axis.min), hi = static_cast<double>(axis.max);
    const double step = (hi - lo) / axis.divisions;
    const auto magnitude = [](double v) { return static_cast<int>(std::floor(std::log10(v))); };
    // Down to the step's second digit (a step of 2.5 x 10^n has two); further, the floats' own error would show.
    const int stepAt = magnitude(step);
    const double scale = std::pow(10.0, std::max(3, 1 - stepAt));
    const int digits = std::max(6, magnitude(std::max(std::fabs(lo), std::fabs(hi))) - stepAt + 2);
    const double value = std::round((lo + step * i) * scale) / scale + 0.0; // + 0.0: no "-0"
    char buf[48];
    std::snprintf(buf, sizeof buf, "%.*g", std::min(digits, 17), value);
    return buf;
}

namespace {

/// The points of the line being drawn, reused from chart to chart (the UI runs on one thread).
std::vector<ImVec2> linePoints;
/// A chart's labels and line picks when it has no cache of its own, reused from chart to chart.
ChartCache drawChartScratch;

} // namespace

const std::vector<std::string>& chartLabels(const ChartAxis& axis, ChartCache* cache) {
    ChartCache& out = cache ? *cache : drawChartScratch;
    const ChartCache::Key key{.data = 0, .from = axis.min, .to = axis.max, .columns = axis.divisions};
    if (cache && out.labelsKey == key) return out.labels;
    out.labels.resize(static_cast<std::size_t>(std::max(0, axis.divisions)) + 1);
    for (std::size_t i = 0; i < out.labels.size(); ++i)
        out.labels[i] = chartLabel(axis, static_cast<int>(i));
    out.labelsKey = key;
    return out.labels;
}

void drawChart(const char* id, const std::vector<float>& values, const ChartOptions& o, const ChartPalette& palette) {
    const ImVec2 size = chartSize(o);
    const float w = size.x, h = size.y;
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, size);
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // The rest only draws: out of view, skip formatting the axis labels and building the series.
    if (!draw::rectVisible(dl, p, {p.x + w, p.y + h})) return;
    const Color c = palette.series;

    const ChartAxis axis = chartAxis(values, o);
    const float mn = axis.min, mx = axis.max;
    const int divisions = axis.divisions;

    const float gutter = dp(40), top = p.y + (o.title.empty() ? dp(8) : dp(32)), bottom = p.y + h - dp(8);
    const float x0 = p.x + gutter, x1 = p.x + w - dp(8);
    if (!o.title.empty()) draw::drawText(dl, TextStyle::TitleSmall, {p.x, p.y}, palette.title, o.title);
    // grid + labels
    const std::vector<std::string>& labels = chartLabels(axis, o.cache);
    for (int i = 0; i <= divisions; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(divisions);
        float y = bottom - (bottom - top) * t;
        draw::hLine(dl, x0, x1, y, i == 0 ? palette.baseLine : palette.gridLine, dp(1));
        const std::string& label = labels[static_cast<std::size_t>(i)];
        ImVec2 ts = draw::measure(TextStyle::LabelSmall, label);
        draw::drawText(dl, TextStyle::LabelSmall, {x0 - dp(8) - ts.x, y - ts.y * 0.5f}, palette.label, label);
    }
    const int n = static_cast<int>(values.size());
    if (n == 0) return;
    auto px = [&](int i) {
        if (o.bars) return x0 + (x1 - x0) * (static_cast<float>(i) + 0.5f) / static_cast<float>(n);
        return n == 1 ? (x0 + x1) * 0.5f : x0 + (x1 - x0) * static_cast<float>(i) / static_cast<float>(n - 1);
    };
    auto py = [&](float v) { return bottom - (bottom - top) * std::clamp((v - mn) / (mx - mn), 0.0f, 1.0f); };
    auto value = [&](int i) { return values[static_cast<std::size_t>(i)]; };
    // Non-finite values (NaN, inf) are gaps, as for the axis range: no bar, no point, no hover readout, and the
    // line breaks around them.
    auto finite = [&](int i) { return std::isfinite(value(i)); };

    // The hovered point: the one nearest the mouse (the earlier on a tie), found from the mouse's x rather than by
    // measuring every point, then moved to the nearest finite one.
    int hoverIdx = -1;
    if (hov) {
        const float mxp = ImGui::GetMousePos().x;
        const float span = std::max(x1 - x0, 1e-6f);
        const float at = o.bars ? (mxp - x0) / span * static_cast<float>(n) - 0.5f
                                : (n == 1 ? 0.0f : (mxp - x0) / span * static_cast<float>(n - 1));
        const int below = static_cast<int>(std::clamp(std::floor(at), 0.0f, static_cast<float>(n - 1)));
        // `below` and the next point bracket the mouse; look outwards from them for the nearest finite point.
        for (int lo = below, hi = below + 1; lo >= 0 || hi < n; --lo, ++hi) {
            const bool loOk = lo >= 0 && finite(lo), hiOk = hi < n && finite(hi);
            if (loOk && (!hiOk || std::fabs(px(lo) - mxp) <= std::fabs(px(hi) - mxp))) {
                hoverIdx = lo;
                break;
            }
            if (hiOk) {
                hoverIdx = hi;
                break;
            }
        }
    }

    if (o.bars) {
        float bw = std::max(dp(2), (x1 - x0) / static_cast<float>(n) * 0.6f);
        for (int i = 0; i < n; ++i) {
            if (!finite(i)) continue;
            float x = px(i);
            // From 0, or the axis' nearer end when a fixed range leaves 0 out. The far end is rounded: the top of a
            // positive bar, the bottom of a negative one.
            float y = py(value(i)), y0 = py(std::clamp(0.0f, mn, mx));
            draw::fillRoundRect(dl, {x - bw * 0.5f, std::min(y, y0)}, {x + bw * 0.5f, std::max(y, y0)},
                                std::min(bw * 0.5f, palette.barRadius), i == hoverIdx ? palette.barHover : c,
                                y > y0 ? ImDrawFlags_RoundBottom : ImDrawFlags_RoundTop);
        }
    } else {
        const ImU32 cTop = col(c.withAlpha(palette.areaAlpha)), cBot = col(c.withAlpha(0.0f));
        // More points than pixel columns: each column draws its lowest and its highest point (in their order), which
        // looks the same as all of them.
        const int columns = std::max(1, static_cast<int>(std::ceil(x1 - x0)));
        const bool decimate = n > columns;
        // The values to draw through depend on the data and the plot's x extent only (a column's lowest and highest
        // by value, not by pixel), so a cache keeps them while those are the same. Keyed on x0 itself, not only the
        // width: a point's column is worked out from its x, whose rounding depends on where the plot is.
        const ChartCache::Key key{
            .data = o.cache ? o.cache->data : 0, .count = values.size(), .cells = false, .from = x0, .to = x1};
        ChartCache& line = o.cache ? *o.cache : drawChartScratch;
        if (!o.cache || line.lineKey != key) {
            pickLinePoints(
                values, decimate, [&](int k) { return std::clamp(static_cast<int>(px(k) - x0), 0, columns - 1); },
                line);
            line.lineKey = key;
        }
        // One polyline per run of finite points; a lone point between gaps is a dot.
        for (const ChartCache::Run& run : line.runs) {
            const auto point = [&](std::size_t j) {
                const int k = line.picks[run.first + j];
                return ImVec2{px(k), py(value(k))};
            };
            if (run.dot) {
                draw::fillCircle(dl, point(0), dp(1.5f), c);
                continue;
            }
            linePoints.clear();
            for (std::size_t j = 0; j < run.count; ++j)
                linePoints.push_back(point(j));
            if (o.fill) // a vertical gradient under the line, between neighbouring points
                for (std::size_t k = 0; k + 1 < linePoints.size(); ++k)
                    draw::fillAreaBelow(dl, linePoints[k], linePoints[k + 1], bottom, cTop, cBot);
            dl->AddPolyline(linePoints.data(), static_cast<int>(linePoints.size()), col(c), palette.lineWidth,
                            ImDrawFlags_AALineEnds);
        }
    }
    if (hoverIdx >= 0) {
        float x = px(hoverIdx), y = py(value(hoverIdx));
        if (!o.bars) {
            draw::vLine(dl, x, top, bottom, palette.hoverLine, dp(1));
            draw::fillCircle(dl, {x, y}, dp(5), c);
            draw::strokeCircle(dl, {x, y}, dp(6), surfaceColor(), dp(2));
        }
        char buf[48];
        std::snprintf(buf, sizeof buf, "%.3g", static_cast<double>(value(hoverIdx)));
        if (palette.readout) {
            palette.readout(buf);
            return;
        }
        const TextStyle style = palette.readoutStyle;
        ImVec2 ts = draw::measure(style, buf);
        float bw = ts.x + dp(16), bh = dp(24);
        // Inside the chart; a chart narrower than the readout starts it at its left edge.
        const float bx = std::max(p.x, std::min(x - bw * 0.5f, p.x + w - bw)), by = std::max(p.y, y - bh - dp(10));
        if (palette.readoutBackground) palette.readoutBackground(dl, {bx, by}, {bx + bw, by + bh});
        draw::drawText(dl, style, {bx + dp(8), draw::textTop(style, by + bh * 0.5f)}, palette.readoutText, buf);
    }
}

} // namespace imlui::charts
