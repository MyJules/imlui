// ui.rectOf(target): where an element was laid out on the last frame rendered, in dp from the window's top-left, or
// nil when it wasn't rendered on it. The renderer keeps each visual element's corner next to its size in the layout
// cache (layout::recordElement), and native.elementRect finds it there. Renders headless ImGui frames
// (tests/support/headless_frame.cppm).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.theme.dpi;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

/// A plain w x h element that records where it was placed.
class Box final : public Element {
public:
    static void declare(TypeBuilder<Box>& type) {
        type.property("w", &Box::w, &Box::setW).property("h", &Box::h, &Box::setH);
    }
    void render(Frame&) override {
        min = ImGui::GetCursorScreenPos();
        ImGui::Dummy({m_w, m_h});
    }
    [[nodiscard]] float w() const { return m_w; }
    void setW(float w) { m_w = w; }
    [[nodiscard]] float h() const { return m_h; }
    void setH(float h) { m_h = h; }

    ImVec2 min{};

private:
    float m_w = 100.0f;
    float m_h = 40.0f;
};

class RectOfTest : public ::testing::Test {
protected:
    RectOfTest() : m_h{{.builtins = true}} {}
    void SetUp() override {
        m_h.registerType<Box>("Box");
        luaui::clearErrors();
    }
    void TearDown() override { EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front(); }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format("assert({0}, [[failed: {0}]])", condition)), "");
    }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    /// ui.rectOf(`target`) is the rect Box `name` was placed at (its corner, as the Box saw it, in dp) of w x h.
    void expectRect(std::string_view target, std::string_view name, float w, float h) {
        Box* box = m_h.instance<Box>(name);
        ASSERT_NE(box, nullptr);
        const ImVec2 origin = ImGui::GetMainViewport()->Pos;
        const float scale = dpiScale();
        check(std::format("(function() local r = ui.rectOf({}); return r and math.abs(r.x - {}) < 0.01 and "
                          "math.abs(r.y - {}) < 0.01 and math.abs(r.width - {}) < 0.01 and "
                          "math.abs(r.height - {}) < 0.01 end)()",
                          target, (box->min.x - origin.x) / scale, (box->min.y - origin.y) / scale, w / scale,
                          h / scale));
    }

    test::HeadlessFrame m_h;
};

TEST_F(RectOfTest, ElementsByIdAndByTable) {
    run(R"(root = Column { Box { id = "first", w = 100, h = 40 }, Box { id = "second", w = 50, h = 20 } })");
    frames(2);
    expectRect("'first'", "first", 100, 40);
    expectRect("'second'", "second", 50, 20);
    expectRect("second", "second", 50, 20); // the element itself, a free name
    check("ui.rectOf('second').y > ui.rectOf('first').y + 39");
}

TEST_F(RectOfTest, NilBeforeTheFirstFrameAndForUnknownTargets) {
    run(R"(root = Column { Box { id = "box" } })");
    check("ui.rectOf('box') == nil");
    frames();
    check("ui.rectOf('box') ~= nil");
    check("ui.rectOf('nothing') == nil");
    check("ui.rectOf(42) == nil");
    check("ui.rectOf({}) == nil"); // a table that isn't an element
}

TEST_F(RectOfTest, NilOnceNoLongerRendered) {
    run(R"(
        s = state { shown = true }
        root = Column { If { condition = function() return s.shown end, Box { id = "box" } } }
    )");
    frames(2);
    check("ui.rectOf('box') ~= nil");
    run("s.shown = false");
    frames(2);
    check("ui.rectOf('box') == nil");
    run("s.shown = true");
    frames(2);
    check("ui.rectOf('box') ~= nil");
}

TEST_F(RectOfTest, FollowsTheLayout) {
    run(R"(
        s = state { h = 40 }
        root = Column { Box { id = "top", h = bind(s, "h") }, Box { id = "below" } }
    )");
    frames(2);
    run("y0 = ui.rectOf('below').y");
    run("s.h = 100");
    frames(2);
    check("math.abs(ui.rectOf('below').y - (y0 + 60 / native.dpiScale())) < 0.01");
}

TEST_F(RectOfTest, ScopedElementsByTable) {
    run(R"(
        local Card = component(function(props, ids)
            local c = Column { Box { id = "inner", w = 30, h = 10 } }
            cardIds = ids
            return c
        end)
        root = Column { Card {} }
    )");
    frames(2);
    check("ui.rectOf('inner') == nil"); // not an app-level id
    check("cardIds.inner ~= nil and ui.rectOf(cardIds.inner).width == 30 / native.dpiScale()");
}

TEST_F(RectOfTest, InsideAFrameIsTheLastFrame) {
    run(R"(
        root = Column { Box { id = "box" } }
        seen = {}
        ui.onFrame(function() seen[#seen + 1] = ui.rectOf("box") ~= nil end)
    )");
    frames(3);
    // The first frame's callback runs before anything rendered; the later ones see the frame before.
    check("seen[1] == false and seen[2] == true and seen[3] == true");
}

} // namespace
