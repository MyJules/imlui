// Box: children layered over each other, each placed by its `anchor` and margins. Positions are measured with a probe
// element that records where it was placed; later layers render in child windows of their own, so the tests also
// check that a layer is clicked before what is under it (a Card included) and that a layer's size reaches the layout
// cache under the key the box reads (its placement settles). Renders headless ImGui frames
// (tests/support/headless_frame.cppm).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.test.headless_frame;
import imlui.test.last_item_probe;
import imlui.runtime.frame_request;
import imlui.runtime.layout_cache;

using namespace imlui;

namespace {

/// A w x h item that records where it was placed. With `intrinsic = true` it reports its size before rendering.
class Probe final : public Element {
public:
    static void declare(TypeBuilder<Probe>& type) {
        type.property("w", &Probe::w, &Probe::setW)
            .property("h", &Probe::h, &Probe::setH)
            .property("intrinsic", &Probe::intrinsic, &Probe::setIntrinsic);
    }
    std::optional<ImVec2> intrinsicSize(const Frame&, float) override {
        if (!m_intrinsic) return std::nullopt;
        return ImVec2{m_w, m_h};
    }
    void render(Frame&) override {
        m_pos = ImGui::GetCursorScreenPos();
        ImGui::Dummy({m_w, m_h});
    }
    [[nodiscard]] float w() const { return m_w; }
    void setW(float w) { m_w = w; }
    [[nodiscard]] float h() const { return m_h; }
    void setH(float h) { m_h = h; }
    [[nodiscard]] bool intrinsic() const { return m_intrinsic; }
    void setIntrinsic(bool intrinsic) { m_intrinsic = intrinsic; }
    [[nodiscard]] ImVec2 pos() const { return m_pos; }

private:
    float m_w = 10.0f;
    float m_h = 10.0f;
    bool m_intrinsic = false;
    ImVec2 m_pos{-1.0f, -1.0f};
};

/// Fills the width, and the height with `height = "fill"`; records what it was given.
class Filler final : public Element {
public:
    static void declare(TypeBuilder<Filler>& type) { type.fillsWidth(); }
    void render(Frame& frame) override {
        m_size = {frame.resolvedWidth(0.0f), frame.resolvedHeight(1.0f)};
        ImGui::Dummy(m_size);
    }
    [[nodiscard]] ImVec2 size() const { return m_size; }

private:
    ImVec2 m_size;
};

class BoxTest : public ::testing::Test {
protected:
    void SetUp() override {
        m_h.registerType<Probe>("Probe");
        m_h.registerType<Filler>("Filler");
        m_h.registerType<test::LastItemProbe>("Last");
        luaui::clearErrors();
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    Probe& probe(std::string_view name) {
        Probe* p = m_h.instance<Probe>(name);
        EXPECT_NE(p, nullptr) << name;
        static Probe none;
        return p ? *p : none;
    }
    [[nodiscard]] ImVec2 lastSize(std::string_view name) {
        test::LastItemProbe* p = m_h.instance<test::LastItemProbe>(name);
        EXPECT_NE(p, nullptr) << name;
        return p ? p->size() : ImVec2{};
    }
    [[nodiscard]] ImVec2 lastMin(std::string_view name) {
        test::LastItemProbe* p = m_h.instance<test::LastItemProbe>(name);
        EXPECT_NE(p, nullptr) << name;
        return p ? p->min() : ImVec2{};
    }
    /// On-demand rendering, like the Engine: a first frame, then frames while one is due now (requested), at most `limit`.
    /// Returns how many it rendered.
    int renderWhileRequested(std::string_view root, int limit = 30) {
        m_h.renderFrame(root); // the first frame, which nothing requested
        int n = 1;
        for (; n < limit && secondsUntilFrame() == 0.0; ++n)
            m_h.renderFrame(root);
        return n;
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

TEST_F(BoxTest, EachAnchorPlacesItsChildInTheBox) {
    // Nine children, one per anchor, in a 300 x 200 box: the corners, the edges' middles and the center.
    run(R"(
        local function p(id, anchor) return Probe { id = id, w = 40, h = 20, intrinsic = true, anchor = anchor } end
        root = Last { id = "box", Box { width = 300, height = 200,
            p("tl", "topLeft"), p("t", "top"), p("topr", "topRight"),
            p("l", "left"), p("c", "center"), p("r", "right"),
            p("bl", "bottomLeft"), p("b", "bottom"), p("br", "bottomRight") } })");
    renderWhileRequested("root");
    const ImVec2 o = lastMin("box");
    EXPECT_FLOAT_EQ(lastSize("box").x, 300.0f);
    EXPECT_FLOAT_EQ(lastSize("box").y, 200.0f);
    const auto at = [&](const char* id, float x, float y) {
        EXPECT_FLOAT_EQ(probe(id).pos().x - o.x, x) << id;
        EXPECT_FLOAT_EQ(probe(id).pos().y - o.y, y) << id;
    };
    at("tl", 0, 0);
    at("t", 130, 0);
    at("topr", 260, 0);
    at("l", 0, 90);
    at("c", 130, 90);
    at("r", 260, 90);
    at("bl", 0, 180);
    at("b", 130, 180);
    at("br", 260, 180);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

TEST_F(BoxTest, MarginsInsetTheAnchorAndASideOverridesMargin) {
    run(R"(
        root = Last { id = "box", Box { width = 300, height = 200,
            Probe { id = "tl", intrinsic = true, margin = 10 },
            Probe { id = "br", w = 40, h = 20, intrinsic = true, anchor = "bottomRight", margin = 10, marginRight = 30 },
            Probe { id = "c", w = 40, h = 20, intrinsic = true, anchor = "center", marginLeft = 100 } } })");
    renderWhileRequested("root");
    const ImVec2 o = lastMin("box");
    EXPECT_FLOAT_EQ(probe("tl").pos().x - o.x, 10.0f);
    EXPECT_FLOAT_EQ(probe("tl").pos().y - o.y, 10.0f);
    EXPECT_FLOAT_EQ(probe("br").pos().x - o.x, 300.0f - 30.0f - 40.0f);
    EXPECT_FLOAT_EQ(probe("br").pos().y - o.y, 200.0f - 10.0f - 20.0f);
    // Centered in what the left margin leaves: 100 + (200 - 40) / 2.
    EXPECT_FLOAT_EQ(probe("c").pos().x - o.x, 180.0f);
}

TEST_F(BoxTest, WithoutAHeightItIsTheTallestChildWithItsMargins) {
    run(R"(
        after = Probe { id = "after" }
        root = Column { spacing = 0,
            Last { id = "box", Box { width = 200,
                Probe { w = 50, h = 30, intrinsic = true },
                Probe { w = 50, h = 40, intrinsic = true, anchor = "bottom", marginTop = 15 } } },
            after })");
    renderWhileRequested("root");
    EXPECT_FLOAT_EQ(lastSize("box").y, 55.0f);
    EXPECT_FLOAT_EQ(probe("after").pos().y - lastMin("box").y, 55.0f); // what follows starts below it
}

// An infinite or absurd size is capped (sizeProp): ImGui casts positions to int, undefined for an infinite one (the
// clang-asan preset reports it).
TEST_F(BoxTest, AnInfiniteSizeIsCapped) {
    for (const char* size : {"math.huge", "1e300", "1e38"}) {
        SCOPED_TRACE(size);
        run(std::format("root = Column {{ Last {{ id = 'box', Box {{ width = {0}, height = {0}, Probe {{}} }} }}, Probe {{}} }}",
                        size));
        renderWhileRequested("root");
        EXPECT_FLOAT_EQ(lastSize("box").x, 1e7f);
        EXPECT_FLOAT_EQ(lastSize("box").y, 1e7f);
    }
}

TEST_F(BoxTest, AFillHeightTakesTheHeightLeftAndCentersInIt) {
    // The hello-world case: a box filling what is left of the window, a child in its center.
    run(R"(
        root = Column { spacing = 0, Probe { id = "top", w = 10, h = 100 },
            Last { id = "box", Box { height = "fill", Probe { id = "c", w = 80, h = 20, intrinsic = true, anchor = "center" } } } })");
    renderWhileRequested("root");
    const ImVec2 box = lastSize("box"), o = lastMin("box");
    EXPECT_GT(box.y, 100.0f);
    EXPECT_FLOAT_EQ(probe("c").pos().x - o.x, std::floor((box.x - 80.0f) * 0.5f));
    EXPECT_FLOAT_EQ(probe("c").pos().y - o.y, std::floor((box.y - 20.0f) * 0.5f));
}

TEST_F(BoxTest, AChildWithoutAnIntrinsicSizeSettlesOnTheLastFramesSize) {
    // Not intrinsic: its first frame renders unseen, then it is placed by last frame's size. A later layer (in its own
    // child window) records its size under the key the box reads, so placement settles and the frames stop.
    run(R"(
        root = Last { id = "box", Box { width = 300, height = 200,
            Probe { id = "under", w = 300, h = 200 },
            Probe { id = "c", w = 60, h = 40, anchor = "center" } } })");
    const int frames = renderWhileRequested("root");
    EXPECT_LT(frames, 30) << "the placement never settled";
    const ImVec2 o = lastMin("box");
    EXPECT_FLOAT_EQ(probe("c").pos().x - o.x, 120.0f);
    EXPECT_FLOAT_EQ(probe("c").pos().y - o.y, 80.0f);
}

TEST_F(BoxTest, ALaterLayerIsClickedBeforeTheCardUnderIt) {
    // The card is a child window: an inline item after it would draw (and be hovered) under it. The badge's layer
    // has its own child window, begun after the card's, so the click reaches the badge.
    run(R"(
        clicks = 0
        root = Last { id = "box", Box { width = 300, height = 160,
            Card { height = 160, Text "A card under the badge" },
            Button { id = "badge", "Badge", anchor = "topRight", margin = 8,
                     onClicked = function() clicks = clicks + 1 end } } })");
    renderWhileRequested("root");
    test::LastItemProbe* box = m_h.instance<test::LastItemProbe>("box");
    ASSERT_NE(box, nullptr);
    // A point inside the badge: 8 dp in from the box's top-right corner, a few pixels further in.
    const ImVec2 o = box->min();
    m_h.click("root", o.x + 300.0f - 8.0f - 10.0f, o.y + 8.0f + 10.0f, 2);
    EXPECT_EQ(m_h.run("assert(clicks == 1, 'clicks: ' .. clicks)"), "");
}

TEST_F(BoxTest, ItsIntrinsicSizeIsTheOneItRendersAt) {
    run(R"(
        root = Column { spacing = 0,
            Row { spacing = 0, Last { id = "box", Box { width = 120,
                Probe { w = 50, h = 30, intrinsic = true },
                Probe { w = 20, h = 45, intrinsic = true, anchor = "right", margin = 5 } } }, Probe { id = "after" } } })");
    m_h.renderFrame("root"); // one frame: the row places `after` by the box's intrinsic size, not a guess
    EXPECT_FLOAT_EQ(lastSize("box").x, 120.0f);
    EXPECT_FLOAT_EQ(lastSize("box").y, 55.0f);
    EXPECT_GE(probe("after").pos().x - lastMin("box").x, 120.0f);
}

TEST_F(BoxTest, AnUnknownAnchorIsReported) {
    run(R"(root = Box { width = 100, height = 50, Probe { anchor = "middle" } })");
    m_h.renderFrame("root");
    ASSERT_FALSE(luaui::errors().empty());
    EXPECT_NE(luaui::errors().front().find("unknown anchor 'middle'"), std::string::npos) << luaui::errors().front();
}

// An aligned Column without a width in a Box is placed by its widest child, and aligns its children in that width,
// not in the area from where it was placed to the box's right edge (a centered one landed far right of center). The
// same as a later layer, in its own child window.
TEST_F(BoxTest, AnAlignedColumnAlignsInItsWidestChild) {
    int n = 0;
    for (const bool layer : {false, true}) {
        for (const auto& [anchor, x] : {std::pair{"center", 170.0f}, {"topLeft", 0.0f}, {"bottomRight", 340.0f}}) {
            SCOPED_TRACE(std::format("{} {}", anchor, layer ? "layer" : "inline"));
            const std::string box = std::format("box{}", n++);
            run(std::format(R"(
                narrow = Probe {{ w = 20, h = 10, intrinsic = true }} wide = Probe {{ w = 60, h = 30, intrinsic = true }}
                root = Last {{ id = "{}", Box {{ width = 400, height = 200, {}
                    Column {{ anchor = "{}", align = "center", spacing = 0, narrow, wide }} }} }})",
                            box, layer ? "Probe { w = 400, h = 200, intrinsic = true }," : "", anchor));
            renderWhileRequested("root");
            const float o = lastMin(box).x;
            EXPECT_FLOAT_EQ(probe("wide").pos().x - o, x);
            EXPECT_FLOAT_EQ(probe("narrow").pos().x - o, x + 20.0f);
            EXPECT_FLOAT_EQ(lastSize(box).x, 400.0f);
        }
    }
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// A negative margin moves a child past the box's edge (a badge overhanging a card's corner), inline and as a later
// layer; the box keeps its own size, and what follows it its place.
TEST_F(BoxTest, ANegativeMarginOverhangsTheBox) {
    run(R"(
        root = Column { spacing = 0,
            Last { id = "box", Box { width = 300, height = 100,
                Probe { id = "tl", w = 40, h = 20, intrinsic = true, marginLeft = -6, marginTop = -4 },
                Card { width = 300, height = 100 },
                Probe { id = "topr", w = 40, h = 20, intrinsic = true, anchor = "topRight", margin = -6 },
                Probe { id = "br", w = 40, h = 20, intrinsic = true, anchor = "bottomRight", margin = -6 } } },
            Probe { id = "after" } })");
    renderWhileRequested("root");
    const ImVec2 o = lastMin("box");
    EXPECT_FLOAT_EQ(probe("tl").pos().x - o.x, -6.0f);
    EXPECT_FLOAT_EQ(probe("tl").pos().y - o.y, -4.0f);
    EXPECT_FLOAT_EQ(probe("topr").pos().x - o.x, 300.0f + 6.0f - 40.0f);
    EXPECT_FLOAT_EQ(probe("topr").pos().y - o.y, -6.0f);
    EXPECT_FLOAT_EQ(probe("br").pos().x - o.x, 300.0f + 6.0f - 40.0f);
    EXPECT_FLOAT_EQ(probe("br").pos().y - o.y, 100.0f + 6.0f - 20.0f);
    EXPECT_FLOAT_EQ(lastSize("box").x, 300.0f);
    EXPECT_FLOAT_EQ(lastSize("box").y, 100.0f);
    EXPECT_FLOAT_EQ(probe("after").pos().y - o.y, 100.0f);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// A later layer's window is rounded up to whole pixels, its place in the layout isn't: a box filled by a layer with a
// fractional size is as large as one without it. A layer larger than the box still counts in full.
TEST_F(BoxTest, ALayersRoundedWindowDoesntGrowTheBox) {
    run(R"(
        local function column(id, size)
            return Column { width = 200, spacing = 0,
                Last { id = id, Box { width = 100.5, height = 50.5,
                    Probe { w = 10, h = 10, intrinsic = true },
                    size and Probe { w = size[1], h = size[2], intrinsic = true } or nil } },
                Probe { id = id .. "After" } }
        end
        root = Row { spacing = 0, column("plain"), column("filled", { 100.5, 50.5 }), column("larger", { 120, 70 }) })");
    renderWhileRequested("root");
    EXPECT_FLOAT_EQ(lastSize("filled").x, lastSize("plain").x);
    EXPECT_FLOAT_EQ(lastSize("filled").y, lastSize("plain").y);
    EXPECT_FLOAT_EQ(probe("filledAfter").pos().y, probe("plainAfter").pos().y);
    EXPECT_FLOAT_EQ(lastSize("larger").x, 120.0f);
    EXPECT_FLOAT_EQ(lastSize("larger").y, 70.0f);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// And the box is placed as that large: one of 44 dp around a button's 48 dp touch target was placed by its 44, 4 dp too
// far right, and asked for frames until the layout gave up on it.
TEST_F(BoxTest, ABoxSmallerThanItsChildIsPlacedInFull) {
    for (const std::string_view first : {"", "Probe { w = 5, h = 5, intrinsic = true },"}) {
        SCOPED_TRACE(first);
        run(std::format(R"(
            root = Last {{ id = "outer", Box {{ width = 300, height = 200,
                Box {{ width = 44, height = 44, anchor = "bottomRight", margin = 12, {}
                    Probe {{ id = "target", w = 48, h = 48, intrinsic = true }} }} }} }})",
                        first));
        EXPECT_LE(renderWhileRequested("root"), 2);
        EXPECT_FLOAT_EQ(probe("target").pos().x, lastMin("outer").x + 300.0f - 12.0f - 48.0f);
        EXPECT_FLOAT_EQ(probe("target").pos().y, lastMin("outer").y + 200.0f - 12.0f - 48.0f);
    }
}

// The others are anchored in the size it takes, whichever comes first and whether its size is known before it renders:
// a 42 dp disc behind a button's 48 dp touch target was centered in the 42 dp the box asked for, 3 dp off the button.
TEST_F(BoxTest, ChildrenAreAnchoredInTheSizeALargerOneGivesTheBox) {
    int n = 0;
    for (const bool intrinsic : {true, false}) {
        for (const bool largerFirst : {true, false}) {
            SCOPED_TRACE(std::format("{} {}", intrinsic, largerFirst));
            const std::string id = std::format("b{}", n++);
            const std::string larger =
                std::format("Probe {{ id = '{}Larger', w = 48, h = 52, intrinsic = {} }},", id, intrinsic);
            run(std::format(R"(
                root = Column {{ spacing = 0, Last {{ id = "{0}", Box {{ width = 42, height = 42, {1}
                    Probe {{ id = "{0}Disc", w = 42, h = 42, intrinsic = {3}, anchor = "center" }},
                    Probe {{ id = "{0}Corner", w = 10, h = 10, intrinsic = {3}, anchor = "bottomRight", margin = 2 }},
                    Probe {{ id = "{0}Badge", w = 10, h = 10, intrinsic = {3}, anchor = "topRight", margin = -4 }},
                    Filler {{ id = "{0}Fill", height = "fill", marginLeft = 1 }}, {2} }} }} }})",
                            id, largerFirst ? larger : "", largerFirst ? "" : larger, intrinsic));
            EXPECT_LE(renderWhileRequested("root"), 4);
            const ImVec2 o = lastMin(id);
            const auto at = [&](std::string_view child) {
                const ImVec2 pos = probe(id + std::string{child}).pos();
                return std::pair{pos.x - o.x, pos.y - o.y};
            };
            EXPECT_EQ(at("Larger"), (std::pair{0.0f, 0.0f}));
            EXPECT_EQ(at("Disc"), (std::pair{3.0f, 5.0f}));
            EXPECT_EQ(at("Corner"), (std::pair{36.0f, 40.0f}));
            EXPECT_EQ(at("Badge"), (std::pair{42.0f, -4.0f}));
            EXPECT_FLOAT_EQ(m_h.instance<Filler>(id + "Fill")->size().x, 47.0f);
            EXPECT_FLOAT_EQ(m_h.instance<Filler>(id + "Fill")->size().y, 52.0f);
            EXPECT_FLOAT_EQ(lastSize(id).x, 48.0f);
            EXPECT_FLOAT_EQ(lastSize(id).y, 52.0f);
        }
    }
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// With padding too: the area they are anchored in is the size the box takes less it. Without a height, the box is as
// tall as its tallest child, and as wide as its widest.
TEST_F(BoxTest, ALargerChildInABoxWithPadding) {
    for (const std::string_view height : {"height = 40,", ""}) {
        SCOPED_TRACE(height);
        run(std::format(R"(
            root = Column {{ spacing = 0, Last {{ id = "box", Box {{ width = 40, {} padding = 4,
                Probe {{ id = "disc", w = 20, h = 20, intrinsic = true, anchor = "center" }},
                Probe {{ id = "larger", w = 60, h = 60, intrinsic = true }} }} }} }})",
                        height));
        EXPECT_LE(renderWhileRequested("root"), 2);
        const ImVec2 o = lastMin("box"), size = lastSize("box");
        EXPECT_FLOAT_EQ(probe("larger").pos().x - o.x, 4.0f);
        EXPECT_FLOAT_EQ(probe("larger").pos().y - o.y, 4.0f);
        EXPECT_FLOAT_EQ(size.x, 64.0f);
        EXPECT_FLOAT_EQ(probe("disc").pos().x - o.x, (size.x - 20.0f) / 2.0f);
        EXPECT_FLOAT_EQ(probe("disc").pos().y - o.y, (size.y - 20.0f) / 2.0f);
    }
}

// What follows the box's size doesn't keep it: when the larger child goes, or gets smaller, the box is as it says
// again.
TEST_F(BoxTest, ABoxIsItsOwnSizeAgainWithoutTheLargerChild) {
    for (const bool intrinsic : {true, false}) {
        SCOPED_TRACE(intrinsic);
        const auto id = [&](std::string_view name) { return std::format("{}{}", name, intrinsic); };
        run(std::format(R"(
            s = state {{ shown = true, w = 60 }}
            root = Column {{ spacing = 0, Last {{ id = "box{0}", Box {{ width = 40, height = 40,
                Filler {{ id = "fill{0}", height = "fill" }},
                Probe {{ id = "disc{0}", w = 20, h = 20, intrinsic = {0}, anchor = "center" }},
                Probe {{ w = function() return s.w end, h = 60, intrinsic = {0},
                         visible = function() return s.shown end }} }} }} }})",
                        intrinsic));
        renderWhileRequested("root");
        const auto expect = [&](float w, float h) {
            EXPECT_FLOAT_EQ(lastSize(id("box")).x, w);
            EXPECT_FLOAT_EQ(lastSize(id("box")).y, h);
            EXPECT_FLOAT_EQ(m_h.instance<Filler>(id("fill"))->size().x, w);
            EXPECT_FLOAT_EQ(m_h.instance<Filler>(id("fill"))->size().y, h);
            EXPECT_FLOAT_EQ(probe(id("disc")).pos().x - lastMin(id("box")).x, (w - 20.0f) / 2.0f);
            EXPECT_FLOAT_EQ(probe(id("disc")).pos().y - lastMin(id("box")).y, (h - 20.0f) / 2.0f);
        };
        expect(60.0f, 60.0f);
        run("s.w = 50");
        renderWhileRequested("root");
        expect(50.0f, 60.0f);
        run("s.shown = false");
        renderWhileRequested("root");
        expect(40.0f, 40.0f);
    }
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// A layer past the box's edge takes the mouse where it overhangs (inside the window's clip).
TEST_F(BoxTest, AnOverhangingLayerIsClickedWhereItOverhangs) {
    run(R"(
        clicks = 0
        root = Column { Row { Column { width = 20 }, Column { spacing = 0, Column { height = 20 },
            Last { id = "box", Box { width = 200, height = 100,
                Card { width = 200, height = 100 },
                Last { id = "badge", anchor = "topRight", margin = -10,
                       Button { "!", onClicked = function() clicks = clicks + 1 end } } } } } } })");
    renderWhileRequested("root");
    test::LastItemProbe* badge = m_h.instance<test::LastItemProbe>("badge");
    ASSERT_NE(badge, nullptr);
    const ImVec2 o = lastMin("box");
    EXPECT_LT(badge->min().y, o.y);
    EXPECT_GT(badge->max().x, o.x + 200.0f);
    // Above the box and right of it: only the overhang is there.
    m_h.click("root", o.x + 200.0f + 4.0f, o.y - 4.0f, 2);
    EXPECT_EQ(m_h.run("assert(clicks == 1, 'clicks: ' .. clicks)"), "");
}

// ------------------------------------------------------------ Column: height, justify, fill heights, side padding

TEST_F(BoxTest, ColumnJustifyPlacesTheChildrenInItsHeight) {
    run(R"(
        local function col(id, justify)
            return Last { id = id, Column { height = 200, spacing = 10, justify = justify,
                Probe { id = id .. "1", w = 20, h = 30, intrinsic = true },
                Probe { id = id .. "2", w = 20, h = 50, intrinsic = true } } }
        end
        root = Row { spacing = 0, col("start", "start"), col("center", "center"), col("end", "end"),
                     col("between", "spaceBetween") })");
    renderWhileRequested("root");
    for (const char* id : {"start", "center", "end", "between"})
        EXPECT_FLOAT_EQ(lastSize(id).y, 200.0f) << id; // as tall as its height, whatever it holds
    // 30 + 10 + 50 = 90 of content in 200: 110 free.
    const auto y = [&](const std::string& id) { return probe(id).pos().y - lastMin(id.substr(0, id.size() - 1)).y; };
    EXPECT_FLOAT_EQ(y("start1"), 0.0f);
    EXPECT_FLOAT_EQ(y("start2"), 40.0f);
    EXPECT_FLOAT_EQ(y("center1"), 55.0f);
    EXPECT_FLOAT_EQ(y("center2"), 95.0f);
    EXPECT_FLOAT_EQ(y("end1"), 110.0f);
    EXPECT_FLOAT_EQ(y("end2"), 150.0f);
    EXPECT_FLOAT_EQ(y("between1"), 0.0f);
    EXPECT_FLOAT_EQ(y("between2"), 150.0f); // the free space all in the one gap: at the bottom
}

TEST_F(BoxTest, ColumnFillHeightsShareWhatTheOthersLeave) {
    run(R"(
        root = Last { id = "col", Column { height = 300, spacing = 0,
            Probe { id = "top", w = 20, h = 60, intrinsic = true },
            Spacer { height = "fill" },
            Probe { id = "mid", w = 20, h = 40, intrinsic = true },
            Spacer { height = "fill" },
            Probe { id = "bottom", w = 20, h = 20, intrinsic = true } } })");
    renderWhileRequested("root");
    // 300 - 60 - 40 - 20 = 180 for the two fills: 90 each, so the last child ends at the column's bottom.
    const float y0 = lastMin("col").y;
    EXPECT_FLOAT_EQ(probe("top").pos().y - y0, 0.0f);
    EXPECT_FLOAT_EQ(probe("mid").pos().y - y0, 150.0f);
    EXPECT_FLOAT_EQ(probe("bottom").pos().y - y0, 280.0f);
    EXPECT_FLOAT_EQ(lastSize("col").y, 300.0f);
}

TEST_F(BoxTest, AFillHeightColumnCentersInWhatIsLeft) {
    run(R"(
        root = Column { spacing = 0, Probe { id = "above", w = 10, h = 100, intrinsic = true },
            Last { id = "col", Column { height = "fill", justify = "center", align = "center",
                Probe { id = "c", w = 80, h = 20, intrinsic = true } } } })");
    renderWhileRequested("root");
    const ImVec2 col = lastSize("col"), o = lastMin("col");
    EXPECT_GT(col.y, 100.0f);
    EXPECT_NEAR(probe("c").pos().y - o.y, (col.y - 20.0f) * 0.5f, 1.0f);
    // `align` centers in the available width (the window's content), not in the column's own (auto) width.
    const float avail = 800.0f - 2.0f * ImGui::GetStyle().WindowPadding.x;
    EXPECT_NEAR(probe("c").pos().x - o.x, (avail - 80.0f) * 0.5f, 1.0f);
}

TEST_F(BoxTest, ColumnSidePaddingOverridesPadding) {
    run(R"(
        root = Last { id = "col", Column { padding = 4, paddingTop = 80, paddingLeft = 30,
            Probe { id = "p", w = 50, h = 20, intrinsic = true } } }
        m = Column { padding = 4, paddingTop = 80, paddingLeft = 30, Probe { w = 50, h = 20, intrinsic = true } })");
    renderWhileRequested("root");
    const ImVec2 o = lastMin("col");
    EXPECT_FLOAT_EQ(probe("p").pos().x - o.x, 30.0f);
    EXPECT_FLOAT_EQ(probe("p").pos().y - o.y, 80.0f);
    // 30 + 50 + 4 wide, 80 + 20 + 4 tall.
    EXPECT_FLOAT_EQ(lastSize("col").x, 84.0f);
    EXPECT_FLOAT_EQ(lastSize("col").y, 104.0f);
}

// ------------------------------------------------------------ hovered / onHoveredChanged

TEST_F(BoxTest, HoveredFollowsTheMouseOnTheElementsThatAsk) {
    // `hovered = false` or an onHoveredChanged handler asks for it; a card and the button inside are both hovered; a
    // bind() gets the write; leaving clears them, and each change calls the handler once.
    run(R"(
        s = state { cardHover = false }
        changes = {}
        root = Column { spacing = 0,
            Last { id = "card", Card { width = 300, hovered = bind(s, "cardHover"),
                Button { id = "btn", "Inside", hovered = false,
                    onHoveredChanged = function(self, h) changes[#changes + 1] = h end } } },
            Probe { id = "below", w = 300, h = 200, intrinsic = true } })");
    renderWhileRequested("root");
    const ImVec2 card = lastMin("card");
    const auto moveTo = [&](float x, float y) {
        ASSERT_EQ(m_h.run("native.injectMouse(" + std::to_string(x) + ", " + std::to_string(y) + ")"), "");
        m_h.renderFrames("root", 3);
    };
    moveTo(card.x + 30.0f, card.y + 30.0f); // over the button, inside the card's padding
    EXPECT_EQ(m_h.run("assert(s.cardHover == true, 'card') assert(btn.hovered == true, 'btn')"), "");
    moveTo(card.x + 150.0f, probe("below").pos().y + 100.0f); // below the card
    EXPECT_EQ(m_h.run("assert(s.cardHover == false, 'card') assert(btn.hovered == false, 'btn')"), "");
    EXPECT_EQ(m_h.run("assert(#changes == 2 and changes[1] == true and changes[2] == false, #changes)"), "");
}

TEST_F(BoxTest, AFunctionBindingHearsOfEachHoverChangeOnce) {
    // A function binding answers with its own value whatever is written, so the change is measured against the state
    // last given: the handler runs once per change, not on every frame the mouse stays.
    run(R"(
        changes = {}
        root = Column { spacing = 0,
            Last { id = "box", Button { "Inside", hovered = function() return false end,
                onHoveredChanged = function(self, h) changes[#changes + 1] = h end } },
            Probe { id = "below", w = 300, h = 200, intrinsic = true } })");
    renderWhileRequested("root");
    const ImVec2 at = lastMin("box");
    ASSERT_EQ(m_h.run("native.injectMouse(" + std::to_string(at.x + 5.0f) + ", " + std::to_string(at.y + 5.0f) + ")"), "");
    m_h.renderFrames("root", 6);
    EXPECT_EQ(m_h.run("assert(#changes == 1 and changes[1] == true, #changes)"), "");
    ASSERT_EQ(m_h.run("native.injectMouse(" + std::to_string(at.x + 5.0f) + ", " +
                      std::to_string(probe("below").pos().y + 100.0f) + ")"),
              "");
    m_h.renderFrames("root", 6);
    EXPECT_EQ(m_h.run("assert(#changes == 2 and changes[2] == false, #changes)"), "");
}

TEST_F(BoxTest, AnElementInTwoPlacesIsHoveredWhileEitherCopyIs) {
    // One element table in two places is one element, hovered while the pointer is over either copy: the copy it isn't
    // over doesn't undo it. (It did: `hovered` flipped on every frame, the handler ran on each, and the frame each
    // asked for kept the app rendering.)
    run(R"(
        changes = {}
        inTwo = Probe { w = 300, h = 40, intrinsic = true, hovered = false,
            onHoveredChanged = function(self, h) changes[#changes + 1] = h end }
        root = Column { spacing = 0,
            Last { id = "first", inTwo },
            Last { id = "second", inTwo },
            Probe { id = "below", w = 300, h = 200, intrinsic = true } })");
    renderWhileRequested("root");
    const ImVec2 first = lastMin("first");
    const ImVec2 second = lastMin("second");
    ASSERT_GT(second.y, first.y);
    const auto moveTo = [&](float x, float y) {
        ASSERT_EQ(m_h.run("native.injectMouse(" + std::to_string(x) + ", " + std::to_string(y) + ")"), "");
        // The few frames pointer motion asks for (hoverSettleFrames) and the frames the change asks for, then none.
        EXPECT_LT(renderWhileRequested("root", 60), 60) << "the app kept asking for frames";
        m_h.renderFrames("root", 4);
    };
    moveTo(first.x + 5.0f, first.y + 5.0f); // over the first copy only
    EXPECT_EQ(m_h.run("assert(inTwo.hovered == true) assert(#changes == 1 and changes[1] == true, #changes)"), "");
    EXPECT_GT(secondsUntilFrame(), 0.0);
    moveTo(second.x + 5.0f, second.y + 5.0f); // over the second copy only: still hovered, no change
    EXPECT_EQ(m_h.run("assert(inTwo.hovered == true) assert(#changes == 1, #changes)"), "");
    moveTo(first.x + 5.0f, probe("below").pos().y + 100.0f); // over neither
    EXPECT_EQ(m_h.run("assert(inTwo.hovered == false) assert(#changes == 2 and changes[2] == false, #changes)"), "");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

TEST_F(BoxTest, AnElementThatDoesntAskGetsNoHoveredField) {
    run(R"(root = Column { Button { id = "plain", "Plain" } })");
    m_h.renderFrame("root");
    ASSERT_EQ(m_h.run("native.injectMouse(20, 20)"), "");
    m_h.renderFrames("root", 3);
    EXPECT_EQ(m_h.run("assert(rawget(plain, 'hovered') == nil)"), "");
}

namespace {

/// The last frame's drawing: every vertex's position and color, hashed.
std::uint64_t drawnHash() {
    std::uint64_t h = 0xcbf29ce484222325ull;
    const auto mix = [&h](std::uint32_t v) { h = (h ^ v) * 0x100000001b3ull; };
    const ImDrawData* data = ImGui::GetDrawData();
    if (!data) return h;
    for (const ImDrawList* list : data->CmdLists)
        for (const ImDrawVert& v : list->VtxBuffer) {
            mix(std::bit_cast<std::uint32_t>(v.pos.x));
            mix(std::bit_cast<std::uint32_t>(v.pos.y));
            mix(v.col);
        }
    return h;
}

} // namespace

// Pointer motion over a UI that shows nothing on hover asks for a few frames only (InputKind::Hover), not the
// settle period other input gets: the app renders them and sleeps.
TEST_F(BoxTest, AMoveOverAStaticUiRendersAFewFramesThenSleeps) {
    run(R"(root = Column { spacing = 0,
            Probe { id = "a", w = 300, h = 40, intrinsic = true },
            Probe { id = "b", w = 300, h = 40, intrinsic = true } })");
    renderWhileRequested("root");
    ASSERT_TRUE(std::isinf(secondsUntilFrame()));
    for (const float y : {10.0f, 30.0f, 60.0f}) {
        ASSERT_EQ(m_h.run("native.injectMouse(20, " + std::to_string(y) + ")"), "");
        EXPECT_LE(renderWhileRequested("root", 60), hoverSettleFrames + 1) << y;
        EXPECT_TRUE(std::isinf(secondsUntilFrame())) << y;
    }
}

// A hover state layer (a Button's) animates to its end on the frames it asks for itself, past the few frames the
// motion asked for, and then the app sleeps: what it shows then is what it keeps showing.
TEST_F(BoxTest, AHoverStateLayerAnimatesToItsEndThenTheAppSleeps) {
    run(R"(root = Column { Last { id = "btn", Button { "Hover me" } } })");
    renderWhileRequested("root");
    const ImVec2 at = lastMin("btn");
    const std::uint64_t before = drawnHash();
    ASSERT_EQ(m_h.run("native.injectMouse(" + std::to_string(at.x + 10.0f) + ", " + std::to_string(at.y + 10.0f) + ")"),
              "");
    EXPECT_LT(renderWhileRequested("root", 200), 200) << "the app kept asking for frames";
    EXPECT_TRUE(std::isinf(secondsUntilFrame()));
    const std::uint64_t settled = drawnHash();
    EXPECT_NE(settled, before) << "the hover shows nothing";
    m_h.renderFrames("root", 30);
    EXPECT_EQ(drawnHash(), settled) << "the hover's look went on changing after the app slept";
}

// A layer that fills the height is as tall as on the last frame when the box places it. In a box that got lower, what
// comes after the box was below the old layer for a frame, out of the window, and nothing asked for another: in the
// OS's modal loop of a window dragged out of maximized, which renders one frame, it was gone until the drag ended.
TEST_F(BoxTest, ALayerPlacedByAnOldHeightIsStale) {
    run(R"(
        root = Column { id = "page", height = 400, spacing = 0,
            Box { height = "fill",
                Probe { w = 10, h = 10, intrinsic = true },
                Column { height = "fill", Probe { w = 10, h = 10 } } },
            Probe { id = "below", w = 10, h = 30, intrinsic = true } })");
    renderWhileRequested("root");
    const float y = probe("below").pos().y;
    run("page.height = 200");
    std::uint64_t stale = layout::staleCount();
    m_h.renderFrame("root");
    EXPECT_GT(layout::staleCount(), stale); // what the Engine renders again before it presents a new window size
    EXPECT_EQ(secondsUntilFrame(), 0.0);
    stale = layout::staleCount();
    m_h.renderFrame("root");
    EXPECT_FLOAT_EQ(probe("below").pos().y, y - 200.0f);
    EXPECT_EQ(layout::staleCount(), stale);
    renderWhileRequested("root");
    EXPECT_GT(secondsUntilFrame(), 0.0);
}

// So is a box as tall as its tallest child, when that child's height is known only from the last frame.
TEST_F(BoxTest, ABoxAsTallAsAnOldChildIsStale) {
    run(R"(root = Last { id = "box", Box { Probe { id = "child", w = 10, h = 40 } } })");
    renderWhileRequested("root");
    EXPECT_FLOAT_EQ(lastSize("box").y, 40.0f);
    run("child.h = 90");
    const std::uint64_t stale = layout::staleCount();
    m_h.renderFrame("root");
    EXPECT_GT(layout::staleCount(), stale);
    EXPECT_EQ(secondsUntilFrame(), 0.0);
    renderWhileRequested("root");
    EXPECT_FLOAT_EQ(lastSize("box").y, 90.0f);
}
