// A Card without a `height` on its first frame, under both designs. ImGui hides a new auto-sized child window for a
// frame and lays it out empty, so a Card is told its height up front: what the first frame draws is what the settled
// one draws, vertex by vertex, in every container, and no other frame is asked for. A Card whose content can't tell its
// size is hidden for that frame, but takes the space it needs, and asks for the frame that shows it. Renders headless
// ImGui frames (tests/support/headless_frame.cppm).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.runtime.frame_request;
import imlui.runtime.layout_cache;
import imlui.test.headless_frame;
import imlui.test.last_item_probe;
import imlui.theme.dpi;
import imlui.theme.theme;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;

using namespace imlui;

namespace {

/// A w x h box that can't tell its size before rendering, and counts its renders.
class Blind final : public Element {
public:
    static void declare(TypeBuilder<Blind>& type) {
        type.property("w", &Blind::w, &Blind::setW).property("h", &Blind::h, &Blind::setH);
    }
    void render(Frame& frame) override {
        ++m_renders;
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const ImVec2 size{static_cast<float>(m_w), static_cast<float>(m_h)};
        frame.drawList()->AddRectFilled(at, {at.x + size.x, at.y + size.y}, 0xff0000ffu);
        ImGui::Dummy(size);
    }
    [[nodiscard]] double w() const { return m_w; }
    void setW(double w) { m_w = w; }
    [[nodiscard]] double h() const { return m_h; }
    void setH(double h) { m_h = h; }
    [[nodiscard]] int renders() const { return m_renders; }

private:
    double m_w = 60.0, m_h = 40.0;
    int m_renders = 0;
};

/// What the last frame drew: every vertex's position.
std::vector<std::array<float, 2>> drawnVertices() {
    std::vector<std::array<float, 2>> out;
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
        for (const ImDrawVert& v : list->VtxBuffer)
            out.push_back({v.pos.x, v.pos.y});
    return out;
}

/// The design a test runs in: its `theme { design = ... }`.
class CardFirstFrameTest : public ::testing::TestWithParam<const char*> {
protected:
    CardFirstFrameTest() {
        m_h.registerType<Blind>("Blind");
        m_h.registerType<test::LastItemProbe>("Last");
    }
    ~CardFirstFrameTest() override {
        setTheme(Theme{});
        applyPendingTheme();
    }
    void SetUp() override {
        run(std::format(R"(theme {{ design = "{}" }})", GetParam()));
        ASSERT_TRUE(applyPendingTheme());
        run("root = Column {}");
        frames(3); // the harness's own first frames (its window, the fonts)
    }

    void run(const std::string& code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    [[nodiscard]] test::LastItemProbe& last(const char* id) {
        test::LastItemProbe* p = m_h.instance<test::LastItemProbe>(id);
        EXPECT_NE(p, nullptr) << id;
        static test::LastItemProbe none;
        return p ? *p : none;
    }

    // Tall enough for every tree: part of what is out of view is drawn on one frame and culled on another.
    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.height = 4000.0f, .builtins = true}};
};

INSTANTIATE_TEST_SUITE_P(Designs, CardFirstFrameTest, ::testing::Values("material", "fluent"),
                         [](const auto& design) { return std::string{design.param}; });

TEST_P(CardFirstFrameTest, IsWhatTheSettledFrameDraws) {
    constexpr std::array<std::string_view, 16> trees = {
        // In a stack, a Row, an aligned stack, a grid cell.
        R"(Column { Card { variant = V, Text { "a" } }, Text { "after" } })",
        R"(Row { Card { variant = V, Text { "a" } }, Card { variant = V, Text { "two\nlines" } } })",
        R"(Column { align = "center", Card { variant = V, width = 200, Text { "a" } }, Text { "after" } })",
        R"(Grid { columns = 3, Card { variant = V, Text { "a" } }, Card { variant = V, Button { "b" } } })",
        R"(Column { ScrollView { height = 300, Card { variant = V, Text { "a" } }, Text { "after" } } })",
        // The benchmark's page: a Repeater's delegates in a Grid, a fill-width text in a Row.
        R"(Grid { columns = 4, spacing = 8, Repeater { model = { 1, 2, 3, 4, 5, 6 }, delegate = function(n)
               return Card { variant = V, padding = 12,
                   Row { Text { "Card " .. n, style = "bodyMedium", width = "fill" }, Button { "Button" } } } end } })",
        // Contents.
        R"(Column { Card { variant = V, Row { Text { "a", width = "fill" }, Button { "b" } } }, Text { "after" } })",
        R"(Column { Card { variant = V, Text { WORDS, wrap = true } }, Text { "after" } })",
        R"(Grid { columns = 7, Card { variant = V, Text { WORDS, wrap = true } }, Card { variant = V } })",
        R"(Column { Card { variant = V, spacing = 3, align = "end", Text { "a" }, Button { "b" } }, Text { "after" } })",
        R"(Column { Card { variant = V, TextField {}, Slider {}, Divider {} }, Text { "after" } })",
        R"(Column { Card { variant = V }, Card { variant = V, padding = 0 }, Text { "after" } })",
        // Nested.
        R"(Column { Card { variant = V, Text { "a" }, Card { variant = V, Text { WORDS, wrap = true } } },
                    Text { "after" } })",
        R"(Grid { columns = 2, Card { variant = V, Card { variant = V, Card { Text { "deep" } }, Button { "b" } } } })",
        // With a height of its own.
        R"(Column { Card { variant = V, height = 90, Text { "a" } }, Text { "after" } })",
        R"(Column { height = 300, Card { variant = V, height = "fill", Text { "a" } } })",
    };
    for (const std::string_view variant : {"elevated", "filled", "outlined"}) {
        for (const std::string_view tree : trees) {
            const std::string what = std::format("{}: {}", variant, tree);
            run(std::format("V = '{}'; WORDS = ('the quick brown fox jumps '):rep(12)", variant));
            run(std::format("root = {}", tree));
            frames();
            const auto first = drawnVertices();
            EXPECT_GT(secondsUntilFrame(), 0.0) << what; // nothing was placed by a size it didn't have
            frames(4);
            const auto settled = drawnVertices();
            EXPECT_EQ(first.size(), settled.size()) << what;
            EXPECT_TRUE(first == settled) << what;
        }
    }
    EXPECT_TRUE(luaui::errors().empty());
}

// At a scale where paddings, texts and columns aren't whole pixels too: wrapped text in a column of a fractional width,
// a padding of 16.25 px.
TEST_P(CardFirstFrameTest, FitsAtFractionalScales) {
    for (const float scale : {1.1f, 1.25f, 1.5f, 1.75f}) {
        setZoom(scale);
        reapplyTheme();
        for (const int padding : {12, 13}) {
            for (const int columns : {1, 3, 7}) {
                run(std::format(R"(
                    local words = ("the quick brown fox jumps "):rep(6)
                    root = Grid {{ columns = {1}, spacing = 5,
                        Card {{ padding = {0}, Text {{ words, wrap = true }}, Card {{ padding = {0}, Button {{ "b" }} }} }},
                        Card {{ padding = {0}, variant = "filled", Text {{ "a", style = "bodySmall" }} }},
                        Card {{ padding = {0}, variant = "outlined", Text {{ words, wrap = true }} }} }})",
                                padding, columns));
                frames();
                const auto first = drawnVertices();
                EXPECT_GT(secondsUntilFrame(), 0.0) << scale << " " << padding << " " << columns;
                frames(4);
                EXPECT_TRUE(first == drawnVertices()) << scale << " " << padding << " " << columns;
            }
        }
    }
    setZoom(1.0f);
    reapplyTheme();
    EXPECT_TRUE(luaui::errors().empty());
}

// A Card that comes back with other content than it had, or in another window, is drawn at its new height at once.
TEST_P(CardFirstFrameTest, ACardThatComesBackFitsWhatItHoldsNow) {
    run(R"(
        s = state { on = true, text = "one", inside = false }
        card = Card { variant = "filled", Text { text = function() return s.text end } }
        root = Column {
            Loader { item = function() return s.on and not s.inside and card or nil end },
            ScrollView { height = 200, Loader { item = function() return s.on and s.inside and card or nil end } },
            Text { "after" } })");
    frames(4);
    run("s.on = false");
    frames(3);
    run("s.on = true; s.text = 'one\\ntwo\\nthree'");
    frames();
    auto first = drawnVertices();
    frames(4);
    EXPECT_TRUE(first == drawnVertices());

    run("s.inside = true"); // another parent window: another child window
    frames();
    first = drawnVertices();
    frames(4);
    EXPECT_TRUE(first == drawnVertices());
    EXPECT_TRUE(luaui::errors().empty());
}

// A Card below the view on its first frame isn't laid out by ImGui: it keeps the height it was told until it is
// scrolled to, so what comes after it stays where it is.
TEST_P(CardFirstFrameTest, ACardOutOfViewKeepsItsHeight) {
    run(R"(root = Column { cull = false, Spacer { height = 4000 }, Last { id = "card", Card { Text { "a\nb\nc" } } } })");
    frames();
    const ImVec2 first = last("card").size();
    EXPECT_GT(first.y, 50.0f);
    frames(4);
    EXPECT_EQ(last("card").size().y, first.y);
}

// Content that can't tell its size (a custom element without an intrinsic size, a Grid, a Table): the Card is hidden on
// its first frame, but takes the space it needs, nested ones too, and the next frame, which it asks for, shows it.
TEST_P(CardFirstFrameTest, UnknownContentTakesItsSpaceUnseen) {
    for (const std::string_view variant : {"elevated", "filled", "outlined"}) {
        for (const std::string_view tree : {
                 R"(Card { variant = V, Blind {} })",
                 R"(Card { variant = V, Text { "a" }, Card { variant = V, Card { variant = V, Blind {} } } })",
                 R"(Card { variant = V, Grid { columns = 2, Text { "a" }, Text { "b" }, Text { "c" } } })",
                 R"(Table { columns = { "a", "b" }, rows = { { "1", "2" }, { "3", "4" } } })",
             }) {
            const std::string what = std::format("{}: {}", variant, tree);
            run(std::format("V = '{}'", variant));
            run(std::format(R"(box = Last {{ {} }}; after = Last {{ Text {{ "x" }} }}; root = Column {{ box, after }})",
                            tree));
            const std::uint64_t stale = layout::staleCount();
            frames();
            const ImVec2 size = last("box").size(), after = last("after").min();
            EXPECT_EQ(secondsUntilFrame(), 0.0) << what;
            EXPECT_GT(layout::staleCount(), stale) << what; // a resized window's frame is rendered again
            frames();
            const auto second = drawnVertices();
            frames(4);
            EXPECT_EQ(size.y, last("box").size().y) << what;
            EXPECT_EQ(after.y, last("after").min().y) << what;
            EXPECT_TRUE(second == drawnVertices()) << what;
            EXPECT_GT(secondsUntilFrame(), 0.0) << what;
        }
    }
    EXPECT_TRUE(luaui::errors().empty());
}

// A Card grows a frame after its content, whatever its variant: it asks for that frame itself, so it doesn't stay too
// small until the next input when a timer or a background result changed the content.
TEST_P(CardFirstFrameTest, ContentThatGrowsAsksForAFrame) {
    for (const std::string_view variant : {"elevated", "filled", "outlined"}) {
        run(std::format(R"(
            s = state {{ text = "one" }}
            card = Last {{ Card {{ variant = "{}", Text {{ text = function() return s.text end }} }} }}
            root = Column {{ card }})",
                        variant));
        frames(4);
        EXPECT_GT(secondsUntilFrame(), 0.0) << variant;
        const float before = last("card").size().y;
        run("s.text = 'one\\ntwo\\nthree'");
        frames();
        for (int n = 0; n < 10 && secondsUntilFrame() == 0.0; ++n)
            frames();
        const float settled = last("card").size().y;
        EXPECT_GT(settled, before + 20.0f) << variant;
        frames(4);
        EXPECT_EQ(last("card").size().y, settled) << variant;
    }
}

} // namespace
