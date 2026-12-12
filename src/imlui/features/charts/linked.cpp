// The definitions of imlui.features.charts.linked. Compiled into the target that holds the feature's files
// (imlui_feature_charts in the build tree, imlui_feature_charts_files_install for an install), not with the modules, as
// a skin's linked.cpp is. Module-only translation unit.
module imlui.features.charts.linked;

import std;

import imgui;
import imlui.controls;
import imlui.embedded.imlui_feature_charts;
import imlui.features.charts.look;
import imlui.features.charts.neutral;
import imlui.features.charts.plot;
import imlui.features.linked;
import imlui.features.looks;
import imlui.resources;
import imlui.resources.package;
import imlui.skin.registry;
import imlui.theme.theme;
import imlui.theme.skin_tokens;
import imlui.types.registry;

namespace imlui::charts {

namespace {

/// The values the kit's chart draws.
const std::vector<float> kitChartValues{3, 1, 4, 1, 5, 9, 2, 6};

/// The kit's chart: lines at the natural height, bars (`on`) 80dp high, titled with the label's visible part.
ChartOptions kitChartOptions(const FeatureControlArgs& a) {
    const std::string_view label{a.label};
    ChartOptions o;
    o.bars = a.on;
    o.width = a.width;
    o.height = a.on ? 80.0f : 0.0f;
    o.title = label.substr(0, label.find("##"));
    return o;
}

constexpr std::array<FeatureControl, 1> chartKitControls{{
    {.name = "chart",
     .draw = [](const FeatureControlArgs& a) { chartLook().chart("##chart", kitChartValues, kitChartOptions(a)); },
     .size = [](const FeatureControlArgs& a) { return chartLook().chartSize(kitChartOptions(a)); },
     .outset = [] { return chartLook().drawOutset(); }},
}};

} // namespace

void registerTypes(TypeRegistry& types) { types.registerType<Plot>("Plot"); }

std::span<const TokenSpec> tokens() { return chartTokenSpecs(); }

std::vector<TokenResolved> tokenValues(const Theme& t) {
    const std::optional<std::string> skinName = skinOf(t.design);
    const ChartLook& look = skinName ? chartLookOf(*skinName) : neutralChartLook();
    return readTokenValues(look.tokensUnder(t), chartTokenFields());
}

std::span<const FeatureControl> controls() { return chartKitControls; }

std::vector<ResourcePackage> packages() { return embedded::imlui_feature_charts::packages(); }

void mount(Resources& resources) { embedded::imlui_feature_charts::mount(resources); }

} // namespace imlui::charts
