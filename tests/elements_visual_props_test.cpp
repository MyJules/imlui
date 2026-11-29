// The common visual props (`opacity`, `offsetX`/`offsetY`, `scale`/`scaleX`/`scaleY`): applied by the renderer to
// the vertices an element drew (imlui.ui.draw_transform), never to its layout. A test element draws a rect of a color
// of its own, found again in the frame's draw data, so the tests see where it was drawn and at what alpha, next to
// where the layout put it. Renders headless ImGui frames (tests/support/headless_frame.cppm).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.theme.dpi;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.test.headless_frame;
import imlui.test.last_item_probe;

using namespace imlui;

namespace {

/// A w x h rect (pixels) in color `rgb` at alpha 200, recording where the layout placed it.
class Swatch final : public Element {
public:
    static void declare(TypeBuilder<Swatch>& type) {
        type.property("w", &Swatch::w, &Swatch::setW)
            .property("h", &Swatch::h, &Swatch::setH)
            .property("rgb", &Swatch::rgb, &Swatch::setRgb)
            .property("clip", &Swatch::clip, &Swatch::setClip);
    }
    void render(Frame& frame) override {
        m_pos = ImGui::GetCursorScreenPos();
        ImGui::Dummy({m_w, m_h});
        ImDrawList* list = frame.drawList();
        // A rect a little larger than the clip rect around it: cut to the swatch by its own clip rect.
        if (m_clip) list->PushClipRect(m_pos, {m_pos.x + m_w, m_pos.y + m_h}, true);
        const float grow = m_clip ? 4.0f : 0.0f;
        list->AddRectFilled({m_pos.x - grow, m_pos.y - grow}, {m_pos.x + m_w + grow, m_pos.y + m_h + grow},
                            color(m_rgb));
        if (m_clip) list->PopClipRect();
    }
    /// The packed color of `rgb` (0xRRGGBB) at alpha 200.
    [[nodiscard]] static ImU32 color(int rgb) {
        const auto c = static_cast<unsigned>(rgb);
        return imgui::col32((c >> 16) & 0xFFu, (c >> 8) & 0xFFu, c & 0xFFu, 200);
    }
    [[nodiscard]] float w() const { return m_w; }
    void setW(float w) { m_w = w; }
    [[nodiscard]] float h() const { return m_h; }
    void setH(float h) { m_h = h; }
    [[nodiscard]] int rgb() const { return m_rgb; }
    void setRgb(int rgb) { m_rgb = rgb; }
    [[nodiscard]] bool clip() const { return m_clip; }
    void setClip(bool clip) { m_clip = clip; }
    [[nodiscard]] ImVec2 pos() const { return m_pos; }

private:
    float m_w = 40.0f;
    float m_h = 20.0f;
    int m_rgb = 0x0C2238;
    bool m_clip = false;
    ImVec2 m_pos{-1.0f, -1.0f};
};

/// The vertices of one color in the frame's draw data, whatever their alpha.
struct Drawn {
    int count = 0;
    ImVec2 min{std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
    ImVec2 max{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest()};
    std::set<unsigned> alphas;
};

Drawn drawn(int rgb) {
    constexpr ImU32 alphaMask = ImU32{0xFF} << imgui::colAlphaShift;
    const ImU32 want = Swatch::color(rgb) & ~alphaMask;
    Drawn d;
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
        for (const ImDrawVert& v : list->VtxBuffer) {
            if ((v.col & ~alphaMask) != want) continue;
            ++d.count;
            d.min = {std::min(d.min.x, v.pos.x), std::min(d.min.y, v.pos.y)};
            d.max = {std::max(d.max.x, v.pos.x), std::max(d.max.y, v.pos.y)};
            d.alphas.insert((v.col & alphaMask) >> imgui::colAlphaShift);
        }
    return d;
}

/// The clip rects of the draw commands that draw vertices of one color.
std::vector<ImVec4> clipsOf(int rgb) {
    constexpr ImU32 alphaMask = ImU32{0xFF} << imgui::colAlphaShift;
    const ImU32 want = Swatch::color(rgb) & ~alphaMask;
    std::vector<ImVec4> clips;
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
        for (const ImDrawCmd& cmd : list->CmdBuffer)
            for (unsigned i = 0; i < cmd.ElemCount; ++i) {
                const unsigned vertex = cmd.VtxOffset + list->IdxBuffer[static_cast<int>(cmd.IdxOffset + i)];
                if ((list->VtxBuffer[static_cast<int>(vertex)].col & ~alphaMask) != want) continue;
                clips.push_back(cmd.ClipRect);
                break;
            }
    return clips;
}

/// The draw commands of every draw list in the frame.
int commands() {
    int n = 0;
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
        n += list->CmdBuffer.Size;
    return n;
}

class VisualPropsTest : public ::testing::Test {
protected:
    void SetUp() override {
        m_h.registerType<Swatch>("Swatch");
        m_h.registerType<test::LastItemProbe>("Last");
        luaui::clearErrors();
    }
    void TearDown() override { EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front(); }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    void frames(int n = 2) { m_h.renderFrames("root", n); }
    Swatch& swatch(std::string_view name) {
        Swatch* s = m_h.instance<Swatch>(name);
        EXPECT_NE(s, nullptr) << name;
        static Swatch none;
        return s ? *s : none;
    }
    test::LastItemProbe& last(std::string_view name) {
        test::LastItemProbe* p = m_h.instance<test::LastItemProbe>(name);
        EXPECT_NE(p, nullptr) << name;
        static test::LastItemProbe none;
        return p ? *p : none;
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

TEST_F(VisualPropsTest, UnsetPropsDrawWhereTheLayoutPutsAndCostNoDrawListWork) {
    run(R"(
        s = state { set = false }
        root = Last { id = "probe", Column {
            Swatch { id = "a", w = 40, h = 20,
                opacity = function() return s.set and 1 or nil end,
                offsetX = function() return s.set and 0 or nil end,
                scale = function() return s.set and 1 or nil end },
            Swatch { id = "b", rgb = 0x405060 } } })");
    frames();
    const Drawn a = drawn(0x0C2238);
    const ImVec2 at = swatch("a").pos();
    EXPECT_EQ(a.count, 4); // one filled rect, no anti-aliased fringe
    EXPECT_FLOAT_EQ(a.min.x, at.x);
    EXPECT_FLOAT_EQ(a.min.y, at.y);
    EXPECT_FLOAT_EQ(a.max.x, at.x + 40.0f);
    EXPECT_FLOAT_EQ(a.max.y, at.y + 20.0f);
    EXPECT_EQ(a.alphas, std::set<unsigned>{200});
    const int unset = commands();

    // Their defaults set (from bindings) leave the drawing alone as well: no draw command of their own.
    run("s.set = true");
    frames();
    const Drawn same = drawn(0x0C2238);
    EXPECT_FLOAT_EQ(same.min.x, a.min.x);
    EXPECT_FLOAT_EQ(same.max.y, a.max.y);
    EXPECT_EQ(same.alphas, std::set<unsigned>{200});
    EXPECT_EQ(commands(), unset);
}

TEST_F(VisualPropsTest, OffsetAndScaleMoveTheDrawingButNotTheLayout) {
    run(R"(
        s = state { on = false }
        root = Last { id = "probe", Column {
            Swatch { id = "a", w = 40, h = 20,
                offsetX = function() return s.on and 10 or 0 end,
                offsetY = function() return s.on and 5 or 0 end,
                scale = function() return s.on and 2 or 1 end },
            Swatch { id = "b", rgb = 0x405060 } } })");
    frames();
    const ImVec2 at = swatch("a").pos();
    const ImVec2 after = swatch("b").pos();
    const ImVec2 size = last("probe").size();
    const Drawn before = drawn(0x405060);

    run("s.on = true");
    frames();
    // The layout: the same slot, the same size in the layout cache (the probe measures the group), the sibling where
    // it was.
    EXPECT_FLOAT_EQ(swatch("a").pos().x, at.x);
    EXPECT_FLOAT_EQ(swatch("a").pos().y, at.y);
    EXPECT_FLOAT_EQ(swatch("b").pos().x, after.x);
    EXPECT_FLOAT_EQ(swatch("b").pos().y, after.y);
    EXPECT_FLOAT_EQ(last("probe").size().x, size.x);
    EXPECT_FLOAT_EQ(last("probe").size().y, size.y);
    // The drawing: twice the size about the rect's center (at.x + 20, at.y + 10), then moved by the offset in dp.
    const Drawn a = drawn(0x0C2238);
    const float cx = at.x + 20.0f + dp(10.0f);
    const float cy = at.y + 10.0f + dp(5.0f);
    EXPECT_FLOAT_EQ(a.min.x, cx - 40.0f);
    EXPECT_FLOAT_EQ(a.max.x, cx + 40.0f);
    EXPECT_FLOAT_EQ(a.min.y, cy - 20.0f);
    EXPECT_FLOAT_EQ(a.max.y, cy + 20.0f);
    // The sibling's drawing doesn't move with it.
    const Drawn b = drawn(0x405060);
    EXPECT_FLOAT_EQ(b.min.x, before.min.x);
    EXPECT_FLOAT_EQ(b.min.y, before.min.y);
}

TEST_F(VisualPropsTest, ScaleXAndScaleYMultiplyScale) {
    run(R"(root = Column { Swatch { id = "a", w = 40, h = 20, scale = 2, scaleX = 0.5 },
                           Swatch { id = "b", rgb = 0x405060, w = 40, h = 20, scaleY = 3 } })");
    frames();
    const Drawn a = drawn(0x0C2238);
    EXPECT_FLOAT_EQ(a.max.x - a.min.x, 40.0f);
    EXPECT_FLOAT_EQ(a.max.y - a.min.y, 40.0f);
    EXPECT_FLOAT_EQ((a.min.x + a.max.x) * 0.5f, swatch("a").pos().x + 20.0f);
    const Drawn b = drawn(0x405060);
    EXPECT_FLOAT_EQ(b.max.x - b.min.x, 40.0f);
    EXPECT_FLOAT_EQ(b.max.y - b.min.y, 60.0f);
}

TEST_F(VisualPropsTest, OpacityScalesTheAlphaOfTheVertices) {
    run(R"(root = Column { Swatch { id = "a", opacity = 0.5 }, Swatch { id = "b", rgb = 0x405060 } })");
    frames();
    EXPECT_EQ(drawn(0x0C2238).alphas, std::set<unsigned>{100});
    EXPECT_EQ(drawn(0x405060).alphas, std::set<unsigned>{200}); // the sibling's own
}

TEST_F(VisualPropsTest, NestedOpacitiesMultiply) {
    run(R"(root = Column { opacity = 0.5,
        Swatch { opacity = 0.5 },
        Column { Swatch { rgb = 0x405060 } } })");
    frames();
    EXPECT_EQ(drawn(0x0C2238).alphas, std::set<unsigned>{50});
    EXPECT_EQ(drawn(0x405060).alphas, std::set<unsigned>{100});
}

TEST_F(VisualPropsTest, OpacityIsClampedAndNonFiniteValuesAreIgnored) {
    run(R"(
        s = state { o = 2 }
        root = Column { Swatch { id = "a", opacity = bind(s, "o") } })");
    frames();
    EXPECT_EQ(drawn(0x0C2238).alphas, std::set<unsigned>{200});
    run("s.o = 0/0");
    frames();
    EXPECT_EQ(drawn(0x0C2238).alphas, std::set<unsigned>{200});
    run("s.o = 'half'");
    frames();
    EXPECT_EQ(drawn(0x0C2238).alphas, std::set<unsigned>{200});
    // 0 (and below): invisible, but still laid out and drawn, so a fade can bring it in.
    run("s.o = -1");
    frames();
    const Drawn a = drawn(0x0C2238);
    EXPECT_EQ(a.count, 4);
    EXPECT_EQ(a.alphas, std::set<unsigned>{0});
    run("s.o = 0.25");
    frames();
    EXPECT_EQ(drawn(0x0C2238).alphas, std::set<unsigned>{50});
}

TEST_F(VisualPropsTest, BindingsAreReadEveryFrame) {
    run(R"(
        s = state { x = 0, o = 1 }
        root = Column { Swatch { id = "a", offsetX = bind(s, "x"), opacity = function() return s.o end } })");
    frames();
    const float x = drawn(0x0C2238).min.x;
    run("s.x = 7; s.o = 0.5");
    frames();
    EXPECT_FLOAT_EQ(drawn(0x0C2238).min.x, x + dp(7.0f));
    EXPECT_EQ(drawn(0x0C2238).alphas, std::set<unsigned>{100});
}

TEST_F(VisualPropsTest, ChildWindowsFollowTheElement) {
    // A Card draws its content in a child window, with a draw list of its own.
    run(R"(
        s = state { on = false }
        root = Column { Card { id = "card", opacity = function() return s.on and 0.5 or 1 end,
                               offsetY = function() return s.on and 8 or 0 end,
                               Swatch { id = "a" } } })");
    frames();
    const Drawn before = drawn(0x0C2238);
    ASSERT_EQ(before.count, 4);
    run("s.on = true");
    frames();
    const Drawn a = drawn(0x0C2238);
    EXPECT_FLOAT_EQ(a.min.x, before.min.x);
    EXPECT_FLOAT_EQ(a.min.y, before.min.y + dp(8.0f));
    EXPECT_EQ(a.alphas, std::set<unsigned>{100});
    // The child window's clip rects moved with it: the swatch isn't cut where the card's content was.
    const std::vector<ImVec4> clips = clipsOf(0x0C2238);
    ASSERT_EQ(clips.size(), 1u);
    EXPECT_LE(clips[0].y, a.min.y);
    EXPECT_GE(clips[0].w, a.max.y);
}

TEST_F(VisualPropsTest, AMovedElementsOwnClipRectMovesWithIt) {
    // The swatch clips itself to its rect, and draws 4px past it on every side: what shows is its rect, moved.
    run(R"(
        s = state { x = 0 }
        root = Column { Swatch { id = "a", w = 40, h = 20, clip = true, offsetX = bind(s, "x") },
                        Swatch { id = "b", rgb = 0x405060 } })");
    frames();
    const ImVec2 at = swatch("a").pos();
    std::vector<ImVec4> clips = clipsOf(0x0C2238);
    ASSERT_EQ(clips.size(), 1u);
    EXPECT_FLOAT_EQ(clips[0].x, at.x);
    EXPECT_FLOAT_EQ(clips[0].z, at.x + 40.0f);
    const std::vector<ImVec4> sibling = clipsOf(0x405060);
    ASSERT_EQ(sibling.size(), 1u);

    run("s.x = 30");
    frames();
    clips = clipsOf(0x0C2238);
    ASSERT_EQ(clips.size(), 1u);
    EXPECT_FLOAT_EQ(clips[0].x, at.x + dp(30.0f));
    EXPECT_FLOAT_EQ(clips[0].z, at.x + 40.0f + dp(30.0f));
    EXPECT_FLOAT_EQ(clips[0].y, at.y);
    EXPECT_FLOAT_EQ(clips[0].w, at.y + 20.0f);
    // What is drawn after it keeps the clip rect it had: the moved one isn't left current.
    const std::vector<ImVec4> after = clipsOf(0x405060);
    ASSERT_EQ(after.size(), 1u);
    EXPECT_FLOAT_EQ(after[0].x, sibling[0].x);
    EXPECT_FLOAT_EQ(after[0].z, sibling[0].z);
}
