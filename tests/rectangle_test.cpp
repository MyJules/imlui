// The Rectangle element: its size, what it draws (found by its colors in the frame's draw data) on the first frame and
// with a border, the corner radius clamped to a pill or circle, transitions, and the common pointer props. Renders
// headless ImGui frames (tests/support/headless_frame.cppm) 1/64 s apart, so a tween's elapsed time adds up exactly.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.color;
import imlui.lua.errors;
import imlui.runtime.frame_request;
import imlui.test.headless_frame;
import imlui.test.last_item_probe;
import imlui.theme.theme;
import imlui.ui.elements.rectangle;

using namespace imlui;

namespace {

constexpr ImU32 alphaMask = ImU32{0xFF} << imgui::colAlphaShift;

/// The vertices drawn in one color (the outer ones of the anti-aliased fringe, at alpha 0, included).
struct Drawn {
    std::vector<ImVec2> points;
    ImVec2 min{std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
    ImVec2 max{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest()};
    unsigned alpha = 0; ///< the largest
};

Drawn drawn(Color color) {
    Drawn d;
    const ImU32 want = color.u32() & ~alphaMask;
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
        for (const ImDrawVert& v : list->VtxBuffer) {
            if ((v.col & ~alphaMask) != want) continue;
            d.points.push_back(v.pos);
            d.min = {std::min(d.min.x, v.pos.x), std::min(d.min.y, v.pos.y)};
            d.max = {std::max(d.max.x, v.pos.x), std::max(d.max.y, v.pos.y)};
            d.alpha = std::max(d.alpha, (v.col & alphaMask) >> imgui::colAlphaShift);
        }
    return d;
}

Drawn drawn(std::string_view hex) { return drawn(parseHex(hex).value()); }

class RectangleTest : public ::testing::Test {
protected:
    void SetUp() override {
        m_h.registerType<test::LastItemProbe>("Last");
        luaui::clearErrors();
    }
    void TearDown() override { EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front(); }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    /// Renders one frame of a Rectangle with `props`, the root's only child.
    void show(std::string_view props) {
        run(std::format("r = Rectangle {{ {} }}; root = Last {{ r }}", props));
        frames();
    }
    Rectangle& rectangle(std::string_view name = "r") { return *m_h.instance<Rectangle>(name); }
    test::LastItemProbe& last(std::string_view name = "root") { return *m_h.instance<test::LastItemProbe>(name); }
    /// What `d` covers is the rect [a, b], up to the anti-aliased fringe (half a pixel).
    static void expectCovers(const Drawn& d, ImVec2 a, ImVec2 b) {
        ASSERT_FALSE(d.points.empty());
        EXPECT_NEAR(d.min.x, a.x, 0.51f);
        EXPECT_NEAR(d.min.y, a.y, 0.51f);
        EXPECT_NEAR(d.max.x, b.x, 0.51f);
        EXPECT_NEAR(d.max.y, b.y, 0.51f);
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.deltaTime = 1.0f / 64.0f, .builtins = true}};
};

} // namespace

TEST_F(RectangleTest, DefaultsAndPropsReachTheInstance) {
    show("width = 40, height = 20");
    EXPECT_FALSE(rectangle().color().has_value());
    EXPECT_FLOAT_EQ(rectangle().rounding(), 0.0f);
    EXPECT_FLOAT_EQ(rectangle().borderWidth(), 0.0f);
    EXPECT_FALSE(rectangle().borderColor().has_value());
    expectCovers(drawn(theme().scheme.primary), last().min(), last().max()); // unset: primary
    EXPECT_TRUE(drawn(theme().scheme.outlineVariant).points.empty());

    show("width = 40, height = 20, color = 'error', rounding = 4, borderWidth = 2");
    EXPECT_EQ(rectangle().color(), theme().scheme.error); // a theme role
    EXPECT_FLOAT_EQ(rectangle().rounding(), 4.0f);
    EXPECT_FLOAT_EQ(rectangle().borderWidth(), 2.0f);
    expectCovers(drawn(theme().scheme.outlineVariant), last().min(), last().max()); // the border's default
}

// Its size is its props': the layout and the drawing agree from the first frame on, with no other frame asked for.
TEST_F(RectangleTest, TakesItsSizeAndDrawsItOnTheFirstFrame) {
    clearFrameRequests();
    show("width = 40, height = 20, color = '#123456', rounding = 4");
    EXPECT_FLOAT_EQ(last().size().x, 40.0f);
    EXPECT_FLOAT_EQ(last().size().y, 20.0f);
    const Drawn d = drawn("#123456");
    EXPECT_EQ(d.alpha, 255u);
    expectCovers(d, last().min(), last().max());
    EXPECT_EQ(secondsUntilFrame(), std::numeric_limits<double>::infinity());
}

// Placed by its size (centered in a Box and in a Column), it is there on the first frame: its size is known before it
// renders. It opens no window of its own.
TEST_F(RectangleTest, IsInPlaceOnTheFirstFrameWhenPlacedByItsSize) {
    run(R"(root = Box { width = 400, height = 300,
                        Rectangle { width = 40, height = 20, color = "#123456", anchor = "center" } })");
    frames();
    const ImVec2 origin = ImGui::GetStyle().WindowPadding;
    expectCovers(drawn("#123456"), {origin.x + 180.0f, origin.y + 140.0f}, {origin.x + 220.0f, origin.y + 160.0f});
    EXPECT_EQ(ImGui::GetDrawData()->CmdLists.Size, 1);
    run(R"(root = Column { width = 400, align = "center", Rectangle { width = 40, height = 20, color = "#123456" } })");
    frames();
    expectCovers(drawn("#123456"), {origin.x + 180.0f, origin.y}, {origin.x + 220.0f, origin.y + 20.0f});
}

TEST_F(RectangleTest, FillSizes) {
    run(R"(root = Column { width = 400, height = 300, spacing = 0,
                           Last { id = "bar", Rectangle { width = -1, height = 8, color = "#123456" } },
                           Row { spacing = 10, Last { id = "fixed", Rectangle { width = 90, height = 20 } },
                                 Rectangle { id = "share", width = -1, height = 20, color = "#654321" } },
                           Last { id = "inset", Rectangle { width = -50, height = 8 } } })");
    frames(2);
    EXPECT_FLOAT_EQ(last("bar").size().x, 400.0f);
    EXPECT_FLOAT_EQ(last("bar").size().y, 8.0f);
    expectCovers(drawn("#123456"), last("bar").min(), last("bar").max());
    const Drawn share = drawn("#654321"); // the rest of the Row
    EXPECT_NEAR(share.max.x - share.min.x, 300.0f, 1.1f);
    EXPECT_FLOAT_EQ(last("inset").size().x, 350.0f);

    // Both ways: a background in a Box with a height.
    run(R"(root = Box { width = 200, height = 60, Rectangle { width = -1, height = -1, color = "#123456" },
                        Text { "over", anchor = "center" } })");
    frames(2);
    const ImVec2 origin = ImGui::GetStyle().WindowPadding;
    expectCovers(drawn("#123456"), origin, {origin.x + 200.0f, origin.y + 60.0f});
}

// Nothing is drawn for a size of 0 (an unset one is 0, so a bar whose width comes to 0 is empty, not full), nor for
// colors that don't show.
TEST_F(RectangleTest, DrawsNothingWithoutASizeOrAColor) {
    const auto vertices = [] { return ImGui::GetDrawData()->TotalVtxCount; };
    run("root = Last { Spacer { width = 40, height = 20 } }");
    frames();
    const int none = vertices();
    for (const std::string_view props :
         {"color = 'error'", "width = 40", "height = 20", "width = 0, height = 20, borderWidth = 2",
          "width = 40, height = 20, color = '#12345600'",
          "width = 40, height = 20, color = '#12345600', borderColor = '#ff0000'",
          "width = 40, height = 20, color = '#12345600', borderWidth = 2, borderColor = '#ff000000'"}) {
        show(props);
        EXPECT_EQ(vertices(), none) << props;
    }
    show("width = 0, height = 20");
    EXPECT_FLOAT_EQ(last().size().x, 0.0f);
    EXPECT_FLOAT_EQ(last().size().y, 20.0f);
    show("width = 40, height = 20");
    EXPECT_GT(vertices(), none);
}

TEST_F(RectangleTest, RoundingIsClampedToHalfTheSmallerSide) {
    const auto shape = [&](std::string_view rounding, float width) {
        show(std::format("width = {}, height = 20, color = '#123456', rounding = {}", width, rounding));
        return drawn("#123456").points;
    };
    const auto same = [](const std::vector<ImVec2>& p, const std::vector<ImVec2>& q) {
        return std::ranges::equal(p, q, [](ImVec2 a, ImVec2 b) { return a.x == b.x && a.y == b.y; });
    };
    const std::vector<ImVec2> pill = shape("10", 40.0f);
    EXPECT_TRUE(same(shape("11", 40.0f), pill));
    EXPECT_TRUE(same(shape("1000", 40.0f), pill));
    EXPECT_TRUE(same(shape("math.huge", 40.0f), pill));
    EXPECT_GT(pill.size(), shape("2", 40.0f).size());
    EXPECT_TRUE(same(shape("-5", 40.0f), shape("0", 40.0f)));

    const std::vector<ImVec2> circle = shape("1000", 20.0f);
    ASSERT_FALSE(circle.empty());
    const ImVec2 c = last().center();
    for (const ImVec2 p : circle)
        EXPECT_NEAR(std::hypot(p.x - c.x, p.y - c.y), 10.0f, 0.75f);
}

// The border lies inside the size, and the fill inside the border: translucent colors don't add up.
TEST_F(RectangleTest, BorderLiesInsideTheSizeAroundTheFill) {
    show("width = 40, height = 20, color = '#123456', rounding = 6, borderWidth = 3, borderColor = '#654321'");
    const ImVec2 a = last().min(), b = last().max();
    EXPECT_FLOAT_EQ(b.x - a.x, 40.0f);
    expectCovers(drawn("#654321"), a, b);
    expectCovers(drawn("#123456"), {a.x + 3.0f, a.y + 3.0f}, {b.x - 3.0f, b.y - 3.0f});

    // No fill: the border alone.
    show("width = 40, height = 20, color = '#12345600', borderWidth = 1, borderColor = '#654321'");
    EXPECT_TRUE(drawn("#123456").points.empty());
    expectCovers(drawn("#654321"), last().min(), last().max());

    // A border no fill is left inside covers it all, and no more.
    for (const std::string_view width : {"10", "15", "1000"}) {
        show(std::format("width = 40, height = 20, color = '#123456', borderWidth = {}, borderColor = '#654321'",
                         width));
        EXPECT_TRUE(drawn("#123456").points.empty()) << width;
        expectCovers(drawn("#654321"), last().min(), last().max());
    }
}

TEST_F(RectangleTest, NumbersAndColorsEase) {
    run(R"(
        s = state { on = false }
        root = Last { Rectangle { id = "r", height = 20,
            width = function() return s.on and 100 or 40 end,
            color = function() return s.on and "#ff0000" or "#0000ff" end,
            rounding = function() return s.on and 10 or 0 end,
            borderWidth = function() return s.on and 4 or 0 end,
            borderColor = function() return s.on and "#ffffff" or "#000000" end,
            transition = { default = { duration = 500, easing = "linear" } } } })");
    frames(2);
    EXPECT_FLOAT_EQ(last().size().x, 40.0f);
    run("s.on = true");
    frames(16); // half way
    EXPECT_NEAR(last().size().x, 70.0f, 0.01f);
    EXPECT_NEAR(rectangle().rounding(), 5.0f, 0.01f);
    EXPECT_NEAR(rectangle().borderWidth(), 2.0f, 0.01f);
    EXPECT_NEAR(rectangle().color().value_or(Color{}).r, 0.5f, 1e-4f);
    EXPECT_NEAR(rectangle().borderColor().value_or(Color{}).g, 0.5f, 1e-4f);
    frames(20);
    EXPECT_FLOAT_EQ(last().size().x, 100.0f);
    EXPECT_FLOAT_EQ(rectangle().rounding(), 10.0f);
    EXPECT_EQ(rectangle().color(), (Color{1.0f, 0.0f, 0.0f, 1.0f}));
}

TEST_F(RectangleTest, CommonPropsWork) {
    run(R"(
        clicks = {}
        root = Last { Rectangle { id = "r", width = 40, height = 20, color = "#123456", hovered = false,
                                  opacity = 0.5, offsetX = 100, offsetY = 30,
                                  onClicked = function(self, x, y) clicks[#clicks + 1] = { x, y } end } })");
    frames(2);
    const ImVec2 a = last().min();
    const Drawn d = drawn("#123456");
    EXPECT_NEAR(static_cast<double>(d.alpha), 127.5, 1.0);
    expectCovers(d, {a.x + 100.0f, a.y + 30.0f}, {a.x + 140.0f, a.y + 50.0f});
    // Hit where it is laid out, as every element.
    m_h.click("root", a.x + 10.0f, a.y + 5.0f);
    EXPECT_EQ(m_h.run("assert(#clicks == 1 and clicks[1][1] == 10 and clicks[1][2] == 5); assert(r.hovered)"), "");
    m_h.click("root", a.x + 60.0f, a.y + 5.0f);
    EXPECT_EQ(m_h.run("assert(#clicks == 1 and not r.hovered)"), "");
}

// Under every design the same shape (only a color left unset is the theme's).
TEST_F(RectangleTest, IsTheSameUnderEveryDesign) {
    std::vector<std::vector<ImVec2>> shapes;
    for (const std::string_view design : {"material", "fluent"}) {
        run(std::format("theme {{ design = '{}' }}", design));
        applyPendingTheme();
        run(R"(root = Box { width = 100, height = 50,
                            Rectangle { width = 40, height = 20, color = "#123456", rounding = 6,
                                        anchor = "center" } })");
        frames(2);
        std::vector<ImVec2> points = drawn("#123456").points;
        const ImVec2 origin = ImGui::GetStyle().WindowPadding;
        for (ImVec2& p : points)
            p = {p.x - origin.x, p.y - origin.y};
        shapes.push_back(std::move(points));
    }
    ASSERT_FALSE(shapes[0].empty());
    EXPECT_TRUE(std::ranges::equal(shapes[0], shapes[1], [](ImVec2 a, ImVec2 b) { return a.x == b.x && a.y == b.y; }));
}

// It is a leaf: children given to it aren't rendered, and the size stays its own.
TEST_F(RectangleTest, IgnoresChildren) {
    show("width = 40, height = 20, color = '#123456', Rectangle { width = 80, height = 80, color = '#654321' }");
    EXPECT_FLOAT_EQ(last().size().x, 40.0f);
    EXPECT_FLOAT_EQ(last().size().y, 20.0f);
    EXPECT_TRUE(drawn("#654321").points.empty());
}

// The name is free in the prelude and the Lua globals: the constructor is the element's.
TEST_F(RectangleTest, IsAGlobalConstructor) {
    run("local e = Rectangle { width = 1 }; assert(ui.Rectangle == Rectangle and e.__type == 'Rectangle')");
}
