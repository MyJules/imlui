// ui.rectOf(target): where an element was laid out on the last frame rendered, in dp from the window's top-left, or
// nil when it wasn't rendered on it. The renderer keeps each visual element's corner next to its size in the layout
// cache (layout::recordElement), and native.elementRect finds it there. A non-visual element that shows a window of its
// own (a Dialog, a ModalNavigationDrawer, the snackbar) records where it showed (Frame::recordRect), and the snackbar
// its buttons as named parts (rectOf(snackbar, "action")), under both designs. Renders headless ImGui frames
// (tests/support/headless_frame.cppm).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.theme.dpi;
import imlui.theme.theme;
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

// The overlays: not laid out, so they had no rect (UI tests found them only with `hidden = true` and couldn't click a
// snackbar's action); they record where they show, while they show.
class OverlayRectTest : public RectOfTest, public ::testing::WithParamInterface<const char*> {
protected:
    void SetUp() override {
        RectOfTest::SetUp();
        run(std::format(R"(theme {{ design = "{}" }})", GetParam()));
        ASSERT_TRUE(applyPendingTheme());
    }
    ~OverlayRectTest() override {
        setTheme(Theme{});
        applyPendingTheme();
    }
    /// `inner` (a Lua expression for a rect) lies inside `outer`.
    void expectInside(std::string_view inner, std::string_view outer) {
        check(std::format("(function() local a, b = {}, {}; return a and b and a.x >= b.x - 0.01 and a.y >= b.y - 0.01 "
                          "and a.x + a.width <= b.x + b.width + 0.01 and a.y + a.height <= b.y + b.height + 0.01 "
                          "and a.width > 0 and a.height > 0 end)()",
                          inner, outer));
    }
};

TEST_P(OverlayRectTest, ASnackbarAndItsButtons) {
    run(R"(
        acted = 0
        snack = Snackbar { text = "Deleted", actionText = "Undo", closable = true, shownAt = -1,
                           onAction = function() acted = acted + 1 end }
        root = Column { Box { id = "box" }, snack }
    )");
    frames(2);
    check("ui.rectOf(snack) == nil and ui.rectOf(snack, 'action') == nil"); // not shown
    run("snack.shownAt = ui.time()");
    frames(30); // slid in
    check("ui.rectOf(snack) ~= nil");
    // At the bottom of the 800 x 600 display, centered.
    check("(function() local r = ui.rectOf(snack); local w, h = window.width, window.height; "
          "return r.y + r.height <= h and r.y > h / 2 and math.abs(r.x + r.width / 2 - w / 2) < 1 end)()");
    expectInside("ui.rectOf(snack, 'action')", "ui.rectOf(snack)");
    expectInside("ui.rectOf(snack, 'close')", "ui.rectOf(snack)");
    check("ui.rectOf(snack, 'nothing') == nil");
    check("ui.rectOf(snack, 'action').x + ui.rectOf(snack, 'action').width <= ui.rectOf(snack, 'close').x + 0.01");
    // The action's rect is where a click acts (hit testing, not a call of onAction).
    run(R"(
        local r, s = ui.rectOf(snack, "action"), native.dpiScale()
        cx, cy = (r.x + r.width / 2) * s, (r.y + r.height / 2) * s
    )");
    run("native.injectMouse(cx, cy)");
    frames();
    run("native.injectMouse(cx, cy, true)");
    frames();
    run("native.injectMouse(cx, cy, false)");
    frames();
    check("acted == 1");
    EXPECT_NE(m_h.run("native.elementRect(snack, 42)").find("the part must be a string"), std::string::npos);
}

TEST_P(OverlayRectTest, ADialogWhileOpen) {
    run(R"(
        s = state { open = false }
        root = Column {
            Box { id = "box" },
            Dialog { id = "dlg", title = "Delete?", open = bind(s, "open"), Box { id = "content", w = 200, h = 30 },
                     actions = { Button { id = "ok", "OK" } } },
        }
    )");
    frames(2);
    check("ui.rectOf('dlg') == nil");
    run("s.open = true");
    frames(3);
    expectInside("ui.rectOf('content')", "ui.rectOf('dlg')");
    expectInside("ui.rectOf('ok')", "ui.rectOf('dlg')");
    run("s.open = false");
    frames(30); // closed (and any exit played)
    check("ui.rectOf('dlg') == nil");
}

// An element has a rect once it is where it shows, not on the frame it is only measured (a popup's first frame, which
// ImGui hides; an action rendered unseen until its width is known): a click at the first rect ui.rectOf gives hits it.
TEST_P(OverlayRectTest, ADialogsActionIsClickedWhereItsFirstRectIs) {
    run(R"(
        s = state { open = false }
        clicked = 0
        root = Column {
            Box { id = "box" },
            Dialog { id = "dlg", title = "Replace the file?", open = bind(s, "open"),
                     Text { "A file with this name is already there." },
                     actions = { Button { id = "no", "Cancel" },
                                 Button { id = "yes", "Replace", onClicked = function() clicked = clicked + 1 end } } },
        }
    )");
    frames(2);
    run("s.open = true");
    bool found = false;
    for (int i = 0; i < 10 && !found; ++i) {
        frames(1);
        found = m_h.run("assert(ui.rectOf('yes'))").empty();
    }
    ASSERT_TRUE(found);
    const std::string at = std::format("(function() local r = ui.rectOf('yes'); return (r.x + r.width / 2) * {0}, "
                                       "(r.y + r.height / 2) * {0} end)()",
                                       dpiScale());
    run(std::format("px, py = {}", at));
    run("native.injectMouse(px, py)");
    frames(1);
    run("native.injectMouse(px, py, true)");
    frames(1);
    run("native.injectMouse(px, py, false)");
    frames(2);
    check("clicked == 1");
}

TEST_P(OverlayRectTest, AModalDrawerWhileOpen) {
    run(R"(
        s = state { open = false }
        root = Column {
            Box { id = "box" },
            ModalNavigationDrawer { id = "drawer", open = bind(s, "open"), Box { id = "item", w = 100, h = 30 } },
        }
    )");
    frames(2);
    check("ui.rectOf('drawer') == nil");
    run("s.open = true");
    frames(40); // slid in
    expectInside("ui.rectOf('item')", "ui.rectOf('drawer')");
    check("ui.rectOf('drawer').x < 1");
}

INSTANTIATE_TEST_SUITE_P(Designs, OverlayRectTest, ::testing::Values("material", "fluent"),
                         [](const ::testing::TestParamInfo<const char*>& info) { return std::string{info.param}; });
