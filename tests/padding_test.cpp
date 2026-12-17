// The padding of the layout containers (Column, Row, Box, Grid, Card, ScrollView, ListView): `padding` and the four
// sides mean the same in each. The element's size includes the padding (a fixed width, a fill, its natural size,
// which is its intrinsic size too), its children are laid out in what is left (fills, align, justify, anchors, a fill
// height), the padding is the element's for the mouse, a view's scroll range reaches it at both ends, a side eases
// with a transition, and no padding lays out as before. Positions are measured with a probe element that records
// where it was placed. Renders headless ImGui frames (tests/support/headless_frame.cppm).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.ui.elements.list_view;
import imlui.ui.elements.scroll_view;
import imlui.test.headless_frame;
import imlui.test.last_item_probe;
import imlui.runtime.frame_request;

using namespace imlui;

namespace {

/// A w x h item that records where it was placed. With `intrinsic = true` it reports its size before rendering; with
/// `width = "fill"` it is as wide as it is given (and `height = "fill"` as tall).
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
    void render(Frame& frame) override {
        m_pos = ImGui::GetCursorScreenPos();
        m_size = {frame.resolvedWidth(m_w), frame.resolvedHeight(m_h)};
        ImGui::Dummy(m_size);
    }
    [[nodiscard]] float w() const { return m_w; }
    void setW(float w) { m_w = w; }
    [[nodiscard]] float h() const { return m_h; }
    void setH(float h) { m_h = h; }
    [[nodiscard]] bool intrinsic() const { return m_intrinsic; }
    void setIntrinsic(bool intrinsic) { m_intrinsic = intrinsic; }
    [[nodiscard]] ImVec2 pos() const { return m_pos; }
    [[nodiscard]] ImVec2 size() const { return m_size; }

private:
    float m_w = 10.0f;
    float m_h = 10.0f;
    bool m_intrinsic = false;
    ImVec2 m_pos{-1.0f, -1.0f};
    ImVec2 m_size{};
};

/// Renders its children top to bottom and records, for each, the intrinsic size it reported before rendering and
/// the size it took.
class Measure final : public Element {
public:
    struct Result {
        std::optional<ImVec2> intrinsic;
        ImVec2 rendered;
    };
    static void declare(TypeBuilder<Measure>&) {}
    void render(Frame& frame) override {
        results.clear();
        frame.forEachChild([&](Frame::Child& c) {
            if (!c.isVisual()) return;
            const std::optional<ImVec2> intrinsic = c.intrinsicSize(frame.available().x);
            c.render();
            results.push_back({intrinsic, ImGui::GetItemRectSize()});
        });
    }
    std::vector<Result> results;
};

class PaddingTest : public ::testing::Test {
protected:
    void SetUp() override {
        m_h.registerType<Probe>("Probe");
        m_h.registerType<Measure>("Measure");
        m_h.registerType<test::LastItemProbe>("Last");
        luaui::clearErrors();
    }
    void TearDown() override { EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front(); }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    Probe& probe(std::string_view name) {
        Probe* p = m_h.instance<Probe>(name);
        EXPECT_NE(p, nullptr) << name;
        static Probe none;
        return p ? *p : none;
    }
    /// Where probe `name` is in the element that `Last { id = last, ... }` holds.
    [[nodiscard]] ImVec2 at(std::string_view name, std::string_view last) {
        const ImVec2 p = probe(name).pos(), o = lastMin(last);
        return {p.x - o.x, p.y - o.y};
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
    /// On-demand rendering, like the Engine: a first frame, then frames while one is due now (requested).
    void renderWhileRequested(std::string_view root, int limit = 30) {
        m_h.renderFrame(root);
        for (int n = 1; n < limit && secondsUntilFrame() == 0.0; ++n)
            m_h.renderFrame(root);
    }
    /// Each of `measure`'s children reported the size it rendered at.
    void expectIntrinsicIsRendered(std::string_view measure) {
        Measure* m = m_h.instance<Measure>(measure);
        ASSERT_NE(m, nullptr);
        ASSERT_FALSE(m->results.empty());
        for (std::size_t i = 0; i < m->results.size(); ++i) {
            const Measure::Result& r = m->results[i];
            ASSERT_TRUE(r.intrinsic.has_value()) << i;
            EXPECT_FLOAT_EQ(r.intrinsic->x, r.rendered.x) << i;
            EXPECT_FLOAT_EQ(r.intrinsic->y, r.rendered.y) << i;
        }
    }
    template <class T>
    T& view(std::string_view name) {
        T* v = m_h.instance<T>(name);
        EXPECT_NE(v, nullptr) << name;
        static T none;
        return v ? *v : none;
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

// ------------------------------------------------------------ Row

TEST_F(PaddingTest, ARowPlacesItsChildrenInsideItsPadding) {
    run(R"(
        root = Last { id = "row", Row { spacing = 0, align = "start", padding = 10, paddingLeft = 30,
            Probe { id = "a", w = 40, h = 20, intrinsic = true }, Probe { id = "b", w = 30, h = 10, intrinsic = true } } })");
    renderWhileRequested("root");
    EXPECT_FLOAT_EQ(at("a", "row").x, 30.0f);
    EXPECT_FLOAT_EQ(at("a", "row").y, 10.0f);
    EXPECT_FLOAT_EQ(at("b", "row").x, 70.0f);
    // 30 + 40 + 30 + 10 wide, 10 + 20 + 10 tall.
    EXPECT_FLOAT_EQ(lastSize("row").x, 110.0f);
    EXPECT_FLOAT_EQ(lastSize("row").y, 40.0f);
}

TEST_F(PaddingTest, ARowsWidthIncludesThePaddingAndItsFillsShareTheRest) {
    run(R"(
        root = Last { id = "row", Row { width = 300, spacing = 0, padding = 10, paddingRight = 30,
            Probe { id = "a", width = "fill", h = 10 }, Probe { id = "b", width = "fill", h = 10 } } }
        justified = Last { id = "end", Row { width = 200, paddingRight = 20, justify = "end",
            Probe { id = "c", w = 40, h = 10, intrinsic = true } } })");
    renderWhileRequested("root");
    EXPECT_FLOAT_EQ(at("a", "row").x, 10.0f);
    EXPECT_FLOAT_EQ(probe("a").size().x, 130.0f); // (300 - 10 - 30) / 2
    EXPECT_FLOAT_EQ(at("b", "row").x, 140.0f);
    EXPECT_FLOAT_EQ(lastSize("row").x, 300.0f);
    renderWhileRequested("justified");
    EXPECT_FLOAT_EQ(at("c", "end").x, 200.0f - 20.0f - 40.0f);
    EXPECT_FLOAT_EQ(lastSize("end").x, 200.0f);
}

TEST_F(PaddingTest, ARowAlignsInsideItsPaddingAndAFillHeightEndsAtTheBottomPadding) {
    run(R"(
        root = Last { id = "row", Row { align = "end", spacing = 0, paddingTop = 6, paddingBottom = 10,
            Probe { id = "tall", w = 10, h = 30, intrinsic = true }, Probe { id = "short", w = 10, h = 10, intrinsic = true } } }
        filled = Column { height = 300, spacing = 0,
            Last { id = "frow", Row { align = "start", paddingTop = 10, paddingBottom = 25,
                Probe { id = "fill", w = 10, height = "fill" } } } })");
    renderWhileRequested("root");
    EXPECT_FLOAT_EQ(at("tall", "row").y, 6.0f);
    EXPECT_FLOAT_EQ(at("short", "row").y, 6.0f + 20.0f);
    EXPECT_FLOAT_EQ(lastSize("row").y, 46.0f);
    renderWhileRequested("filled");
    // The column's 300 less the row's top and bottom padding.
    EXPECT_FLOAT_EQ(probe("fill").size().y, 300.0f - 10.0f - 25.0f);
    EXPECT_FLOAT_EQ(lastSize("frow").y, 300.0f);
}

// ------------------------------------------------------------ Box

TEST_F(PaddingTest, ABoxAnchorsItsChildrenInsideItsPadding) {
    run(R"(
        root = Last { id = "box", Box { width = 200, height = 100, padding = 10, paddingLeft = 30,
            Probe { id = "tl", w = 40, h = 20, intrinsic = true },
            Probe { id = "br", w = 40, h = 20, intrinsic = true, anchor = "bottomRight", margin = 5 },
            Probe { id = "edge", w = 20, h = 20, intrinsic = true, anchor = "topRight", margin = -10 } } })");
    renderWhileRequested("root");
    EXPECT_FLOAT_EQ(at("tl", "box").x, 30.0f);
    EXPECT_FLOAT_EQ(at("tl", "box").y, 10.0f);
    EXPECT_FLOAT_EQ(at("br", "box").x, 200.0f - 10.0f - 5.0f - 40.0f);
    EXPECT_FLOAT_EQ(at("br", "box").y, 100.0f - 10.0f - 5.0f - 20.0f);
    // A margin as negative as the padding: at the box's corner, inside it.
    EXPECT_FLOAT_EQ(at("edge", "box").x, 200.0f - 20.0f);
    EXPECT_FLOAT_EQ(at("edge", "box").y, 0.0f);
    EXPECT_FLOAT_EQ(lastSize("box").x, 200.0f);
    EXPECT_FLOAT_EQ(lastSize("box").y, 100.0f);
}

TEST_F(PaddingTest, ABoxWithoutAHeightIsItsTallestChildAndThePadding) {
    run(R"(
        root = Column { spacing = 0,
            Last { id = "box", Box { width = 200, padding = 10, paddingBottom = 20,
                Probe { w = 50, h = 30, intrinsic = true } } },
            Probe { id = "after" } }
        measure = Measure { Box { width = 200, padding = 10, paddingBottom = 20, Probe { w = 50, h = 30, intrinsic = true } },
                            Box { width = 120, paddingTop = 7, height = 90, Probe { w = 50, h = 30, intrinsic = true } } }
        filled = Last { id = "fbox", Box { width = 100, height = 120, padding = 10, paddingTop = 15,
            Probe { id = "fill", width = "fill", height = "fill" } } })");
    renderWhileRequested("root");
    EXPECT_FLOAT_EQ(lastSize("box").y, 10.0f + 30.0f + 20.0f);
    EXPECT_FLOAT_EQ(probe("after").pos().y - lastMin("box").y, 60.0f);
    renderWhileRequested("measure");
    expectIntrinsicIsRendered("measure");
    renderWhileRequested("filled");
    EXPECT_FLOAT_EQ(probe("fill").size().x, 80.0f);
    EXPECT_FLOAT_EQ(probe("fill").size().y, 120.0f - 15.0f - 10.0f);
    EXPECT_FLOAT_EQ(at("fill", "fbox").y, 15.0f);
}

// ------------------------------------------------------------ Grid

// A fill height in a cell ends at the grid's bottom padding: the grid then ends where its column does.
TEST_F(PaddingTest, AGridsFillHeightEndsAtItsBottomPadding) {
    run(R"(
        root = Column { height = 200, spacing = 0,
            Last { id = "grid", Grid { columns = 2, spacing = 8, width = 300, paddingTop = 10, paddingBottom = 30,
                Probe { id = "fill", width = "fill", height = "fill" }, Probe { w = 10, h = 10 } } } })");
    renderWhileRequested("root");
    EXPECT_FLOAT_EQ(lastSize("grid").y, 200.0f);
    EXPECT_FLOAT_EQ(probe("fill").size().y, 200.0f - 10.0f - 30.0f - 8.0f); // the cell's 4 above and below
}

TEST_F(PaddingTest, AGridsTableIsInsideItsPadding) {
    // The same grid with and without padding: the cells move by the left and top padding and share the width less the
    // padding; the grid is the padding taller.
    run(R"(
        plain = Last { id = "plain", Grid { columns = 2, spacing = 0, width = 300,
            Probe { id = "p1", width = "fill", h = 20 }, Probe { id = "p2", width = "fill", h = 20 } } }
        padded = Last { id = "padded", Grid { columns = 2, spacing = 0, width = 300, padding = 10, paddingTop = 24,
            Probe { id = "q1", width = "fill", h = 20 }, Probe { id = "q2", width = "fill", h = 20 } } })");
    renderWhileRequested("plain");
    renderWhileRequested("padded");
    EXPECT_FLOAT_EQ(at("q1", "padded").x, at("p1", "plain").x + 10.0f);
    EXPECT_FLOAT_EQ(at("q1", "padded").y, at("p1", "plain").y + 24.0f);
    EXPECT_FLOAT_EQ(probe("p1").size().x, 150.0f);
    EXPECT_FLOAT_EQ(probe("q1").size().x, 140.0f);
    EXPECT_FLOAT_EQ(at("q2", "padded").x, 10.0f + 140.0f);
    EXPECT_FLOAT_EQ(lastSize("padded").x, 300.0f);
    EXPECT_FLOAT_EQ(lastSize("padded").y, lastSize("plain").y + 24.0f + 10.0f);
}

// ------------------------------------------------------------ Card

TEST_F(PaddingTest, ACardsSidesPadItsContent) {
    run(R"(
        root = Column { spacing = 0,
            Last { id = "card", Card { width = 300, padding = 0, paddingLeft = 20, paddingTop = 30, paddingBottom = 5,
                Probe { id = "p", w = 40, h = 20, intrinsic = true }, Probe { id = "fill", width = "fill", h = 10 } } },
            Probe { id = "after" } }
        measure = Measure { Card { width = 300, padding = 0, paddingLeft = 20, paddingTop = 30, paddingBottom = 5,
                                   Probe { w = 40, h = 20, intrinsic = true } },
                            Card { width = 300, paddingRight = 40, Probe { w = 40, h = 20, intrinsic = true } } })");
    renderWhileRequested("root");
    EXPECT_FLOAT_EQ(at("p", "card").x, 20.0f);
    EXPECT_FLOAT_EQ(at("p", "card").y, 30.0f);
    EXPECT_FLOAT_EQ(probe("fill").size().x, 300.0f - 20.0f); // no right padding
    const float content = 20.0f + ImGui::GetStyle().ItemSpacing.y + 10.0f;
    EXPECT_FLOAT_EQ(lastSize("card").y, 30.0f + content + 5.0f);
    EXPECT_FLOAT_EQ(probe("after").pos().y - lastMin("card").y, lastSize("card").y);
    renderWhileRequested("measure");
    expectIntrinsicIsRendered("measure");
}

// A Card's padding as a padded Column's: the same place for the content, the same size.
TEST_F(PaddingTest, ACardPadsAsAColumnDoes) {
    run(R"(
        root = Column { spacing = 0,
            Last { id = "card", Card { width = 300, padding = 4, paddingLeft = 12, paddingTop = 18, paddingRight = 30,
                Probe { id = "a", w = 40, h = 20, intrinsic = true } } },
            Last { id = "col", Column { width = 300, padding = 4, paddingLeft = 12, paddingTop = 18, paddingRight = 30,
                Probe { id = "b", w = 40, h = 20, intrinsic = true } } } })");
    renderWhileRequested("root");
    EXPECT_FLOAT_EQ(at("a", "card").x, at("b", "col").x);
    EXPECT_FLOAT_EQ(at("a", "card").y, at("b", "col").y);
    EXPECT_FLOAT_EQ(lastSize("card").x, lastSize("col").x);
    EXPECT_FLOAT_EQ(lastSize("card").y, lastSize("col").y);
}

// ------------------------------------------------------------ ScrollView and ListView

TEST_F(PaddingTest, AScrollViewsSidesPadItsContentAndItsScrollRangeReachesThem) {
    run(R"(
        plain = ScrollView { width = 300, height = 100, Probe { id = "pfill", width = "fill", h = 300 } }
        root = Last { id = "view", ScrollView { id = "sv", width = 300, height = 100, padding = 0, paddingLeft = 10,
            paddingTop = 20, paddingRight = 30, paddingBottom = 40,
            Probe { id = "fill", width = "fill", h = 300 } } })");
    renderWhileRequested("plain");
    renderWhileRequested("root");
    EXPECT_FLOAT_EQ(at("fill", "view").x, 10.0f);
    EXPECT_FLOAT_EQ(at("fill", "view").y, 20.0f);
    // The same room as without padding (the scrollbar's, if any, taken too), less the left and right padding.
    EXPECT_FLOAT_EQ(probe("fill").size().x, probe("pfill").size().x - 10.0f - 30.0f);
    // Scrolled to the end, the bottom padding is below the content: 20 + 300 + 40 - 100.
    run("sv:scrollToBottom()");
    renderWhileRequested("root");
    EXPECT_FLOAT_EQ(view<ScrollView>("sv").scroll().y, 260.0f);
    EXPECT_FLOAT_EQ(lastMin("view").y + 100.0f - (probe("fill").pos().y + 300.0f), 40.0f);
}

TEST_F(PaddingTest, AScrollViewScrollsToItsRightPaddingAndAFillHeightEndsAtTheBottomOne) {
    run(R"(
        wide = Last { id = "view", ScrollView { id = "sv", width = 200, height = 100, paddingRight = 25,
            Probe { id = "p", w = 400, h = 10, intrinsic = true } } }
        tall = Last { id = "tview", ScrollView { id = "tv", width = 200, height = 200, paddingTop = 10, paddingBottom = 40,
            Probe { id = "fill", w = 10, height = "fill" } } })");
    renderWhileRequested("wide");
    run("sv:scrollTo(1000, nil)");
    renderWhileRequested("wide");
    EXPECT_FLOAT_EQ(view<ScrollView>("sv").scroll().x, 400.0f + 25.0f - 200.0f);
    renderWhileRequested("tall");
    EXPECT_FLOAT_EQ(probe("fill").size().y, 200.0f - 10.0f - 40.0f);
    EXPECT_FLOAT_EQ(view<ScrollView>("tv").scroll().y, 0.0f);
    m_h.renderFrames("tall", 2);
    EXPECT_FLOAT_EQ(probe("fill").size().y, 150.0f); // it fits: no scrollbar comes, nothing moves
}

TEST_F(PaddingTest, AListViewsScrollRangeReachesItsBottomPadding) {
    for (const bool itemHeight : {true, false}) {
        SCOPED_TRACE(itemHeight);
        run(std::format(R"(
            root = ListView {{ id = "lv{}", width = 200, height = 100, spacing = 0, paddingTop = 10, paddingBottom = 30,
                {} model = 20, delegate = function(i) return Probe {{ w = 10, h = 20, intrinsic = true }} end }})",
                        int{itemHeight}, itemHeight ? "itemHeight = 20," : ""));
        const std::string lv = std::format("lv{}", int{itemHeight});
        renderWhileRequested("root");
        run(lv + ":scrollToBottom()");
        renderWhileRequested("root");
        // 10 + 20 x 20 + 30 - 100.
        EXPECT_FLOAT_EQ(view<ListView>(lv).scroll().y, 340.0f);
        run(lv + ":scrollToTop()");
        renderWhileRequested("root");
        EXPECT_FLOAT_EQ(view<ListView>(lv).scroll().y, 0.0f);
    }
}

// ------------------------------------------------------------ every container

// The padding is the element's: a click on it is the element's, as on its content.
TEST_F(PaddingTest, APressOnThePaddingClicksTheElement) {
    for (const char* type : {"Row", "Box", "Grid", "Column", "Card", "ScrollView"}) {
        SCOPED_TRACE(type);
        run(std::format(R"(
            clicks = 0
            root = Last {{ id = "c{0}", {0} {{ width = 200, height = 80, padding = 30, paddingLeft = 0,
                onClicked = function() clicks = clicks + 1 end, Probe {{ w = 20, h = 20, intrinsic = true }} }} }})",
                        type));
        renderWhileRequested("root");
        const ImVec2 o = lastMin(std::format("c{}", type));
        m_h.click("root", o.x + 10.0f, o.y + 70.0f, 2); // below the content: the bottom padding
        EXPECT_EQ(m_h.run("assert(clicks == 1, 'clicks: ' .. clicks)"), "");
    }
}

// A side eases with a transition, as a Column's does.
TEST_F(PaddingTest, ASideEasesWithATransition) {
    for (const char* type : {"Row", "Box", "Column"}) {
        SCOPED_TRACE(type);
        run(std::format(R"(
            s = state {{ left = 0 }}
            root = Last {{ id = "c{0}", {0} {{ width = 300, paddingLeft = bind(s, "left"),
                transition = {{ paddingLeft = {{ duration = 200, easing = "linear" }} }},
                Probe {{ id = "p{0}", w = 20, h = 20, intrinsic = true }} }} }})",
                        type));
        const std::string p = std::format("p{}", type), c = std::format("c{}", type);
        renderWhileRequested("root");
        EXPECT_FLOAT_EQ(at(p, c).x, 0.0f);
        run("s.left = 100");
        m_h.renderFrame("root");
        m_h.advanceTime(0.1);
        m_h.renderFrame("root");
        const float half = at(p, c).x;
        EXPECT_GT(half, 10.0f);
        EXPECT_LT(half, 90.0f);
        m_h.advanceTime(0.2);
        renderWhileRequested("root");
        EXPECT_FLOAT_EQ(at(p, c).x, 100.0f);
    }
}

// No padding, or a padding of 0, lays out as before: the same places and sizes.
TEST_F(PaddingTest, NoPaddingIsLaidOutAsAPaddingOfZero) {
    for (const char* type : {"Row", "Box", "Grid", "Column", "ScrollView"}) {
        SCOPED_TRACE(type);
        run(std::format(R"(
            root = Column {{ spacing = 0,
                Last {{ id = "a{0}", {0} {{ width = 220, height = 90, Probe {{ id = "pa{0}", w = 30, h = 20, intrinsic = true }} }} }},
                Last {{ id = "b{0}", {0} {{ width = 220, height = 90, padding = 0, paddingTop = 0,
                    Probe {{ id = "pb{0}", w = 30, h = 20, intrinsic = true }} }} }} }})",
                        type));
        const std::string t{type}, a = "a" + t, b = "b" + t, pa = "pa" + t, pb = "pb" + t;
        renderWhileRequested("root");
        EXPECT_FLOAT_EQ(at(pa, a).x, at(pb, b).x);
        EXPECT_FLOAT_EQ(at(pa, a).y, at(pb, b).y);
        EXPECT_FLOAT_EQ(lastSize(a).x, lastSize(b).x);
        EXPECT_FLOAT_EQ(lastSize(a).y, lastSize(b).y);
    }
}

// A Row's and a Column's padding put their content in the same place, and take the same size around it.
TEST_F(PaddingTest, ARowPadsAsAColumnDoes) {
    run(R"(
        root = Column { spacing = 0,
            Last { id = "row", Row { padding = 6, paddingLeft = 14, paddingBottom = 22, Probe { id = "a", w = 40, h = 20, intrinsic = true } } },
            Last { id = "col", Column { padding = 6, paddingLeft = 14, paddingBottom = 22, Probe { id = "b", w = 40, h = 20, intrinsic = true } } } }
        measure = Measure { Row { padding = 6, paddingLeft = 14, paddingBottom = 22, Probe { w = 40, h = 20, intrinsic = true } },
                            Row { padding = 3, paddingTop = 9, spacing = 4, Probe { w = 40, h = 20, intrinsic = true },
                                  Probe { w = 30, h = 26, intrinsic = true } } })");
    renderWhileRequested("root");
    EXPECT_FLOAT_EQ(at("a", "row").x, at("b", "col").x);
    EXPECT_FLOAT_EQ(at("a", "row").y, at("b", "col").y);
    EXPECT_FLOAT_EQ(lastSize("row").x, lastSize("col").x);
    EXPECT_FLOAT_EQ(lastSize("row").y, lastSize("col").y);
    renderWhileRequested("measure");
    expectIntrinsicIsRendered("measure");
}
