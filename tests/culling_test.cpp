// Culling (imlui.ui.culling): stacks and Grid skip the children out of view and lay out only their cached sizes.
// Culled children don't run their bindings; positions and the content height are the same with culling on and off;
// scrolling brings culled children back in place on the first frame; a Timer, a Dialog, a focused TextField and
// nested ScrollViews keep working; scrolling a settled list asks for no frames; `cull = false` and ui.setCulling turn
// it off; a zoom measures the culled children again; old pins are dropped. Renders headless ImGui frames
// (tests/support/headless_frame.cppm).
#include <gtest/gtest.h>

import std;

import lua;
import imgui;
import imlui.lua.errors;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.test.headless_frame;
import imlui.theme.dpi;
import imlui.ui.culling;
import imlui.runtime.frame_request;
import imlui.ui.renderer;

using namespace imlui;

namespace {

/// A w x h box that records where it rendered and how often. `scaled`: h is dp, so its height follows the zoom.
class Box final : public Element {
public:
    static void declare(TypeBuilder<Box>& type) {
        type.property("w", &Box::w, &Box::setW)
            .property("h", &Box::h, &Box::setH)
            .property("scaled", &Box::scaled, &Box::setScaled);
    }
    void render(Frame& frame) override {
        m_pos = ImGui::GetCursorScreenPos();
        ++m_renders;
        ImGui::Dummy({m_w, m_scaled ? frame.dp(m_h) : m_h});
    }
    [[nodiscard]] bool scaled() const { return m_scaled; }
    void setScaled(bool scaled) { m_scaled = scaled; }
    [[nodiscard]] float w() const { return m_w; }
    void setW(float w) { m_w = w; }
    [[nodiscard]] float h() const { return m_h; }
    void setH(float h) { m_h = h; }
    [[nodiscard]] ImVec2 pos() const { return m_pos; }
    [[nodiscard]] int renders() const { return m_renders; }

private:
    float m_w = 10.0f;
    float m_h = 10.0f;
    bool m_scaled = false;
    ImVec2 m_pos{-1.0f, -1.0f};
    int m_renders = 0;
};

/// Scrolls the window it renders in to `y` (ImGui applies it on the next frame) when `y` >= 0. Non-visual, so it
/// renders wherever it is (and is never culled).
class Scroller final : public Element {
public:
    static void declare(TypeBuilder<Scroller>& type) { type.property("y", &Scroller::y, &Scroller::setY).nonVisual(); }
    void render(Frame&) override {
        if (m_y >= 0.0f) ImGui::SetScrollY(m_y);
        m_maxY = ImGui::GetScrollMaxY();
        m_scrollY = ImGui::GetScrollY();
        m_top = ImGui::GetWindowPos().y;
        m_bottom = m_top + ImGui::GetWindowSize().y;
    }
    [[nodiscard]] float y() const { return m_y; }
    void setY(float y) { m_y = y; }
    [[nodiscard]] float maxY() const { return m_maxY; }
    [[nodiscard]] float scrollY() const { return m_scrollY; }
    /// The screen y of the window it renders in (its view), top and bottom.
    [[nodiscard]] float top() const { return m_top; }
    [[nodiscard]] float bottom() const { return m_bottom; }

private:
    float m_y = -1.0f;
    float m_maxY = 0.0f;
    float m_scrollY = 0.0f;
    float m_top = 0.0f;
    float m_bottom = 0.0f;
};

/// A tree of every stack kind around boxes of mixed heights, 400 dp tall: `n` items in a ScrollView, each a Column,
/// Card, Row or Grid of boxes. `reads` counts the evaluations of the boxes' `h` bindings.
constexpr const char* mixedTree = R"(
    reads = 0
    scroll = state { y = -1 }
    local function h(i) return function() reads = reads + 1; return 12 + (i % 5) * 7 end end
    local function item(i)
        local k = i % 4
        if k == 0 then return Column { spacing = 3, named("b" .. i, Box { h = h(i) }), Box { h = 9 } } end
        if k == 1 then return Card { padding = 6, named("b" .. i, Box { h = h(i), w = 40 }) } end
        if k == 2 then return Row { named("b" .. i, Box { h = h(i) }), Box { h = 30 } } end
        return Grid { columns = 3, named("b" .. i, Box { h = h(i) }), Box { h = 5 }, Box { h = 25 }, Box { h = 8 } }
    end
    root = Column {
        Box { id = "top", h = 20 },
        ScrollView { id = "sv", height = 400, spacing = 5, align = "center",
            Scroller { id = "scroller", y = function() return scroll.y end },
            Repeater { model = N, delegate = function(i) return item(i) end } },
    })";

/// A Grid of `N` boxes of mixed heights, 4 columns, one hidden (its cell stays empty), and a Timer among them, in a
/// ScrollView 400 dp tall.
constexpr const char* gridTree = R"(
    reads = 0
    scroll = state { y = -1 }
    local function h(i) return function() reads = reads + 1; return 12 + (i * 13 % 9) * 5 end end
    root = ScrollView { id = "sv", height = 400,
        Scroller { id = "scroller", y = function() return scroll.y end },
        Grid { columns = 4, spacing = 6,
            Timer { interval = 1000 },
            Repeater { model = N, delegate = function(i)
                return named("b" .. i, Box { h = h(i), visible = i ~= 7 }) end } } })";

struct Snapshot {
    std::vector<ImVec2> positions; ///< of the boxes b1..bN that rendered on the last frame (-1, -1: not rendered)
    std::vector<bool> rendered;    ///< whether each rendered on the last frame (a position above the view is < 0 too)
    std::vector<float> heights;    ///< each box's `h`
    float maxScroll = 0.0f;
    float top = 0.0f; ///< the scroller's view (Scroller::top, bottom)
    float bottom = 0.0f;
};

/// Each shot taken with culling on (`on`) shows what the same shot with it off (`off`) does: the same scroll range,
/// no box rendered that doesn't render with culling off, each one rendered at the position it has with culling off,
/// and every box in view with culling off rendered (none skipped by mistake).
void expectSameShots(const std::vector<Snapshot>& on, const std::vector<Snapshot>& off) {
    ASSERT_EQ(on.size(), off.size());
    for (std::size_t s = 0; s < on.size(); ++s) {
        EXPECT_FLOAT_EQ(on[s].maxScroll, off[s].maxScroll) << "shot " << s;
        ASSERT_EQ(on[s].positions.size(), off[s].positions.size());
        for (std::size_t i = 0; i < on[s].positions.size(); ++i) {
            const ImVec2 a = on[s].positions[i], b = off[s].positions[i];
            if (on[s].rendered[i]) {
                EXPECT_TRUE(off[s].rendered[i]) << "shot " << s << " b" << i + 1 << " rendered only with culling on";
                EXPECT_FLOAT_EQ(a.x, b.x) << "shot " << s << " b" << i + 1;
                EXPECT_FLOAT_EQ(a.y, b.y) << "shot " << s << " b" << i + 1;
            }
            // In view (a pixel inside it, not touching its edges) with culling off: rendered with it on.
            const bool inView = off[s].rendered[i] && b.y + off[s].heights[i] > off[s].top + 1.0f &&
                                b.y < off[s].bottom - 1.0f;
            if (inView) EXPECT_TRUE(on[s].rendered[i]) << "shot " << s << " b" << i + 1 << " in view but culled";
        }
    }
}

class CullingTest : public ::testing::Test {
protected:
    void SetUp() override { start(); }
    void TearDown() override { setZoom(1.0f); }
    void start() {
        m_h.emplace(test::HeadlessFrame::Options{.builtins = true});
        m_h->registerType<Box>("Box");
        m_h->registerType<Scroller>("Scroller");
        // Delegates have id scopes of their own: name their boxes in the environment instead (box(name)).
        run("function named(name, e) _ENV[name] = e; return e end");
    }
    void run(std::string_view code) { ASSERT_EQ(m_h->run(code), ""); }
    Box& box(std::string_view name) {
        Box* b = m_h->instance<Box>(name);
        EXPECT_NE(b, nullptr) << name;
        static Box none;
        return b ? *b : none;
    }
    /// The number held by the free name `name` in the script environment.
    int readNumber(std::string_view name) {
        EXPECT_EQ(m_h->run("rawset(_G, '__number', " + std::string{name} + ")"), "");
        lua::State* s = m_h->state();
        lua::getglobal(s, "__number");
        const int n = lua::isnumber(s, -1) ? static_cast<int>(lua::tonumber(s, -1)) : -1;
        lua::pop(s);
        return n;
    }
    /// Renders `frames` frames scrolled to `y` (applied on the first) and returns where the boxes were on the last.
    Snapshot snapshot(int n, float y, int frames) {
        std::vector<int> before(static_cast<std::size_t>(n) + 1);
        run("scroll.y = " + std::to_string(y));
        for (int f = 0; f < frames; ++f) {
            for (int i = 1; i <= n; ++i)
                before[static_cast<std::size_t>(i)] = box("b" + std::to_string(i)).renders();
            m_h->renderFrame("root");
            run("scroll.y = -1");
        }
        Snapshot s;
        for (int i = 1; i <= n; ++i) {
            Box& b = box("b" + std::to_string(i));
            const bool rendered = b.renders() > before[static_cast<std::size_t>(i)];
            s.positions.push_back(rendered ? b.pos() : ImVec2{-1.0f, -1.0f});
            s.rendered.push_back(rendered);
            s.heights.push_back(b.h());
        }
        const Scroller* scroller = m_h->instance<Scroller>("scroller");
        s.maxScroll = scroller->maxY();
        s.top = scroller->top();
        s.bottom = scroller->bottom();
        return s;
    }

    std::optional<test::HeadlessFrame> m_h;
};

constexpr int count = 120;

} // namespace

TEST_F(CullingTest, CulledChildrenDontRunTheirBindings) {
    run(std::string{"N = 200\n"} + mixedTree);
    m_h->renderFrames("root", 4);
    const int all = readNumber("reads");
    run("reads = 0");
    m_h->renderFrame("root");
    const int visible = readNumber("reads");
    EXPECT_GT(visible, 0);
    EXPECT_LT(visible, 60) << all; // a ScrollView 400 dp tall shows a few dozen of the 200 items
    const int far = box("b150").renders();
    m_h->renderFrames("root", 3);
    EXPECT_EQ(box("b150").renders(), far); // out of view: not rendered
    EXPECT_TRUE(luaui::errors().empty());
}

// Positions and the content height are the same with culling on and off, at the top, after scrolling (on the very
// first frame the culled children come back) and after scrolling back.
TEST_F(CullingTest, PositionsAndContentHeightAreTheSameOnAndOff) {
    for (const char* tree : {mixedTree, gridTree}) {
        const auto sequence = [&](bool culling) {
            start();
            run(std::string{"N = "} + std::to_string(count) + "\n" + tree);
            if (!culling) run("ui.setCulling(false)");
            m_h->renderFrame("root"); // builds the delegates
            std::vector<Snapshot> shots;
            shots.push_back(snapshot(count, -1.0f, 4));
            shots.push_back(snapshot(count, 1500.0f, 2)); // the scroll applies on the 2nd frame: its first in view
            shots.push_back(snapshot(count, 1e6f, 2));    // the bottom
            shots.push_back(snapshot(count, 700.0f, 2));
            shots.push_back(snapshot(count, 0.0f, 2));
            return shots;
        };
        const std::vector<Snapshot> on = sequence(true);
        const std::vector<Snapshot> off = sequence(false);
        ASSERT_EQ(on.size(), off.size());
        for (std::size_t s = 0; s < on.size(); ++s) {
            EXPECT_FLOAT_EQ(on[s].maxScroll, off[s].maxScroll) << s;
            int seen = 0;
            for (std::size_t i = 0; i < on[s].positions.size(); ++i) {
                const ImVec2 a = on[s].positions[i];
                // Culled. (Without culling, a box in a Card out of view doesn't render either: ImGui clips the card's
                // window.)
                if (a.y < 0.0f || off[s].positions[i].y < 0.0f) continue;
                ++seen;
                EXPECT_FLOAT_EQ(a.x, off[s].positions[i].x) << "shot " << s << " b" << i + 1;
                EXPECT_FLOAT_EQ(a.y, off[s].positions[i].y) << "shot " << s << " b" << i + 1;
            }
            EXPECT_GT(seen, 5) << s;
            int culled = 0;
            for (const ImVec2 a : on[s].positions)
                culled += a.y < 0.0f ? 1 : 0;
            EXPECT_GT(culled, count / 2) << s;
        }
        EXPECT_GT(on[2].maxScroll, 1000.0f);
        EXPECT_TRUE(luaui::errors().empty());
    }
}

TEST_F(CullingTest, ATimerOutOfViewStillFires) {
    run(R"(
        fired = 0
        root = ScrollView { height = 200,
            Repeater { model = 100, delegate = function(i) return Box { h = 30 } end },
            Column { Box { id = "last" }, Timer { interval = 50, ["repeat"] = true,
                                                  onTriggered = function() fired = fired + 1 end } } })");
    m_h->renderFrames("root", 4);
    const int renders = box("last").renders();
    m_h->renderFrames("root", 30);             // half a second
    EXPECT_EQ(box("last").renders(), renders); // its column is culled
    EXPECT_GE(readNumber("fired"), 5);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(CullingTest, ADialogDeclaredOutOfViewStillOpens) {
    run(R"(
        s = state { open = false }
        root = ScrollView { height = 200,
            Repeater { model = 100, delegate = function(i) return Box { h = 30 } end },
            Column { Box { id = "last" },
                     Dialog { open = bind(s, "open"), title = "T", Box { id = "inDialog" } } } })");
    m_h->renderFrames("root", 4);
    EXPECT_EQ(box("inDialog").renders(), 0);
    run("s.open = true");
    m_h->renderFrames("root", 3);
    EXPECT_GT(box("inDialog").renders(), 0);
    EXPECT_TRUE(luaui::errors().empty());
}

// A page longer than Renderer::convergeRenders: on its first frame, the children below the view that were never
// measured are laid out at an estimate instead of rendering, except one whose subtree holds a non-visual element (a
// Dialog), which renders, so the Dialog opens right away, in a stack and in a Grid cell alike.
TEST_F(CullingTest, AFirstFrameEstimatesWhatIsBelowTheViewButRendersADialogInIt) {
    for (const char* layout : {"Column", "Grid"}) {
        start();
        run(std::string{"Layout = "} + layout + R"(
            s = state { open = false }
            renders = 0
            root = ScrollView { height = 200,
                Layout { columns = 2,
                    Repeater { model = 1000, delegate = function(i)
                        return Box { h = function() renders = renders + 1; return 30 end } end },
                    Column { Box { id = "last" },
                             Dialog { open = bind(s, "open"), title = "T", Box { id = "inDialog" } } } } })");
        m_h->renderFrame("root");
        EXPECT_LT(readNumber("renders"), 500) << layout; // not every box of the 1000 on the first frame
        EXPECT_EQ(box("inDialog").renders(), 0) << layout;
        run("s.open = true");
        m_h->renderFrames("root", 2);
        EXPECT_GT(box("inDialog").renders(), 0) << layout;
        EXPECT_TRUE(luaui::errors().empty()) << layout;
    }
}

TEST_F(CullingTest, AFocusedTextFieldScrolledOutKeepsItsEdit) {
    run(R"(
        s = state { t = "" }
        scroll = state { y = -1 }
        root = ScrollView { height = 300,
            Scroller { id = "scroller", y = function() return scroll.y end },
            Column { TextField { id = "field", text = bind(s, "t"), width = 300 } },
            Repeater { model = 200, delegate = function(i) return Box { h = 30 } end } })");
    m_h->renderFrames("root", 4);
    // Click the field (its column is the window's first item).
    const float x = ImGui::GetStyle().WindowPadding.x + 150.0f;
    m_h->click("root", x, 40.0f, 2);
    ImGui::GetIO().AddInputCharacter('a');
    m_h->renderFrames("root", 2);
    ASSERT_EQ(m_h->run(R"(assert(s.t == "a", s.t))"), "");
    run("scroll.y = 3000");
    m_h->renderFrames("root", 3);
    run("scroll.y = -1");
    EXPECT_GT(m_h->instance<Scroller>("scroller")->scrollY(), 2000.0f); // the field is far out of view
    ImGui::GetIO().AddInputCharacter('b');
    m_h->renderFrames("root", 2);
    EXPECT_EQ(m_h->run(R"(assert(s.t == "ab", s.t))"), "");
    EXPECT_TRUE(ImGui::IsAnyItemActive());
    EXPECT_TRUE(luaui::errors().empty());
}

// A long page renders every child on its first frame only. On the next ones (where the ScrollView's scrollbar
// appears and the width its children get changes) the children below the view are laid out by their last sizes,
// except for up to Renderer::convergeRenders a frame that render so their sizes settle: the scroll range converges,
// over frames it asks for, to the one with culling off, and then the page asks for nothing.
TEST_F(CullingTest, ALongPageConvergesWithoutRenderingEveryChildAgain) {
    constexpr int n = 2000;
    const auto renderedOnNextFrame = [&] {
        std::vector<int> before(n + 1);
        for (int i = 1; i <= n; ++i)
            before[static_cast<std::size_t>(i)] = box("b" + std::to_string(i)).renders();
        m_h->renderFrame("root");
        int rendered = 0;
        for (int i = 1; i <= n; ++i)
            rendered += box("b" + std::to_string(i)).renders() > before[static_cast<std::size_t>(i)] ? 1 : 0;
        return rendered;
    };
    run(std::string{"N = "} + std::to_string(n) + "\n" + mixedTree);
    m_h->renderFrame("root");
    EXPECT_LT(renderedOnNextFrame(), Renderer::convergeRenders + 100); // not all n again
    int frames = 1;
    for (; frames < 100 && !std::isinf(secondsUntilFrame()); ++frames)
        m_h->renderFrame("root");
    EXPECT_GT(frames, 2);   // it converged over frames it asked for ...
    EXPECT_LT(frames, 100); // ... and then asks for nothing
    const float converged = m_h->instance<Scroller>("scroller")->maxY();

    start();
    run(std::string{"N = "} + std::to_string(n) + "\n" + mixedTree);
    run("ui.setCulling(false)");
    m_h->renderFrames("root", 6);
    EXPECT_FLOAT_EQ(converged, m_h->instance<Scroller>("scroller")->maxY());
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(CullingTest, ScrollingASettledListAsksForNoFrames) {
    run(std::string{"N = 300\n"} + mixedTree);
    m_h->renderFrames("root", 6);
    for (const int y : {500, 1500, 4000, 2500, 0}) {
        run("scroll.y = " + std::to_string(y));
        m_h->renderFrame("root");
        run("scroll.y = -1");
        m_h->renderFrame("root"); // the scroll applies here: culled children come into view
        m_h->renderFrame("root");
        EXPECT_TRUE(std::isinf(secondsUntilFrame())) << y;
    }
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(CullingTest, NestedScrollViews) {
    const auto sequence = [&](bool culling) {
        start();
        run(R"(
            outer = state { y = -1 } inner = state { y = -1 }
            root = ScrollView { height = 400, spacing = 4,
                Scroller { y = function() return outer.y end },
                Repeater { model = 30, delegate = function(i) return named("o" .. i, Box { h = 20 + i % 3 }) end },
                ScrollView { id = "in", height = 150, spacing = 2,
                    Scroller { id = "innerScroller", y = function() return inner.y end },
                    Repeater { model = 60, delegate = function(i) return named("i" .. i, Box { h = 15 + i % 4 }) end } },
                Repeater { model = 30, delegate = function(i) return named("p" .. i, Box { h = 25 }) end } })");
        if (!culling) run("ui.setCulling(false)");
        std::vector<ImVec2> out;
        const auto shot = [&] {
            for (const char* prefix : {"o", "i", "p"})
                for (int i = 1; i <= 30; ++i) {
                    Box& b = box(std::string{prefix} + std::to_string(i));
                    out.push_back(b.pos());
                }
            out.push_back({m_h->instance<Scroller>("innerScroller")->maxY(), 0.0f});
        };
        m_h->renderFrames("root", 4);
        run("outer.y = 500");
        m_h->renderFrames("root", 2);
        run("outer.y = -1 inner.y = 400");
        m_h->renderFrames("root", 2);
        run("inner.y = -1");
        shot();
        return out;
    };
    const std::vector<ImVec2> on = sequence(true);
    const std::vector<ImVec2> off = sequence(false);
    ASSERT_EQ(on.size(), off.size());
    // Every box rendered at some point; a culled one keeps the position it last rendered at. Those that rendered on
    // the last frame with culling on are the same.
    int same = 0;
    for (std::size_t i = 0; i < on.size(); ++i)
        if (on[i].x == off[i].x && on[i].y == off[i].y) ++same;
    EXPECT_FLOAT_EQ(on.back().x, off.back().x); // the inner content height
    EXPECT_GT(same, 10);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(CullingTest, CullFalseAndSetCullingRenderEveryChild) {
    run(R"(
        root = Column {
            ScrollView { height = 100, cull = false,
                Repeater { model = 50, delegate = function(i) return named("a" .. i, Box { h = 30 }) end } },
            ScrollView { height = 100,
                Repeater { model = 50, delegate = function(i) return named("b" .. i, Box { h = 30 }) end } } })");
    m_h->renderFrames("root", 4);
    const int a = box("a50").renders(), b = box("b50").renders();
    m_h->renderFrames("root", 2);
    EXPECT_EQ(box("a50").renders(), a + 2); // cull = false: rendered every frame
    EXPECT_EQ(box("b50").renders(), b);     // culled
    run("assert(ui.culling() == true) ui.setCulling(false) assert(ui.culling() == false)");
    m_h->renderFrames("root", 2);
    EXPECT_EQ(box("b50").renders(), b + 2);
    EXPECT_TRUE(luaui::errors().empty());
}

// The sizes culled children are laid out by are pixels: on a frame the DPI scale changed (a zoom, a monitor with
// another scale), nothing is culled, as on a resize, so the children above the view don't keep their old sizes (which
// had settled) and move what is in view. Positions and the content height are the same as with culling off.
TEST_F(CullingTest, AZoomMeasuresCulledChildrenAgain) {
    constexpr int n = 120;
    const std::string tree = std::string{"N = "} + std::to_string(n) + R"(
        scroll = state { y = -1 }
        root = ScrollView { id = "sv", height = 300, spacing = 0,
            Scroller { id = "scroller", y = function() return scroll.y end },
            Repeater { model = N, delegate = function(i)
                return named("b" .. i, Box { h = 10 + i % 3 * 5, scaled = true }) end } })";
    const auto sequence = [&](bool culling) {
        start();
        run(tree);
        if (!culling) run("ui.setCulling(false)");
        m_h->renderFrame("root");
        (void)snapshot(n, -1.0f, 4);
        (void)snapshot(n, 800.0f, 4); // the boxes above the view are culled, at their settled sizes
        setZoom(2.0f);
        Snapshot shot = snapshot(n, -1.0f, 4);
        setZoom(1.0f);
        return shot;
    };
    const Snapshot on = sequence(true);
    const Snapshot off = sequence(false);
    EXPECT_FLOAT_EQ(on.maxScroll, off.maxScroll);
    int seen = 0;
    for (std::size_t i = 0; i < on.positions.size(); ++i) {
        if (on.positions[i].y < 0.0f || off.positions[i].y < 0.0f) continue;
        ++seen;
        EXPECT_FLOAT_EQ(on.positions[i].y, off.positions[i].y) << "b" << i + 1;
    }
    EXPECT_GT(seen, 5);
    EXPECT_TRUE(luaui::errors().empty());
}

// A page made narrower: what is below the view, settled at the old width, is measured again instead of keeping the
// content as wide as it was (a horizontal scrollbar over nothing).
TEST_F(CullingTest, ANarrowerPageMeasuresWhatIsBelowTheViewAgain) {
    run(R"(
        s = state { w = 700 }
        root = Column { width = function() return s.w end,
            ScrollView { id = "sv", height = 200, spacing = 0,
                Repeater { model = 60, delegate = function(i)
                    return Column { Slider {}, Text { "row " .. i } } end } } })");
    m_h->renderFrames("root", 40); // every row settled at 700
    run("s.w = 300");
    m_h->renderFrames("root", 40);
    run("sv:scrollTo(5000, nil)");
    m_h->renderFrames("root", 4);
    run("x = sv.contentX or 0");
    EXPECT_EQ(readNumber("x"), 0);
    EXPECT_TRUE(luaui::errors().empty());
}

// Pins are remembered for the frame they are made on and the next; the older ones are dropped in sweeps that come
// when the pins have doubled since the last one, so many pins on every frame cost no walk over all of them each.
TEST_F(CullingTest, OldPinsAreDropped) {
    run("root = Column {}");
    m_h->renderFrame("root");
    constexpr ImGuiID perFrame = 3000;
    ImGuiID next = 1;
    for (int frame = 0; frame < 12; ++frame) {
        for (ImGuiID i = 0; i < perFrame; ++i)
            cull::pin(next++);
        EXPECT_TRUE(cull::pinned(next - 1));
        // At most the pins of this frame and the last, and as many again since the last sweep.
        EXPECT_LE(cull::pinCount(), 4 * perFrame) << frame;
        m_h->renderFrame("root");
    }
    EXPECT_TRUE(cull::pinned(next - 1));                 // pinned on the last frame
    EXPECT_FALSE(cull::pinned(next - 2 * perFrame - 1)); // two frames ago
}

// The memo of a container's children (Renderer::Culling) remembers them by position and table address, which Lua
// reuses once a table is collected (the DSL collects after drops): a new element at a dead one's address and
// position is another element, not the one remembered. Simulated deterministically: the culled table is emptied, loses
// its instance and takes a Dialog's contents, as a table reallocated at its address would. The Dialog isn't taken for
// the culled Box it replaced (visual, of the Box's key and size): it renders, and opens.
TEST_F(CullingTest, ANewElementAtARecycledTableAddressIsntTakenForTheDeadOne) {
    m_h.emplace(test::HeadlessFrame::Options{.builtins = true, .fullDebug = true});
    m_h->registerType<Box>("Box");
    run(R"(
        slot = Box { h = 30 }
        root = ScrollView { height = 200,
            Repeater { model = 100, delegate = function(i) return Box { h = 30 } end },
            slot })");
    m_h->renderFrames("root", 4); // `slot` is culled, at its settled size
    run(R"(
        local new = Dialog { open = true, title = "T", Box { id = "inDialog" } }
        debug.getregistry()["imlui.anchors"][slot] = nil
        for k in next, slot do rawset(slot, k, nil) end
        for k, v in next, new do if k ~= "__native" then rawset(slot, k, v) end end
        setmetatable(slot, getmetatable(new)))");
    m_h->renderFrames("root", 3);
    EXPECT_GT(box("inDialog").renders(), 0);
    EXPECT_TRUE(luaui::errors().empty());
}

// Whether a child's subtree holds a non-visual element is remembered with its memo entry; a child list that changed
// since (a Dialog added to a column below the view, never measured yet) is walked again, so the Dialog renders at
// once instead of the column being laid out at an estimate until it converges.
TEST_F(CullingTest, ADialogAddedBelowTheViewBeforeItWasMeasuredOpens) {
    for (const char* layout : {"Column", "Grid"}) {
        start();
        run(std::string{"Layout = "} + layout + R"(
            last = Column { Box { id = "last" } }
            root = ScrollView { height = 200,
                Layout { columns = 2,
                    Repeater { model = 1000, delegate = function(i) return Box { h = 30 } end },
                    last } })");
        m_h->renderFrame("root");
        run(R"(table.insert(last, Dialog { open = true, title = "T", Box { id = "inDialog" } }))");
        m_h->renderFrames("root", 2);
        EXPECT_GT(box("inDialog").renders(), 0) << layout;
        EXPECT_TRUE(luaui::errors().empty()) << layout;
    }
}

// What a script changes in a child out of view shows on the next frame, as with culling off: a child far below hidden
// and shown again (`visible` written, a `visible` binding, its own metatable whose __index answers `visible`), an inline
// container hidden and shown, a child removed below the view and one inserted above it; a height changed while culled
// shows once the child is back in view. The stack's walk keeps what it knows of each child across frames (its shape:
// element, inline, its metatable's class), but none of these. Then large jumps show exactly the children in view.
TEST_F(CullingTest, ChangesToChildrenOutOfViewShowOnTheNextFrame) {
    constexpr int n = 300;
    const std::string tree = std::string{"N = "} + std::to_string(n) + R"(
        scroll = state { y = -1 }
        hide = state { v = false }
        local kids = { height = 300, spacing = 2, Scroller { id = "scroller", y = function() return scroll.y end } }
        for i = 1, 150 do kids[#kids + 1] = named("b" .. i, Box { h = 10 + i % 4 * 5 }) end
        kids[#kids + 1] = named("mid", Repeater { model = 20, delegate = function(i) return Box { h = 12 } end })
        for i = 151, N do
            kids[#kids + 1] = named("b" .. i, Box { h = 10 + i % 4 * 5,
                                                    visible = i == 270 and function() return not hide.v end or nil })
        end
        root = named("sv", ScrollView(kids)))";
    const auto sequence = [&](bool culling) {
        start();
        run(tree);
        if (!culling) run("ui.setCulling(false)");
        m_h->renderFrames("root", 40); // every size settled
        std::vector<Snapshot> shots;
        shots.push_back(snapshot(n, -1.0f, 2));
        const auto after = [&](std::string_view code) {
            run(code);
            shots.push_back(snapshot(n, -1.0f, 1)); // the frame after the change
            shots.push_back(snapshot(n, -1.0f, 1)); // and its scroll range (the Scroller reads it as a frame starts)
        };
        after("b250.visible = false");
        after("b250.visible = true");
        after("setmetatable(b260, { __index = { visible = false } })"); // the same table and instance
        after("hide.v = true");                                         // b270's binding
        after("mid.visible = false");
        after("mid.visible = true");
        after("for k, v in ipairs(sv) do if v == b280 then table.remove(sv, k) break end end");
        shots.push_back(snapshot(n, 2000.0f, 2)); // the middle
        after("table.insert(sv, 3, Box { h = 50 })"); // above the view, never measured: renders
        run("b230.h = 60");                           // culled: not synced until it is back in view
        (void)snapshot(n, 4650.0f, 2);                // b230 in view: its new height (the range follows a frame later)
        shots.push_back(snapshot(n, -1.0f, 1));
        shots.push_back(snapshot(n, -1.0f, 1));
        for (const float y : {1e6f, 20.0f, 3000.0f, 5200.0f, 0.0f})
            shots.push_back(snapshot(n, y, 2));
        return shots;
    };
    const std::vector<Snapshot> on = sequence(true);
    EXPECT_TRUE(luaui::errors().empty());
    const std::vector<Snapshot> off = sequence(false);
    expectSameShots(on, off);
    EXPECT_FALSE(on.front().rendered[249]); // b250 was culled at the top
    EXPECT_TRUE(luaui::errors().empty());
}

// A long list scrolled by jumps of thousands of pixels, up and down: every child in view renders where it would with
// culling off, and the scroll range is the same.
TEST_F(CullingTest, LargeJumpsShowExactlyTheChildrenInView) {
    constexpr int n = 1000;
    const std::string tree = std::string{"N = "} + std::to_string(n) + R"(
        scroll = state { y = -1 }
        root = ScrollView { height = 300, spacing = 0,
            Scroller { id = "scroller", y = function() return scroll.y end },
            Repeater { model = N, delegate = function(i) return named("b" .. i, Box { h = 8 + i * 7 % 23 }) end } })";
    const auto sequence = [&](bool culling) {
        start();
        run(tree);
        if (!culling) run("ui.setCulling(false)");
        m_h->renderFrames("root", 40); // every size settled
        std::vector<Snapshot> shots;
        for (const float y : {9000.0f, 1500.0f, 1e6f, 20.0f, 12000.0f, 4000.0f, 16000.0f, 0.0f})
            shots.push_back(snapshot(n, y, 2));
        return shots;
    };
    const std::vector<Snapshot> on = sequence(true);
    const std::vector<Snapshot> off = sequence(false);
    expectSameShots(on, off);
    int culled = 0;
    for (const bool r : on[0].rendered)
        culled += r ? 0 : 1;
    EXPECT_GT(culled, n / 2);
    EXPECT_TRUE(luaui::errors().empty());
}

// A Shortcut in the middle of a long page, thousands of pixels from the view: non-visual, it renders where it is
// whatever the children around it, which are culled, and its key fires from the top and the bottom of the page.
TEST_F(CullingTest, AShortcutAmongCulledChildrenFires) {
    run(R"(
        fired = 0
        scroll = state { y = -1 }
        root = ScrollView { height = 200,
            Scroller { id = "scroller", y = function() return scroll.y end },
            Repeater { model = 150, delegate = function(i) return named("b" .. i, Box { h = 30 }) end },
            Shortcut { "F6", onActivated = function() fired = fired + 1 end },
            Repeater { model = 150, delegate = function(i) return Box { h = 30 } end } })");
    m_h->renderFrames("root", 4);
    const auto press = [&] {
        ImGui::GetIO().AddKeyEvent(ImGuiKey_F6, true);
        m_h->renderFrame("root");
        ImGui::GetIO().AddKeyEvent(ImGuiKey_F6, false);
        m_h->renderFrames("root", 2);
    };
    const int far = box("b140").renders();
    press();
    EXPECT_EQ(readNumber("fired"), 1);
    EXPECT_EQ(box("b140").renders(), far); // culled meanwhile
    run("scroll.y = 1e6");
    m_h->renderFrame("root");
    run("scroll.y = -1");
    m_h->renderFrames("root", 2);
    EXPECT_GT(m_h->instance<Scroller>("scroller")->scrollY(), 8000.0f);
    press();
    EXPECT_EQ(readNumber("fired"), 2);
    EXPECT_TRUE(luaui::errors().empty());
}

// A long page with an inline container (a Repeater) in the middle: focus() on a culled child brings it into view and
// gives it the keyboard focus; the arrow keys move the focus past the bottom of the view, which scrolls along.
TEST_F(CullingTest, FocusAndArrowKeysReachCulledChildren) {
    run(R"(
        pressed = ""
        rows = {}
        for i = 1, 200 do rows[i] = Button { "Row " .. i, onClicked = function() pressed = pressed .. i end } end
        local kids = { id = "view", height = 200 }
        for i = 1, 100 do kids[#kids + 1] = rows[i] end
        kids[#kids + 1] = Repeater { model = 50, delegate = function(i) return Box { h = 20 } end }
        for i = 101, 200 do kids[#kids + 1] = rows[i] end
        root = ScrollView(kids))");
    const auto press = [&](std::string_view key) {
        run(std::format(R"(ui.native.injectKey("{0}", true); ui.native.injectKey("{0}", false))", key));
        m_h->renderFrames("root", 4);
    };
    const auto inView = [&](int row) {
        EXPECT_EQ(m_h->run(std::format(R"(
            local r, v = rectOf(rows[{0}]), rectOf(view)
            assert(r and r.y >= v.y and r.y + r.height <= v.y + v.height, "row {0}: " .. tostring(r and r.y)))",
                                       row)),
                  "");
    };
    m_h->renderFrames("root", 4);
    run(R"(assert(not rectOf(rows[150])); rows[150]:focus())"); // culled, after the Repeater
    m_h->renderFrames("root", 8);
    inView(150);
    press("Enter");
    run(R"(assert(pressed == "150", pressed); pressed = "")");

    run("rows[1]:focus()");
    m_h->renderFrames("root", 8);
    for (int i = 0; i < 12; ++i)
        press("Down"); // row 13: below the first view
    inView(13);
    run("assert(not rectOf(rows[1]))"); // scrolled away, culled
    press("Enter");
    run(R"(assert(pressed == "13", pressed))");
    EXPECT_TRUE(luaui::errors().empty());
}
