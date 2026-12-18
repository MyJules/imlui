// The typed data elements (CircularProgress, BusyIndicator, Plot, Table, Canvas), through the headless frame
// harness: defaults, props reaching the instance, nil resets, the two-way Table.currentRow, the signals with
// their arguments (injected mouse clicks), and the Canvas painter.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.color;
import imlui.lua.errors;
import imlui.lua.painter;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.lua_convert;
import imlui.types.type_builder;
import imlui.ui.elements.circular_progress;
import imlui.ui.elements.busy_indicator;
import imlui.features.charts.plot;
import imlui.features.table.table;
import imlui.ui.elements.canvas;
import imlui.runtime.frame_request;
import imlui.test.headless_frame;
import imlui.test.last_item_probe;
import imlui.theme.theme;
import imlui.controls;
import imlui.features.charts.draw;
import imlui.features.charts.look;

using namespace imlui;

namespace {

using Probe = test::LastItemProbe;

class DataTest : public ::testing::Test {
protected:
    void SetUp() override { m_h.registerType<Probe>("Probe"); }

    void run(const std::string& code) { ASSERT_EQ(m_h.run(code), ""); }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    /// Moves the mouse to (x, y) and clicks there, a frame for each step.
    void click(float x, float y) { m_h.click("root", x, y); }
    [[nodiscard]] Probe& probe() { return *m_h.instance<Probe>("root"); }
    [[nodiscard]] ImVec2 probeSize() { return probe().size(); }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

// ------------------------------------------------------------------ CircularProgress / BusyIndicator

TEST_F(DataTest, CircularProgressPropsDefaultsAndSize) {
    run(R"(
        s = state { v = 0.4 }
        root = Probe { CircularProgress { id = "progress", value = function() return s.v end, size = 40 } })");
    frames();
    CircularProgress* progress = m_h.instance<CircularProgress>("progress");
    EXPECT_DOUBLE_EQ(progress->value(), 0.4);
    EXPECT_FALSE(progress->indeterminate());
    EXPECT_DOUBLE_EQ(progress->thickness(), 4.0);
    EXPECT_NEAR(probeSize().x, 40.0f, 1.0f);
    run("progress.indeterminate = true; progress.thickness = 6; s.v = nil");
    frames();
    EXPECT_TRUE(progress->indeterminate());
    EXPECT_DOUBLE_EQ(progress->thickness(), 6.0);
    EXPECT_DOUBLE_EQ(progress->value(), 0.0);
}

// A value of NaN (done / total with total == 0) or below 0 is not "indeterminate": the widgets read any negative
// fraction as indeterminate and animate (and request frames) forever.
TEST_F(DataTest, ProgressValuesAreClampedNotIndeterminate) {
    for (const char* value : {"0/0", "-0.5", "-math.huge", "math.huge", "2"}) {
        run(std::string{"root = Probe { ProgressBar { value = "} + value + " }, CircularProgress { value = " + value +
            " } }");
        frames(3);
        EXPECT_EQ(secondsUntilFrame(), std::numeric_limits<double>::infinity()) << value;
    }
    run("root = Probe { ProgressBar { indeterminate = true } }");
    frames(2);
    EXPECT_EQ(secondsUntilFrame(), 0.0); // indeterminate still animates
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(DataTest, BusyIndicatorKeepsItsSpaceWhenStopped) {
    run(R"(
        s = state { running = false }
        root = Probe { BusyIndicator { id = "busy", running = function() return s.running end } })");
    frames();
    BusyIndicator* busy = m_h.instance<BusyIndicator>("busy");
    EXPECT_FALSE(busy->running());
    EXPECT_DOUBLE_EQ(busy->thickness(), 4.0);
    EXPECT_NEAR(probeSize().x, 48.0f, 0.5f); // the 48 dp default
    EXPECT_NEAR(probeSize().y, 48.0f, 0.5f);
    run("busy.size = 30; s.running = nil");
    frames(2);
    EXPECT_TRUE(busy->running()); // nil: the default
    run("s.running = false");
    frames(2);
    EXPECT_NEAR(probeSize().x, 30.0f, 0.5f);
}

// ------------------------------------------------------------------ Plot

TEST_F(DataTest, PlotPropsAndDefaults) {
    run(R"(
        s = state { values = { 1, 2.5, 3 } }
        root = Probe { Plot { id = "plain" },
                       Plot { id = "set", values = function() return s.values end, kind = "bars", fill = false,
                              title = "Label", color = "#FF0000", max = 10, height = 120 } })");
    frames();
    Plot* plain = m_h.instance<Plot>("plain");
    EXPECT_TRUE(plain->values().empty());
    EXPECT_EQ(plain->kind(), Plot::Kind::Lines);
    EXPECT_TRUE(plain->fill());
    EXPECT_EQ(plain->title(), "");
    EXPECT_FALSE(plain->color().has_value());
    EXPECT_FALSE(plain->min().has_value());
    EXPECT_FALSE(plain->max().has_value());
    Plot* set = m_h.instance<Plot>("set");
    EXPECT_EQ(set->values(), (std::vector<Sample>{{1.0f}, {2.5f}, {3.0f}}));
    EXPECT_EQ(set->kind(), Plot::Kind::Bars);
    EXPECT_FALSE(set->fill());
    EXPECT_EQ(set->title(), "Label");
    ASSERT_TRUE(set->color().has_value());
    EXPECT_EQ(toHex(*set->color()), "#FF0000");
    EXPECT_FALSE(set->min().has_value());
    EXPECT_EQ(set->max(), std::optional<double>{10.0});
    EXPECT_NEAR(probeSize().y, 120.0f, 1.0f);
    run(R"(set.title = "Title"; s.values = { 4 })");
    frames();
    EXPECT_EQ(set->title(), "Title");
    EXPECT_EQ(set->values(), (std::vector<Sample>{{4.0f}}));
    EXPECT_TRUE(luaui::errors().empty());
    // "histogram" isn't a kind: it is reported, and the plot keeps its bars.
    run(R"(set.kind = "histogram")");
    frames();
    EXPECT_EQ(set->kind(), Plot::Kind::Bars);
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors()[0].find(R"(Plot.kind: PlotKind ('lines'|'bars') expected, got string "histogram")"),
              std::string::npos)
        << luaui::errors()[0];
}

// ------------------------------------------------------------------ Table

TEST_F(DataTest, TablePropsAndDefaults) {
    run(R"(root = Probe { Table { id = "plain" },
                         Table { id = "set", columns = { "A", "B" }, rowHeight = 40, border = false, currentRow = 2 } })");
    frames();
    Table* plain = m_h.instance<Table>("plain");
    EXPECT_TRUE(plain->columns().empty());
    EXPECT_DOUBLE_EQ(plain->rowHeight(), 52.0);
    EXPECT_TRUE(plain->border());
    EXPECT_EQ(plain->currentRow(), 0);
    Table* set = m_h.instance<Table>("set");
    EXPECT_EQ(set->columns(), (std::vector<std::string>{"A", "B"}));
    EXPECT_DOUBLE_EQ(set->rowHeight(), 40.0);
    EXPECT_FALSE(set->border());
    EXPECT_EQ(set->currentRow(), 2);
}

TEST_F(DataTest, TableRowClickWritesBackAndEmitsRowClicked) {
    run(R"(
        s = state { row = 0, rows = { { "x", 1 }, { "y", 2 }, { "z" } } }
        got = nil
        root = Probe { Table { columns = { "Name", "Value" }, rows = function() return s.rows end,
                               currentRow = bind(s, "row"), border = false, width = 400,
                               onRowClicked = function(_, row) got = row end } })");
    frames(2);
    const ImVec2 a = probe().min(), b = probe().max();
    EXPECT_NEAR(b.y - a.y, 56.0f + 3 * 52.0f, 2.0f); // header + three rows, from Lua
    click(a.x + 40.0f, a.y + 56.0f + 52.0f + 26.0f); // the second row
    run(R"(assert(s.row == 2 and math.type(s.row) == "integer", tostring(s.row)))");
    run(R"(assert(got == 2, tostring(got)))");
}

TEST_F(DataTest, TableRowsThatArentListsRenderEmptyAndAreReported) {
    run(R"(root = Probe { Table { columns = { "A", "B" }, rows = { "a", { "x", "y" }, 3 }, border = false } })");
    frames(2);
    EXPECT_NEAR(probe().max().y - probe().min().y, 56.0f + 3 * 52.0f, 2.0f); // every row keeps its place
    const auto& errors = luaui::errors();
    ASSERT_EQ(errors.size(), 2u); // reported once each, not every frame
    EXPECT_NE(errors[0].find("rows[1]"), std::string::npos) << errors[0];
    EXPECT_NE(errors[1].find("rows[3]"), std::string::npos) << errors[1];
}

// The rows run to the largest index, not to the border `#rows` picks: a nil row is reported like any row that isn't a
// list, and the rows after it are drawn.
TEST_F(DataTest, TableRowsAfterANilRowAreShown) {
    for (const char* rows : {"{ { 'a' }, nil, { 'c' }, { 'd' } }", "(function() local t = { { 'a' } }; t[3], t[4] = "
                                                                   "{ 'c' }, { 'd' }; return t end)()"}) {
        SCOPED_TRACE(rows);
        luaui::clearErrors();
        run(std::string{"root = Probe { Table { columns = { 'A' }, border = false, rows = "} + rows + " } }");
        frames(2);
        EXPECT_NEAR(probe().max().y - probe().min().y, 56.0f + 4 * 52.0f, 2.0f);
        const auto& errors = luaui::errors();
        ASSERT_EQ(errors.size(), 1u);
        EXPECT_NE(errors[0].find("rows[2]"), std::string::npos) << errors[0];
    }
    luaui::clearErrors();
}

TEST_F(DataTest, TableColumnsAreCappedAtImGuisLimit) {
    run(R"(
        local columns, row = {}, {}
        for i = 1, 600 do columns[i] = "c" .. i; row[i] = i end
        root = Probe { Table { columns = columns, rows = { row }, border = false } })");
    frames(2);
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors()[0].find("at most 511"), std::string::npos) << luaui::errors()[0];
}

// A rowHeight below 1 is reported (once) and taken as 1; NaN or infinity as the default 52.
TEST_F(DataTest, TableRowHeightIsClampedAndReported) {
    run(R"(
        t = Table { columns = { "A" }, rows = { { 1 }, { 2 }, { 3 } }, rowHeight = -5, border = false }
        root = Probe { t })");
    frames(3);
    EXPECT_NEAR(probe().max().y - probe().min().y, 56.0f + 3 * 1.0f, 2.0f);
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors()[0].find("Table.rowHeight: -5"), std::string::npos) << luaui::errors()[0];
    run("t.rowHeight = 0/0");
    frames(3);
    EXPECT_NEAR(probe().max().y - probe().min().y, 56.0f + 3 * 52.0f, 2.0f);
    EXPECT_EQ(luaui::errors().size(), 2u); // NaN: reported once, though it never equals itself
    luaui::clearErrors();
}

// `width` applies with or without the card.
TEST_F(DataTest, TableWidthAppliesWithoutTheCard) {
    run(R"(root = Probe { Table { columns = { "A", "B" }, rows = { { 1, 2 } }, border = false, width = 300 } })");
    frames(2);
    EXPECT_FLOAT_EQ(probeSize().x, 300.0f);
    run(R"(root = Probe { Table { columns = { "A", "B" }, rows = { { 1, 2 } }, border = false } })");
    frames(2);
    EXPECT_GT(probeSize().x, 700.0f); // unset: fills
}

// onRowClicked runs after the rows are drawn: a handler that removes rows doesn't make the rest of the frame
// read rows that are gone (reported as "rows[i] is not a list of cells").
TEST_F(DataTest, TableRowClickedHandlerMayRemoveRows) {
    run(R"(
        rows = { { "x" }, { "y" }, { "z" } }
        got = nil
        root = Probe { Table { columns = { "Name" }, rows = rows, border = false, width = 400,
                               onRowClicked = function(_, row) got = row; for i = #rows, 1, -1 do rows[i] = nil end end } })");
    frames(2);
    const ImVec2 a = probe().min();
    click(a.x + 40.0f, a.y + 56.0f + 26.0f); // the first row
    run(R"(assert(got == 1, tostring(got)))");
    frames(2);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// A large table submits only the rows in view (ImGuiListClipper): it used to read and stringify every cell of every
// row each frame. It still takes the height of all its rows, and a click on a row in view selects it.
TEST_F(DataTest, ALargeTableSubmitsOnlyTheRowsInView) {
    for (const char* border : {"false", "true"}) {
        run(std::string{R"(
            strings = 0
            local cell = { __tostring = function(c) strings = strings + 1 return c.text end }
            rows = {}
            for i = 1, 5000 do rows[i] = { setmetatable({ text = "r" .. i }, cell), i } end
            got = nil
            root = Probe { Table { columns = { "Name", "N" }, rows = rows, width = 400, border = )"} +
            border + R"(, onRowClicked = function(_, row) got = row end } })");
        frames(2);
        run("strings = 0");
        frames();
        run("assert(strings > 0 and strings <= 20, strings)"); // the dozen rows in the 600px window
        const ImVec2 a = probe().min(), b = probe().max();
        EXPECT_NEAR(b.y - a.y, 56.0f + 5000 * 52.0f, 3.0f) << border; // header + every row
        click(a.x + 40.0f, a.y + 56.0f + 2 * 52.0f + 26.0f);            // the third row
        run("assert(got == 3, tostring(got))");
        run("assert(root[1].currentRow == 3)");
    }
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(DataTest, PlotOfLargeOrConstantValuesDraws) {
    // A float `max = min + 1` doesn't change 1e9, and the axis math took log10(0).
    run(R"(root = Probe { Plot { values = { 1e9, 1e9, 1e9 } }, Plot { values = { 5, 5 }, min = 3, max = 3 },
                         Plot { values = { 0 / 0, 1, 2 } }, Plot { values = { 3e38, -3e38 } } })");
    frames(2);
    EXPECT_TRUE(luaui::errors().empty());
}

// A Lua `0/0` in a Plot's values is a gap, like an infinity: it reaches the Plot as NaN (not as 0, as a size prop reads
// it), and each window look draws it as it draws `math.huge`, not as a dip to a value.
TEST_F(DataTest, PlotValuesKeepNaNAsAGap) {
    const ImU32 col = parseHex("#123456").value().u32();
    int plots = 0; // a new id each: the replaced Plot keeps its own until it is gone
    const auto vertices = [&](std::string_view values) {
        run(std::format(R"(root = Probe {{ Plot {{ id = "p{}", color = "#123456", fill = false, values = {} }} }})",
                        ++plots, values));
        frames(2);
        int n = 0;
        for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
            for (const auto& v : list->VtxBuffer)
                if ((v.col & 0x00FFFFFFu) == (col & 0x00FFFFFFu)) ++n;
        return n;
    };
    for (const std::string_view design : {"material", "fluent"}) {
        run(std::format(R"(theme {{ design = "{}" }})", design));
        ASSERT_TRUE(applyPendingTheme());
        const int nan = vertices("{ 1, 2, 0/0, 4 }");
        const std::vector<Sample>& kept = m_h.instance<Plot>(std::format("p{}", plots))->values();
        ASSERT_EQ(kept.size(), 4u);
        EXPECT_TRUE(std::isnan(kept[2].value)) << design;
        // Read back, the gap is NaN in Lua too.
        run("local v = root[1].values[3]; assert(v ~= v, tostring(v))");
        EXPECT_GT(nan, 0) << design;
        EXPECT_EQ(nan, vertices("{ 1, 2, math.huge, 4 }")) << design;
        EXPECT_NE(nan, vertices("{ 1, 2, 0, 4 }")) << design;
    }
    setTheme(Theme{});
    applyPendingTheme();
    EXPECT_TRUE(luaui::errors().empty());
}

// A size given NaN keeps reading as 0, as before Plot's values kept it: the guard stays for sizes and positions.
TEST_F(DataTest, ASizeOfNaNStillReadsAsZero) {
    const auto size = [&](std::string_view width) {
        run(std::format(R"(root = Probe {{ Column {{ width = {}, height = 24, Text {{ text = "x" }} }} }})", width));
        frames(2);
        return probeSize();
    };
    const ImVec2 zero = size("0");
    const ImVec2 nan = size("0/0");
    EXPECT_FLOAT_EQ(nan.x, zero.x);
    EXPECT_FLOAT_EQ(nan.y, zero.y);
    EXPECT_TRUE(luaui::errors().empty());
}

// The axis labels follow its step: small values read "0" at every line, and a large value's small steps all alike.
TEST_F(DataTest, PlotLabelsTellTheGridLinesApart) {
    const auto labels = [](const std::vector<float>& values, std::optional<std::pair<float, float>> range = {}) {
        charts::ChartOptions o;
        o.autoRange = !range;
        if (range) std::tie(o.min, o.max) = *range;
        const charts::ChartAxis axis = charts::chartAxis(values, o);
        std::string out;
        for (int i = 0; i <= axis.divisions; ++i)
            out += charts::chartLabel(axis, i) + (i < axis.divisions ? " " : "");
        return out;
    };
    EXPECT_EQ(labels({}, std::pair{0.0001f, 0.0002f}), "0.0001 0.000125 0.00015 0.000175 0.0002");
    EXPECT_EQ(labels({0.0f, 0.01f}), "0 0.0025 0.005 0.0075 0.01");
    EXPECT_EQ(labels({}, std::pair{-2e-7f, 2e-7f}), "-2e-07 -1e-07 0 1e-07 2e-07");
    EXPECT_EQ(labels({}, std::pair{1000000.0f, 1000040.0f}), "1000000 1000010 1000020 1000030 1000040");
    // As before.
    EXPECT_EQ(labels({0.0f, 1.0f}), "0 0.25 0.5 0.75 1");
    EXPECT_EQ(labels({0.0f, 100.0f}), "0 25 50 75 100");
    EXPECT_EQ(labels({}, std::pair{0.0f, 0.5f}), "0 0.125 0.25 0.375 0.5");
    EXPECT_EQ(labels({0.0f, 4e9f}), "0 1e+09 2e+09 3e+09 4e+09");
    // The smallest and the largest floats.
    EXPECT_FALSE(labels({0.0f, std::numeric_limits<float>::denorm_min()}).empty());
    EXPECT_FALSE(labels({-3e38f, 3e38f}).empty());
}

// The hover readout keeps inside the chart; a chart narrower than the readout put it at the left edge (it called
// std::clamp with the upper bound below the lower one).
TEST_F(DataTest, PlotNarrowerThanItsHoverReadoutDraws) {
    for (const char* kind : {"lines", "bars"}) {
        run(std::string{"root = Probe { Plot { width = 12, height = 80, kind = '"} + kind +
            "', values = { 123456789, -0.000123 } } }");
        frames();
        run("ui.native.injectMouse(" + std::to_string(probe().center().x) + ", " + std::to_string(probe().center().y) +
            ")");
        frames(2);
    }
    EXPECT_TRUE(luaui::errors().empty());
}

// ------------------------------------------------------------------ Canvas

TEST_F(DataTest, CanvasPaintsWithThePainterAndEmitsClickedInDp) {
    run(R"(
        painted = nil
        clicked = nil
        root = Probe { Canvas { id = "canvas", width = 200, height = 100,
            onClicked = function(_, x, y) clicked = { x, y } end,
            onPaint = function(_, p)
                painted = { p.width, p.height, p.hovered, p.time ~= nil }
                p:rect(0, 0, p.width, p.height, "primary", 8)
                p:rect(0, 0, p.width, p.height, "outlineVariant", 8, true)
                p:circle(50, 50, 10, "tertiary")
                p:circle(50, 50, 10, "tertiary", true, 2)
                p:line(0, 10, 200, 10, "onSurface", 1)
                p:line(10, 0, 10, 100, "onSurface", 2)
                p:line(0, 0, 200, 100)
                p:polyline({ 0, 0, 50, 50, 100, 0 }, "primary", 3)
                p:text(4, 4, "hi")
                p:icon(20, 20, "star")
            end } })");
    frames();
    EXPECT_FALSE(m_h.instance<Canvas>("canvas")->animated());
    EXPECT_NEAR(probeSize().x, 200.0f, 0.5f);
    EXPECT_NEAR(probeSize().y, 100.0f, 0.5f);
    run(R"(assert(painted and painted[1] == 200 and painted[2] == 100 and painted[3] == false and painted[4],
                  "onPaint"))");
    EXPECT_TRUE(luaui::errors().empty());

    const ImVec2 a = probe().min();
    click(a.x + 50.0f, a.y + 20.0f);
    run(R"(assert(clicked and clicked[1] == 50 and clicked[2] == 20, "onClicked"))");
    run(R"(assert(math.type(clicked[1]) == "integer", "whole positions are integers, like the handler's"))");
}

// p:polyline reads its points to the largest index, not to the border `#t` picks: the points after a hole are drawn,
// and a pair with a hole (or a value that isn't a number) is left out, so the line is the one without it.
TEST_F(DataTest, PainterPolylineDrawsThePointsAfterAHole) {
    run(R"(
        points = { 0, 0, 50, 50, 100, 0, 150, 50 }
        root = Probe { Canvas { width = 200, height = 100,
            onPaint = function(_, p) p:polyline(points, "#123456", 2) end } })");
    const ImU32 col = parseHex("#123456").value().u32();
    const auto vertices = [&] {
        frames();
        int n = 0;
        for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
            for (const auto& v : list->VtxBuffer)
                if ((v.col & 0x00FFFFFFu) == (col & 0x00FFFFFFu)) ++n;
        return n;
    };
    const int whole = vertices();
    ASSERT_GT(whole, 0);
    run("points = { 0, 0, 50, 50, nil, nil, 100, 0, 150, 50 }");
    EXPECT_EQ(vertices(), whole);
    run("points = { 0, 0, 50, 50 }; points[7], points[8], points[9], points[10] = 100, 0, 150, 50");
    EXPECT_EQ(vertices(), whole);
    run("points = { 0, 0, 50, 50, 'x', 1, 100, 0, 150, 50 }");
    EXPECT_EQ(vertices(), whole);
    EXPECT_TRUE(luaui::errors().empty());
}

// ImGui asserts (and so aborts) on a font size that isn't positive: an icon below a pixel draws nothing, and a huge
// one is drawn at draw::maxIconPixels instead of a glyph larger than the font atlas.
TEST_F(DataTest, PainterIconOfAnyNumericSizeDrawsWithoutAborting) {
    run(R"(
        root = Probe { Canvas { width = 100, height = 100,
            onPaint = function(_, p)
                for _, size in ipairs { 0, -8, 0/0, 0.01, 1/0, -1/0, 1e9, 1e300, 32 } do
                    p:icon(50, 50, "star", size)
                end
                p:icon(50, 50, nil)
                p:icon(50, 50, 42)
            end } })");
    frames(2);
    EXPECT_TRUE(luaui::errors().empty());
}

// A color role the painter draws with ("primary") follows a theme change: the painter keeps the colors it resolved
// for the theme they were resolved under only.
TEST_F(DataTest, PainterRoleColorsFollowTheTheme) {
    run(R"(
        root = Probe { Canvas { width = 40, height = 40,
            onPaint = function(_, p) p:rect(0, 0, 40, 40, "primary") p:rect(0, 0, 4, 4, "primary/0.5") end } })");
    const auto drawn = [&](ImU32 col) {
        frames();
        for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
            for (const auto& v : list->VtxBuffer)
                if (v.col == col) return true;
        return false;
    };
    const Theme before = theme();
    EXPECT_TRUE(drawn(before.scheme.primary.u32()));
    Theme other = before;
    other.scheme.primary = Color{0.9f, 0.2f, 0.1f, 1.0f};
    setTheme(other);
    ASSERT_TRUE(applyPendingTheme());
    const ImU32 now = theme().scheme.primary.u32();
    EXPECT_NE(now, before.scheme.primary.u32());
    EXPECT_TRUE(drawn(now));
    EXPECT_TRUE(drawn(theme().scheme.primary.withAlpha(0.5f).u32()));
    setTheme(before);
    applyPendingTheme();
    EXPECT_TRUE(drawn(before.scheme.primary.u32()));
    EXPECT_TRUE(luaui::errors().empty());
}

// A C++ exception in a painter method becomes a Lua error that names the method (catchCxx), catchable with pcall: the
// paint goes on, and an uncaught one is reported like any onPaint error without ending the frame.
// setPainterFaultForTesting() throws where nothing in the painter does.
TEST_F(DataTest, PainterTurnsACxxExceptionIntoALuaError) {
    struct NotStd {};
    struct ResetFault {
        ResetFault(const ResetFault&) = delete;
        ResetFault& operator=(const ResetFault&) = delete;
        ResetFault() = default;
        ~ResetFault() { luaui::setPainterFaultForTesting(nullptr); }
    } reset;
    luaui::setPainterFaultForTesting([](std::string_view method) {
        if (method == "rect") throw std::runtime_error("injected failure");
        if (method == "circle") throw NotStd{};
    });
    run(R"(
        caught, unknown, after = nil, nil, false
        root = Probe { Canvas { width = 40, height = 40,
            onPaint = function(_, p)
                local ok, err = pcall(p.rect, p, 0, 0, 40, 40, "primary")
                caught = not ok and err or nil
                ok, err = pcall(p.circle, p, 20, 20, 5)
                unknown = not ok and err or nil
                p:line(0, 0, 40, 40)
                after = true
                p:rect(0, 0, 1, 1) -- uncaught: reported, the frame still ends
            end } })");
    frames(2);
    luaui::setPainterFaultForTesting(nullptr);
    run(R"(
        assert(caught == "imlui.painter.rect: injected failure", tostring(caught))
        assert(type(unknown) == "string" and unknown:find("imlui.painter.circle", 1, true), tostring(unknown))
        assert(after))");
    bool reported = false;
    for (const std::string& e : luaui::errors())
        reported = reported || e.find("imlui.painter.rect: injected failure") != std::string::npos;
    EXPECT_TRUE(reported);
    luaui::clearErrors();
    frames(); // without the fault: paints cleanly
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// painter:text takes a string (or a number), like textSize: anything else is an error, not a null text range.
TEST_F(DataTest, PainterTextChecksItsText) {
    run(R"(
        errs = {}
        root = Probe { Canvas { width = 40, height = 40,
            onPaint = function(_, p)
                for i, v in ipairs { {}, true } do errs[i] = select(2, pcall(p.text, p, 0, 0, v)) end
                errs.missing = select(2, pcall(p.text, p, 0, 0))
                p:text(0, 0, 12)
                p:text(0, 0, "fine")
                errs.done = true
            end } })");
    frames();
    run(R"(
        assert(errs.done)
        for _, k in ipairs { 1, 2, "missing" } do
            assert(tostring(errs[k]):find("painter:text expects a string", 1, true), tostring(errs[k]))
        end)");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

TEST_F(DataTest, PainterOutsideOnPaintIsAnError) {
    run(R"(
        saved = nil
        root = Probe { Canvas { onPaint = function(_, p) saved = p end } })");
    frames();
    EXPECT_NE(m_h.run("saved:rect(0, 0, 1, 1)").find("painter used outside of Canvas.onPaint"), std::string::npos);
}

// ------------------------------------------------------------------ painter: polygons, gradients, curves, paths

namespace {

/// The vertices of the last frame whose color (alpha left out) is `rgb`, or all of them when `rgb` is none.
std::vector<ImDrawVert> drawnVertices(std::optional<ImU32> rgb = std::nullopt) {
    std::vector<ImDrawVert> out;
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
        for (const ImDrawVert& v : list->VtxBuffer)
            if (!rgb || (v.col & 0x00FFFFFFu) == (*rgb & 0x00FFFFFFu)) out.push_back(v);
    return out;
}

/// The red, green, blue and alpha of a vertex color, 0..255.
std::array<int, 4> channels(ImU32 c) {
    return {static_cast<int>(c & 0xFF), static_cast<int>((c >> 8) & 0xFF), static_cast<int>((c >> 16) & 0xFF),
            static_cast<int>(c >> 24)};
}

} // namespace

// Every new method draws, chained path calls return the path, and nothing reports an error.
TEST_F(DataTest, PainterDrawsPolygonsGradientsCurvesAndPaths) {
    run(R"(
        chained = nil
        root = Probe { Canvas { width = 200, height = 120,
            onPaint = function(_, p)
                p:polygon({ 10, 10, 60, 10, 35, 30, 60, 50, 10, 50 }, "#102030")
                p:gradientRect(0, 0, 200, 40, { "#ff0000", "#0000ff" })
                p:gradientRect(0, 40, 200, 40, { { 0, "#ff0000" }, { 0.5, { 0, 1, 0 } }, { 1, "#0000ff" } },
                               { direction = "horizontal", rounding = 8 })
                p:gradientRect(0, 80, 200, 40, { "primary", "tertiary/0.5" }, { angle = 45 })
                p:radialGradient(100, 60, 40, { "#ffcc00", "#ffcc0000" })
                p:arc(100, 60, 30, 0, 270, "#405060", 2)
                p:bezier(0, 0, 50, 100, 150, -50, 200, 100, "#506070", 3)
                p:quadBezier(0, 100, 100, 0, 200, 100, "#607080")
                local path = p:path()
                chained = path:moveTo(20, 80):lineTo(60, 80):quadTo(80, 60, 100, 80):cubicTo(110, 70, 130, 70, 140, 80)
                    :arcTo(160, 80, 20, 180, 360):close() == path
                path:fill({ linear = { "#708090", "#8090a0" } })
                path:stroke("#90a0b0", 2)
                path:fill({ radial = { "#a0b0c0", "#b0c0d0" }, center = { 80, 80 }, radius = 60 })
            end } })");
    frames();
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    run("assert(chained, 'the building methods return the path')");
    for (const ImU32 c : {0x302010u, 0x605040u, 0x706050u, 0x807060u, 0xb0a090u})
        EXPECT_FALSE(drawnVertices(c).empty()) << std::hex << c;
}

// A vertical gradient is the first stop at the top and the last at the bottom; a middle stop gets vertices of its own
// color (the triangles are split where the colors aren't linear), and premultiplied mixing keeps a stop that fades to
// transparent from darkening the color before it.
TEST_F(DataTest, PainterGradientsHaveTheirStopsColors) {
    run(R"(
        stops = { "#ff0000", "#0000ff" }
        root = Probe { Canvas { width = 100, height = 100,
            onPaint = function(_, p) p:gradientRect(0, 0, 100, 100, stops) end } })");
    frames();
    const ImVec2 top = probe().min();
    bool sawTop = false, sawBottom = false;
    for (const ImDrawVert& v : drawnVertices()) {
        const auto [r, g, b, a] = channels(v.col);
        if (a < 255 || v.pos.x < top.x || v.pos.x > top.x + 100) continue; // the fringe, the window
        if (v.pos.y <= top.y + 1.0f && r >= 250 && b <= 5) sawTop = true;
        if (v.pos.y >= top.y + 99.0f && b >= 250 && r <= 5) sawBottom = true;
    }
    EXPECT_TRUE(sawTop);
    EXPECT_TRUE(sawBottom);

    // Red, green, blue: without vertices at the middle, the green would be lost between red and blue.
    run(R"(stops = { "#ff0000", "#00ff00", "#0000ff" })");
    frames();
    EXPECT_FALSE(drawnVertices(0x00FF00u).empty());

    // Yellow to transparent black: each vertex that shows is yellow, none darker.
    run(R"(
        root = Probe { Canvas { width = 100, height = 100,
            onPaint = function(_, p) p:radialGradient(50, 50, 50, { "#ffcc00", "#00000000" }) end } })");
    frames();
    int seen = 0;
    for (const ImDrawVert& v : drawnVertices()) {
        const auto [r, g, b, a] = channels(v.col);
        if (a == 0 || b != 0) continue; // a fringe, the window's own colors
        ++seen;
        EXPECT_EQ(r, 255);
        EXPECT_EQ(g, 0xcc);
        EXPECT_EQ(b, 0);
    }
    EXPECT_GT(seen, 0);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// A radial gradient's center has its first stop's color, its rim fades out over the anti-aliased fringe, and the
// colors between come in rings: no step between two rings larger than the tolerance shows as a band.
TEST_F(DataTest, PainterRadialGradientIsSmooth) {
    run(R"(
        root = Probe { Canvas { width = 200, height = 200,
            onPaint = function(_, p) p:radialGradient(100, 100, 90, { "#ff8000", { 0.3, "#ff800080" }, "#ff800000" })
            end } })");
    frames();
    const ImVec2 c{probe().min().x + 100, probe().min().y + 100};
    std::map<int, int> alphaByRadius; // the alpha of each ring, by its radius in whole pixels
    for (const ImDrawVert& v : drawnVertices(0x0080FFu)) {
        const float d = std::hypot(v.pos.x - c.x, v.pos.y - c.y);
        if (d > 91.0f) continue;
        alphaByRadius[static_cast<int>(std::lround(d))] = channels(v.col)[3];
    }
    ASSERT_GE(alphaByRadius.size(), 3u);
    EXPECT_EQ(alphaByRadius.begin()->second, 255); // the center
    EXPECT_LE(alphaByRadius.rbegin()->second, 1);  // the rim
    for (auto it = alphaByRadius.begin(); std::next(it) != alphaByRadius.end(); ++it)
        EXPECT_GE(it->second, std::next(it)->second) << "at " << it->first << "px"; // fading outwards only
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// A concave polygon fills the same in either winding (ImGui's fringe needs clockwise: the painter turns it), and a
// polygon with fewer than three points, or a point that isn't finite, draws nothing.
TEST_F(DataTest, PainterPolygonTakesEitherWinding) {
    run(R"(
        points = { 10, 10, 90, 10, 50, 40, 90, 90, 10, 90 }
        root = Probe { Canvas { width = 100, height = 100,
            onPaint = function(_, p) p:polygon(points, "#123456") end } })");
    const auto count = [&] {
        frames();
        return drawnVertices(0x563412u).size();
    };
    const std::size_t clockwise = count();
    ASSERT_GT(clockwise, 0u);
    run("points = { 10, 90, 90, 90, 50, 40, 90, 10, 10, 10 }");
    EXPECT_EQ(count(), clockwise);
    run("points = { 10, 10, 90, 10 }");
    EXPECT_EQ(count(), 0u);
    run("points = { 10, 10, 90, 10, 0/0, 50 }; points[7], points[8] = 50, 1/0");
    EXPECT_EQ(count(), 0u);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// Shapes outside the canvas's clip rect build no vertices.
TEST_F(DataTest, PainterCullsShapesOutOfView) {
    run(R"(
        root = Probe { Canvas { width = 100, height = 100,
            onPaint = function(_, p)
                local x = 5000
                p:polygon({ x, 0, x + 50, 0, x + 25, 50 }, "#123456")
                p:gradientRect(x, 0, 50, 50, { "#123456", "#123456" })
                p:radialGradient(x, 0, 50, { "#123456", "#123456" })
                p:arc(x, 0, 40, 0, 360, "#123456", 2)
                p:bezier(x, 0, x + 10, 10, x + 20, 0, x + 30, 10, "#123456")
                p:quadBezier(x, 0, x + 10, 10, x + 20, 0, "#123456")
                p:path():moveTo(x, 0):lineTo(x + 50, 0):lineTo(x, 50):fill("#123456")
                p:path():moveTo(x, 0):lineTo(x + 50, 0):stroke("#123456")
            end } })");
    frames();
    EXPECT_TRUE(drawnVertices(0x563412u).empty());
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// Curves are flattened in pixels: an arc twice as large gets more points, and so does one at a larger DPI scale.
TEST_F(DataTest, PainterCurvesFlattenByTheirSizeInPixels) {
    run(R"(
        r = 10
        root = Probe { Canvas { width = 300, height = 300,
            onPaint = function(_, p) p:arc(150, 150, r, 0, 360, "#123456", 1) end } })");
    const auto count = [&] {
        frames();
        return drawnVertices(0x563412u).size();
    };
    const std::size_t small = count();
    run("r = 100");
    const std::size_t large = count();
    EXPECT_GT(small, 0u);
    EXPECT_GT(large, small * 2);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// A path is data in dp: kept from one frame, it fills again on the next. moveTo starts subpaths, each filled.
TEST_F(DataTest, PainterPathIsKeptAcrossFrames) {
    run(R"(
        kept = nil
        root = Probe { Canvas { width = 100, height = 100,
            onPaint = function(_, p)
                kept = kept or p:path():moveTo(10, 10):lineTo(40, 10):lineTo(40, 40):close()
                                       :moveTo(60, 60):lineTo(90, 60):lineTo(90, 90):close()
                kept:fill("#123456")
            end } })");
    frames();
    const std::size_t first = drawnVertices(0x563412u).size();
    EXPECT_GT(first, 0u);
    frames();
    EXPECT_EQ(drawnVertices(0x563412u).size(), first);
    run(R"(assert(tostring(kept):find("CanvasPath", 1, true), tostring(kept)))");
    // Filling outside onPaint is an error, like any painter call.
    EXPECT_NE(m_h.run("kept:fill('#123456')").find("painter used outside of Canvas.onPaint"), std::string::npos);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// Bad arguments raise at the caller's line ("test:<line>:"), naming the method and what is wrong.
TEST_F(DataTest, PainterChecksTheArgumentsOfTheNewMethods) {
    run(R"(
        errs = {}
        local function try(name, f) errs[name] = select(2, pcall(f)) or "no error" end
        root = Probe { Canvas { width = 40, height = 40,
            onPaint = function(_, p)
                try("polygon", function() p:polygon(nil) end)
                try("rectNumber", function() p:gradientRect(0, "x", 10, 10, { "red" }) end)
                try("noStops", function() p:gradientRect(0, 0, 10, 10, {}) end)
                try("badStop", function() p:gradientRect(0, 0, 10, 10, { "primary", "pirmary" }) end)
                try("badPos", function() p:gradientRect(0, 0, 10, 10, { { "x", "primary" } }) end)
                try("direction", function() p:gradientRect(0, 0, 10, 10, { "primary" }, { direction = "up" }) end)
                try("opts", function() p:gradientRect(0, 0, 10, 10, { "primary" }, 5) end)
                try("radial", function() p:radialGradient(0, 0, nil, { "primary" }) end)
                try("arc", function() p:arc(0, 0, 10, 0, 90, "primary", "thick") end)
                try("bezier", function() p:bezier(0, 0, 1, 1, 2, 2, 3) end)
                try("both", function() p:polygon({ 0, 0, 10, 0, 0, 10 }, { linear = { "primary" }, radial = { "primary" } }) end)
                try("from", function() p:polygon({ 0, 0, 10, 0, 0, 10 }, { linear = { "primary" }, from = 3 }) end)
                try("moveTo", function() p:path():moveTo(1) end)
                try("self", function() local path = p:path() path.lineTo(1, 2) end)
                errs.done = true
            end } })");
    frames();
    run(R"(
        assert(errs.done)
        local expected = {
            polygon = "painter:polygon: points must be a list",
            rectNumber = "painter:gradientRect: y must be a number, got string",
            noStops = "painter:gradientRect: stops must hold at least one color",
            badStop = "painter:gradientRect: stop 2 is not a color",
            badPos = "painter:gradientRect: stop 1: the position must be a finite number",
            direction = "painter:gradientRect: opts.direction must be",
            opts = "painter:gradientRect: opts must be a table, got number",
            radial = "painter:radialGradient: r must be a number, got nil",
            arc = "painter:arc: thickness must be a number, got string",
            bezier = "painter:bezier: y2 must be a number, got no value",
            both = "painter:polygon: a gradient is either linear or radial",
            from = "painter:polygon: the gradient's from must be {x, y}",
            moveTo = "path:moveTo: y must be a number",
            self = "path:lineTo: call it on a path",
        }
        for name, text in pairs(expected) do
            local e = tostring(errs[name])
            assert(e:find(text, 1, true), name .. ": " .. e)
            assert(e:match("^test:%d+: "), name .. " names the caller's line: " .. e)
        end
        assert(errs.badStop:find("unknown role 'pirmary'", 1, true), errs.badStop))");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// ------------------------------------------------------------------ painter: transforms

namespace {

/// The bounds of `vertices`' positions, relative to `origin`.
std::pair<ImVec2, ImVec2> boundsOf(const std::vector<ImDrawVert>& vertices, ImVec2 origin) {
    ImVec2 lo{std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
    ImVec2 hi{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest()};
    for (const ImDrawVert& v : vertices) {
        lo = {std::min(lo.x, v.pos.x - origin.x), std::min(lo.y, v.pos.y - origin.y)};
        hi = {std::max(hi.x, v.pos.x - origin.x), std::max(hi.y, v.pos.y - origin.y)};
    }
    return {lo, hi};
}

/// The opaque vertex of `vertices` nearest to `at` (relative to `origin`).
ImDrawVert nearestOpaque(const std::vector<ImDrawVert>& vertices, ImVec2 origin, ImVec2 at) {
    ImDrawVert best{};
    float bestD = std::numeric_limits<float>::max();
    for (const ImDrawVert& v : vertices) {
        if (channels(v.col)[3] < 255) continue;
        const float d = std::hypot(v.pos.x - origin.x - at.x, v.pos.y - origin.y - at.y);
        if (d < bestD) {
            bestD = d;
            best = v;
        }
    }
    return best;
}

} // namespace

// translate, rotate and scale compose as a canvas 2D context's (each applies inside the ones before it), save() and
// restore() nest, and toLocal() is toCanvas()'s inverse.
TEST_F(DataTest, PainterTransformsComposeAndRestore) {
    run(R"(
        got = nil
        root = Probe { Canvas { width = 100, height = 100,
            onPaint = function(_, p)
                local r = {}
                local function at(name, x, y) local cx, cy = p:toCanvas(x, y); r[name] = { cx, cy } end
                at("none", 1, 1)
                p:save()
                p:translate(10, 20)
                p:rotate(90)
                p:scale(2, 3)
                at("composed", 1, 1) -- (2, 3), turned a quarter clockwise: (-3, 2), moved: (7, 22)
                local lx, ly = p:toLocal(7, 22)
                r.back = { lx, ly }
                p:save()
                p:scale(0.5)
                at("nested", 2, 2)
                p:restore()
                at("restored", 1, 1)
                p:restore()
                at("outer", 1, 1)
                p:rotate(180, 50, 50)
                at("around", 40, 50)
                p:rotate(30)
                p:rotate(-30)
                at("undone", 40, 50)
                got = r
            end } })");
    frames();
    run(R"(
        local function near(name, x, y)
            local v = got[name]
            assert(math.abs(v[1] - x) < 1e-3 and math.abs(v[2] - y) < 1e-3,
                   string.format("%s: %g, %g instead of %g, %g", name, v[1], v[2], x, y))
        end
        near("none", 1, 1)
        near("composed", 7, 22)
        near("back", 1, 1)
        near("nested", 7, 22)
        near("restored", 7, 22)
        near("outer", 1, 1)
        near("around", 60, 50)
        near("undone", 60, 50))");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// Shapes follow the transform: a moved rect is a rect where it was moved to, a turned one a polygon whose corners
// stick out, a moved path is drawn where each frame moves it, and an uneven scale makes a circle an ellipse.
TEST_F(DataTest, PainterShapesFollowTheTransform) {
    run(R"(
        mode = "translate"
        kept = nil
        root = Probe { Canvas { width = 200, height = 200,
            onPaint = function(_, p)
                p:save()
                if mode == "translate" then
                    p:translate(30, 40)
                    p:rect(0, 0, 20, 10, "#123456")
                elseif mode == "rotate" then
                    p:rotate(45, 100, 100)
                    p:rect(80, 80, 40, 40, "#123456")
                elseif mode == "path" then
                    kept = kept or p:path():moveTo(0, 0):lineTo(10, 0):lineTo(10, 10):close()
                    p:translate(50, 60)
                    kept:fill("#123456")
                    p:translate(100, 0)
                    kept:fill("#123456")
                elseif mode == "ellipse" then
                    p:translate(100, 100)
                    p:scale(2, 1)
                    p:circle(0, 0, 40, "#123456")
                end
                p:restore()
            end } })");
    const ImVec2 o = [&] {
        frames();
        return probe().min();
    }();
    auto [lo, hi] = boundsOf(drawnVertices(0x563412u), o);
    EXPECT_NEAR(lo.x, 30.0f, 1.0f);
    EXPECT_NEAR(lo.y, 40.0f, 1.0f);
    EXPECT_NEAR(hi.x, 50.0f, 1.0f);
    EXPECT_NEAR(hi.y, 50.0f, 1.0f);

    run(R"(mode = "rotate")");
    frames();
    std::tie(lo, hi) = boundsOf(drawnVertices(0x563412u), o);
    const float half = 20.0f * std::numbers::sqrt2_v<float>; // the diagonal's half
    EXPECT_NEAR(lo.x, 100.0f - half, 1.5f);
    EXPECT_NEAR(hi.x, 100.0f + half, 1.5f);
    EXPECT_NEAR(lo.y, 100.0f - half, 1.5f);
    EXPECT_NEAR(hi.y, 100.0f + half, 1.5f);

    run(R"(mode = "path")");
    frames();
    const std::vector<ImDrawVert> path = drawnVertices(0x563412u);
    std::tie(lo, hi) = boundsOf(path, o);
    EXPECT_NEAR(lo.x, 50.0f, 1.5f); // the anti-aliased fringe reaches past the corners
    EXPECT_NEAR(hi.x, 160.0f, 1.5f);
    EXPECT_NEAR(lo.y, 60.0f, 1.5f);
    EXPECT_NEAR(hi.y, 70.0f, 1.5f);
    EXPECT_FALSE(std::ranges::any_of(path, [&](const ImDrawVert& v) {
        return v.pos.x - o.x > 62.0f && v.pos.x - o.x < 148.0f; // nothing between the two
    }));

    run(R"(mode = "ellipse")");
    frames();
    std::tie(lo, hi) = boundsOf(drawnVertices(0x563412u), o);
    EXPECT_NEAR(hi.x - lo.x, 160.0f, 2.0f);
    EXPECT_NEAR(hi.y - lo.y, 80.0f, 2.0f);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// A stroke scales with the transform: a line's width by how far the transform stretches across it (a horizontal
// line under scale(2, 1) stays 1px, a vertical one gets 2px), a circle's outline by the uniform scale.
TEST_F(DataTest, PainterStrokesScaleWithTheTransform) {
    run(R"(
        mode = "h"
        root = Probe { Canvas { width = 100, height = 100,
            onPaint = function(_, p)
                if mode == "h" then p:scale(2, 1); p:line(5, 10, 40, 10, "#123456", 1)
                elseif mode == "v" then p:scale(2, 1); p:line(10, 5, 10, 40, "#123456", 1)
                elseif mode == "big" then p:scale(3); p:line(5, 10, 20, 10, "#123456", 1)
                elseif mode == "ring" then p:scale(2); p:circle(20, 20, 10, "#123456", true, 2)
                else p:circle(40, 40, 20, "#123456", true, 4) end
            end } })");
    const auto bounds = [&] {
        frames();
        return boundsOf(drawnVertices(0x563412u), probe().min());
    };
    auto [lo, hi] = bounds();
    EXPECT_NEAR(hi.y - lo.y, 1.0f, 0.01f);
    EXPECT_NEAR(hi.x - lo.x, 70.0f, 0.01f);
    run(R"(mode = "v")");
    std::tie(lo, hi) = bounds();
    EXPECT_NEAR(hi.x - lo.x, 2.0f, 0.01f);
    run(R"(mode = "big")");
    std::tie(lo, hi) = bounds();
    EXPECT_NEAR(hi.y - lo.y, 3.0f, 0.01f);
    // A ring under scale(2) is the ring of twice the radius and width.
    const auto ring = [&](std::string_view m) {
        run(std::format(R"(mode = "{}")", m));
        frames();
        std::vector<ImVec2> out;
        for (const ImDrawVert& v : drawnVertices(0x563412u))
            out.push_back({v.pos.x - probe().min().x, v.pos.y - probe().min().y});
        return out;
    };
    const std::vector<ImVec2> scaledRing = ring("ring"), plainRing = ring("plainRing");
    ASSERT_EQ(scaledRing.size(), plainRing.size());
    for (std::size_t i = 0; i < scaledRing.size(); ++i) {
        EXPECT_NEAR(scaledRing[i].x, plainRing[i].x, 0.01f) << i;
        EXPECT_NEAR(scaledRing[i].y, plainRing[i].y, 0.01f) << i;
    }
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// Gradients turn and stretch with their shape: a vertical gradientRect turned a quarter runs right to left; a linear
// fill under an uneven scale keeps its stop lines through the same local points (the points halfway along it have
// the same color); a radial gradient under scale(2, 1) is an ellipse twice as wide as high.
TEST_F(DataTest, PainterGradientsFollowTheTransform) {
    run(R"(
        mode = "turned"
        root = Probe { Canvas { width = 200, height = 200,
            onPaint = function(_, p)
                if mode == "turned" then
                    p:translate(100, 0)
                    p:rotate(90)
                    p:gradientRect(0, 0, 100, 100, { "#ff0000", "#0000ff" })
                elseif mode == "stretched" then
                    p:scale(2, 1)
                    p:polygon({ 0, 0, 50, 0, 50, 50, 0, 50 },
                        { linear = { "#ff0000", "#0000ff" }, from = { 0, 0 }, to = { 50, 50 } })
                else
                    p:scale(2, 1)
                    p:radialGradient(50, 50, 40, { "#ff0000", "#0000ff" })
                end
            end } })");
    frames();
    const ImVec2 o = probe().min();
    const std::vector<ImDrawVert> all = drawnVertices();
    // Local top (red) is on the right after a quarter turn clockwise, local bottom (blue) on the left.
    auto [r, g, b, a] = channels(nearestOpaque(all, o, {99, 50}).col);
    EXPECT_GE(r, 245);
    EXPECT_LE(b, 10);
    std::tie(r, g, b, a) = channels(nearestOpaque(all, o, {1, 50}).col);
    EXPECT_LE(r, 10);
    EXPECT_GE(b, 245);

    run(R"(mode = "stretched")");
    frames();
    const std::vector<ImDrawVert> stretched = drawnVertices();
    const auto right = channels(nearestOpaque(stretched, o, {99, 1}).col); // local (50, 0): halfway
    const auto low = channels(nearestOpaque(stretched, o, {1, 49}).col);   // local (0, 50): halfway
    EXPECT_NEAR(right[0], low[0], 6);
    EXPECT_NEAR(right[2], low[2], 6);
    EXPECT_NEAR(right[0], 128, 12);
    std::tie(r, g, b, a) = channels(nearestOpaque(stretched, o, {1, 1}).col);
    EXPECT_GE(r, 245);
    std::tie(r, g, b, a) = channels(nearestOpaque(stretched, o, {99, 49}).col);
    EXPECT_GE(b, 245);

    run(R"(mode = "radial")");
    frames();
    // The disc's vertices: mixes of red and blue (the window's own have other colors).
    std::vector<ImDrawVert> disc;
    for (const ImDrawVert& v : drawnVertices()) {
        const auto [vr, vg, vb, va] = channels(v.col);
        if (vg == 0 && vr + vb >= 250 && va > 0) disc.push_back(v);
    }
    const auto [lo, hi] = boundsOf(disc, o);
    EXPECT_NEAR(hi.x - lo.x, 160.0f, 2.0f);
    EXPECT_NEAR(hi.y - lo.y, 80.0f, 2.0f);
    EXPECT_NEAR((lo.x + hi.x) * 0.5f, 100.0f, 1.0f);
    std::tie(r, g, b, a) = channels(nearestOpaque(disc, o, {100, 50}).col);
    EXPECT_GE(r, 245); // the center is the first stop
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// Text and icons follow the transform: scale(2) draws text twice as large (rasterized at that size), a quarter turn
// swaps its width and height, and a turned icon is still drawn.
TEST_F(DataTest, PainterTextFollowsTheTransform) {
    run(R"(
        mode = "plain"
        root = Probe { Canvas { width = 300, height = 300,
            onPaint = function(_, p)
                p:translate(100, 100)
                if mode == "scaled" then p:scale(2)
                elseif mode == "turned" then p:rotate(90)
                elseif mode == "icon" then p:rotate(30); p:icon(0, 0, "home", 24, "#123456"); return end
                p:text(0, 0, "Hello", "#123456", "titleLarge")
            end } })");
    const auto size = [&] {
        frames();
        const auto [lo, hi] = boundsOf(drawnVertices(0x563412u), probe().min());
        return ImVec2{hi.x - lo.x, hi.y - lo.y};
    };
    const ImVec2 plain = size();
    ASSERT_GT(plain.x, 10.0f);
    run(R"(mode = "scaled")");
    const ImVec2 scaled = size();
    EXPECT_NEAR(scaled.x / plain.x, 2.0f, 0.15f);
    EXPECT_NEAR(scaled.y / plain.y, 2.0f, 0.15f);
    run(R"(mode = "turned")");
    const ImVec2 turned = size();
    EXPECT_NEAR(turned.x, plain.y, 1.0f);
    EXPECT_NEAR(turned.y, plain.x, 1.0f);
    run(R"(mode = "icon")");
    EXPECT_GT(size().x, 5.0f);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// restore() without save() and bad arguments raise; a save() left without its restore() is reported once onPaint
// ends, and the transform doesn't leak into the next frame; a scale of 0 draws nothing.
TEST_F(DataTest, PainterTransformMisuse) {
    run(R"(
        errs = {}
        frame = 0
        local function try(name, f) errs[name] = select(2, pcall(f)) or "no error" end
        root = Probe { Canvas { width = 100, height = 100,
            onPaint = function(_, p)
                frame = frame + 1
                if frame == 1 then
                    try("restore", function() p:restore() end)
                    try("translate", function() p:translate(0 / 0, 1) end)
                    try("rotate", function() p:rotate("x") end)
                    try("around", function() p:rotate(10, 5) end)
                    try("scale", function() p:scale(1, 1 / 0) end)
                    try("deep", function() for _ = 1, 2000 do p:save() end end)
                    for _ = 1, 1024 do p:restore() end
                    p:save()
                    p:translate(50, 50) -- left saved: reported, and gone next frame
                elseif frame == 2 then
                    p:rect(0, 0, 10, 10, "#123456")
                    p:save(); p:scale(0); p:rect(0, 0, 10, 10, "#654321"); p:text(0, 0, "x", "#654321")
                    errs.collapsed = select("#", p:toLocal(1, 1))
                    p:restore()
                end
            end } })");
    frames();
    bool reported = false;
    for (const std::string& e : luaui::errors())
        reported = reported || e.find("1 painter:save() without its restore()") != std::string::npos;
    EXPECT_TRUE(reported);
    luaui::clearErrors();
    frames();
    const auto [lo, hi] = boundsOf(drawnVertices(0x563412u), probe().min());
    EXPECT_NEAR(lo.x, 0.0f, 1.0f);
    EXPECT_NEAR(hi.x, 10.0f, 1.0f);
    EXPECT_TRUE(drawnVertices(0x214365u).empty());
    run(R"(
        local expected = {
            restore = "painter:restore: no save() to restore",
            translate = "painter:translate: x must be a finite number",
            rotate = "painter:rotate: angle must be a number, got string",
            around = "painter:rotate: cy must be a number, got no value",
            scale = "painter:scale: sy must be a finite number",
            deep = "painter:save: at most 1024 saved transforms",
        }
        for name, text in pairs(expected) do
            local e = tostring(errs[name])
            assert(e:find(text, 1, true), name .. ": " .. e)
            assert(e:match("^test:%d+: "), name .. " names the caller's line: " .. e)
        end
        assert(errs.collapsed == 0, tostring(errs.collapsed)))");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}
