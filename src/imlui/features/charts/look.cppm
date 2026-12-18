// The charts' skin interface (docs/extending.md, "Feature looks"): what a skin implements to draw the charts its own
// way, ChartLook, a FeatureLook (imlui.features.linked). The skins imlui ships have one each (looks/material.cppm,
// looks/fluent.cppm, linked when a program has both the charts and that skin); a skin without one draws with its base's
// (imlui_skin(<name> BASE <base>)), else with the neutral look (imlui.features.charts.neutral). Also the options a
// chart is drawn with and the tokens its looks take (`charts.lineWidth`, ...).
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
