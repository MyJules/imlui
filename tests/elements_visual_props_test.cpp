// The common visual props (`opacity`, `offsetX`/`offsetY`, `scale`/`scaleX`/`scaleY`): applied by the renderer to
// the vertices an element drew (imlui.runtime.draw_transform), never to its layout. A test element draws a rect of a
// color of its own, found again in the frame's draw data, so the tests see where it was drawn and at what alpha, next
// to where the layout put it. Renders headless ImGui frames (tests/support/headless_frame.cppm).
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

/// A w x h rect (pixels) in color `rgb` at alpha 200, recording where the layout placed it and the clip rect in force.
/// `clip` cuts it to its own rect (it draws 4px past it), `cw` x `ch` (with `cx`, `cy`: from the window's top-left)
/// to a fixed clip rect; `fg` draws it on the foreground draw list; `boom` throws once it has drawn.
class Swatch final : public Element {
public:
    static void declare(TypeBuilder<Swatch>& type) {
        type.property("w", &Swatch::w, &Swatch::setW)
            .property("h", &Swatch::h, &Swatch::setH)
            .property("rgb", &Swatch::rgb, &Swatch::setRgb)
            .property("clip", &Swatch::clip, &Swatch::setClip)
            .property("cx", &Swatch::cx, &Swatch::setCx)
            .property("cy", &Swatch::cy, &Swatch::setCy)
            .property("cw", &Swatch::cw, &Swatch::setCw)
            .property("ch", &Swatch::ch, &Swatch::setCh)
            .property("fg", &Swatch::fg, &Swatch::setFg)
            .property("boom", &Swatch::boom, &Swatch::setBoom);
    }
    void render(Frame& frame) override {
        m_pos = ImGui::GetCursorScreenPos();
        ImGui::Dummy({m_w, m_h});
        ImDrawList* list = m_fg ? ImGui::GetForegroundDrawList() : frame.drawList();
        m_clipAt = list->_CmdHeader.ClipRect;
        const ImVec2 window = ImGui::GetWindowPos();
        const bool fixed = m_cw > 0.0f && m_ch > 0.0f;
        // A rect a little larger than the clip rect around it: cut to the swatch by its own clip rect.
        if (m_clip) list->PushClipRect(m_pos, {m_pos.x + m_w, m_pos.y + m_h}, true);
        if (fixed)
            list->PushClipRect({window.x + m_cx, window.y + m_cy}, {window.x + m_cx + m_cw, window.y + m_cy + m_ch});
        const float grow = m_clip ? 4.0f : 0.0f;
        list->AddRectFilled({m_pos.x - grow, m_pos.y - grow}, {m_pos.x + m_w + grow, m_pos.y + m_h + grow},
                            color(m_rgb));
        if (fixed) list->PopClipRect();
        if (m_clip) list->PopClipRect();
        if (m_boom) throw std::runtime_error("swatch exploded");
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
    [[nodiscard]] float cx() const { return m_cx; }
    void setCx(float v) { m_cx = v; }
    [[nodiscard]] float cy() const { return m_cy; }
    void setCy(float v) { m_cy = v; }
    [[nodiscard]] float cw() const { return m_cw; }
    void setCw(float v) { m_cw = v; }
    [[nodiscard]] float ch() const { return m_ch; }
    void setCh(float v) { m_ch = v; }
    [[nodiscard]] bool fg() const { return m_fg; }
    void setFg(bool fg) { m_fg = fg; }
    [[nodiscard]] bool boom() const { return m_boom; }
    void setBoom(bool boom) { m_boom = boom; }
    [[nodiscard]] ImVec2 pos() const { return m_pos; }
    /// The clip rect in force on its draw list when it rendered.
    [[nodiscard]] ImVec4 clipAt() const { return m_clipAt; }

private:
    float m_w = 40.0f;
    float m_h = 20.0f;
    int m_rgb = 0x0C2238;
    bool m_clip = false;
    float m_cx = 0.0f, m_cy = 0.0f, m_cw = 0.0f, m_ch = 0.0f;
    bool m_fg = false;
    bool m_boom = false;
    ImVec2 m_pos{-1.0f, -1.0f};
    ImVec4 m_clipAt{};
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

TEST_F(VisualPropsTest, MovedElementsShareADrawCommand) {
    run(R"(
        s = state { on = false }
        local function moved(rgb)
            return Swatch { rgb = rgb, w = 40, h = 20, offsetX = function() return s.on and 10 or 0 end }
        end
        root = Column { Swatch {}, moved(0x405060), moved(0x506070), moved(0x607080), Swatch { rgb = 0x708090 } })");
    frames();
    const int still = commands();
    const float x = drawn(0x607080).min.x;
    run("s.on = true");
    frames();
    EXPECT_EQ(commands(), still);
    EXPECT_FLOAT_EQ(drawn(0x607080).min.x, x + dp(10.0f));
    EXPECT_EQ(drawn(0x708090).count, 4); // what is drawn after them is still there
}

TEST_F(VisualPropsTest, AMovedElementThatIsCutKeepsItsDrawCommand) {
    // The card cuts the wide swatch; moved left, its clip rect moves along and must still cut it.
    run(R"(
        s = state { on = false }
        root = Column { Swatch {}, Card { width = 100, height = 60,
            Column { offsetX = function() return s.on and -10 or 0 end,
                     Swatch { rgb = 0x405060, w = 400, h = 20 } },
            Swatch { rgb = 0x506070, w = 20, h = 10 } } })");
    frames();
    const std::vector<ImVec4> still = clipsOf(0x405060);
    const std::vector<ImVec4> sibling = clipsOf(0x506070);
    ASSERT_EQ(still.size(), 1u);
    const int before = commands();
    run("s.on = true");
    frames();
    EXPECT_GT(commands(), before);
    const std::vector<ImVec4> clips = clipsOf(0x405060);
    ASSERT_EQ(clips.size(), 1u);
    EXPECT_LT(clips[0].z, drawn(0x405060).max.x); // it cuts
    ASSERT_EQ(clipsOf(0x506070).size(), 1u);
    EXPECT_FLOAT_EQ(clipsOf(0x506070)[0].x, sibling.at(0).x);
    EXPECT_FLOAT_EQ(clipsOf(0x506070)[0].z, sibling.at(0).z);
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
    const std::vector<ImVec4> unmoved = clipsOf(0x0C2238);
    ASSERT_EQ(unmoved.size(), 1u);
    run("s.on = true");
    frames();
    const Drawn a = drawn(0x0C2238);
    EXPECT_FLOAT_EQ(a.min.x, before.min.x);
    EXPECT_FLOAT_EQ(a.min.y, before.min.y + dp(8.0f));
    EXPECT_EQ(a.alphas, std::set<unsigned>{100});
    // The child window's clip rects moved with it: the swatch isn't cut where the card's content was.
    const std::vector<ImVec4> clips = clipsOf(0x0C2238);
    ASSERT_EQ(clips.size(), 1u);
    EXPECT_FLOAT_EQ(clips[0].x, unmoved[0].x);
    EXPECT_FLOAT_EQ(clips[0].y, unmoved[0].y + dp(8.0f));
    EXPECT_FLOAT_EQ(clips[0].w, unmoved[0].w + dp(8.0f));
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

namespace {

/// Whether `clip` holds all of `d`'s vertices.
bool holds(ImVec4 clip, const Drawn& d) {
    return clip.x <= d.min.x && clip.y <= d.min.y && clip.z >= d.max.x && clip.w >= d.max.y;
}

/// Whether `outer` holds `inner`.
bool holds(ImVec4 outer, ImVec4 inner) {
    return outer.x <= inner.x && outer.y <= inner.y && outer.z >= inner.z && outer.w >= inner.w;
}

/// Whether `clip` shows nothing.
bool empty(ImVec4 clip) { return clip.z <= clip.x || clip.w <= clip.y; }

/// The vertices of every draw list in the frame.
int vertices() {
    int n = 0;
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
        n += list->VtxBuffer.Size;
    return n;
}

bool hasError(std::string_view part) {
    return std::ranges::any_of(luaui::errors(),
                               [&](const std::string& e) { return e.find(part) != std::string::npos; });
}

} // namespace

TEST_F(VisualPropsTest, NestedMovesCompose) {
    run(R"(
        s = state { on = false }
        root = Column { Column { id = "outer", offsetX = function() return s.on and 10 or 0 end,
                                 scale = function() return s.on and 2 or 1 end,
            Swatch { id = "a", w = 40, h = 20, offsetX = function() return s.on and 5 or 0 end } } })");
    frames();
    const ImVec2 at = swatch("a").pos();
    run("s.on = true");
    frames();
    // The inner offset first, then the outer scale about the outer column's center (the swatch's) and its offset.
    const float cx = at.x + 20.0f;
    const Drawn a = drawn(0x0C2238);
    EXPECT_FLOAT_EQ(a.min.x, cx + (at.x + dp(5.0f) - cx) * 2.0f + dp(10.0f));
    EXPECT_FLOAT_EQ(a.max.x, cx + (at.x + 40.0f + dp(5.0f) - cx) * 2.0f + dp(10.0f));
    EXPECT_FLOAT_EQ(a.max.y - a.min.y, 40.0f);
}

TEST_F(VisualPropsTest, AScaledElementsClipRectScalesWithIt) {
    run(R"(root = Column { Swatch { id = "a", w = 40, h = 20, clip = true, scale = 2, offsetX = 100, offsetY = 100 } })");
    frames();
    const ImVec2 at = swatch("a").pos();
    const std::vector<ImVec4> clips = clipsOf(0x0C2238);
    ASSERT_EQ(clips.size(), 1u);
    // Its own rect, twice the size about its center, moved.
    EXPECT_FLOAT_EQ(clips[0].x, at.x + 20.0f - 40.0f + dp(100.0f));
    EXPECT_FLOAT_EQ(clips[0].z, at.x + 20.0f + 40.0f + dp(100.0f));
    EXPECT_FLOAT_EQ(clips[0].y, at.y + 10.0f - 20.0f + dp(100.0f));
    EXPECT_FLOAT_EQ(clips[0].w, at.y + 10.0f + 20.0f + dp(100.0f));
}

// A scale that lands a clip rect on a fraction of a pixel rounds it out to whole pixels: a renderer's scissor is whole
// pixels, cut from the fraction, so the content lost up to a pixel at its right and bottom where the element's own
// background still reached (imlui-steam: a line of the card's color past a hovered capsule's art, at scale 1.03).
TEST_F(VisualPropsTest, AScaledClipRectIsRoundedOutToWholePixels) {
    run(R"(root = Column { Swatch { id = "a", w = 41, h = 23, clip = true, scale = 1.03, offsetX = 0.3 } })");
    frames();
    const ImVec2 at = swatch("a").pos();
    const std::vector<ImVec4> clips = clipsOf(0x0C2238);
    ASSERT_EQ(clips.size(), 1u);
    const ImVec4 c = clips[0];
    for (const float v : {c.x, c.y, c.z, c.w})
        EXPECT_EQ(v, std::floor(v)) << v;
    // It holds the scaled rect (about the center, moved by the offset): nothing of the content is cut.
    const float cx = at.x + 20.5f + dp(0.3f), cy = at.y + 11.5f;
    EXPECT_LE(c.x, cx - 20.5f * 1.03f);
    EXPECT_GE(c.z, cx + 20.5f * 1.03f);
    EXPECT_LE(c.y, cy - 11.5f * 1.03f);
    EXPECT_GE(c.w, cy + 11.5f * 1.03f);
}

TEST_F(VisualPropsTest, ScaleZeroAndNegativeScales) {
    run(R"(root = Column { Swatch { id = "a", w = 40, h = 20, scale = 0, offsetY = 100 },
                           Swatch { id = "b", rgb = 0x405060, w = 40, h = 20, clip = true, scaleX = -1 } })");
    frames();
    // 0: every vertex at the center, nothing to see but nothing broken.
    const ImVec2 at = swatch("a").pos();
    const Drawn a = drawn(0x0C2238);
    EXPECT_EQ(a.count, 4);
    EXPECT_FLOAT_EQ(a.min.x, at.x + 20.0f);
    EXPECT_FLOAT_EQ(a.max.x, at.x + 20.0f);
    EXPECT_FLOAT_EQ(a.min.y, at.y + 10.0f + dp(100.0f));
    for (const ImVec4& c : clipsOf(0x0C2238)) {
        EXPECT_LE(c.x, c.z);
        EXPECT_LE(c.y, c.w);
    }
    // Negative: mirrored about the center (the same rect here); its clip rect is a rect, not an inverted one.
    const ImVec2 bt = swatch("b").pos();
    const Drawn b = drawn(0x405060);
    EXPECT_FLOAT_EQ(b.min.x, bt.x - 4.0f);
    EXPECT_FLOAT_EQ(b.max.x, bt.x + 44.0f);
    const std::vector<ImVec4> clips = clipsOf(0x405060);
    ASSERT_EQ(clips.size(), 1u);
    EXPECT_FLOAT_EQ(clips[0].x, bt.x);
    EXPECT_FLOAT_EQ(clips[0].z, bt.x + 40.0f);
}

TEST_F(VisualPropsTest, AHugeScaleOrOffsetIsClamped) {
    // A finite scale that would put the vertices at infinity, and an offset that would in pixels.
    run(R"(root = Column { Swatch { id = "a", w = 40, h = 20, scale = 3e38 },
                           Swatch { id = "b", rgb = 0x405060, offsetX = 1e300, scaleY = -1e300 } })");
    frames();
    const Drawn a = drawn(0x0C2238);
    ASSERT_EQ(a.count, 4);
    EXPECT_TRUE(std::isfinite(a.min.x) && std::isfinite(a.max.x) && std::isfinite(a.min.y) && std::isfinite(a.max.y));
    EXPECT_FLOAT_EQ(a.max.x - a.min.x, 40.0f * 1e4f); // the scale is at most 1e4
    const Drawn b = drawn(0x405060);
    ASSERT_EQ(b.count, 4);
    EXPECT_TRUE(std::isfinite(b.min.x) && std::isfinite(b.max.x) && std::isfinite(b.min.y) && std::isfinite(b.max.y));
    EXPECT_FLOAT_EQ(b.min.x, swatch("b").pos().x + dp(1e6f)); // an offset at most 1e6 dp
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
        for (const ImDrawCmd& cmd : list->CmdBuffer)
            EXPECT_TRUE(std::isfinite(cmd.ClipRect.x) && std::isfinite(cmd.ClipRect.z));
}

TEST_F(VisualPropsTest, ABoxLayerMovedPastItsRectStillShows) {
    // A later layer renders in a child window of its own, cut to its rect (and a bleed): moved, it is cut to the box's
    // clip rect instead, like the inline layer.
    run(R"(
        s = state { y = 0 }
        root = Column { Box { height = 300,
            Swatch { id = "base", rgb = 0x405060, w = 300, h = 300 },
            Swatch { id = "a", w = 40, h = 20, offsetY = bind(s, "y") } } })");
    frames(3);
    const Drawn before = drawn(0x0C2238);
    ASSERT_EQ(before.count, 4);
    run("s.y = 200");
    frames();
    const Drawn a = drawn(0x0C2238);
    EXPECT_FLOAT_EQ(a.min.y, before.min.y + dp(200.0f));
    const std::vector<ImVec4> clips = clipsOf(0x0C2238);
    ASSERT_EQ(clips.size(), 1u);
    EXPECT_TRUE(holds(clips[0], a)) << clips[0].y << " " << clips[0].w << " " << a.min.y;
}

TEST_F(VisualPropsTest, AMovedGridCellKeepsItsColumnsClipRect) {
    // ImGui merges a table's column channels that drew one command into one with a clip rect of them all: a moved cell
    // must not be (it may draw into the next column), nor widen that clip rect when it moves away.
    run(R"(
        s = state { x = 0 }
        root = Column { Grid { columns = 2,
            Swatch { id = "a", w = 40, h = 20, offsetX = bind(s, "x") },
            Swatch { id = "b", rgb = 0x405060, w = 40, h = 20 } } })");
    frames();
    const std::vector<ImVec4> unmoved = clipsOf(0x405060);
    ASSERT_EQ(unmoved.size(), 1u);
    const ImVec4 column = swatch("a").clipAt();
    // Into the next column: cut at its own column's edge.
    run("s.x = (" + std::to_string(column.z - column.x) + ") / " + std::to_string(dp(1.0f)) + " - 20");
    frames();
    std::vector<ImVec4> clips = clipsOf(0x0C2238);
    ASSERT_EQ(clips.size(), 1u);
    EXPECT_LE(clips[0].z, column.z);
    EXPECT_GE(clips[0].x, column.x);
    // Far past the window: nothing of it shows, and the next cell's clip rect is the same.
    run("s.x = 5000");
    frames();
    clips = clipsOf(0x0C2238);
    ASSERT_EQ(clips.size(), 1u);
    EXPECT_TRUE(holds(column, clips[0]));
    EXPECT_GE(drawn(0x0C2238).min.x, clips[0].z);
    const std::vector<ImVec4> b = clipsOf(0x405060);
    ASSERT_EQ(b.size(), 1u);
    EXPECT_FLOAT_EQ(b[0].z, unmoved[0].z);
    EXPECT_FLOAT_EQ(b[0].x, unmoved[0].x);
}

TEST_F(VisualPropsTest, AGridWithoutClipLetsAMovedCellReachPastItsColumn) {
    // Grid { clip = false }: no clip rect per column, so what a cell draws past its column shows (a hover's growth,
    // imlui-steam's capsules scaled 1.03 were cut at their cells' edges); the window's clip rect still holds it.
    run(R"(
        s = state { x = 0 }
        root = Column { Grid { columns = 2, clip = false,
            Swatch { id = "a", w = 40, h = 20, offsetX = bind(s, "x") },
            Swatch { id = "b", rgb = 0x405060, w = 40, h = 20 } } })");
    frames();
    // Into the next column: 20dp past where the second cell's swatch starts.
    const float next = drawn(0x405060).min.x;
    const float start = drawn(0x0C2238).min.x;
    run("s.x = (" + std::to_string(next - start) + ") / " + std::to_string(dp(1.0f)) + " - 20");
    frames();
    const std::vector<ImVec4> clips = clipsOf(0x0C2238);
    ASSERT_EQ(clips.size(), 1u);
    EXPECT_GT(drawn(0x0C2238).max.x, next) << "it reaches into the next column";
    EXPECT_GE(clips[0].z, drawn(0x0C2238).max.x) << "and all of it shows";
}

TEST_F(VisualPropsTest, TheFirstCommandIsntTakenByWhatWasDrawnBefore) {
    // Both swatches clip to the same rect: ImGui would draw the second into the first's command, whose clip rect
    // stays.
    run(R"(
        s = state { x = 0 }
        root = Column { Swatch { id = "p", rgb = 0x405060, cw = 300, ch = 300 },
                        Swatch { id = "a", cw = 300, ch = 300, offsetX = bind(s, "x") } })");
    frames();
    run("s.x = 30");
    frames();
    const float left = ImGui::GetMainViewport()->Pos.x; // the harness window's
    const std::vector<ImVec4> clips = clipsOf(0x0C2238);
    ASSERT_FALSE(clips.empty());
    for (const ImVec4& c : clips)
        EXPECT_FLOAT_EQ(c.x, left + dp(30.0f));
    const std::vector<ImVec4> p = clipsOf(0x405060);
    ASSERT_EQ(p.size(), 1u);
    EXPECT_FLOAT_EQ(p[0].x, left);
}

TEST_F(VisualPropsTest, TheFirstCommandIsntMergedAwayByATable) {
    // A moved Grid: its table merges its column channels back into the draw list, into the command before the grid's
    // first when their clip rects match. On its first frame, when its size isn't known yet and the clip rect isn't
    // widened (AShrunkElementShowsWhatIsBelowTheWindow), its clip rect is the window's, moved and cut to the window's.
    // (Taller than the window: its commands would join the one before if nothing were cut.)
    run(R"(root = Column { Swatch { id = "p", rgb = 0x405060 },
                           Grid { columns = 1, offsetY = 30, Swatch { id = "a", h = 5000 } } })");
    frames(1);
    const std::vector<ImVec4> p = clipsOf(0x405060);
    ASSERT_EQ(p.size(), 1u);
    const std::vector<ImVec4> clips = clipsOf(0x0C2238);
    ASSERT_EQ(clips.size(), 1u);
    EXPECT_FLOAT_EQ(clips[0].y, p[0].y + dp(30.0f));
    EXPECT_FLOAT_EQ(clips[0].w, p[0].w);
}

TEST_F(VisualPropsTest, AnErrorThatCutsTheRenderShortStillFadesAndMoves) {
    run(R"(
        boom = Swatch { id = "b", rgb = 0x405060, boom = true }
        root = Column { Column { opacity = 0, offsetX = 10, Swatch { id = "a" }, boom },
                        Column { opacity = 0, Grid { columns = 2, Swatch { id = "c", rgb = 0x706050 },
                                                     Swatch { rgb = 0x102030, boom = true } } } })");
    frames(1);
    EXPECT_TRUE(hasError("swatch exploded"));
    const Drawn a = drawn(0x0C2238);
    ASSERT_EQ(a.count, 4);
    EXPECT_EQ(a.alphas, std::set<unsigned>{0});
    EXPECT_FLOAT_EQ(a.min.x, swatch("a").pos().x + dp(10.0f));
    EXPECT_EQ(drawn(0x405060).alphas, std::set<unsigned>{0});
    // In a table, with another of its draw channels in the draw list.
    run("boom.boom = false");
    luaui::clearErrors();
    frames(1);
    EXPECT_TRUE(hasError("swatch exploded"));
    const Drawn c = drawn(0x706050);
    ASSERT_EQ(c.count, 4);
    EXPECT_EQ(c.alphas, std::set<unsigned>{0});
    EXPECT_EQ(drawn(0x102030).alphas, std::set<unsigned>{0});
    luaui::clearErrors();
}

TEST_F(VisualPropsTest, TheForegroundDrawListFollowsTheElement) {
    // A Slider's value bubble draws on the foreground draw list.
    run(R"(root = Column { Column { offsetX = 10, opacity = 0.5,
                                    Swatch { id = "a", fg = true, offsetX = 5, opacity = 0.5 } },
                           Swatch { id = "b", rgb = 0x405060, fg = true } })");
    frames();
    const Drawn a = drawn(0x0C2238);
    ASSERT_EQ(a.count, 4);
    EXPECT_FLOAT_EQ(a.min.x, swatch("a").pos().x + dp(15.0f));
    EXPECT_EQ(a.alphas, std::set<unsigned>{50});
    // Its clip rect stays the foreground's (the whole viewport).
    const std::vector<ImVec4> clips = clipsOf(0x0C2238);
    ASSERT_EQ(clips.size(), 1u);
    EXPECT_FLOAT_EQ(clips[0].x, swatch("a").clipAt().x);
    EXPECT_FLOAT_EQ(clips[0].z, swatch("a").clipAt().z);
    // What is drawn there after it isn't.
    const Drawn b = drawn(0x405060);
    EXPECT_FLOAT_EQ(b.min.x, swatch("b").pos().x);
    EXPECT_EQ(b.alphas, std::set<unsigned>{200});
}

TEST_F(VisualPropsTest, RenderedUnseenAMovedElementStaysUnseen) {
    // A Box's later layer renders unseen on its first frame (its size isn't known): under an empty clip rect.
    run(R"(root = Column { Box { height = 100, Swatch { rgb = 0x405060 },
                                 Swatch { id = "a", opacity = 0.5, offsetX = 50, scale = 0.5 } } })");
    frames(1);
    const Drawn a = drawn(0x0C2238);
    EXPECT_EQ(a.alphas, std::set<unsigned>{100});
    const std::vector<ImVec4> clips = clipsOf(0x0C2238);
    ASSERT_FALSE(clips.empty());
    for (const ImVec4& c : clips)
        EXPECT_TRUE(empty(c));
    frames(2);
    for (const ImVec4& c : clipsOf(0x0C2238))
        EXPECT_FALSE(empty(c));
}

TEST_F(VisualPropsTest, TrulyUnsetPropsCostNoDrawListWork) {
    // Unset (not a binding that returns nil): one raw lookup each and nothing done to the drawing, the same draw
    // commands and vertices as with their defaults written out.
    run(R"(
        s = state { set = false }
        local function look(t)
            if s.set then t.opacity, t.offsetX, t.offsetY, t.scale, t.scaleX, t.scaleY = 1, 0, 0, 1, 1, 1 end
            return t
        end
        tree = function(id) return Column { look(Swatch { id = id }), look(Swatch { rgb = 0x405060 }) } end
        root = tree("a"))");
    frames();
    const ImVec2 at = swatch("a").pos();
    const Drawn a = drawn(0x0C2238);
    EXPECT_EQ(a.count, 4);
    EXPECT_FLOAT_EQ(a.min.x, at.x);
    EXPECT_FLOAT_EQ(a.max.y, at.y + 20.0f);
    EXPECT_EQ(a.alphas, std::set<unsigned>{200});
    const int unset = commands();
    const int drawnVertices = vertices();
    run("s.set = true; root = tree()");
    frames();
    EXPECT_EQ(commands(), unset);
    EXPECT_EQ(vertices(), drawnVertices);
    // "Raw" honours a script's own metatable (an element made from a prototype), like every property read.
    run(R"(
        local proto = { opacity = 0.5 }
        root = Column { setmetatable(Swatch {}, { __index = proto }) })");
    frames();
    EXPECT_EQ(drawn(0x0C2238).alphas, std::set<unsigned>{100});
}

TEST_F(VisualPropsTest, AShrunkElementShowsWhatIsBelowTheWindow) {
    // ImGui and imlui cull against the layout, not where the drawing goes: shrunk, the lower swatch, out of view in the
    // layout, lands in view, and is drawn.
    // Unmoved, the lower swatch is past the culling margin below the window.
    run(R"(root = Column { scale = 0.5, offsetY = -200, spacing = 0,
                           Swatch { id = "top", rgb = 0x405060, w = 100, h = 700 },
                           Swatch { id = "low", w = 100, h = 300 } })");
    frames(4);
    const Drawn low = drawn(0x0C2238);
    ASSERT_EQ(low.count, 4);
    EXPECT_LT(low.min.y, ImGui::GetMainViewport()->Size.y);
}

TEST_F(VisualPropsTest, AShrunkTextShowsItsLowerLines) {
    // The lines outside the clip rect are culled. 35 lines of 24px, in a window 600px tall: 25 show, and all of them
    // when shrunk around their middle, which stays inside the window.
    std::string lines;
    for (int i = 0; i < 35; ++i)
        lines += "line " + std::to_string(i) + " abcdefghijklmnopqrstuvwxyz\\n";
    run("s = state { k = 1 } root = Column { Text { text = \"" + lines + "\", scale = bind(s, \"k\") } }");
    frames();
    const int full = vertices();
    run("s.k = 0.25");
    frames();
    EXPECT_GT(vertices(), full + 500);
}

// The renderer reads only the fields of the visual props (and `enter`, `exit`) that an element table holds, known from
// its stamp (imlui::visualKeys(), kept by the type registry): what a table gets after it rendered without them must be
// seen on the next frame, however it got there.
TEST_F(VisualPropsTest, AFieldWrittenAfterTheTableRenderedWithoutItIsSeen) {
    run(R"(
        a = Swatch { id = "a" }
        root = Column { a, Swatch { rgb = 0x405060 } })");
    frames();
    const ImVec2 at = swatch("a").pos();
    EXPECT_EQ(drawn(0x0C2238).alphas, std::set<unsigned>{200});
    run("a.opacity = 0.5"); // a plain write
    frames(1);
    EXPECT_EQ(drawn(0x0C2238).alphas, std::set<unsigned>{100});
    run("a.opacity = nil");
    frames(1);
    EXPECT_EQ(drawn(0x0C2238).alphas, std::set<unsigned>{200});
    run(R"(rawset(a, "offsetX", 10))"); // a raw one
    frames(1);
    EXPECT_FLOAT_EQ(drawn(0x0C2238).min.x, at.x + dp(10.0f));
    run(R"(rawset(a, "offsetX", nil); rawset(a, "scaleY", 2))");
    frames(1);
    const Drawn d = drawn(0x0C2238);
    EXPECT_FLOAT_EQ(d.min.x, at.x);
    EXPECT_FLOAT_EQ(d.max.y - d.min.y, 40.0f);
    EXPECT_EQ(d.alphas, std::set<unsigned>{200});
}

// A raw write during a frame, which luaui::changes() doesn't count (a binding of an element rendered before it), is
// seen on that frame: the render's check stamps the table again.
TEST_F(VisualPropsTest, ARawWriteDuringTheFrameIsSeenOnIt) {
    run(R"(
        s = state { go = false }
        a = Swatch { id = "a" }
        root = Column {
            Swatch { rgb = 0x405060, w = function() if s.go then rawset(a, "opacity", 0.5) end return 40 end },
            a })");
    frames();
    EXPECT_EQ(drawn(0x0C2238).alphas, std::set<unsigned>{200});
    run("s.go = true");
    frames(1);
    EXPECT_EQ(drawn(0x0C2238).alphas, std::set<unsigned>{100});
}

// A table with a metatable of its own reads every field through it: a prototype that gets a visual prop later (the
// table itself doesn't change) is seen, and so is a metatable set on a table that rendered without one.
TEST_F(VisualPropsTest, APrototypesFieldAddedLaterIsSeen) {
    run(R"(
        proto = {}
        b = Swatch { rgb = 0x405060 }
        root = Column { setmetatable(Swatch {}, { __index = proto }), b })");
    frames();
    EXPECT_EQ(drawn(0x0C2238).alphas, std::set<unsigned>{200});
    run("proto.opacity = 0.5");
    frames(1);
    EXPECT_EQ(drawn(0x0C2238).alphas, std::set<unsigned>{100});
    EXPECT_EQ(drawn(0x405060).alphas, std::set<unsigned>{200});
    run("setmetatable(b, { __index = proto })");
    frames(1);
    EXPECT_EQ(drawn(0x405060).alphas, std::set<unsigned>{100});
}

// A binding that returned nil (unset) and then returns a value: read every frame, as its field stays the function.
TEST_F(VisualPropsTest, ABindingThatStartsReturningAValueIsSeen) {
    run(R"(
        s = state { on = false }
        root = Column { Swatch { id = "a", opacity = function() return s.on and 0.5 or nil end } })");
    frames();
    EXPECT_EQ(drawn(0x0C2238).alphas, std::set<unsigned>{200});
    run("s.on = true");
    frames(1);
    EXPECT_EQ(drawn(0x0C2238).alphas, std::set<unsigned>{100});
}

// A `transition` added to an element after it rendered without one eases its next change (a frame after: a prop the
// transition first sees starts at its value, as on an element's first frame).
TEST_F(VisualPropsTest, ATransitionAddedLaterEases) {
    run(R"(
        s = state { o = 1 }
        a = Swatch { id = "a", opacity = function() return s.o end }
        root = Column { a })");
    frames();
    run(R"(a.transition = { opacity = { duration = 1000, easing = "linear" } })");
    frames(1);
    run("s.o = 0.5");
    frames(1);
    const std::set<unsigned> alphas = drawn(0x0C2238).alphas;
    ASSERT_EQ(alphas.size(), 1u);
    EXPECT_GT(*alphas.begin(), 100u);
    EXPECT_LT(*alphas.begin(), 200u);
}

// An `enter` and an `exit` added to an element after it rendered without them play.
TEST_F(VisualPropsTest, EnterAndExitAddedLaterPlay) {
    run(R"(
        s = state { shown = true }
        a = Swatch { id = "a", visible = function() return s.shown end }
        root = Column { a })");
    frames();
    run("s.shown = false");
    frames();
    EXPECT_EQ(drawn(0x0C2238).count, 0);
    run(R"(a.enter = { opacity = 0 }; a.transition = { opacity = { duration = 1000, easing = "linear" } }
           s.shown = true)");
    frames(1);
    std::set<unsigned> alphas = drawn(0x0C2238).alphas;
    ASSERT_EQ(alphas.size(), 1u);
    EXPECT_LT(*alphas.begin(), 50u); // just begun, from 0
    m_h.renderFrames("root", 80);
    EXPECT_EQ(drawn(0x0C2238).alphas, std::set<unsigned>{200});
    run(R"(a.exit = { opacity = 0 })");
    frames();
    run("s.shown = false");
    frames(10);
    alphas = drawn(0x0C2238).alphas;
    ASSERT_EQ(alphas.size(), 1u); // still drawn, fading out
    EXPECT_LT(*alphas.begin(), 200u);
}
