// The charts' skin interface (docs/extending.md, "Feature looks"): what a skin implements to draw the charts its own
// way, ChartLook, a FeatureLook (imlui.features.linked). The skins imlui ships have one each (looks/material.cppm,
// looks/fluent.cppm, linked when a program has both the charts and that skin); a skin without one draws with its base's
// (imlui_skin(<name> BASE <base>)), else with the neutral look (imlui.features.charts.neutral). Also the options a
// chart is drawn with, what it keeps between frames for unchanged data (ChartCache, a Plot's) and the tokens its looks
// take (`charts.lineWidth`, ...).
export module imlui.features.charts.look;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.features.linked;
import imlui.runtime.placement;
import imlui.theme.dpi;
import imlui.theme.skin_tokens;
import imlui.theme.theme;

export namespace imlui::charts {

/// The feature's name, what FEATURES takes and what its looks are registered under.
inline constexpr std::string_view featureName = "charts";
/// The skin whose chart look draws in a terminal's cells (the tui backend's own): a chart in cells draws with it when
/// the active skin's look doesn't (ChartLook::drawsCells()).
inline constexpr std::string_view cellSkin = "terminal";

/// What a chart keeps from frame to frame while its data doesn't change (a Plot's own, ChartOptions::cache): the
/// finite values' range, the values a line is drawn through, a terminal's bar per column and the axis labels, each
/// made again when what it depends on changes (its Key). The values' owner bumps `data` whenever they change: nothing
/// here notices a change by itself, so a chart whose values change without it draws stale.
struct ChartCache {
    /// What a result was made for: the data's generation, the number of values, and the size or range it depends on.
    struct Key {
        std::uint64_t data = std::numeric_limits<std::uint64_t>::max(); ///< max: nothing made yet
        std::size_t count = 0;
        bool cells = false;
        float from = 0.0f, to = 0.0f;
        int columns = 0, rows = 0;
        friend bool operator==(const Key&, const Key&) = default;
    };
    /// A run of finite values of a line: `picks`[first, first + count), a lone point (a dot) when `dot`.
    struct Run {
        std::size_t first = 0, count = 0;
        bool dot = false;
    };

    std::uint64_t data = 0;  ///< the values' generation: bumped by their owner when they change
    std::uint64_t scans = 0; ///< passes over every value (the range, a line's points, a terminal's bars); for tests

    Key rangeKey;
    double low = 0.0, high = 0.0; ///< the finite values' range (low > high: none is finite)
    Key lineKey;
    std::vector<int> picks; ///< the values a line is drawn through, in order (lineRuns())
    std::vector<Run> runs;
    Key barsKey;
    std::vector<int> barAt; ///< a terminal's bars: the value each column shows (-1: none)
    Key labelsKey;
    std::vector<std::string> labels; ///< the axis labels (chartLabels())
};

/// The finite values' range {low, high} (low > high when none is finite), from `cache` when its data hasn't changed.
[[nodiscard]] std::pair<double, double> finiteRange(const std::vector<float>& values, ChartCache* cache);

/// Fills `out.picks` and `out.runs` with a line's points: a run per stretch of finite values (a lone one a dot), each
/// through all its values, or with `decimate` through each column's lowest and highest value (in their order), the
/// column of value k being `columnOf(k)` (non-decreasing in k). In the interface: a template.
template <class ColumnOf>
void pickLinePoints(const std::vector<float>& values, bool decimate, ColumnOf columnOf, ChartCache& out) {
    out.picks.clear();
    out.runs.clear();
    ++out.scans;
    const int n = static_cast<int>(values.size());
    const auto value = [&](int i) { return values[static_cast<std::size_t>(i)]; };
    const auto finite = [&](int i) { return std::isfinite(value(i)); };
    for (int i = 0; i < n;) {
        if (!finite(i)) {
            ++i;
            continue;
        }
        int end = i;
        while (end + 1 < n && finite(end + 1))
            ++end;
        const std::size_t first = out.picks.size();
        if (end == i) {
            out.picks.push_back(i);
        } else if (!decimate) {
            for (int k = i; k <= end; ++k)
                out.picks.push_back(k);
        } else {
            int column = -1, lowAt = 0, highAt = 0;
            const auto flush = [&] {
                if (column < 0) return;
                const int lower = std::min(lowAt, highAt), upper = std::max(lowAt, highAt);
                out.picks.push_back(lower);
                if (upper != lower) out.picks.push_back(upper);
            };
            for (int k = i; k <= end; ++k) {
                const int at = columnOf(k);
                if (at != column) {
                    flush();
                    column = at;
                    lowAt = highAt = k;
                } else if (value(k) < value(lowAt)) {
                    lowAt = k;
                } else if (value(k) > value(highAt)) {
                    highAt = k;
                }
            }
            flush();
        }
        out.runs.push_back({first, out.picks.size() - first, end == i});
        i = end + 1;
    }
}

/// A line or bar chart's range, kind, size, color and title.
struct ChartOptions {
    float min = 0, max = 1;
    bool autoRange = true;
    bool bars = false;
    bool fill = true;
    float width = -1.0f, height = 0.0f;
    std::optional<Color> color;
    std::string_view title;
    /// Drawn in a terminal's cells (Frame::characters()): a look that drawsCells() draws in characters then, as a
    /// window's chart otherwise.
    bool cells = false;
    /// Kept between frames for these values (a Plot's): their range and points aren't worked out again while they
    /// and the chart's size don't change. None: worked out every time.
    ChartCache* cache = nullptr;
};

/// The tokens a chart look draws with (dp where they are lengths): a theme's or a design's `tokens` set them by name,
/// over the look's own defaults (ChartLook::tokenDefaults()).
struct ChartTokens {
    float lineWidth = 2.0f;    ///< `charts.lineWidth`: the line's width
    float areaOpacity = 0.24f; ///< `charts.areaOpacity`: the area under the line, at its top (it fades to 0)
    float barRadius = 4.0f;    ///< `charts.barRadius`: the bars' corner radius at their far end

    friend bool operator==(const ChartTokens&, const ChartTokens&) = default;
};

/// The charts' tokens, in ChartTokens' order: what LinkedFeature::tokens gives.
[[nodiscard]] std::span<const TokenField<ChartTokens>> chartTokenFields();
[[nodiscard]] std::span<const TokenSpec> chartTokenSpecs();

/// The size of a chart drawn with `o` (`o.width` resolved like layout::itemWidth(): 0 is the natural 320dp; a height of
/// 0 is 160dp): ChartLook::chartSize()'s default, and what drawChart() takes.
[[nodiscard]] ImVec2 chartSize(const ChartOptions& o);

/// How a skin draws a chart. drawChart() (imlui.features.charts.draw) does the axis, the layout, the gaps and the hover
/// readout; a look picks the colors, the readout's background and its token defaults.
class ChartLook : public FeatureLook {
public:
    /// Draws a chart of `values` as one ImGui item of chartSize(o).
    virtual void chart(const char* id, const std::vector<float>& values, const ChartOptions& o) const = 0;
    /// The size of chart() with the same options. Default: charts::chartSize(o).
    [[nodiscard]] virtual ImVec2 chartSize(const ChartOptions& o) const;
    /// How far chart() may draw past its item rect (Skin::drawOutset()'s, for the skin test kit). Default: none.
    [[nodiscard]] virtual Outset drawOutset() const;
    /// Whether it draws in characters when ChartOptions::cells is set (the terminal skin's look). Default: false.
    [[nodiscard]] virtual bool drawsCells() const;
    /// The tokens' defaults under `t`, before a design's and a theme's overrides. Default: ChartTokens{}.
    [[nodiscard]] virtual ChartTokens tokenDefaults(const Theme& t) const;
    /// The tokens it draws with under the theme in effect: tokenDefaults() with the design's and the theme's
    /// overrides (resolveFeatureTokens()), made again when the theme changes.
    [[nodiscard]] const ChartTokens& tokens() const;
    /// The tokens under `t`: tokenDefaults(t) with `t`'s design's and its own overrides (what tokens() caches for the
    /// theme in effect; tokensOf() lists them for any design).
    [[nodiscard]] ChartTokens tokensUnder(const Theme& t) const;

private:
    mutable ChartTokens m_tokens;
    mutable std::uint64_t m_generation = std::numeric_limits<std::uint64_t>::max();
};

} // namespace imlui::charts

module :private;

namespace imlui::charts {

namespace {

constexpr std::array<TokenField<ChartTokens>, 3> chartFields{
    tokenField<&ChartTokens::lineWidth>(
        {.name = "charts.lineWidth", .doc = "A line chart's line width (dp).", .min = 0.5f, .max = 8.0f}),
    tokenField<&ChartTokens::areaOpacity>({.name = "charts.areaOpacity",
                                           .doc = "The opacity of the area under a line, at its top (it fades to 0 "
                                                  "at the bottom); 0: none.",
                                           .min = 0.0f,
                                           .max = 1.0f}),
    tokenField<&ChartTokens::barRadius>(
        {.name = "charts.barRadius",
         .doc = "The corner radius of a bar at its far end (dp; at most half the bar's width).",
         .min = 0.0f,
         .max = 32.0f}),
};

constexpr std::array<TokenSpec, chartFields.size()> chartSpecs = tokenSpecs(chartFields);

} // namespace

std::pair<double, double> finiteRange(const std::vector<float>& values, ChartCache* cache) {
    const ChartCache::Key key{.data = cache ? cache->data : 0, .count = values.size()};
    if (cache && cache->rangeKey == key) return {cache->low, cache->high};
    double lo = std::numeric_limits<double>::infinity(), hi = -lo;
    for (const float v : values)
        if (std::isfinite(v)) {
            lo = std::min(lo, static_cast<double>(v));
            hi = std::max(hi, static_cast<double>(v));
        }
    if (cache) {
        ++cache->scans;
        cache->rangeKey = key;
        cache->low = lo;
        cache->high = hi;
    }
    return {lo, hi};
}

std::span<const TokenField<ChartTokens>> chartTokenFields() { return chartFields; }
std::span<const TokenSpec> chartTokenSpecs() { return chartSpecs; }

ImVec2 chartSize(const ChartOptions& o) {
    return {layout::itemWidth(o.width, dp(320)), o.height > 0 ? o.height : dp(160)};
}

ImVec2 ChartLook::chartSize(const ChartOptions& o) const { return charts::chartSize(o); }

Outset ChartLook::drawOutset() const { return {}; }

bool ChartLook::drawsCells() const { return false; }

ChartTokens ChartLook::tokenDefaults(const Theme&) const { return {}; }

ChartTokens ChartLook::tokensUnder(const Theme& t) const {
    const std::span<const TokenField<ChartTokens>> fields = chartFields;
    ChartTokens out = tokenDefaults(t);
    applyResolved(out, fields, resolveFeatureTokens(chartSpecs, readTokenValues(out, fields), t));
    return out;
}

const ChartTokens& ChartLook::tokens() const {
    if (m_generation != themeGeneration()) {
        m_generation = themeGeneration();
        m_tokens = tokensUnder(theme());
    }
    return m_tokens;
}

} // namespace imlui::charts
