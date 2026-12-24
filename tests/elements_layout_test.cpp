// The layout built-ins as typed elements (Column/Item, Row, Grid, ScrollView/ListView, Card, TabBar/Tab,
// Section, TreeNode): defaults, props reaching the layout (measured with a probe element that records
// where it was placed), two-way write-back through bind, signals, ScrollView keeping its scroll position
// when it moves to another place in the tree, element identity (a recycled table address starts fresh) and the
// once-a-frame sync seeing a write that bypassed the change count. Renders headless ImGui frames
// (tests/support/headless_frame.cppm).
#include <gtest/gtest.h>

import lua;
import imgui;
import imlui.controls;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.platform.stack;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.ui.elements.card;
import imlui.ui.elements.column;
import imlui.ui.elements.grid;
import imlui.ui.elements.list_view;
import imlui.ui.elements.row;
import imlui.ui.elements.scroll_view;
import imlui.ui.elements.section;
import imlui.ui.elements.stack_props;
import imlui.ui.elements.tab;
import imlui.ui.elements.tab_bar;
import imlui.features.table.tree_node;
import imlui.test.headless_frame;
import imlui.testing.headless_frame;
import imlui.test.last_item_probe;
import imlui.theme.dpi;
import imlui.theme.theme;
import imlui.runtime.frame_request;
import imlui.runtime.item_size;
import imlui.ui.renderer;
import imlui.ui.stack_layout;
import imlui.types.registry;
import imlui.runtime.layout_cache;
import imlui.types.props;
import imlui.color;
import imlui.widgets.card;
import imlui.widgets.surface;
import imlui.skin.material.tabs;

using namespace imlui;

namespace {

/// A w x h box that records where it was placed, the item width it got and how often it rendered. With
/// `intrinsic = true` it reports its size before rendering (Element::intrinsicSize).
class Probe final : public Element {
public:
    static void declare(TypeBuilder<Probe>& type) {
        type.property("w", &Probe::w, &Probe::setW)
            .property("h", &Probe::h, &Probe::setH)
            .property("intrinsic", &Probe::intrinsic, &Probe::setIntrinsic);
    }
    std::optional<ImVec2> intrinsicSize(const Frame&, float) override {
        ++m_queries;
        if (!m_intrinsic) return std::nullopt;
        return ImVec2{m_w, m_h};
    }
    void render(Frame&) override {
        m_pos = ImGui::GetCursorScreenPos();
        m_itemWidth = ImGui::CalcItemWidth();
        const ImDrawList* dl = ImGui::GetWindowDrawList();
        m_seen = dl->GetClipRectMax().x > dl->GetClipRectMin().x && dl->GetClipRectMax().y > dl->GetClipRectMin().y;
        ++m_renders;
        ImGui::Dummy({m_w, m_h});
    }

    [[nodiscard]] float w() const { return m_w; }
    void setW(float w) { m_w = w; }
    [[nodiscard]] float h() const { return m_h; }
    void setH(float h) { m_h = h; }
    [[nodiscard]] bool intrinsic() const { return m_intrinsic; }
    void setIntrinsic(bool intrinsic) { m_intrinsic = intrinsic; }
    [[nodiscard]] ImVec2 pos() const { return m_pos; }
    [[nodiscard]] float itemWidth() const { return m_itemWidth; }
    [[nodiscard]] int renders() const { return m_renders; }
    /// How often intrinsicSize() ran (TypeRegistry memoizes it per frame and maxWidth).
    [[nodiscard]] int queries() const { return m_queries; }
    /// Whether it could be seen when it last rendered (not clipped away).
    [[nodiscard]] bool seen() const { return m_seen; }

private:
    float m_w = 10.0f;
    float m_h = 10.0f;
    ImVec2 m_pos{-1.0f, -1.0f};
    float m_itemWidth = 0.0f;
    int m_renders = 0;
    int m_queries = 0;
    bool m_seen = false;
    bool m_intrinsic = false;
};

/// Renders its children top to bottom and records, for each, the intrinsic size it reported before rendering and
/// the size it took.
class Measure final : public Element {
public:
    struct Result {
        std::string type;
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
            results.push_back({c.type(), intrinsic, ImGui::GetItemRectSize()});
        });
    }
    std::vector<Result> results;
};

/// Raw ImGui inside an element: wrapped text and the item width ImGui gives, like a custom element would draw.
class RawImGui final : public Element {
public:
    static void declare(TypeBuilder<RawImGui>&) {}
    void render(Frame&) override {
        m_itemWidth = ImGui::CalcItemWidth();
        ImGui::TextWrapped("%s", "The quick brown fox jumps over the lazy dog, again and again and again.");
        m_text = ImGui::GetItemRectSize();
    }
    [[nodiscard]] float itemWidth() const { return m_itemWidth; }
    [[nodiscard]] ImVec2 text() const { return m_text; }

private:
    float m_itemWidth = 0.0f;
    ImVec2 m_text{};
};

/// A box that grows by 10 px every frame and never asks for frames: a layout that can never settle.
class Grower final : public Element {
public:
    static void declare(TypeBuilder<Grower>&) {}
    void render(Frame&) override {
        m_w += 10.0f;
        ImGui::Dummy({m_w, 10.0f});
    }

private:
    float m_w = 10.0f;
};

/// Emits onRender while it renders (Lua code running mid-frame, like a handler) and takes no space.
class Writer final : public Element {
public:
    static void declare(TypeBuilder<Writer>& type) { type.signal("onRender"); }
    void render(Frame&) override { emit("onRender"); }
};

/// Takes its resolved `width` and records where it was placed and how wide it was.
class Filler final : public Element {
public:
    static void declare(TypeBuilder<Filler>&) {}
    void render(Frame& frame) override {
        m_pos = ImGui::GetCursorScreenPos();
        m_w = frame.resolvedWidth();
        ImGui::Dummy({m_w, 10.0f});
    }
    [[nodiscard]] ImVec2 pos() const { return m_pos; }
    [[nodiscard]] float w() const { return m_w; }

private:
    ImVec2 m_pos{-1.0f, -1.0f};
    float m_w = 0.0f;
};

/// Renders its children; before each it records the child's ImGui ID (Frame::Child::id()) and the size the layout
/// cache holds for it.
class Inspect final : public Element {
public:
    static void declare(TypeBuilder<Inspect>&) {}
    void render(Frame& frame) override {
        ids.clear();
        sizes.clear();
        frame.forEachChild([&](Frame::Child& c) {
            ids.push_back(c.id());
            sizes.push_back(layout::lastSize(c.id()));
            c.render();
        });
    }
    std::vector<ImGuiID> ids;
    std::vector<std::optional<ImVec2>> sizes;
};

/// Counts its renders in ImGui's state storage, under an ID of its own scope (like a widget keeps an open tree or a
/// scroll position): the count goes on while the element's ImGui ID scope is the same.
class Counter final : public Element {
public:
    static void declare(TypeBuilder<Counter>&) {}
    void render(Frame&) override {
        ImGuiStorage* storage = ImGui::GetStateStorage();
        const ImGuiID key = ImGui::GetID("##renders");
        m_count = storage->GetInt(key) + 1;
        storage->SetInt(key, m_count);
        ImGui::Dummy({30.0f, 10.0f});
    }
    [[nodiscard]] int count() const { return m_count; }

private:
    int m_count = 0;
};

/// Asks each child for its instance (a layout's query: the child is synced), then, when `w` is set, writes it into
/// the child's `w` field with a raw lua_setfield, which luaui::changes() doesn't count, or through Node::set
/// (`counted`), which it does, and renders the child.
class RawWriter final : public Element {
public:
    static void declare(TypeBuilder<RawWriter>& type) {
        type.property("w", &RawWriter::w, &RawWriter::setW)
            .property("counted", &RawWriter::counted, &RawWriter::setCounted);
    }
    void render(Frame& frame) override {
        frame.forEachChild([&](Frame::Child& c) {
            (void)c.syncProperties();
            if (m_w > 0.0) {
                if (m_counted) {
                    c.node().set("w", m_w);
                } else {
                    lua::pushnumber(c.node().state(), m_w);
                    lua::setfield(c.node().state(), c.node().index(), "w");
                }
            }
            c.render();
        });
    }
    [[nodiscard]] double w() const { return m_w; }
    void setW(double w) { m_w = w; }
    [[nodiscard]] bool counted() const { return m_counted; }
    void setCounted(bool on) { m_counted = on; }

private:
    double m_w = 0.0;
    bool m_counted = false;
};

/// Its constructor throws: the element has no instance, so it counts as visual but renders nothing.
class Broken final : public Element {
public:
    static void declare(TypeBuilder<Broken>&) {}
    Broken() { throw std::runtime_error("broken on purpose"); }
    void render(Frame&) override {}
};

/// Records the Material surface it renders on (widgets::surfaceColor) and how many cards are open around it; with
/// `boom` set it throws instead, cutting the render pass short.
class SurfaceProbe final : public Element {
public:
    static void declare(TypeBuilder<SurfaceProbe>& type) {
        type.property("boom", &SurfaceProbe::boom, &SurfaceProbe::setBoom);
    }
    void render(Frame&) override {
        if (m_boom) throw std::runtime_error("surface probe exploded");
        m_surface = widgets::surfaceColor();
        m_cards = widgets::cardDepth();
        ImGui::Dummy({10.0f, 10.0f});
    }
    [[nodiscard]] bool boom() const { return m_boom; }
    void setBoom(bool on) { m_boom = on; }
    [[nodiscard]] Color surface() const { return m_surface; }
    [[nodiscard]] std::size_t cards() const { return m_cards; }

private:
    bool m_boom = false;
    Color m_surface{};
    std::size_t m_cards = 99;
};

bool hasError(std::string_view part) {
    for (const auto& e : luaui::errors())
        if (e.find(part) != std::string::npos) return true;
    return false;
}

class LayoutTest : public ::testing::Test {
protected:
    void SetUp() override {
        m_h.registerType<Probe>("Probe");
        m_h.registerType<test::LastItemProbe>("Last");
        m_h.registerType<RawImGui>("Raw");
        m_h.registerType<Grower>("Grower");
        m_h.registerType<Measure>("Measure");
        m_h.registerType<Writer>("Writer");
        m_h.registerType<Filler>("Filler");
        m_h.registerType<Inspect>("Inspect");
        m_h.registerType<Counter>("Counter");
        m_h.registerType<RawWriter>("RawWriter");
        m_h.registerType<SurfaceProbe>("SurfaceProbe");
        m_h.registerType<Broken>("Broken");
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
    /// The headless window's content width (800 px wide, 8 px padding).
    [[nodiscard]] static float contentWidth() { return 800.0f - 2.0f * ImGui::GetStyle().WindowPadding.x; }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    void check(std::string_view lua) { EXPECT_EQ(m_h.run("assert(" + std::string{lua} + ")"), "") << lua; }
    Probe& probe(std::string_view name) {
        Probe* p = m_h.instance<Probe>(name);
        EXPECT_NE(p, nullptr) << name;
        static Probe none;
        return p ? *p : none;
    }
    /// On-demand rendering, like the Engine: renders frames while one is due now (requested), at most `limit`.
    /// Returns how many it rendered.
    int renderWhileRequested(std::string_view root, int limit = 50) {
        int n = 0;
        for (; n < limit && secondsUntilFrame() == 0.0; ++n)
            m_h.renderFrame(root);
        return n;
    }
    /// A left click at (x, y): move, press, release, one frame each.
    void click(std::string_view root, float x, float y) { m_h.click(root, x, y); }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true, .fullDebug = true}}; // debug.getmetatable
};

// ------------------------------------------------------------ the stack layout's wiring

// Frame::renderStack and Frame::stackSize run the stack layout the Renderer was given (it can't import
// imlui.ui.stack_layout): the harness passes stackLayout(), as the Engine does.
TEST_F(LayoutTest, TheRendererIsGivenTheStackLayout) {
    const Renderer::StackLayout stack = stackLayout();
    EXPECT_NE(stack.render, nullptr);
    EXPECT_NE(stack.size, nullptr);
    EXPECT_TRUE(m_h.renderer().hasStackLayout());
    TypeRegistry types;
    const Renderer bare{types, {}};
    EXPECT_FALSE(bare.hasStackLayout());
}

// ------------------------------------------------------------ Column

TEST_F(LayoutTest, ColumnDefaults) {
    run("col = Column {} item = Column { padding = 4, spacing = 6, align = 'center' }");
    Column* col = m_h.instance<Column>("col");
    ASSERT_NE(col, nullptr);
    EXPECT_FLOAT_EQ(col->padding(), 0.0f);
    EXPECT_FALSE(col->spacing().has_value());
    EXPECT_EQ(col->align(), Align::Start);
    Column* item = m_h.instance<Column>("item");
    ASSERT_NE(item, nullptr);
    EXPECT_FLOAT_EQ(item->padding(), 4.0f);
    EXPECT_EQ(item->spacing(), 6.0);
    EXPECT_EQ(item->align(), Align::Center);
}

TEST_F(LayoutTest, ColumnPaddingSpacingWidthAndAlign) {
    run(R"(
        a = Probe {} b = Probe {} c = Probe {} d = Probe { w = 40 }
        root = Row { align = "start",
                     Column { a },
                     Column { padding = 10, spacing = 20, width = 200, b, c },
                     Column { width = 100, align = "end", d } })");
    m_h.renderFrames("root", 3);
    const ImVec2 a = probe("a").pos(), b = probe("b").pos(), c = probe("c").pos();
    EXPECT_FLOAT_EQ(b.y - a.y, 10.0f);                              // the padding above
    EXPECT_FLOAT_EQ(c.y - b.y, 10.0f + 20.0f);                      // b's height, then the spacing
    EXPECT_FLOAT_EQ(probe("b").itemWidth(), 200.0f - 2.0f * 10.0f); // the width less the padding on each side
    EXPECT_FLOAT_EQ(b.x - a.x, probe("a").w() + ImGui::GetStyle().ItemSpacing.x + 10.0f); // and on the left
    EXPECT_FLOAT_EQ(probe("d").itemWidth(), 100.0f);
}

// An `align` is an Align name: a typo is reported once with the names (not on every frame), and the stack places the
// children at the start meanwhile. The instance keeps the value it had, like any property given a bad value.
TEST_F(LayoutTest, ColumnReportsAnUnknownAlignOnce) {
    run(R"(a = Probe { w = 40 } root = Column { width = 200, align = "end", a })");
    m_h.renderFrames("root", 2);
    const float x0 = ImGui::GetStyle().WindowPadding.x;
    EXPECT_FLOAT_EQ(probe("a").pos().x, x0 + 160.0f);
    run(R"(root.align = "middle")");
    m_h.renderFrames("root", 3);
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors()[0].find(R"(Column.align: Align ('start'|'center'|'end') expected, got string "middle")"),
              std::string::npos)
        << luaui::errors()[0];
    EXPECT_FLOAT_EQ(probe("a").pos().x, x0);
    EXPECT_EQ(m_h.instance<Column>("root")->align(), Align::End);
    // Reported when the field was written, not again on the frames after it.
    luaui::clearErrors();
    m_h.renderFrames("root", 3);
    EXPECT_TRUE(luaui::errors().empty());
    // The old aliases are typos too.
    run(R"(root.align = "right")");
    m_h.renderFrame("root");
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors()[0].find(R"(got string "right")"), std::string::npos) << luaui::errors()[0];
}

// A Row's `justify` is a Justify name: a typo is reported with the names, and the row keeps its justification.
TEST_F(LayoutTest, RowReportsAnUnknownJustify) {
    run(R"(
        a = Probe { w = 50 } b = Probe { w = 30 }
        root = Row { width = 400, spacing = 0, justify = "end", a, b })");
    m_h.renderFrames("root", 2);
    const float x0 = ImGui::GetStyle().WindowPadding.x;
    EXPECT_FLOAT_EQ(probe("a").pos().x, x0 + 320.0f);
    run(R"(root.justify = "spaceAround")");
    m_h.renderFrames("root", 3);
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors()[0].find(R"(Row.justify: Justify ('start'|'center'|'end'|'spaceBetween') expected, )"
                                      R"(got string "spaceAround")"),
              std::string::npos)
        << luaui::errors()[0];
    EXPECT_EQ(m_h.instance<Row>("root")->justify(), Justify::End);
    EXPECT_FLOAT_EQ(probe("a").pos().x, x0 + 320.0f);
    // `bottom` is no longer a name of the vertical alignment: `end` is.
    // (A full sync, after any write to the element, reports a field still wrong again: set right first.)
    run(R"(root.justify = "end")");
    luaui::clearErrors();
    run(R"(root.align = "bottom")");
    m_h.renderFrame("root");
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors()[0].find(R"(Row.align: Align ('start'|'center'|'end') expected, got string "bottom")"),
              std::string::npos)
        << luaui::errors()[0];
}

// A fixed width is the children's available width: `align` and fills measure the column, not the window.
TEST_F(LayoutTest, AFixedWidthColumnConstrainsAlignAndFills) {
    m_h.registerType<test::LastItemProbe>("Last");
    run(R"(
        start = Probe { w = 0, h = 0 } d = Probe { w = 30 } e = Probe { w = 30 }
        root = Row { spacing = 0, align = "start", start,
                     Column { width = 100, align = "end", d },
                     Column { width = 200, align = "center", e },
                     Column { width = 120, Last { id = "fill", ProgressBar { width = "fill" } } },
                     Column { width = 200, Last { id = "field", TextField { width = "fill" } } } })");
    m_h.renderFrames("root", 3);
    const float x0 = probe("start").pos().x;
    EXPECT_FLOAT_EQ(probe("d").pos().x - x0, 100.0f - 30.0f); // at the column's right edge, not the window's
    EXPECT_FLOAT_EQ(probe("e").pos().x - x0, 100.0f + (200.0f - 30.0f) * 0.5f);
    EXPECT_FLOAT_EQ(m_h.instance<test::LastItemProbe>("fill")->size().x, 120.0f);
    EXPECT_FLOAT_EQ(m_h.instance<test::LastItemProbe>("field")->size().x, 200.0f);
    EXPECT_TRUE(luaui::errors().empty());
}

// The narrowing ends with the column: a sibling after it fills the window again.
TEST_F(LayoutTest, AFixedWidthColumnRestoresTheRegion) {
    m_h.registerType<test::LastItemProbe>("Last");
    run(R"(
        root = Column { Column { width = 100, Probe {} },
                        Last { id = "after", ProgressBar { width = "fill" } } })");
    m_h.renderFrames("root", 2);
    EXPECT_GT(m_h.instance<test::LastItemProbe>("after")->size().x, 500.0f);
}

// Wrapping text measures the column too: text::text (Text { wrap }) and raw ImGui::TextWrapped in a custom element,
// which also gets the column's width as its item width.
TEST_F(LayoutTest, AFixedWidthColumnWrapsText) {
    run(R"(
        local long = "The quick brown fox jumps over the lazy dog, again and again and again."
        rawText = Raw {}
        root = Column { Last { id = "line", Text { long } },
                        Column { width = 150, Last { id = "wrapped", Text { long, wrap = true } } },
                        Column { width = 120, rawText } })");
    m_h.renderFrames("root", 2);
    const ImVec2 line = lastSize("line"), wrapped = lastSize("wrapped");
    EXPECT_GT(line.x, 150.0f);
    EXPECT_LE(wrapped.x, 150.0f);
    EXPECT_GT(wrapped.x, 100.0f);
    EXPECT_GE(wrapped.y, 3.0f * line.y - 1.0f); // at least three lines
    RawImGui* raw = m_h.instance<RawImGui>("rawText");
    ASSERT_NE(raw, nullptr);
    EXPECT_FLOAT_EQ(raw->itemWidth(), 120.0f);
    EXPECT_LE(raw->text().x, 120.0f);
    EXPECT_GT(raw->text().y, 2.0f * line.y);
    EXPECT_TRUE(luaui::errors().empty());
}

// The padding insets a Column's content on every side, with or without a width; a width is the column's own,
// padding included (like a Card's).
TEST_F(LayoutTest, ColumnPaddingBoundsFillsOnBothSides) {
    run(R"(
        root = Column { Column { padding = 10, Last { id = "padded", ProgressBar { width = "fill" } } },
                        Column { padding = 10, width = 200, Last { id = "sized", ProgressBar { width = "fill" } } },
                        Column { padding = 16, width = "fill", Last { id = "filled", ProgressBar { width = "fill" } } } })");
    m_h.renderFrames("root", 2);
    const float x0 = ImGui::GetStyle().WindowPadding.x;
    EXPECT_FLOAT_EQ(lastSize("padded").x, contentWidth() - 20.0f);
    EXPECT_FLOAT_EQ(lastMin("padded").x, x0 + 10.0f);
    EXPECT_FLOAT_EQ(lastSize("sized").x, 200.0f - 20.0f);
    EXPECT_FLOAT_EQ(lastMin("sized").x, x0 + 10.0f);
    EXPECT_FLOAT_EQ(lastSize("filled").x, contentWidth() - 32.0f); // used to reach the right edge: no inset there
    EXPECT_FLOAT_EQ(lastMin("filled").x, x0 + 16.0f);
}

// A padded Column's size (its group's, and the intrinsic size a layout places it by) is its content plus the padding
// on both sides, so a Row puts the next child after the right padding.
TEST_F(LayoutTest, APaddedColumnsSizeIncludesThePaddingOnBothSides) {
    run(R"(
        a = Probe { w = 40, h = 20, intrinsic = true } b = Probe { w = 30, h = 20, intrinsic = true }
        c = Probe { w = 10, intrinsic = true } d = Probe { w = 10, intrinsic = true }
        measure = Measure { Column { padding = 10, a },
                            Column { padding = 10, width = 200, b },
                            Column { padding = 8, width = "fill", Probe { w = 10, intrinsic = true } } }
        row = Row { spacing = 0, align = "start", Column { padding = 12, c }, d })");
    m_h.renderFrames("measure", 2);
    Measure* m = m_h.instance<Measure>("measure");
    ASSERT_NE(m, nullptr);
    ASSERT_EQ(m->results.size(), 3u);
    const float widths[] = {40.0f + 20.0f, 200.0f, contentWidth()};
    for (std::size_t i = 0; i < 3; ++i) {
        ASSERT_TRUE(m->results[i].intrinsic.has_value()) << i;
        EXPECT_FLOAT_EQ(m->results[i].intrinsic->x, widths[i]) << i;
        EXPECT_FLOAT_EQ(m->results[i].rendered.x, widths[i]) << i;
        EXPECT_FLOAT_EQ(m->results[i].intrinsic->y, m->results[i].rendered.y) << i;
    }
    m_h.renderFrames("row", 2);
    EXPECT_FLOAT_EQ(probe("d").pos().x - probe("c").pos().x, 10.0f + 12.0f);
    EXPECT_TRUE(luaui::errors().empty());
}

// A padding below ImGui's item spacing pads as much above and below as on the sides: it padded by the item spacing
// vertically (the padding's dummies came out with a negative height).
TEST_F(LayoutTest, AColumnPaddingBelowTheItemSpacingPadsEverySideAlike) {
    ASSERT_GT(ImGui::GetStyle().ItemSpacing.y, 3.0f);
    run(R"(
        a = Probe { w = 40, h = 20, intrinsic = true } b = Probe { w = 40, h = 20, intrinsic = true }
        top = Probe { w = 10, h = 10 } below = Probe { w = 10, h = 10 }
        root = Column { spacing = 0, top, Column { padding = 3, a }, below }
        measure = Measure { Column { padding = 3, b }, Column { padding = 3, width = 100, Probe { w = 10, h = 10,
                            intrinsic = true }, Probe { w = 10, h = 10, intrinsic = true } } })");
    m_h.renderFrames("root", 2);
    const ImVec2 top = probe("top").pos(), a = probe("a").pos(), below = probe("below").pos();
    EXPECT_FLOAT_EQ(a.x - top.x, 3.0f);
    EXPECT_FLOAT_EQ(a.y - (top.y + 10.0f), 3.0f);
    EXPECT_FLOAT_EQ(below.y - (a.y + 20.0f), 3.0f);

    m_h.renderFrames("measure", 2);
    Measure* m = m_h.instance<Measure>("measure");
    ASSERT_NE(m, nullptr);
    ASSERT_EQ(m->results.size(), 2u);
    const ImVec2 sizes[] = {{40.0f + 6.0f, 20.0f + 6.0f},
                            {100.0f, 10.0f + ImGui::GetStyle().ItemSpacing.y + 10.0f + 6.0f}};
    for (std::size_t i = 0; i < 2; ++i) {
        ASSERT_TRUE(m->results[i].intrinsic.has_value()) << i;
        EXPECT_FLOAT_EQ(m->results[i].rendered.x, sizes[i].x) << i;
        EXPECT_FLOAT_EQ(m->results[i].rendered.y, sizes[i].y) << i;
        EXPECT_FLOAT_EQ(m->results[i].intrinsic->x, sizes[i].x) << i;
        EXPECT_FLOAT_EQ(m->results[i].intrinsic->y, sizes[i].y) << i;
    }
    EXPECT_TRUE(luaui::errors().empty());
}

// The containers that size from the available width take a fixed Column's: Grid (a table), ScrollView (a child
// window), Card, Table, TopAppBar, NavigationBar, Divider, TabBar and Section.
TEST_F(LayoutTest, ContainersInAFixedWidthColumnTakeItsWidth) {
    const std::string elements[] = {
        "Grid { Probe {} }",
        "ScrollView { height = 40, Probe {} }",
        "Card { Probe {} }",
        "Table { columns = { 'A' }, rows = { { 1 } } }",
        "Table { border = false, columns = { 'A' }, rows = { { 1 } } }",
        "TopAppBar { title = 'x' }",
        "NavigationBar {}",
        "Divider {}",
        "TabBar { Tab { title = 'One' } }",
        "Section { title = 'S' }",
    };
    for (const std::string& e : elements) {
        // The previous tree is collected first: its `it` would keep the id (the first element registered keeps it).
        run("root = nil; collectgarbage(); root = Column { width = 300, Last { id = 'it', " + e + " } }");
        m_h.renderFrames("root", 2);
        EXPECT_FLOAT_EQ(lastSize("it").x, 300.0f) << e;
    }
    EXPECT_TRUE(luaui::errors().empty());
}

// Inside a Card (a child window) and a Grid cell (a table cell in the same window), fills measure the card's content
// and the cell, also when the Card or Grid is in a fixed Column.
TEST_F(LayoutTest, CardsAndGridCellsAreTheirChildrensBox) {
    run(R"(
        root = Column { width = 300,
                        Card { padding = 10, Last { id = "inCard", ProgressBar { width = "fill" } } },
                        Grid { columns = 2, spacing = 0, Last { id = "cell", ProgressBar { width = "fill" } },
                               Probe {} } })");
    m_h.renderFrames("root", 3);
    EXPECT_FLOAT_EQ(lastSize("inCard").x, 300.0f - 20.0f);
    EXPECT_NEAR(lastSize("cell").x, 150.0f, 2.0f);
    EXPECT_TRUE(luaui::errors().empty());
}

// A vertical Divider is 1dp wide and its `height` high (unset: 24dp; a fill: the room below it), and doesn't fill a
// Row's width as a horizontal one does: the items after it follow it.
TEST_F(LayoutTest, VerticalDivider) {
    run(R"(
        root = Column {
            Row { id = "row", spacing = 8, Probe { id = "a", w = 30, h = 10 },
                  Last { id = "unset", Divider { orientation = "vertical" } }, Probe { id = "b", w = 30, h = 10 } },
            Last { id = "fixed", Divider { orientation = "vertical", height = 40, inset = 4 } },
            Column { height = 100, Last { id = "fill", Divider { orientation = "vertical", height = "fill" } } },
        })");
    m_h.renderFrames("root", 3);
    EXPECT_FLOAT_EQ(lastSize("unset").x, 1.0f);
    EXPECT_FLOAT_EQ(lastSize("unset").y, 24.0f);
    EXPECT_FLOAT_EQ(probe("b").pos().x - probe("a").pos().x, 30.0f + 8.0f + 1.0f + 8.0f);
    EXPECT_FLOAT_EQ(lastSize("fixed").x, 1.0f);
    EXPECT_FLOAT_EQ(lastSize("fixed").y, 40.0f);
    EXPECT_GT(lastSize("fill").y, 24.0f);
    EXPECT_TRUE(luaui::errors().empty());

    // A Divider's `orientation` is its plain rule's: with a text it fills, sharing a Row's width with a fill Spacer.
    run(R"(root = Row { width = 300, spacing = 0, Divider { "Label", orientation = "vertical" },
                        Probe { id = "mid", w = 30, h = 10 }, Spacer { width = "fill" } })");
    m_h.renderFrames("root", 3);
    EXPECT_NEAR(probe("mid").pos().x, ImGui::GetStyle().WindowPadding.x + (300.0f - 30.0f) / 2.0f, 1.0f);
    EXPECT_TRUE(luaui::errors().empty());
}

// ------------------------------------------------------------ Row

TEST_F(LayoutTest, RowSpacingAlignAndDefaults) {
    run(R"(
        a = Probe { w = 50, h = 20 } b = Probe { w = 30, h = 40 }
        root = Row { id = "row", spacing = 10, a, b })");
    Row* row = m_h.instance<Row>("root");
    ASSERT_NE(row, nullptr);
    EXPECT_EQ(row->align(), Align::Center);
    EXPECT_EQ(row->justify(), Justify::Start);
    EXPECT_EQ(row->spacing(), 10.0);
    m_h.renderFrames("root", 3);
    EXPECT_FLOAT_EQ(probe("b").pos().x - probe("a").pos().x, 60.0f);
    EXPECT_FLOAT_EQ(probe("a").pos().y - probe("b").pos().y, 10.0f); // centered on the 40 high row
    run("root.align = 'end'");
    m_h.renderFrames("root", 2);
    EXPECT_FLOAT_EQ(probe("a").pos().y - probe("b").pos().y, 20.0f);
    run("root.align = 'start'");
    m_h.renderFrames("root", 2);
    EXPECT_FLOAT_EQ(probe("a").pos().y, probe("b").pos().y);
}

TEST_F(LayoutTest, RowJustifyAndFillSpacers) {
    run(R"(
        a = Probe { w = 50 } b = Probe { w = 30 } c = Probe { w = 50 } d = Probe { w = 30 }
        s = state { justify = "end" }
        justified = Row { width = 400, spacing = 0, justify = function() return s.justify end, a, b }
        filled = Row { width = 400, c, Spacer { width = "fill" }, d })");
    const float x0 = ImGui::GetStyle().WindowPadding.x; // where the root starts
    m_h.renderFrames("filled", 3);
    EXPECT_FLOAT_EQ(probe("c").pos().x, x0);
    EXPECT_FLOAT_EQ(probe("d").pos().x + 30.0f, x0 + 400.0f); // the fill takes what's left

    m_h.renderFrames("justified", 2);
    EXPECT_FLOAT_EQ(probe("b").pos().x + 30.0f, x0 + 400.0f);
    EXPECT_FLOAT_EQ(probe("a").pos().x, x0 + 320.0f);
    run("s.justify = 'center'");
    m_h.renderFrames("justified", 2);
    EXPECT_FLOAT_EQ(probe("a").pos().x, x0 + 160.0f);
    run("s.justify = 'spaceBetween'");
    m_h.renderFrames("justified", 2);
    EXPECT_FLOAT_EQ(probe("a").pos().x, x0);
    EXPECT_FLOAT_EQ(probe("b").pos().x + 30.0f, x0 + 400.0f);
}

// Children that fill share the width the others leave: a fill width, a type that fills by default
// (TextField, Card), each in a layout box of its share. The zero-width probes between them mark where each ends.
TEST_F(LayoutTest, RowFillsShareTheFreeWidth) {
    run(R"(
        a1 = Probe { w = 0, h = 0 } a2 = Probe { w = 0, h = 0 }
        halves = Row { width = 400, spacing = 0, Button { "A", width = "fill" }, a1,
                                                 Button { "B", width = "fill" }, a2 }
        b0 = Probe { w = 0, h = 0 } b1 = Probe { w = 0, h = 0 } b2 = Probe { w = 0, h = 0 }
        field = Row { width = 400, spacing = 10, b0, TextField {}, b1, Button { "OK" }, b2 }
        c1 = Probe { w = 0, h = 0 } c2 = Probe { w = 0, h = 0 }
        cards = Row { width = 500, spacing = 0, Card { Probe {} }, c1, Card { Probe {} }, c2 })");
    const float x0 = ImGui::GetStyle().WindowPadding.x;
    m_h.renderFrames("halves", 3);
    EXPECT_FLOAT_EQ(probe("a1").pos().x, x0 + 200.0f);
    EXPECT_FLOAT_EQ(probe("a2").pos().x, x0 + 400.0f);

    m_h.renderFrames("field", 3);
    const float fieldW = probe("b1").pos().x - probe("b0").pos().x - 2.0f * 10.0f; // less the gaps around it
    const float buttonW = probe("b2").pos().x - probe("b1").pos().x - 2.0f * 10.0f;
    EXPECT_GT(buttonW, 40.0f);
    EXPECT_FLOAT_EQ(probe("b2").pos().x, x0 + 400.0f); // the button ends the row, nothing overflows
    EXPECT_FLOAT_EQ(fieldW, 400.0f - buttonW - 4.0f * 10.0f);

    m_h.renderFrames("cards", 3);
    EXPECT_FLOAT_EQ(probe("c1").pos().x, x0 + 250.0f);
    EXPECT_FLOAT_EQ(probe("c2").pos().x, x0 + 500.0f);
    EXPECT_TRUE(luaui::errors().empty());
}

// A child that doesn't fill is bounded by the ones after it, so a fill inside it (a Column with a filling bar) stops
// there.
TEST_F(LayoutTest, RowBoundsTheFillsInsideAChild) {
    run(R"(
        bounded = Row { width = 400, spacing = 10, Column { Last { id = "bar", ProgressBar { width = "fill" } } },
                        Probe { w = 50 } })");
    m_h.renderFrames("bounded", 3);
    EXPECT_FLOAT_EQ(lastSize("bar").x, 400.0f - 10.0f - 50.0f);
    EXPECT_TRUE(luaui::errors().empty());
}

// Wrapping Text takes a share and wraps at it: the row stays within its width, the text runs over several lines.
TEST_F(LayoutTest, RowWidthBoundsAWrappingText) {
    run(R"(
        local long = "The quick brown fox jumps over the lazy dog, again and again and again."
        line = Last { Text { long } }
        root = Last { Row { width = 250, spacing = 0, Probe { w = 100, h = 10 }, Text { long, wrap = true } } })");
    m_h.renderFrame("line");
    const ImVec2 line = lastSize("line");
    ASSERT_GT(line.x, 300.0f);
    m_h.renderFrames("root", 3);
    const ImVec2 row = lastSize("root");
    EXPECT_FLOAT_EQ(row.x, 250.0f);         // the text's share is 150
    EXPECT_GE(row.y, 3.0f * line.y - 1.0f); // so it runs over three lines
    EXPECT_TRUE(luaui::errors().empty());
}

// A Text with a `width` keeps that width whatever it says: what follows it in a Row doesn't move when the text
// changes (a counter in a proportional font), a longer line is cut at the box (an ellipsis) instead of pushing the
// row, `align` places the line in the box, and wrapping text wraps at the box. Its intrinsic size is what it takes.
TEST_F(LayoutTest, ATextWithAWidthKeepsItWhateverItSays) {
    run(R"(
        s = state { label = "1" }
        long = "The quick brown fox jumps over the lazy dog, again and again and again."
        after = Probe { w = 10, h = 10 }
        root = Column {
            Row { spacing = 0, Last { id = "fixed", Text { text = function() return s.label end, width = 140 } },
                  after },
            Last { id = "centered", Text { "ab", width = 200, align = "center" } },
            Last { id = "wrapped", Text { long, width = 150, wrap = true } },
            Measure { id = "m", Text { "x", width = 140 }, Text { long, width = 150, wrap = true } },
        })");
    m_h.renderFrames("root", 3);
    const float x = probe("after").pos().x;
    EXPECT_FLOAT_EQ(lastSize("fixed").x, 140.0f);
    for (const char* label : {"'11111'", "'W'", "long", "''"}) {
        run(std::string{"s.label = "} + label);
        m_h.renderFrames("root", 2);
        EXPECT_FLOAT_EQ(probe("after").pos().x, x) << label;
        EXPECT_FLOAT_EQ(lastSize("fixed").x, 140.0f) << label;
    }
    EXPECT_FLOAT_EQ(lastSize("centered").x, 200.0f);
    const ImVec2 wrapped = lastSize("wrapped");
    EXPECT_FLOAT_EQ(wrapped.x, 150.0f);
    EXPECT_GT(wrapped.y, 2.0f * lastSize("centered").y); // several lines
    Measure* m = m_h.instance<Measure>("m");
    ASSERT_NE(m, nullptr);
    ASSERT_EQ(m->results.size(), 2u);
    for (const Measure::Result& r : m->results) {
        ASSERT_TRUE(r.intrinsic);
        EXPECT_FLOAT_EQ(r.intrinsic->x, r.rendered.x);
        EXPECT_FLOAT_EQ(r.intrinsic->y, r.rendered.y);
    }
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(LayoutTest, RowSkipsHiddenAndRendersNonVisualChildren) {
    run(R"(
        fired = 0
        a = Probe { w = 50 } b = Probe { w = 30, visible = false } c = Probe { w = 30 }
        root = Row { spacing = 0, a, b, Timer { interval = 1, onTriggered = function() fired = fired + 1 end }, c })");
    m_h.renderFrames("root", 3);
    EXPECT_EQ(probe("b").renders(), 0);
    EXPECT_FLOAT_EQ(probe("c").pos().x - probe("a").pos().x, 50.0f);
    check("fired > 0");
}

// A child of an unknown type (a misspelled `__type`) is reported and takes no slot: it used to count as visual, so a
// Row gave it a gap and advanced by the previous sibling's size, and a stack couldn't compose its size.
TEST_F(LayoutTest, AnUnknownElementTypeTakesNoSlot) {
    run(R"(
        a = Probe { w = 50, intrinsic = true } c = Probe { w = 30, intrinsic = true }
        d = Probe { w = 20, intrinsic = true }
        measure = Measure { Row { spacing = 10, a, { __type = "Buttn" }, c },
                            Column { align = "end", width = 100, { __type = "Buttn" }, d } })");
    m_h.renderFrames("measure", 2);
    EXPECT_TRUE(hasError("unknown element type 'Buttn'"));
    EXPECT_FLOAT_EQ(probe("c").pos().x - probe("a").pos().x, 50.0f + 10.0f);
    Measure* m = m_h.instance<Measure>("measure");
    ASSERT_NE(m, nullptr);
    ASSERT_EQ(m->results.size(), 2u);
    ASSERT_TRUE(m->results[0].intrinsic.has_value()); // known: the unknown child isn't asked
    EXPECT_FLOAT_EQ(m->results[0].intrinsic->x, 50.0f + 10.0f + 30.0f);
    EXPECT_FLOAT_EQ(m->results[0].rendered.x, 90.0f);
    ASSERT_TRUE(m->results[1].intrinsic.has_value());
    EXPECT_TRUE(probe("d").seen()); // placed by its size, not rendered unseen for the unknown sibling
}

// A child that doesn't render (its constructor threw) submits no item: the Row read the previous sibling's rect as its
// size and moved the ones after it by that. It takes its slot's gap and no width now, with intrinsic sizes and
// without (the row renders unseen then, justified).
TEST_F(LayoutTest, AChildThatFailsToRenderTakesNoWidthInARow) {
    for (const char* props : {"intrinsic = true", "intrinsic = false"}) {
        SCOPED_TRACE(props);
        run(std::string{"a = Probe { w = 50, h = 10, "} + props + " } c = Probe { w = 30, h = 10, " + props + R"( }
            root = Last { Row { spacing = 10, a, Broken {}, c } }
            justified = Last { Row { spacing = 10, justify = "end", width = 300, a, Broken {}, c } })");
        m_h.renderFrames("root", 3);
        EXPECT_TRUE(hasError("broken on purpose"));
        EXPECT_FLOAT_EQ(probe("c").pos().x - probe("a").pos().x, 50.0f + 10.0f + 10.0f);
        EXPECT_FLOAT_EQ(lastSize("root").x, 50.0f + 10.0f + 10.0f + 30.0f);
        m_h.renderFrames("justified", 3);
        EXPECT_FLOAT_EQ(probe("c").pos().x - probe("a").pos().x, 50.0f + 10.0f + 10.0f);
        EXPECT_FLOAT_EQ(probe("c").pos().x + 30.0f, lastMin("justified").x + 300.0f); // ends at the row's end
        luaui::clearErrors();
    }
}

// ... and it has a size, zero, from its first frame on (the renderer records one for an element that can't render):
// the Row used to wait for its first size forever, rendering its children unseen on every frame (a fill, a justify)
// or asking for the frame that aligns them (`align`), so on-demand rendering never stopped. Its siblings, without
// intrinsic sizes, are seen once they are measured, and the frames stop.
TEST_F(LayoutTest, ARowWithAChildThatFailsToRenderSettles) {
    for (const char* row : {"Row { spacing = 10, a, Broken {}, Spacer { width = 'fill' }, c }",
                            "Row { spacing = 10, justify = 'end', width = 300, a, Broken {}, c }",
                            "Row { spacing = 10, align = 'end', a, Broken {}, c }"}) {
        SCOPED_TRACE(row);
        run(std::string{"a = Probe { w = 50, h = 10 } c = Probe { w = 30, h = 20 } root = "} + row);
        m_h.renderFrame("root");
        EXPECT_LE(renderWhileRequested("root"), 3); // the frames that measure and place the probes, then none
        EXPECT_GT(secondsUntilFrame(), 0.0);
        m_h.renderFrame("root");
        EXPECT_TRUE(probe("a").seen());
        EXPECT_TRUE(probe("c").seen());
        EXPECT_TRUE(hasError("broken on purpose"));
        luaui::clearErrors();
    }
}

// ------------------------------------------------------------ Grid

TEST_F(LayoutTest, GridColumnsBindingSpacingAndBorder) {
    run(R"(
        s = state { cols = 2 }
        a = Probe {} b = Probe {} c = Probe {}
        root = Grid { columns = function() return s.cols end, a, b, c })");
    m_h.renderFrames("root", 2);
    Grid* grid = m_h.instance<Grid>("root");
    ASSERT_NE(grid, nullptr);
    EXPECT_EQ(grid->columns(), 2);
    EXPECT_FLOAT_EQ(grid->spacing(), 8.0f);
    EXPECT_FALSE(grid->border());
    EXPECT_FLOAT_EQ(probe("a").pos().y, probe("b").pos().y);
    EXPECT_GT(probe("c").pos().y, probe("a").pos().y);
    EXPECT_FLOAT_EQ(probe("c").pos().x, probe("a").pos().x);
    run("s.cols = 3; root.border = true; root.spacing = 0");
    m_h.renderFrames("root", 2);
    EXPECT_EQ(grid->columns(), 3);
    EXPECT_TRUE(grid->border());
    EXPECT_FLOAT_EQ(probe("c").pos().y, probe("a").pos().y);
    EXPECT_GT(probe("c").pos().x, probe("b").pos().x);
    run("s.cols = 0"); // at least one column
    m_h.renderFrames("root", 2);
    EXPECT_GT(probe("b").pos().y, probe("a").pos().y);
}

TEST_F(LayoutTest, GridHiddenChildKeepsItsCell) {
    run(R"(
        a = Probe {} b = Probe { visible = false } c = Probe {}
        root = Grid { columns = 2, a, b, c })");
    m_h.renderFrames("root", 2);
    EXPECT_GT(probe("c").pos().y, probe("a").pos().y); // c is in the second row, as before the port
}

TEST_F(LayoutTest, GridColumnsAreCappedAtImGuisLimit) {
    run(R"(
        a = Probe {} b = Probe {}
        root = Grid { columns = 100000, a, b })");
    m_h.renderFrames("root", 2);
    EXPECT_FLOAT_EQ(probe("b").pos().y, probe("a").pos().y);
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors()[0].find("at most 511"), std::string::npos) << luaui::errors()[0];
}

// A negative spacing is reported (once) and taken as 0: laid out as `spacing = 0` is.
TEST_F(LayoutTest, GridNegativeSpacingIsClampedAndReported) {
    run(R"(
        a = Probe {} b = Probe {}
        root = Column { Grid { columns = 2, spacing = 0, a, b } })");
    m_h.renderFrames("root", 2);
    const ImVec2 zero = probe("b").pos();
    run(R"(
        a = Probe {} b = Probe {}
        root = Column { Grid { columns = 2, spacing = -40, a, b } })");
    m_h.renderFrames("root", 3);
    EXPECT_FLOAT_EQ(probe("b").pos().x, zero.x);
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors()[0].find("Grid.spacing: -40"), std::string::npos) << luaui::errors()[0];
    luaui::clearErrors();
}

// ------------------------------------------------------------ ScrollView / ListView

TEST_F(LayoutTest, ScrollViewDefaultsPaddingAndListView) {
    run(R"(
        a = Probe {} b = Probe {}
        plain = ScrollView { height = 100, a }
        padded = ScrollView { height = 100, padding = 20, color = "primary", rounding = 4, border = true, b }
        list = ListView { height = 100, spacing = 3, model = { "x", "y" }, delegate = function() return Probe {} end })");
    m_h.renderFrames("plain", 2);
    ScrollView* plain = m_h.instance<ScrollView>("plain");
    ASSERT_NE(plain, nullptr);
    EXPECT_FLOAT_EQ(plain->padding(), 0.0f);
    EXPECT_FALSE(plain->color().has_value());
    EXPECT_FALSE(plain->rounding().has_value());
    EXPECT_FALSE(plain->border());
    m_h.renderFrames("padded", 2);
    ScrollView* padded = m_h.instance<ScrollView>("padded");
    ASSERT_NE(padded, nullptr);
    EXPECT_TRUE(padded->color().has_value());
    EXPECT_EQ(padded->rounding(), 4.0f);
    EXPECT_TRUE(padded->border());
    EXPECT_FLOAT_EQ(probe("b").pos().x - probe("a").pos().x, 20.0f);
    EXPECT_FLOAT_EQ(probe("b").pos().y - probe("a").pos().y, 20.0f);
    ScrollView* list = m_h.instance<ScrollView>("list"); // ListView extends it
    ASSERT_NE(list, nullptr);
    EXPECT_EQ(list->spacing(), 3.0);
    m_h.renderFrames("list", 2);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(LayoutTest, ListViewRendersItsDelegates) {
    run(R"(
        made = {}
        list = ListView { height = 100, model = { "x", "y", "z" },
                          delegate = function(item) local p = Probe { h = 5 }; made[item] = p; return p end })");
    m_h.renderFrames("list", 2);
    for (const char* item : {"x", "y", "z"}) {
        run(std::string{"p = made."} + item);
        EXPECT_GT(probe("p").renders(), 0) << item;
    }
    run("px, pz = made.x, made.z");
    EXPECT_LT(probe("px").pos().y, probe("pz").pos().y);
}

// A ListView is virtualized: of a thousand items only the ones in view and a margin of half the view above and below
// are built and rendered, and the content is as tall as all of them, by `itemHeight` or by the measured heights.
TEST_F(LayoutTest, ListViewBuildsOnlyTheDelegatesInView) {
    run(R"(
        built = 0
        made = {}
        list = ListView { height = 200, spacing = 0, model = 1000,
                          delegate = function(i) built = built + 1; made[i] = Probe { h = 20 }; return made[i] end }
        fixed = ListView { height = 200, spacing = 4, itemHeight = 20, model = 1000,
                           delegate = function(i) return Probe { h = 20 } end })");
    m_h.renderFrames("list", 3);
    ListView* list = m_h.instance<ListView>("list");
    ASSERT_NE(list, nullptr);
    check("built >= 10 and built <= 30"); // 200 px of 20 px items, and 100 px below
    run("p1, p2 = made[1], made[2]");
    EXPECT_FLOAT_EQ(probe("p2").pos().y - probe("p1").pos().y, 20.0f);
    EXPECT_FLOAT_EQ(list->contentHeight(), 1000.0f * 20.0f); // measured: every item is 20 px
    EXPECT_EQ(list->renderedRange().first, 1);
    EXPECT_LE(list->renderedRange().second, 16);

    m_h.renderFrames("fixed", 2);
    ListView* fixed = m_h.instance<ListView>("fixed");
    ASSERT_NE(fixed, nullptr);
    EXPECT_EQ(fixed->itemHeight(), 20.0f);
    EXPECT_FLOAT_EQ(fixed->contentHeight(), 1000.0f * 24.0f - 4.0f);
    EXPECT_TRUE(luaui::errors().empty());
}

// Scrolling builds the delegates that come into view on the frame they do, at the place the scroll puts them.
TEST_F(LayoutTest, ListViewBuildsWhatScrollsIntoViewInPlace) {
    run(R"(
        made = {}
        list = ListView { height = 200, spacing = 0, model = 1000,
                          delegate = function(i) made[i] = Probe { h = 20 }; return made[i] end })");
    m_h.renderFrames("list", 3);
    run("p1 = made[1]");
    const float top = probe("p1").pos().y;
    ListView* list = m_h.instance<ListView>("list");
    ASSERT_NE(list, nullptr);

    run("native.injectMouse(100, 100, nil, -30)"); // far down
    for (int i = 0; i < 3 && list->scroll().y == 0.0f; ++i)
        m_h.renderFrame("list"); // the frame it scrolls on
    const float scroll = list->scroll().y;
    ASSERT_GT(scroll, 1000.0f);
    const auto index = static_cast<int>(scroll / 20.0f) + 1; // the item at the top of the view
    run("p = made[" + std::to_string(index) + "]");
    ASSERT_GT(probe("p").renders(), 0);
    EXPECT_FLOAT_EQ(probe("p").pos().y, top + static_cast<float>(index - 1) * 20.0f - scroll);
    check("made[" + std::to_string(index - 30) + "] == nil"); // not built: never in view or near it
    EXPECT_GE(list->renderedRange().first, index - 6);
    EXPECT_LE(list->renderedRange().second, index + 16);
    EXPECT_TRUE(luaui::errors().empty());
}

// Built delegates are cached: one that scrolls out and back is the same element (its state kept), with a key too.
// The model may grow and shrink: the content follows, and delegates past the end are dropped.
TEST_F(LayoutTest, ListViewKeepsDelegatesAcrossScrollingAndModelChanges) {
    run(R"(
        built = 0
        items = {}
        for i = 1, 200 do items[i] = { id = i } end
        local function fresh()
            local out = {}
            for i, it in ipairs(items) do out[i] = { id = it.id } end
            return out
        end
        made = {}
        list = ListView { height = 200, spacing = 0, model = fresh, key = function(item) return item.id end,
                          delegate = function(item) built = built + 1; made[item.id] = Probe { h = 20 }
                                                    return made[item.id] end })");
    m_h.renderFrames("list", 3);
    run("first, builtBefore = made[1], built");
    run("native.injectMouse(100, 100, nil, -20)");
    m_h.renderFrames("list", 3);
    check("built > builtBefore");
    run("native.injectMouse(100, 100, nil, 40)"); // back to the top
    m_h.renderFrames("list", 3);
    check("made[1] == first");
    ListView* list = m_h.instance<ListView>("list");
    ASSERT_NE(list, nullptr);
    EXPECT_FLOAT_EQ(list->contentHeight(), 200.0f * 20.0f);

    // Shrinking: what is past the end goes; growing: the content follows.
    run("for i = 200, 6, -1 do items[i] = nil end");
    m_h.renderFrames("list", 2);
    check("list.__view.built == 5 and made[1] == first");
    EXPECT_FLOAT_EQ(list->contentHeight(), 5.0f * 20.0f);
    run("for i = 6, 50 do items[i] = { id = 1000 + i } end");
    m_h.renderFrames("list", 2);
    EXPECT_FLOAT_EQ(list->contentHeight(), 50.0f * 20.0f);
    check("made[1] == first");
    EXPECT_TRUE(luaui::errors().empty());
}

// Items of different heights: the content height converges to their sum as they are measured, and when items above
// the view turn out taller than estimated, the scroll moves with them so that the items in view don't jump.
TEST_F(LayoutTest, ListViewVariableHeightsConvergeAndKeepTheViewStill) {
    run(R"(
        made = {}
        local function h(i) return 10 + (i % 4) * 10 end
        small = ListView { height = 500, spacing = 0, model = 20,
                           delegate = function(i) return Probe { h = h(i) } end }
        list = ListView { height = 200, spacing = 2, model = 600,
                          delegate = function(i) made[i] = Probe { h = h(i) * (i > 300 and 3 or 1) }
                                                 return made[i] end })");
    renderWhileRequested("small");
    m_h.renderFrame("small");
    ListView* small = m_h.instance<ListView>("small");
    ASSERT_NE(small, nullptr);
    float sum = 0.0f;
    for (int i = 1; i <= 20; ++i)
        sum += 10.0f + static_cast<float>(i % 4) * 10.0f;
    EXPECT_FLOAT_EQ(small->contentHeight(), sum);

    m_h.renderFrames("list", 3);
    ListView* list = m_h.instance<ListView>("list");
    ASSERT_NE(list, nullptr);
    run("native.injectMouse(100, 100, nil, -1000)"); // to the end: items there are three times as tall
    for (int i = 0; i < 5; ++i) {
        m_h.renderFrame("list");
        renderWhileRequested("list");
    }
    // Scrolling up a little: the items that enter the margin above are measured, taller than the estimate.
    run("native.injectMouse(100, 100, nil, 1)");
    m_h.renderFrame("list");
    const auto range = list->renderedRange();
    const std::int64_t anchor = range.second - 3;
    run("p = made[" + std::to_string(anchor) + "]");
    const float y = probe("p").pos().y;
    renderWhileRequested("list");
    m_h.renderFrames("list", 2);
    EXPECT_NEAR(probe("p").pos().y, y, 1.0f);
    EXPECT_TRUE(luaui::errors().empty());
}

// A delegate that holds what must keep rendering out of view (here a non-visual element; the active item, the nav
// focus and an open popup alike, the culling rules) renders after it scrolled out of the range, at its place.
TEST_F(LayoutTest, ListViewKeepsRenderingAHeldDelegate) {
    run(R"(
        made = {}
        list = ListView { height = 200, spacing = 0, model = 1000,
                          delegate = function(i)
                              made[i] = Probe { h = 20 }
                              if i == 2 then return If { condition = true, made[i], Timer { interval = 1000 } } end
                              return made[i]
                          end })");
    m_h.renderFrames("list", 3);
    run("p2, p3 = made[2], made[3]");
    const float y2 = probe("p2").pos().y;
    run("native.injectMouse(100, 100, nil, -30)");
    m_h.renderFrames("list", 3);
    ListView* list = m_h.instance<ListView>("list");
    ASSERT_NE(list, nullptr);
    ASSERT_GT(list->renderedRange().first, 3);
    const int renders2 = probe("p2").renders();
    const int renders3 = probe("p3").renders();
    m_h.renderFrames("list", 2);
    EXPECT_EQ(probe("p2").renders(), renders2 + 2);
    EXPECT_EQ(probe("p3").renders(), renders3);
    EXPECT_FLOAT_EQ(probe("p2").pos().y, y2 - list->scroll().y);
    EXPECT_TRUE(luaui::errors().empty());
}

// A ListView keeps its scroll when it moves to another place in the tree, like a ScrollView.
TEST_F(LayoutTest, ListViewKeepsScrollWhenItMovesToAnotherParent) {
    run(R"(
        s = state { wide = false }
        lv = ListView { width = 300, height = 200, spacing = 0, model = 500,
                        delegate = function(i) return Probe { h = 30 } end }
        narrow = Column { lv }
        wide = Row { Probe { w = 40 }, lv }
        root = Column { Loader { item = function() return s.wide and wide or narrow end } })");
    m_h.renderFrames("root", 3);
    ListView* lv = m_h.instance<ListView>("lv");
    ASSERT_NE(lv, nullptr);
    run("native.injectMouse(100, 100, nil, -10)");
    m_h.renderFrames("root", 3);
    const float scrolled = lv->scroll().y;
    ASSERT_GT(scrolled, 0.0f);
    const auto range = lv->renderedRange();
    run("s.wide = true");
    m_h.renderFrames("root", 6);
    EXPECT_FLOAT_EQ(lv->scroll().y, scrolled);
    EXPECT_EQ(lv->renderedRange(), range);
    EXPECT_TRUE(luaui::errors().empty());
}

// Delegates that return nil take no space; an inline delegate (an If) is spliced in; built delegates' parent is the
// ListView; a ListView without a delegate shows its own children; ListViews nest.
TEST_F(LayoutTest, ListViewDelegateKinds) {
    run(R"(
        made = {}
        list = ListView { id = "lv", height = 150, spacing = 0, model = { "a", "b", "c", "d" },
                          delegate = function(item, i)
                              if item == "b" then return nil end
                              if item == "c" then return If { condition = true, Probe { h = 7 }, Probe { h = 3 } } end
                              made[item] = Probe { h = 20 }
                              return made[item]
                          end }
        inner = {}
        outer = ListView { height = 150, spacing = 0, model = 3,
                           delegate = function(i)
                               inner[i] = ListView { height = 50, spacing = 0, model = 100,
                                                     delegate = function() return Probe { h = 10 } end }
                               return inner[i]
                           end }
        plain = ListView { height = 100, Probe { h = 10 } }
        root = Column { list, outer, plain })");
    m_h.renderFrames("root", 3);
    check("made.a.parent == list and made.d.parent == list");
    run("pa, pd = made.a, made.d");
    // a (20) + c (7, a gap, 3) + d; b takes no space
    EXPECT_FLOAT_EQ(probe("pd").pos().y - probe("pa").pos().y, 20.0f + 7.0f + 0.0f + 3.0f);
    ListView* inner = nullptr;
    run("i1 = inner[1]");
    inner = m_h.instance<ListView>("i1");
    ASSERT_NE(inner, nullptr);
    EXPECT_FLOAT_EQ(inner->contentHeight(), 1000.0f);
    EXPECT_LE(inner->renderedRange().second, 12);
    check("inner[1].parent == outer");
    run("p = plain[1]");
    EXPECT_GT(probe("p").renders(), 0);
    EXPECT_TRUE(luaui::errors().empty());
}

// A model function that returns fresh item tables on every call rebuilt every delegate on every call (identity by
// item), losing their state. With `key`, a delegate is kept while an item with its key is in the model, also when it
// moves to another index; repeated keys keep one delegate each, and a delegate whose key went away is dropped.
TEST_F(LayoutTest, KeyedDelegatesSurviveFreshModelItems) {
    run(R"(
        built, plainBuilt = 0, 0
        items = { 1, 2, 3 }
        local function fresh()
            local out = {}
            for i, id in ipairs(items) do out[i] = { id = id } end
            return out
        end
        rep = Repeater { model = fresh, key = function(item) return item.id end,
                         delegate = function(item) built = built + 1; return Probe { h = 5 } end }
        lvMade = {}
        lv = ListView { height = 100, model = fresh, key = function(item, i) return item.id end,
                        delegate = function(item) local p = Probe { h = 5 }; lvMade[#lvMade + 1] = p; return p end }
        plain = Repeater { model = fresh, delegate = function() plainBuilt = plainBuilt + 1; return Probe {} end }
        root = Column { rep, lv, plain })");
    m_h.renderFrames("root", 3);
    check("built == 3");
    check("plainBuilt > 3"); // without a key every call rebuilds them
    run("first, third, lvFirst = rep.__list[1], rep.__list[3], lvMade[1]");
    run("ui.__dropped = false; items = { 4, 1, 3 }");
    m_h.renderFrame("root");
    check("built == 4");
    check("#rep.__list == 3 and rep.__list[2] == first and rep.__list[3] == third");
    check("rep.__list[1] ~= first");
    check("#lvMade == 4 and lv.__view.keyed[1].node == lvFirst and lv.__view.keyed[2] == nil");
    check("ui.__dropped"); // 2 went away
    run("items = { 3, 3, 1 }");
    m_h.renderFrames("root", 2);
    check("built == 5 and rep.__list[1] == third and rep.__list[3] == first");
    run("items = {}");
    m_h.renderFrame("root");
    check("#rep.__list == 0 and lv.__view.built == 0");
    EXPECT_TRUE(luaui::errors().empty());
}

// A kept delegate's index follows the model: delegateIndex(ids) is where its item is now, after an insertion or a
// removal before it, in a Repeater and in a ListView, while the `index` the delegate function was given stays.
TEST_F(LayoutTest, AKeptDelegatesIndexFollowsTheModel) {
    run(R"(
        items = { "a", "b", "c" }
        built = 0
        repIds, lvIds, lvBuiltAt = {}, {}, {}
        rep = Repeater { model = function() return items end, key = function(item) return item end,
                         delegate = function(item, index, ids)
                             built = built + 1; repIds[item] = ids; return Probe { h = 5 } end }
        lv = ListView { height = 100, spacing = 0, model = function() return items end,
                        key = function(item) return item end,
                        delegate = function(item, index, ids)
                            lvIds[item], lvBuiltAt[item] = ids, index; return Probe { h = 5 } end }
        root = Column { rep, lv })");
    m_h.renderFrames("root", 3);
    check("delegateIndex(repIds.b) == 2 and delegateIndex(lvIds.b) == 2 and delegateIndex(repIds.c) == 3");
    run("keptB, keptLvB = repIds.b, lvIds.b; items = { 'z', 'a', 'b', 'c' }");
    m_h.renderFrames("root", 2);
    check("built == 4 and repIds.b == keptB and lvIds.b == keptLvB"); // kept, only z built
    check("delegateIndex(repIds.b) == 3 and delegateIndex(lvIds.b) == 3");
    check("delegateIndex(repIds.z) == 1 and delegateIndex(lvIds.z) == 1 and delegateIndex(repIds.c) == 4");
    check("lvBuiltAt.b == 2"); // what the delegate function was given stays
    run("items = { 'b', 'c' }");
    m_h.renderFrames("root", 2);
    check("repIds.b == keptB and delegateIndex(repIds.b) == 1 and delegateIndex(lvIds.b) == 1");
    check("delegateIndex(repIds.c) == 2 and delegateIndex(lvIds.c) == 2");
    // Not a delegate's scope: nil.
    check("delegateIndex({}) == nil");
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(LayoutTest, ScrollViewKeepsScrollWhenItMovesToAnotherParent) {
    // The same ScrollView, first inside a Column, then inside a Row (like Responsive switching layouts): a
    // different ImGui ID path, so a different child window.
    run(R"(
        s = state { wide = false }
        local kids = { width = 300, height = 200 }
        for i = 1, 40 do kids[#kids + 1] = Probe { h = 30 } end
        sv = ScrollView(kids)
        narrow = Column { sv }
        wide = Row { Probe { w = 40 }, sv }
        root = Column { Loader { item = function() return s.wide and wide or narrow end } })");
    m_h.renderFrames("root", 3);
    ScrollView* sv = m_h.instance<ScrollView>("sv");
    ASSERT_NE(sv, nullptr);
    EXPECT_FLOAT_EQ(sv->scroll().y, 0.0f);
    run("native.injectMouse(100, 100, nil, -5)"); // the wheel over the view
    m_h.renderFrames("root", 3);
    const float scrolled = sv->scroll().y;
    ASSERT_GT(scrolled, 0.0f);

    run("s.wide = true");
    m_h.renderFrames("root", 6);
    EXPECT_FLOAT_EQ(sv->scroll().y, scrolled);

    // It doesn't fight the user afterwards: the wheel still scrolls, and it stays there.
    run("native.injectMouse(150, 100, nil, 2)");
    m_h.renderFrames("root", 3);
    const float back = sv->scroll().y;
    EXPECT_LT(back, scrolled);
    m_h.renderFrames("root", 6);
    EXPECT_FLOAT_EQ(sv->scroll().y, back);

    // And back to the first parent: the position comes along again (not the old window's).
    run("s.wide = false");
    m_h.renderFrames("root", 6);
    EXPECT_FLOAT_EQ(sv->scroll().y, back);
}

// A NavigationRail clipped away (below the window) doesn't render its destinations, like a Card or a ScrollView (next
// test): under SkipItems they would record near-zero sizes. Culling is off, so the rail itself renders.
TEST_F(LayoutTest, AClippedNavigationRailSkipsItsDestinations) {
    run(R"(
        big = Probe { h = 10 }
        e = Probe { w = 40, h = 20 }
        root = Column { cull = false, big, NavigationRail { height = 200, e } })");
    m_h.renderFrames("root", 4);
    Probe* e = m_h.instance<Probe>("e");
    ASSERT_NE(e, nullptr);
    EXPECT_GT(e->renders(), 0);
    run("big.h = 2000"); // below the 600 px window
    m_h.renderFrames("root", 3);
    const int renders = e->renders();
    m_h.renderFrames("root", 4);
    EXPECT_EQ(e->renders(), renders);
    run("big.h = 10");
    m_h.renderFrame("root");
    EXPECT_GT(e->renders(), renders);
    EXPECT_TRUE(luaui::errors().empty());
}

// A Card or ScrollView clipped away (below the window here, like scrolled out of view) doesn't render its content:
// under SkipItems it would record near-zero sizes, ask for settle frames, and place a Row inside it wrong on the
// frame it comes back.
TEST_F(LayoutTest, ClippedCardAndScrollViewSkipTheirContent) {
    run(R"(
        big = Probe { h = 10 }
        a = Probe { w = 50 } b = Probe {}
        c = Probe { w = 50 } d = Probe {}
        root = Column { big, Card { Row { a, b } }, ScrollView { height = 100, Row { c, d } } })");
    m_h.renderFrames("root", 6);
    Probe* a = m_h.instance<Probe>("a");
    Probe* b = m_h.instance<Probe>("b");
    Probe* c = m_h.instance<Probe>("c");
    Probe* d = m_h.instance<Probe>("d");
    ASSERT_TRUE(a && b && c && d);
    const float bx = b->pos().x - a->pos().x;
    const float dx = d->pos().x - c->pos().x;
    EXPECT_GE(bx, 50.0f);
    EXPECT_GE(dx, 50.0f);

    run("big.h = 2000"); // both go below the 600 px window
    m_h.renderFrames("root", 3);
    const int aRenders = a->renders();
    const int cRenders = c->renders();
    m_h.renderFrames("root", 4);
    EXPECT_EQ(a->renders(), aRenders);
    EXPECT_EQ(c->renders(), cRenders);
    EXPECT_EQ(secondsUntilFrame(), std::numeric_limits<double>::infinity()); // settled, nothing to redo

    run("big.h = 10"); // back in view: the first frame places the Rows right
    m_h.renderFrame("root");
    EXPECT_GT(a->renders(), aRenders);
    EXPECT_GT(c->renders(), cRenders);
    EXPECT_FLOAT_EQ(b->pos().x - a->pos().x, bx);
    EXPECT_FLOAT_EQ(d->pos().x - c->pos().x, dx);
    EXPECT_TRUE(luaui::errors().empty());
}

// ------------------------------------------------------------ Card

TEST_F(LayoutTest, CardDefaultsAndPadding) {
    run(R"(
        a = Probe {} b = Probe {}
        plain = Card { a }
        custom = Card { variant = "outlined", padding = 30, color = "primary", rounding = 2, b })");
    Card* plain = m_h.instance<Card>("plain");
    ASSERT_NE(plain, nullptr);
    EXPECT_EQ(plain->variant(), CardVariant::Elevated);
    EXPECT_FLOAT_EQ(plain->padding(), 16.0f);
    EXPECT_FALSE(plain->color().has_value());
    EXPECT_FALSE(plain->rounding().has_value());
    m_h.renderFrames("plain", 2);
    const ImVec2 a = probe("a").pos();
    m_h.renderFrames("custom", 2);
    Card* custom = m_h.instance<Card>("custom");
    ASSERT_NE(custom, nullptr);
    EXPECT_EQ(custom->variant(), CardVariant::Outlined);
    EXPECT_EQ(custom->rounding(), 2.0f);
    EXPECT_FLOAT_EQ(probe("b").pos().x - a.x, 14.0f);
    EXPECT_FLOAT_EQ(probe("b").pos().y - a.y, 14.0f);
}

// An error inside a Card (a C++ exception here, a Lua error alike) cuts the render pass short past widgets::endCard():
// the card's surface and card entries are dropped with the ImGui stacks, so what renders afterwards (the rest of the
// frame, the next frames) isn't drawn on the dead card's surface.
TEST_F(LayoutTest, ARecoveredRenderErrorLeavesNoCardOrSurfaceBehind) {
    run(R"(
        boom = SurfaceProbe { boom = true } inside = SurfaceProbe {} outside = SurfaceProbe {}
        root = Column { Card { color = "#ff0000", inside, Card { boom } }, outside })");
    m_h.renderFrame("root");
    EXPECT_TRUE(hasError("surface probe exploded"));
    EXPECT_EQ(widgets::surfaceDepth(), 0u); // unwound in the frame that threw
    EXPECT_EQ(widgets::cardDepth(), 0u);
    luaui::clearErrors();
    run("boom.boom = false");
    m_h.renderFrame("root");
    EXPECT_TRUE(luaui::errors().empty());
    SurfaceProbe* inside = m_h.instance<SurfaceProbe>("inside");
    SurfaceProbe* outside = m_h.instance<SurfaceProbe>("outside");
    ASSERT_NE(inside, nullptr);
    ASSERT_NE(outside, nullptr);
    EXPECT_EQ(inside->surface().vec4().x, 1.0f);
    EXPECT_EQ(inside->cards(), 1u);
    EXPECT_EQ(outside->cards(), 0u);
    const Color windowBg = Color::from(ImGui::GetStyle().Colors[ImGuiCol_WindowBg]);
    EXPECT_EQ(outside->surface().vec4().x, windowBg.vec4().x);
    EXPECT_EQ(outside->surface().vec4().y, windowBg.vec4().y);
    EXPECT_EQ(outside->surface().vec4().z, windowBg.vec4().z);
}

// ------------------------------------------------------------ TabBar / Tab

TEST_F(LayoutTest, TabBarShowsTheCurrentTabAndWritesBackClicks) {
    run(R"(
        s = state { tab = 1 }
        changed = nil
        a = Probe {} b = Probe {}
        t1 = Tab { "One", a }
        t2 = Tab { title = "Two", icon = "home", b }
        root = TabBar { currentIndex = bind(s, "tab"), t1, t2,
                        onCurrentIndexChanged = function(self, i) changed = i end })");
    TabBar* bar = m_h.instance<TabBar>("root");
    ASSERT_NE(bar, nullptr);
    EXPECT_EQ(bar->variant(), TabsVariant::Primary);
    Tab* t2 = m_h.instance<Tab>("t2");
    ASSERT_NE(t2, nullptr);
    EXPECT_EQ(t2->title(), "Two");
    EXPECT_EQ(t2->icon(), "home");
    run("t3 = Tab {}");
    EXPECT_EQ(m_h.instance<Tab>("t3")->title(), "Tab");

    m_h.renderFrames("root", 2);
    EXPECT_GT(probe("a").renders(), 0);
    EXPECT_EQ(probe("b").renders(), 0);

    // Two tabs across the 784 px wide content: click the second one (tabs with an icon are 64 high).
    const ImVec2 origin = ImGui::GetStyle().WindowPadding;
    click("root", origin.x + 784.0f * 0.75f, origin.y + 32.0f);
    m_h.renderFrame("root");
    EXPECT_EQ(bar->currentIndex(), 2);
    check("s.tab == 2");
    check("changed == 2");
    EXPECT_GT(probe("b").renders(), 0);

    // From Lua, and out of range clamps (without writing back).
    run("s.tab = 1");
    const int before = probe("a").renders();
    m_h.renderFrame("root");
    EXPECT_EQ(probe("a").renders(), before + 1);
    run("s.tab = 9");
    const int bBefore = probe("b").renders();
    m_h.renderFrame("root");
    EXPECT_EQ(probe("b").renders(), bBefore + 1);
    check("s.tab == 9");
}

// The current tab renders through the renderer's wrapper, so its own common props apply: `enabled = false` disables
// the page (its button can't be clicked).
TEST_F(LayoutTest, TheCurrentTabTakesItsCommonProps) {
    run(R"(
        s = state { enabled = false }
        clicks = 0
        root = TabBar { Tab { id = "t", title = "One", enabled = function() return s.enabled end,
            Last { id = "btn", Button { "Go", onClicked = function() clicks = clicks + 1 end } } } })");
    m_h.renderFrames("root", 3);
    const ImVec2 at = lastMin("btn");
    const ImVec2 size = lastSize("btn");
    click("root", at.x + size.x * 0.5f, at.y + size.y * 0.5f);
    m_h.renderFrame("root");
    check("clicks == 0");
    run("s.enabled = true");
    m_h.renderFrame("root");
    click("root", at.x + size.x * 0.5f, at.y + size.y * 0.5f);
    m_h.renderFrame("root");
    check("clicks == 1");
    EXPECT_TRUE(luaui::errors().empty());
}

// A TabBar tells its size before it renders (a Row places it right on its first frame): the skin's header
// (Skin::tabsSize), the gap and the current tab's content, exactly what it renders.
TEST_F(LayoutTest, TabBarIntrinsicSizeIsWhatItRenders) {
    for (const std::string tabs : {"Tab { title = 'One', Probe { w = 40, h = 30, intrinsic = true } }",
                                   "Tab { title = 'One', icon = 'home' }, Tab { title = 'Two' }",
                                   "Tab { title = 'One', Probe { w = 400, h = 10, intrinsic = true }, "
                                   "Probe { w = 10, h = 10, intrinsic = true } }"}) {
        run("root = nil; collectgarbage(); root = Column { Last { id = 'it', TabBar { width = 300, " + tabs +
            " } }, Measure { id = 'm', TabBar { width = 300, " + tabs + " } } }");
        m_h.renderFrames("root", 2);
        Measure* m = m_h.instance<Measure>("m");
        ASSERT_NE(m, nullptr);
        ASSERT_EQ(m->results.size(), 1u);
        ASSERT_TRUE(m->results[0].intrinsic.has_value()) << tabs;
        EXPECT_FLOAT_EQ(m->results[0].intrinsic->x, lastSize("it").x) << tabs;
        EXPECT_FLOAT_EQ(m->results[0].intrinsic->y, lastSize("it").y) << tabs;
    }
    EXPECT_TRUE(luaui::errors().empty());
}

// Non-visual children are no tabs: they don't count for currentIndex and render whichever tab is shown, so a
// Dialog in a TabBar opens.
TEST_F(LayoutTest, TabBarRendersNonVisualChildrenInPlace) {
    run(R"(
        fired = 0
        a = Probe {} b = Probe {} c = Probe {}
        root = TabBar { currentIndex = 2,
                        Timer { interval = 10, onTriggered = function() fired = fired + 1 end },
                        Tab { title = "One", a },
                        Dialog { title = "Dlg", open = true, c },
                        Tab { title = "Two", b } })");
    m_h.renderFrames("root", 3);
    EXPECT_EQ(probe("a").renders(), 0);
    EXPECT_EQ(probe("b").renders(), 3); // the second Tab, not the Timer's slot
    EXPECT_GE(probe("c").renders(), 2); // the dialog is open
    check("fired > 0");

    // The index is clamped among the tabs only.
    run("root.currentIndex = 3");
    m_h.renderFrame("root");
    EXPECT_EQ(probe("b").renders(), 4);
    run("root.currentIndex = math.mininteger");
    m_h.renderFrame("root");
    EXPECT_EQ(probe("a").renders(), 1);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(LayoutTest, StrayTabRendersItsContent) {
    run("a = Probe {} root = Tab { title = 'x', a }");
    m_h.renderFrame("root");
    EXPECT_EQ(probe("a").renders(), 1);
}

// ------------------------------------------------------------ Section

TEST_F(LayoutTest, SectionTogglesTwoWay) {
    run(R"(
        s = state { open = true }
        toggled = nil
        a = Probe {}
        root = Section { title = "Advanced", supportingText = "More", expanded = bind(s, "open"),
                         onExpandedChanged = function(self, open) toggled = open end, a })");
    Section* sec = m_h.instance<Section>("root");
    ASSERT_NE(sec, nullptr);
    EXPECT_EQ(sec->title(), "Advanced");
    EXPECT_EQ(sec->supportingText(), "More");
    m_h.renderFrames("root", 2);
    EXPECT_GT(probe("a").renders(), 0);

    const ImVec2 origin = ImGui::GetStyle().WindowPadding;
    click("root", origin.x + 100.0f, origin.y + 20.0f);
    EXPECT_FALSE(sec->expanded());
    check("s.open == false");
    check("toggled == false");
    const int renders = probe("a").renders();
    m_h.renderFrames("root", 2);
    EXPECT_EQ(probe("a").renders(), renders);

    run("s.open = true");
    m_h.renderFrame("root");
    EXPECT_EQ(probe("a").renders(), renders + 1);
    // The indent: children 16 dp right of the header.
    EXPECT_FLOAT_EQ(probe("a").pos().x, origin.x + 16.0f);
}

TEST_F(LayoutTest, SectionDefaultsAndPositionalTitle) {
    run("a = Probe {} root = Section { 'Details', a }");
    Section* sec = m_h.instance<Section>("root");
    ASSERT_NE(sec, nullptr);
    EXPECT_TRUE(sec->expanded());
    EXPECT_EQ(sec->title(), "Details");
    EXPECT_EQ(sec->supportingText(), "");
    m_h.renderFrame("root");
    EXPECT_EQ(probe("a").renders(), 1);
}

// A Section's `width` bounds its children too (their box ends at its right edge, the indent before them), in render()
// and in its intrinsic size alike.
TEST_F(LayoutTest, ASectionsWidthBoundsItsChildren) {
    run(R"(
        f = Filler { width = "fill" }
        root = Column { Last { id = "sec", Section { "S", width = 200, f } },
                        Measure { id = "m", Section { "S", width = 200,
                                                      Column { width = "fill", Probe { intrinsic = true } } } } })");
    m_h.renderFrames("root", 3);
    EXPECT_FLOAT_EQ(m_h.instance<Filler>("f")->w(), 200.0f - 16.0f);
    EXPECT_FLOAT_EQ(lastSize("sec").x, 200.0f);
    Measure* m = m_h.instance<Measure>("m");
    ASSERT_NE(m, nullptr);
    ASSERT_EQ(m->results.size(), 1u);
    ASSERT_TRUE(m->results[0].intrinsic.has_value());
    EXPECT_FLOAT_EQ(m->results[0].intrinsic->x, 200.0f);
    EXPECT_FLOAT_EQ(m->results[0].intrinsic->x, m->results[0].rendered.x);
    EXPECT_FLOAT_EQ(m->results[0].intrinsic->y, m->results[0].rendered.y);
    EXPECT_TRUE(luaui::errors().empty());
}

// An element that submits no ImGui item measures zero, as its intrinsic size says, not as the sibling before it (ImGui
// ends a group at the last item's rect).
TEST_F(LayoutTest, AnElementThatDrawsNothingMeasuresZero) {
    run(R"(
        local function big() return Probe { w = 100, h = 50, intrinsic = true } end
        root = Measure { big(), Table {}, big(), RadioGroup {}, big(), SegmentedButton {}, big(), Column {},
                         big(), Section { "S", Column {} } })");
    m_h.renderFrames("root", 3);
    Measure* m = m_h.instance<Measure>("root");
    ASSERT_NE(m, nullptr);
    ASSERT_EQ(m->results.size(), 10u);
    for (std::size_t i = 1; i < 8; i += 2) {
        SCOPED_TRACE(m->results[i].type);
        EXPECT_FLOAT_EQ(m->results[i].rendered.x, 0.0f);
        EXPECT_FLOAT_EQ(m->results[i].rendered.y, 0.0f);
        if (m->results[i].type != "Table") { // (no intrinsic size of its own)
            ASSERT_TRUE(m->results[i].intrinsic.has_value());
            EXPECT_FLOAT_EQ(m->results[i].intrinsic->x, 0.0f);
            EXPECT_FLOAT_EQ(m->results[i].intrinsic->y, 0.0f);
        }
    }
    // A Section holding one: the empty column takes a line below the header.
    ASSERT_TRUE(m->results[9].intrinsic.has_value());
    EXPECT_FLOAT_EQ(m->results[9].intrinsic->x, m->results[9].rendered.x);
    EXPECT_FLOAT_EQ(m->results[9].intrinsic->y, m->results[9].rendered.y);
    EXPECT_TRUE(luaui::errors().empty());
}

// A child that fails to render (its constructor threw) in a stack with `spacing` is laid out like an empty child: a
// zero line with its gaps, as stackSize() composes it.
TEST_F(LayoutTest, AStackChildThatFailsToRenderIsMeasuredAsItRenders) {
    run(R"(
        root = Measure { Column { spacing = 10, Probe { w = 50, h = 10, intrinsic = true }, Broken {},
                                  Probe { w = 30, h = 10, intrinsic = true } } })");
    m_h.renderFrames("root", 3);
    EXPECT_TRUE(hasError("broken on purpose"));
    Measure* m = m_h.instance<Measure>("root");
    ASSERT_NE(m, nullptr);
    ASSERT_EQ(m->results.size(), 1u);
    ASSERT_TRUE(m->results[0].intrinsic.has_value());
    EXPECT_FLOAT_EQ(m->results[0].intrinsic->x, m->results[0].rendered.x);
    EXPECT_FLOAT_EQ(m->results[0].intrinsic->y, m->results[0].rendered.y);
    luaui::clearErrors();
}

// A Box child keeps its layer (and its ImGui window, which holds its state) when an earlier sibling is hidden or shown:
// the first visual child holds the inline layer while it is hidden.
TEST_F(LayoutTest, ABoxChildKeepsItsLayerWhenAnEarlierOneHides) {
    run(R"(
        s = state { show = true }
        c = Counter {}
        root = Box { width = 300, height = 100,
                     Probe { w = 50, h = 20, intrinsic = true, visible = bind(s, "show") }, c })");
    m_h.renderFrames("root", 4);
    Counter* c = m_h.instance<Counter>("c");
    ASSERT_NE(c, nullptr);
    const int before = c->count();
    run("s.show = false");
    m_h.renderFrame("root");
    EXPECT_EQ(c->count(), before + 1);
    run("s.show = true");
    m_h.renderFrame("root");
    EXPECT_EQ(c->count(), before + 2);
    EXPECT_TRUE(luaui::errors().empty());
}

// ------------------------------------------------------------ TreeNode

TEST_F(LayoutTest, TreeNodeTextAndInitialExpansion) {
    run(R"(
        a = Probe {} b = Probe {}
        closed = TreeNode { "Files", a }
        open = TreeNode { text = "Docs", expanded = true, b })");
    TreeNode* closed = m_h.instance<TreeNode>("closed");
    ASSERT_NE(closed, nullptr);
    EXPECT_EQ(closed->text(), "Files");
    EXPECT_FALSE(closed->expanded());
    m_h.renderFrames("closed", 2);
    EXPECT_EQ(probe("a").renders(), 0);
    m_h.renderFrames("open", 2);
    EXPECT_EQ(probe("b").renders(), 2);
    EXPECT_TRUE(luaui::errors().empty());
}

// `expanded` is two-way: a click writes it back (onExpandedChanged), and the script's write opens or closes the node.
TEST_F(LayoutTest, TreeNodeTogglesTwoWay) {
    run(R"(
        s = state { open = false }
        seen = nil
        a = Probe {}
        root = TreeNode { "Files", expanded = bind(s, "open"), onExpandedChanged = function(_, v) seen = v end, a })");
    m_h.renderFrames("root", 2);
    EXPECT_EQ(probe("a").renders(), 0);
    const ImVec2 origin = ImGui::GetStyle().WindowPadding;
    click("root", origin.x + 10.0f, origin.y + 8.0f);
    check("s.open == true");
    check("seen == true");
    m_h.renderFrame("root");
    EXPECT_GT(probe("a").renders(), 0);

    run("s.open = false");
    const int renders = probe("a").renders();
    m_h.renderFrames("root", 2);
    EXPECT_EQ(probe("a").renders(), renders);
    run("s.open = true");
    m_h.renderFrame("root");
    EXPECT_EQ(probe("a").renders(), renders + 1);
    EXPECT_TRUE(luaui::errors().empty());
}

// It ends where its container does, not at the window's edge: what a Row has beside it stays in view.
TEST_F(LayoutTest, TreeNodeKeepsToItsContainer) {
    run(R"(
        start = Probe { w = 10, h = 20, intrinsic = true }
        beside = Probe { w = 50, h = 20, intrinsic = true }
        root = Row { width = 300, spacing = 0, start, Column { width = "fill", TreeNode { "Files" } }, beside })");
    m_h.renderFrames("root", 4);
    EXPECT_FLOAT_EQ(probe("beside").pos().x - probe("start").pos().x, 250.0f);
}

} // namespace

// ------------------------------------------------------------ Sizes

TEST(ItemSize, ResolveSizeRules) {
    EXPECT_FLOAT_EQ(resolveSize(40.0f, 300.0f, 7.0f), 40.0f);   // fixed
    EXPECT_FLOAT_EQ(resolveSize(0.0f, 300.0f, 7.0f), 7.0f);     // unset: natural
    EXPECT_FLOAT_EQ(resolveSize(-1.0f, 300.0f, 7.0f), 300.0f);  // fill
    EXPECT_FLOAT_EQ(resolveSize(-20.0f, 300.0f, 7.0f), 300.0f); // so does any negative value
    EXPECT_FLOAT_EQ(resolveSize(-1.0f, 0.0f, 7.0f), 1.0f);      // at least 1px
}

// Every element that fills is exactly the available width.
TEST_F(LayoutTest, FillWidthsAreTheSameForEveryElement) {
    m_h.registerType<test::LastItemProbe>("Last");
    // Each element, with its width as `W`.
    const std::string elements[] = {
        "ProgressBar { width = W }",
        "Column { width = W }",
        "Canvas { width = W, height = 10 }",
        "Row { width = W, Spacer { width = 'fill' } }",
        "Spacer { width = W }",
        "Rectangle { width = W, height = 10 }",
        "TopAppBar { width = W }",
        "NavigationBar { width = W }",
    };
    float fill = 0.0f;
    for (const std::string& e : elements) {
        std::string code = e;
        code.replace(code.find('W'), 1, "'fill'");
        run("root = Last { " + code + " }");
        m_h.renderFrame("root"); // right from the first frame: a Row gives a fill its share before it renders
        const float got = m_h.instance<test::LastItemProbe>("root")->size().x;
        if (fill == 0.0f) fill = got; // the first: ProgressBar, through layout::itemWidth
        EXPECT_FLOAT_EQ(got, fill) << code;
    }
    EXPECT_GT(fill, 100.0f);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(LayoutTest, FillHeights) {
    m_h.registerType<test::LastItemProbe>("Last");
    run("root = Last { Spacer { height = 30 } }");
    m_h.renderFrame("root");
    EXPECT_FLOAT_EQ(m_h.instance<test::LastItemProbe>("root")->size().y, 30.0f);
    run("root = Last { Spacer { } }");
    m_h.renderFrame("root");
    EXPECT_FLOAT_EQ(m_h.instance<test::LastItemProbe>("root")->size().y, 1.0f); // unset: 1px
    run(R"(root = Last { Canvas { height = "fill" } })");
    m_h.renderFrame("root");
    const float full = m_h.instance<test::LastItemProbe>("root")->size().y;
    EXPECT_GT(full, 200.0f); // fills the window, not the 200dp default
    run(R"(root = Last { Spacer { height = "fill" } })");
    m_h.renderFrame("root");
    EXPECT_FLOAT_EQ(m_h.instance<test::LastItemProbe>("root")->size().y, full);
}

// What isn't a size says so, once: a negative number and the old `fillWidth`, with what to write instead.
TEST_F(LayoutTest, ASizeIsANumberOrFill) {
    m_h.registerType<test::LastItemProbe>("Last");
    const auto errorOf = [&](std::string_view code) {
        luaui::clearErrors();
        run(code);
        m_h.renderFrames("root", 3);
        EXPECT_EQ(luaui::errors().size(), 1u) << code;
        return luaui::errors().empty() ? std::string{} : luaui::errors()[0];
    };
    EXPECT_EQ(errorOf("root = Last { id = 'minus', Canvas { height = 10, width = -16 } }"),
              "Canvas.width: -16 is not a size. Use \"fill\" for all the space that's left.");
    const float full = m_h.instance<test::LastItemProbe>("minus")->size().x;
    EXPECT_GT(full, 200.0f); // it fills meanwhile
    EXPECT_EQ(errorOf("root = Column { Spacer { height = function() return -1 end } }"),
              "Spacer.height: -1 is not a size. Use \"fill\" for all the space that's left.");
    EXPECT_EQ(errorOf("root = Column { Spacer { width = 'full' } }"),
              "Spacer.width: a number or \"fill\" expected, got \"full\"");
    EXPECT_EQ(errorOf("root = Column { Spacer { width = true } }"),
              "Spacer.width: a number or \"fill\" expected, got boolean");
    EXPECT_EQ(errorOf("root = Column { Button { 'OK', fillWidth = true } }"),
              "Button.fillWidth is gone: use width = \"fill\"");
    luaui::clearErrors();
}

// ------------------------------------------------------------ Layout cache and convergence

// Rendering is on demand: a Timer (or a posted change) renders one frame, in which `align` still places a changed
// label by its old width. The cache sees the mismatch and asks for another frame, so the label ends up centered once
// the frames stop, and a settled layout asks for nothing more.
TEST_F(LayoutTest, ACenteredLabelSettlesAfterATimerChangesIt) {
    run(R"(
        root = Column { align = "center",
                        Last { id = "boxed", Text { id = "caption", text = "Hi" } },
                        Timer { interval = 50, ["repeat"] = false,
                                onTriggered = function() caption.text = "A much longer label than before" end } })");
    const auto centered = [&] {
        const ImVec2 min = lastMin("boxed"), size = lastSize("boxed");
        return std::fabs(min.x + size.x * 0.5f - (ImGui::GetStyle().WindowPadding.x + contentWidth() * 0.5f)) <= 1.0f;
    };
    m_h.renderFrame("root");
    renderWhileRequested("root");
    EXPECT_TRUE(centered());
    // Settled: nothing asks for a frame now (the Timer's own wake-up is later).
    EXPECT_GT(secondsUntilFrame(), 0.0);

    // The frames the Timer's wake-ups render, until it fires.
    const float before = lastSize("boxed").x;
    for (int i = 0; i < 20 && lastSize("boxed").x == before; ++i)
        m_h.renderFrame("root");
    ASSERT_GT(lastSize("boxed").x, before);
    EXPECT_FALSE(centered());            // placed by the old width on the frame it changed
    EXPECT_EQ(secondsUntilFrame(), 0.0); // so the cache asked for another frame
    EXPECT_GE(renderWhileRequested("root"), 1);
    EXPECT_TRUE(centered());
    EXPECT_GT(secondsUntilFrame(), 0.0);

    // A posted change (a script setting a prop between frames) settles the same way.
    run("caption.text = 'Hi'");
    m_h.renderFrame("root");
    EXPECT_EQ(secondsUntilFrame(), 0.0);
    renderWhileRequested("root");
    EXPECT_TRUE(centered());
    EXPECT_TRUE(luaui::errors().empty());
}

// layout::staleCount() moves on a frame that placed something by a size it didn't have (what the Engine renders again
// before presenting after a resize), and stays put on a settled frame.
TEST_F(LayoutTest, TheStaleCountMovesOnlyOnAStaleFrame) {
    run(R"(
        root = Column { align = "center",
                        Last { id = "boxed", Text { id = "caption", text = "Hi" } } })");
    m_h.renderFrame("root");
    renderWhileRequested("root");
    std::uint64_t before = layout::staleCount();
    m_h.renderFrame("root");
    EXPECT_EQ(layout::staleCount(), before); // settled

    run("caption.text = 'A much longer label than before'");
    before = layout::staleCount();
    m_h.renderFrame("root"); // centered by the old width
    EXPECT_GT(layout::staleCount(), before);
    before = layout::staleCount();
    m_h.renderFrame("root"); // by the new one
    EXPECT_EQ(layout::staleCount(), before);
}

// A layout that can never settle (a child that grows every frame) asks for a few frames, then stops.
TEST_F(LayoutTest, AnUnsettledLayoutStopsAskingForFrames) {
    run(R"(root = Column { align = "center", Grower {} })");
    m_h.renderFrame("root");
    const int frames = renderWhileRequested("root", 100);
    EXPECT_LE(frames, layout::maxSettleFrames + 1);
    EXPECT_GT(secondsUntilFrame(), 0.0);
}

// Sizes of elements that went away are dropped: a list whose items change every frame doesn't grow the cache past
// its cap (the least recently used entries go first), and entries not used for long (in frames and in time) go.
TEST_F(LayoutTest, TheLayoutCacheDropsElementsThatAreGone) {
    run(R"(
        items = {}
        root = Column { align = "center",
                        Repeater { model = function() return items end,
                                   delegate = function(item) return Text { text = item } end } }
        function refill(n, count) items = {} for i = 1, count do items[i] = n .. "-" .. i end end)");
    constexpr int perFrame = 500;
    const int frames = static_cast<int>(2 * layout::maxEntries / perFrame); // past the cap
    std::size_t most = 0;
    for (int n = 0; n < frames; ++n) {
        run("refill(" + std::to_string(n) + ", " + std::to_string(perFrame) + ")");
        m_h.renderFrame("root");
        most = std::max(most, layout::cacheEntries());
    }
    // It keeps gone items for a while (a hidden page's sizes), up to the cap (Lua reuses some tables' addresses,
    // which are the keys, so not every frame adds `perFrame`) ...
    EXPECT_GT(most, layout::maxEntries);
    EXPECT_LE(most, layout::maxEntries + perFrame); // ... and no further (one frame's new entries over it at most)
    EXPECT_LE(layout::cacheEntries(), layout::maxEntries + perFrame);

    // Unused for keepFrames frames and keepSeconds seconds: dropped, down to what is still shown.
    run("refill(-1, 3)");
    const int idle =
        std::max(layout::keepFrames, static_cast<int>(layout::keepSeconds * 60.0)) + layout::ageSweepFrames + 2;
    m_h.renderFrames("root", idle);
    EXPECT_LE(layout::cacheEntries(), 10u);
    EXPECT_TRUE(luaui::errors().empty());
}

// A page a TabBar hides keeps its sizes: switching back shows its aligned and Row children in place on the first
// frame, never unseen (the cache used to drop them after two frames, so every switch re-measured them unseen).
TEST_F(LayoutTest, SwitchingTabsNeverRendersAChildUnseenAgain) {
    run(R"(
        a = Probe { w = 40 } b = Probe { w = 50 } c = Probe { w = 30, h = 30 }
        root = TabBar {
            Tab { title = "A", Row { justify = "end", a } },
            Tab { title = "B", Column { align = "center", b }, Row { Probe { intrinsic = true }, c } } })");
    m_h.renderFrame("root");
    renderWhileRequested("root");
    ASSERT_TRUE(probe("a").seen());
    run("root.currentIndex = 2");
    m_h.renderFrame("root"); // b's first appearance: unseen is fine here
    renderWhileRequested("root");
    ASSERT_TRUE(probe("b").seen());
    for (int round = 0; round < 6; ++round) {
        run("root.currentIndex = 1");
        m_h.renderFrame("root");
        EXPECT_TRUE(probe("a").seen()) << round;
        m_h.renderFrames("root", 100); // hidden long past the old two frames
        run("root.currentIndex = 2");
        m_h.renderFrame("root");
        EXPECT_TRUE(probe("b").seen()) << round;
        EXPECT_TRUE(probe("c").seen()) << round;
        m_h.renderFrames("root", 100);
    }
    const float x0 = ImGui::GetStyle().WindowPadding.x;
    EXPECT_FLOAT_EQ(probe("b").pos().x, x0 + (contentWidth() - 50.0f) * 0.5f);
    EXPECT_TRUE(luaui::errors().empty());
}

// A filling child under a centered (or end-aligned) stack: its width is the box's, known before it renders, so it is
// placed on its first frame, and nothing asks for frames to settle it.
TEST_F(LayoutTest, AFillingChildUnderAnAlignedStackSettlesOnItsFirstFrame) {
    run(R"(
        centered = Filler { width = "fill" } ended = Filler { width = "fill" }
        root = Column { Column { align = "center", centered }, Column { align = "end", ended } })");
    m_h.renderFrame("root");
    const float x0 = ImGui::GetStyle().WindowPadding.x;
    const auto check = [&] {
        for (const char* name : {"centered", "ended"}) {
            Filler* f = m_h.instance<Filler>(name);
            ASSERT_NE(f, nullptr);
            EXPECT_FLOAT_EQ(f->w(), contentWidth()) << name;
            EXPECT_FLOAT_EQ(f->pos().x, x0) << name;
        }
    };
    check();
    EXPECT_LE(renderWhileRequested("root"), 1);
    check();
    EXPECT_GT(secondsUntilFrame(), 0.0);
    EXPECT_TRUE(luaui::errors().empty());
}

// A Row asks a child whether it fills and for its intrinsic size, then renders it: one property sync a frame (a
// function-bound prop is read once).
TEST_F(LayoutTest, ARowSyncsEachChildOncePerFrame) {
    run(R"(
        calls = 0
        root = Row { Text { text = function() calls = calls + 1 return "label" end }, Probe { w = 20 } })");
    m_h.renderFrames("root", 3);
    run("calls = 0");
    m_h.renderFrame("root");
    check("calls == 1");
    run("calls = 0");
    m_h.renderFrames("root", 4);
    check("calls == 4");
}

// A container's children are resolved once a frame: a Repeater's model function ran for every pass (a Row's three,
// its parent's fill and size questions). A handler that runs in between makes the next pass resolve them again, so it
// sees the change on the same frame.
TEST_F(LayoutTest, ChildrenAreResolvedOncePerFrame) {
    run(R"(
        calls, built = 0, 0
        items = { "a", "b", "c" }
        root = Column { align = "center",
                        Row { Repeater { model = function() calls = calls + 1 return items end,
                                         delegate = function() built = built + 1 return Probe { w = 5 } end } } })");
    m_h.renderFrames("root", 3);
    run("calls = 0");
    m_h.renderFrame("root");
    check("calls == 1");
    run("calls = 0");
    m_h.renderFrames("root", 4);
    check("calls == 4 and built == 3");
    run(R"(
        calls = 0
        added = false
        mid = Row { Writer { onRender = function() if not added then added = true; items[#items + 1] = "d" end end },
                    Repeater { model = function() calls = calls + 1 return items end,
                               delegate = function() built = built + 1 return Probe { w = 5 } end } })");
    m_h.renderFrame("mid");
    check("calls == 2"); // the layout passes, then the render after the handler
    check("built == 3 + 4");
}

// A numeric model is items 1..n, without a table of them: fractions round down, and NaN or less than 0 is none.
TEST_F(LayoutTest, ANumericModelIsItsIndices) {
    run(R"(
        seen = {}
        n = 3
        root = Column { Repeater { model = function() return n end,
                                   delegate = function(item, i) seen[#seen + 1] = item * 10 + i return Probe {} end } })");
    m_h.renderFrame("root");
    check("#seen == 3 and seen[1] == 11 and seen[3] == 33");
    for (const char* count : {"2.7", "0"}) {
        run(std::string{"seen = {}; n = "} + count);
        m_h.renderFrame("root");
        run("count = #root[1].__list");
        check(std::string{"count == "} + (count[0] == '2' ? "2" : "0"));
        check("#seen == 0"); // nothing new built
    }
    // A count that is negative, NaN or infinite is an error, reported like a model without a length; nothing is built.
    for (const char* count : {"-1", "0 / 0", "1 / 0"}) {
        luaui::clearErrors();
        run(std::string{"seen = {}; n = "} + count);
        m_h.renderFrame("root");
        check("#seen == 0");
        ASSERT_EQ(luaui::errors().size(), 1u) << count;
        EXPECT_NE(luaui::errors()[0].find("Repeater: a model count must be a number >= 0"), std::string::npos)
            << luaui::errors()[0];
    }
    luaui::clearErrors();
    // Growing builds the new indices only; the same count again returns the cached list, the same delegates.
    run("seen = {}; n = 4");
    m_h.renderFrame("root");
    run("list = root[1].__list; first = list[1]");
    check("#seen == 4 and #list == 4");
    run("seen = {}; n = 4");
    m_h.renderFrames("root", 2);
    check("#seen == 0 and root[1].__list == list and list[1] == first and #list == 4");
    run("n = 5");
    m_h.renderFrame("root");
    check("#seen == 1 and seen[1] == 55 and list[1] == first and #list == 5");
    EXPECT_TRUE(luaui::errors().empty());
}

// A delegate that returns nil shows nothing for its item. It left a hole in the child list, where `#list` and the
// renderer's rawlen stopped: later delegates didn't render and a shrinking model didn't clear them. Its entry is
// `false` now; a keyed one is kept, not rebuilt every frame.
TEST_F(LayoutTest, ADelegateThatReturnsNilLeavesNoHole) {
    run(R"(
        built, keyedBuilt = 0, 0
        n = 4
        made = {}
        local function delegate(item)
            built = built + 1
            if item % 2 == 1 then return nil end
            made[item] = Probe { h = 5 }
            return made[item]
        end
        rep = Repeater { model = function() return n end, delegate = delegate }
        keyed = Repeater { model = 3, key = function(item) return item end,
                           delegate = function(item)
                               keyedBuilt = keyedBuilt + 1
                               if item ~= 3 then return nil end
                               return Probe { h = 5 }
                           end }
        root = Column { rep, keyed })");
    m_h.renderFrames("root", 2);
    check("#rep.__list == 4 and rep.__list[1] == false and rep.__list[2] == made[2] and rep.__list[4] == made[4]");
    check("built == 4 and keyedBuilt == 3");
    check("#keyed.__list == 3 and keyed.__list[3].parent == root");
    run("p4 = made[4]");
    EXPECT_GT(probe("p4").renders(), 0);
    run("n = 1");
    m_h.renderFrame("root");
    check("#rep.__list == 1 and rep.__list[1] == false and rep.__list[4] == nil");
    EXPECT_TRUE(luaui::errors().empty());
}

// ... but Lua code that runs between a layout's questions and the render (a handler) may change the child: it is
// synced again, so the change shows on the same frame.
TEST_F(LayoutTest, AChangeMadeMidFrameIsSyncedBeforeTheChildRenders) {
    run(R"(
        label = Probe { w = 10 } after = Probe { w = 10 }
        root = Row { align = "start", spacing = 0,
                     Writer { onRender = function() if grow then label.w = 50 end end }, label, after })");
    m_h.renderFrames("root", 3);
    EXPECT_FLOAT_EQ(probe("after").pos().x - probe("label").pos().x, 10.0f);
    run("grow = true");
    m_h.renderFrame("root");
    EXPECT_FLOAT_EQ(probe("after").pos().x - probe("label").pos().x, 50.0f);
}

// A Lua write that bypasses luaui::changes() (a raw lua_setfield from C++, between a layout's query and the render)
// still reaches the render on the same frame: the sync skip also compares the element's declared fields. A debug
// build reports the bypass; a write through Node::set is counted and reported nowhere.
TEST_F(LayoutTest, AWriteThatBypassesTheChangeCountIsSyncedBeforeTheRender) {
    run("p = Probe { w = 10 } root = RawWriter { p }");
    m_h.renderFrames("root", 2);
    EXPECT_FLOAT_EQ(probe("p").w(), 10.0f);
    run("root.w = 70");
    m_h.renderFrame("root");
    EXPECT_FLOAT_EQ(probe("p").w(), 70.0f); // written after the query's sync, rendered with the new value
    const bool reported = hasError("Probe: a declared field of the element table changed without luaui::changes()");
#ifdef NDEBUG
    EXPECT_FALSE(reported); // handled, not reported
#else
    EXPECT_TRUE(reported);
#endif
    luaui::clearErrors();
    run("root.w = 0 p.w = 10");
    m_h.renderFrame("root");
    run("root.w = 90 root.counted = true");
    m_h.renderFrame("root");
    EXPECT_FLOAT_EQ(probe("p").w(), 90.0f);
    EXPECT_TRUE(luaui::errors().empty());
}

// The sync skip compares the element table's stamp first (lua::tableStamp: its hash part, read in one scan) and
// fingerprints its declared fields only when that moved. A table whose hash part is too big to scan, and one with a
// field no property reads written between frames, still see a bypassing write before the render.
TEST_F(LayoutTest, ABypassingWriteIsSeenInATableWithManyFieldsOrAnUndeclaredWrite) {
    run("p = Probe { w = 10 } for i = 1, 100 do p['extra' .. i] = i end root = RawWriter { p }");
    m_h.renderFrames("root", 2);
    run("root.w = 70");
    m_h.renderFrame("root");
    EXPECT_FLOAT_EQ(probe("p").w(), 70.0f);
    luaui::clearErrors();

    run("q = Probe { w = 10 } root = RawWriter { q }");
    m_h.renderFrames("root", 2);
    run("q.note = 'a'"); // no property reads it: the next skip check fingerprints, and keeps the new stamp
    m_h.renderFrames("root", 2);
    EXPECT_FLOAT_EQ(probe("q").w(), 10.0f);
    run("root.w = 80");
    m_h.renderFrame("root");
    EXPECT_FLOAT_EQ(probe("q").w(), 80.0f);
    luaui::clearErrors();
}

// ------------------------------------------------------------ Element identity

// An element's ImGui ID (its ID scope and its layout cache key) comes from its instance's id, never reused: an
// element that takes the place of a collected one at the same table address starts fresh, with no cached size and
// none of the old one's ImGui state. (Simulated: the table keeps its address and gets a new instance.)
TEST_F(LayoutTest, AnElementAtARecycledAddressStartsFresh) {
    run("a = Counter {} root = Inspect { a }");
    m_h.renderFrames("root", 3);
    Inspect* inspect = m_h.instance<Inspect>("root");
    ASSERT_NE(inspect, nullptr);
    ASSERT_EQ(inspect->sizes.size(), 1u);
    ASSERT_TRUE(inspect->sizes[0]);
    EXPECT_FLOAT_EQ(inspect->sizes[0]->x, 30.0f);
    ASSERT_NE(m_h.instance<Counter>("a"), nullptr);
    EXPECT_EQ(m_h.instance<Counter>("a")->count(), 3);
    const ImGuiID before = inspect->ids[0];

    // The same table (same address) loses its instance (finalized, and `__native` dropped); the next render gives it a
    // new one.
    run("local n = rawget(a, '__native') debug.getmetatable(n).__gc(n) rawset(a, '__native', nil)");
    m_h.renderFrame("root");
    ASSERT_EQ(inspect->ids.size(), 1u);
    EXPECT_NE(inspect->ids[0], before);
    EXPECT_FALSE(inspect->sizes[0]);                   // no size inherited from the dead element
    EXPECT_EQ(m_h.instance<Counter>("a")->count(), 1); // nor its ImGui state
    const ImGuiID after = inspect->ids[0];
    m_h.renderFrame("root");
    EXPECT_EQ(inspect->ids[0], after);
    EXPECT_EQ(m_h.instance<Counter>("a")->count(), 2); // stable while the element lives
    EXPECT_TRUE(luaui::errors().empty());
}

// ------------------------------------------------------------ Intrinsic sizes

// An intrinsic size must be exactly what the element then renders at (or layouts would keep asking for frames):
// every built-in leaf whose size follows from its props, the font and the theme reports its own (fills: what they take
// of the available width), and stacks compose theirs from their children's. Checked at several zooms (the theme
// re-applied at each), where sizes aren't whole pixels. The last ones report none: a titled Divider (ImGui draws it
// to the window's edge), a fill height, a custom element without one, and a stack holding one.
TEST_F(LayoutTest, IntrinsicSizesAreWhatTheElementsRender) {
    // A window tall enough for all of them: ImGui doesn't lay out a child window (a Card) out of view, so it would
    // keep its old size there.
    test::HeadlessFrame h{test::HeadlessFrame::Options{.height = 30000.0f, .builtins = true}};
    h.registerType<Probe>("Probe");
    h.registerType<Measure>("Measure");
    ASSERT_EQ(h.run(R"(
        root = Measure {
            Text { "Hello" }, Text { "" }, Text { "Two\nlines", style = "headlineSmall" },
            Text { "centered", align = "center" }, Text { "at the end", align = "end", style = "titleLarge" },
            Text { "A paragraph long enough to wrap over a few lines of the window, and then some more words.",
                   wrap = true },
            Icon { "home" }, Icon { "home", size = 40 },
            Button { "OK" }, Button { "Save", icon = "save", variant = "tonal" }, Button { "Go", variant = "text" },
            Button { variant = "fab", icon = "add" }, Button { "Compose", variant = "fab", icon = "edit" },
            Button { "Wide", width = 200, height = 50 }, Button { "fill", width = "fill" },
            IconButton { "menu" },
            Spacer {}, Spacer { width = 30, height = 12 }, Spacer { width = "fill" },
            Spacer { width = "fill", height = 4 },
            Rectangle {}, Rectangle { width = 30, height = 12.5 }, Rectangle { width = "fill", height = 4, borderWidth = 1 },
            Link { "imlui", url = "https://example.com" },
            Checkbox { "Check" }, Checkbox {}, Switch { "Wi-Fi" }, Switch {}, RadioButton { "One" },
            RadioGroup { options = { "a", "bb", "ccc" } },
            RadioGroup { options = { "a", "bb" }, orientation = "horizontal" },
            Chip { "Filter" }, Chip { "Selected", checked = true },
            Chip { "Assist", variant = "assist", icon = "event" },
            ProgressBar { value = 0.5 }, ProgressBar { width = "fill" }, ProgressBar { width = 100 },
            CircularProgress { value = 0.3 }, CircularProgress { size = 30 },
            BusyIndicator {}, BusyIndicator { running = false, size = 20 },
            Divider {}, Divider { width = 120 }, Divider { "" }, Divider { orientation = "vertical" },
            Divider { orientation = "vertical", height = 40, inset = 4, insetEnd = 2 },
            TextField { label = "Name" }, TextField { width = 200, supportingText = "Help" },
            TextField { password = true, variant = "outlined" }, TextArea { label = "Notes" }, TextArea { height = 30 },
            Slider {}, Slider { width = 150 },
            SpinBox { label = "Count" }, SpinBox { width = 150, variant = "outlined" },
            ComboBox { options = { "a", "b" } }, ComboBox { options = { "a" }, width = 100, supportingText = "Pick" },
            SegmentedButton { options = { "Day", "Week", "Month" } }, SegmentedButton { options = { "A" }, width = 90 },
            ListItem { "Item" }, ListItem { "Two", supportingText = "lines" },
            Plot { values = { 1, 2, 3 } }, Plot { values = { 1 }, width = 100, height = 40 },
            ColorPicker { color = "#ff0000", label = "Color" }, Canvas {}, Canvas { width = 100, height = 50 },
            DatePicker { label = "Date" }, DatePicker { width = 200, supportingText = "Help", variant = "outlined" },
            TimePicker { time = "09:30", editable = false }, Calendar {}, Calendar { width = 400 },
            NavigationItem { "Home", icon = "home" }, Image { width = 40, height = 30 }, Image {},
            Section { "Header" }, Section { "Open", supportingText = "two lines", expanded = true, Text { "inside" } },
            TopAppBar { title = "Title" }, TopAppBar { title = "Medium", variant = "medium", IconButton { "search" } },
            NavigationBar { NavigationItem { "A", icon = "home" }, NavigationItem { "B", icon = "star" } },
            Column { Text { "a" }, Button { "b" } },
            Column { padding = 12, spacing = 4, align = "center", Text { "x" }, Icon { "home" }, TextField {} },
            Column { width = 200, Text { "a" } }, Column { padding = 3, Checkbox { "c" } }, Column { TextField {} },
            Row { Text { "a" }, Button { "b" } }, Row { justify = "end", Text { "x" } },
            Row { justify = "spaceBetween", Chip { "a" }, Chip { "b" } }, Row { justify = "center", Icon { "home" } },
            Row { Text { "a" }, Spacer { width = "fill" }, Button { "b" } },
            Row { align = "start", spacing = 0, Icon { "home" }, Text { "x" } },
            Row { Text { "label" }, Text { "wraps in its share of the row, over a few lines", wrap = true } },
            Card { Text { "in a card" }, Button { "OK" } }, Card { width = 300, padding = 8, Column { Text { "a" } } },
            Card { variant = "outlined", height = 90, Text { "fixed" } },
            Column { Row { Column { Text { "deep" }, Button { "b" } }, Icon { "home" } },
                     Card { Row { Text { "x" } } } },
            Divider { "Titled" }, TextArea { height = "fill" }, Probe {}, Column { Probe {} },
            Row { Text { "a" }, Probe {} },
            Card { Probe {} } })"),
              "");
    constexpr std::size_t none = 6; // the last ones
    for (const float scale : {1.0f, 1.25f, 1.5f, 2.0f}) {
        setZoom(scale);
        reapplyTheme();
        h.renderFrames("root", 3); // a Card's child window fits its content a frame later (ImGui)
        Measure* m = h.instance<Measure>("root");
        ASSERT_NE(m, nullptr);
        ASSERT_GT(m->results.size(), none);
        for (std::size_t i = 0; i < m->results.size(); ++i) {
            const Measure::Result& r = m->results[i];
            if (i >= m->results.size() - none) {
                EXPECT_FALSE(r.intrinsic) << scale << " " << i << " " << r.type;
                continue;
            }
            ASSERT_TRUE(r.intrinsic) << scale << " " << i << " " << r.type;
            EXPECT_FLOAT_EQ(r.intrinsic->x, r.rendered.x) << scale << " " << i << " " << r.type;
            EXPECT_FLOAT_EQ(r.intrinsic->y, r.rendered.y) << scale << " " << i << " " << r.type;
        }
    }
    setZoom(1.0f);
    reapplyTheme();
    EXPECT_TRUE(luaui::errors().empty());
}

// Wrapping text is as wide and as tall as it wraps in the width it's given, at any width; so is a Column (or a
// Card) of it.
TEST_F(LayoutTest, WrappedTextReportsTheSizeItWrapsTo) {
    run(R"(
        local words = "The quick brown fox jumps over the lazy dog, again and again, until the line runs out."
        local function measured(w)
            return Column { width = w, Measure { id = "m" .. w, Text { words, wrap = true },
                                                 Column { Text { words, wrap = true, style = "titleMedium" } },
                                                 Card { Text { words, wrap = true } } } }
        end
        root = Column { measured(60), measured(150), measured(333), measured(790) })");
    m_h.renderFrames("root", 3);
    float lastHeight = 1e9f;
    for (const int w : {60, 150, 333, 790}) {
        Measure* m = m_h.instance<Measure>("m" + std::to_string(w));
        ASSERT_NE(m, nullptr);
        ASSERT_EQ(m->results.size(), 3u);
        for (const Measure::Result& r : m->results) {
            ASSERT_TRUE(r.intrinsic) << w << " " << r.type;
            EXPECT_FLOAT_EQ(r.intrinsic->x, r.rendered.x) << w << " " << r.type;
            EXPECT_FLOAT_EQ(r.intrinsic->y, r.rendered.y) << w << " " << r.type;
        }
        EXPECT_LE(m->results[0].rendered.x, static_cast<float>(w)) << w;
        EXPECT_LT(m->results[0].rendered.y, lastHeight) << w; // wider: fewer lines
        lastHeight = m->results[0].rendered.y;
    }
    EXPECT_TRUE(luaui::errors().empty());
}

// Layouts place children with an intrinsic size right from their first frame (no misplaced frame, no extra one):
// a centered Column, a Row justified to the end and aligned to the center, TopAppBar actions.
TEST_F(LayoutTest, IntrinsicSizesPlaceChildrenOnTheirFirstFrame) {
    run(R"(
        centered = Probe { w = 40, intrinsic = true }
        short = Probe { w = 30, h = 10, intrinsic = true } tall = Probe { w = 40, h = 40, intrinsic = true }
        action = Probe { w = 48, h = 48, intrinsic = true }
        root = Column {
            Column { align = "center", centered },
            Row { width = 300, spacing = 0, justify = "end", align = "center", short, tall },
            TopAppBar { title = "Title", action } })");
    m_h.renderFrame("root");
    const float x0 = ImGui::GetStyle().WindowPadding.x;
    EXPECT_FLOAT_EQ(probe("centered").pos().x, x0 + (contentWidth() - 40.0f) * 0.5f);
    EXPECT_FLOAT_EQ(probe("short").pos().x, x0 + 300.0f - 70.0f);
    EXPECT_FLOAT_EQ(probe("tall").pos().x, x0 + 300.0f - 40.0f);
    EXPECT_FLOAT_EQ(probe("short").pos().y, probe("tall").pos().y + 15.0f);
    EXPECT_FLOAT_EQ(probe("action").pos().x, x0 + contentWidth() - 4.0f - 48.0f);
    EXPECT_TRUE(probe("centered").seen());
    EXPECT_TRUE(probe("short").seen());
    EXPECT_TRUE(probe("action").seen());
    // Nothing was misplaced, so nothing asks for another frame.
    EXPECT_GT(secondsUntilFrame(), 0.0);
    EXPECT_TRUE(luaui::errors().empty());
}

// Stacks of children with intrinsic sizes have one too, so nested containers are in place on their first frame:
// a stack centered in a Column, a Column at the end of a justified Row, a Column that fills its share of a Row (it
// holds a fill), a Column centered by height in a Row. Nothing renders unseen, nothing asks for another frame.
TEST_F(LayoutTest, NestedContainersArePlacedOnTheirFirstFrame) {
    run(R"(
        title = Probe { w = 40, h = 20, intrinsic = true } ok = Probe { w = 20, intrinsic = true }
        cancel = Probe { w = 30, intrinsic = true }
        ended = Probe { w = 50, intrinsic = true }
        label = Probe { w = 50, intrinsic = true } after = Probe { w = 20, intrinsic = true }
        tall = Probe { w = 10, h = 60, intrinsic = true } a = Probe { h = 10, intrinsic = true }
        b = Probe { h = 10, intrinsic = true }
        root = Column {
            Column { align = "center", Column { title, Row { spacing = 0, ok, cancel } } },
            Row { justify = "end", Column { padding = 5, ended } },
            Row { spacing = 0, label, Column { ProgressBar { width = "fill" } }, after },
            Row { spacing = 0, tall, Column { spacing = 0, a, b } } })");
    m_h.renderFrame("root");
    const float x0 = ImGui::GetStyle().WindowPadding.x;
    // The centered stack is as wide as its widest row: the title (40) under OK and Cancel (50).
    EXPECT_FLOAT_EQ(probe("title").pos().x, x0 + (contentWidth() - 50.0f) * 0.5f);
    EXPECT_FLOAT_EQ(probe("ok").pos().x, probe("title").pos().x);
    EXPECT_FLOAT_EQ(probe("cancel").pos().x, probe("ok").pos().x + 20.0f);
    // The padded column (5 + 50 + 5) at the row's end.
    EXPECT_FLOAT_EQ(probe("ended").pos().x, x0 + contentWidth() - 55.0f);
    // The column holding a fill takes what the probes leave.
    EXPECT_FLOAT_EQ(probe("after").pos().x, x0 + contentWidth() - 20.0f);
    // The two-probe column (10 + spacing 0 + 10) centered by height next to the 60px probe.
    EXPECT_FLOAT_EQ(probe("a").pos().y, probe("tall").pos().y + 20.0f);
    for (const char* name : {"title", "ok", "cancel", "ended", "label", "after", "tall", "a", "b"})
        EXPECT_TRUE(probe(name).seen()) << name;
    EXPECT_GT(secondsUntilFrame(), 0.0); // nothing was misplaced or unseen
    // And they stay there.
    const ImVec2 title = probe("title").pos(), ended = probe("ended").pos(), a = probe("a").pos();
    m_h.renderFrames("root", 3);
    EXPECT_FLOAT_EQ(probe("title").pos().x, title.x);
    EXPECT_FLOAT_EQ(probe("ended").pos().x, ended.x);
    EXPECT_FLOAT_EQ(probe("a").pos().y, a.y);
    EXPECT_TRUE(luaui::errors().empty());
}

// Composing sizes neither syncs an element more than once a frame (a Column in a Row in a Column: the outer stack's
// `align` asks the Row, which asks the inner Column, which asks its children, and then each renders) nor computes an
// intrinsic size more than once a frame for one available width.
TEST_F(LayoutTest, ComposedSizesSyncEachElementOncePerFrame) {
    run(R"(
        counts = {}
        local function counted(name, value)
            return function() counts[name] = (counts[name] or 0) + 1 return value end
        end
        p = Probe { w = counted("probe", 20), intrinsic = true }
        root = Column { align = "center", padding = counted("outer", 0),
                        Row { justify = counted("row", "start"),
                              Column { padding = counted("inner", 2), Text { text = counted("text", "label") }, p },
                              Icon { icon = counted("icon", "home") } } })");
    m_h.renderFrames("root", 3);
    const int queries = probe("p").queries();
    run("counts = {}");
    m_h.renderFrames("root", 2);
    for (const char* name : {"outer", "row", "inner", "text", "probe", "icon"})
        check(std::string{"counts."} + name + " == 2");
    EXPECT_LE(probe("p").queries() - queries, 2 * 2); // at most two widths a frame (the outer box's, the row's)
    EXPECT_TRUE(luaui::errors().empty());
}

// The props every pass over the children reads of each child before syncing it, `visible`, `width` and
// `height`, run their bindings once a frame too: a Row's child is visited by the Row's passes (which fill, their sizes,
// the render), by the fill and size questions of its parent's `align` and by the parent's own render. Lua that may
// change tables running in between (a handler) makes the next pass run them again; a binding that returned false
// (hidden) is no exception.
TEST_F(LayoutTest, VisibleAndSizeBindingsRunOncePerFrame) {
    run(R"(
        counts = {}
        function counted(name, value)
            return function() counts[name] = (counts[name] or 0) + 1 return value end
        end
        root = Column { align = "center",
                        Row { Probe { w = 20, intrinsic = true, visible = counted("visible", true),
                                      width = counted("width", 30) },
                              Probe { w = 10, intrinsic = true, width = counted("fill", "fill") },
                              Spacer { height = counted("height", 6) },
                              Probe { visible = counted("hidden", false) } } })");
    m_h.renderFrames("root", 3);
    run("counts = {}");
    m_h.renderFrames("root", 2);
    for (const char* name : {"visible", "width", "fill", "height", "hidden"})
        check(std::string{"counts."} + name + " == 2");
    run(R"(
        counts = {}
        mid = Column { Row { Writer { onRender = function() end }, Probe { visible = counted("mid", true) } } })");
    m_h.renderFrames("mid", 3);
    run("counts = {}");
    m_h.renderFrame("mid");
    check("counts.mid == 2"); // the Row's plan, then its render after the handler ran
    // The memo keeps the tables of recent frames only: elements that come and go every frame don't make it grow.
    run(R"(
        churn = Row { Repeater { model = function() local t = {} for i = 1, 300 do t[i] = {} end return t end,
                                 delegate = function() return Probe { visible = function() return true end } end } })");
    m_h.renderFrames("churn", 20); // 6000 delegates, 300 a frame
    EXPECT_LE(propMemoEntries(), 3000u);
    EXPECT_TRUE(luaui::errors().empty());
}

// A `tooltip` is read only while its element is hovered: a binding that formats the text doesn't run otherwise.
TEST_F(LayoutTest, ATooltipIsReadOnlyWhileHovered) {
    run(R"(
        reads = 0
        tipped = Probe { w = 40, h = 20, tooltip = function() reads = reads + 1 return "tip" end }
        root = Column { Probe { w = 40, h = 20 }, tipped })");
    m_h.renderFrames("root", 3);
    check("reads == 0");
    const ImVec2 at = probe("tipped").pos();
    run("native.injectMouse(" + std::to_string(at.x + 5.0f) + ", " + std::to_string(at.y + 5.0f) + ")");
    m_h.renderFrames("root", 2);
    check("reads > 0");
    EXPECT_TRUE(luaui::errors().empty());
}

// A custom element without an intrinsic size makes its Column fall back to the layout cache: no intrinsic size, so
// a centered parent renders it unseen on its first frame, and it is in place on the next.
TEST_F(LayoutTest, AStackWithACustomChildFallsBackToTheCache) {
    run(R"(
        custom = Probe { w = 40 }
        root = Column { align = "center", Measure { id = "m", Column { custom, Text { "x" } } } })");
    m_h.renderFrame("root");
    Measure* m = m_h.instance<Measure>("m");
    ASSERT_NE(m, nullptr);
    ASSERT_EQ(m->results.size(), 1u);
    EXPECT_FALSE(m->results[0].intrinsic);
    run("root = Column { align = 'center', Column { custom, Text { 'x' } } }");
    m_h.renderFrame("root");
    EXPECT_FALSE(probe("custom").seen()); // its first frame in this place: measured, not seen
    EXPECT_GE(renderWhileRequested("root"), 1);
    EXPECT_TRUE(probe("custom").seen());
    const float x0 = ImGui::GetStyle().WindowPadding.x;
    EXPECT_FLOAT_EQ(probe("custom").pos().x, x0 + (contentWidth() - 40.0f) * 0.5f);
    EXPECT_GT(secondsUntilFrame(), 0.0); // settled
    EXPECT_TRUE(luaui::errors().empty());
}

// A child without an intrinsic size or a size from the last frame, which a non-start align must place, renders
// unseen on its first frame (measured, not drawn in the wrong place) and asks for the frame that shows it in place.
TEST_F(LayoutTest, AChildWithoutASizeRendersUnseenOnItsFirstFrame) {
    run(R"(
        centered = Probe { w = 40 } rowed = Probe { w = 40 } plain = Probe { w = 40 }
        root = Column { Column { align = "center", centered }, Row { justify = "end", rowed }, plain })");
    m_h.renderFrame("root");
    EXPECT_FALSE(probe("centered").seen());
    EXPECT_FALSE(probe("rowed").seen());
    EXPECT_TRUE(probe("plain").seen()); // placed without knowing its size
    EXPECT_EQ(secondsUntilFrame(), 0.0);
    EXPECT_GE(renderWhileRequested("root"), 1);
    EXPECT_TRUE(probe("centered").seen());
    EXPECT_TRUE(probe("rowed").seen());
    const float x0 = ImGui::GetStyle().WindowPadding.x;
    EXPECT_FLOAT_EQ(probe("centered").pos().x, x0 + (contentWidth() - 40.0f) * 0.5f);
    EXPECT_FLOAT_EQ(probe("rowed").pos().x, x0 + contentWidth() - 40.0f);
    EXPECT_GT(secondsUntilFrame(), 0.0);
}

// A Row that only aligns heights (the default align = "center", justify = "start", no fills) needs no widths to
// place its children: a child without a known height renders seen at the top on its first frame (the others are
// centered among the known heights) and the row asks for the frame that centers it, a shift of a few pixels at most.
TEST_F(LayoutTest, ARowShowsAChildWithAnUnknownHeightOnItsFirstFrame) {
    run(R"(
        tall = Probe { w = 20, h = 30 } short = Probe { w = 20, h = 10, intrinsic = true }
        root = Row { spacing = 0, tall, short })");
    m_h.renderFrame("root");
    EXPECT_TRUE(probe("tall").seen());
    EXPECT_TRUE(probe("short").seen());
    const float top = ImGui::GetStyle().WindowPadding.y;
    EXPECT_FLOAT_EQ(probe("tall").pos().y, top);
    EXPECT_FLOAT_EQ(probe("short").pos().y, top); // the only known height: nothing to center it in yet
    EXPECT_EQ(secondsUntilFrame(), 0.0);
    EXPECT_GE(renderWhileRequested("root"), 1);
    EXPECT_FLOAT_EQ(probe("tall").pos().y, top);
    EXPECT_FLOAT_EQ(probe("short").pos().y, top + 10.0f);
    EXPECT_FLOAT_EQ(probe("short").pos().x, probe("tall").pos().x + 20.0f);
    EXPECT_GT(secondsUntilFrame(), 0.0);
}

// An aligned Column without a width in a Row is as wide as its widest child (its intrinsic width) and aligns its
// children in that width, not in what the row leaves: it used to report (and take) about half the row, so the
// children after it were pushed right, and its size changed on every frame.
TEST_F(LayoutTest, AnAlignedColumnInARowIsAsWideAsItsWidestChild) {
    run(R"(
        a1 = Probe { w = 20, h = 10, intrinsic = true } a2 = Probe { w = 40, h = 30, intrinsic = true }
        b1 = Probe { w = 30, h = 10, intrinsic = true } b2 = Probe { w = 10, h = 50, intrinsic = true }
        after = Probe { w = 10, h = 10, intrinsic = true }
        root = Row { spacing = 10, align = "end",
                     Column { align = "center", spacing = 0, a1, a2 },
                     Column { align = "end", spacing = 0, b1, b2 }, after })");
    const float x0 = ImGui::GetStyle().WindowPadding.x;
    const auto placed = [&] {
        EXPECT_FLOAT_EQ(probe("a1").pos().x, x0 + 10.0f);
        EXPECT_FLOAT_EQ(probe("a2").pos().x, x0);
        EXPECT_FLOAT_EQ(probe("b1").pos().x, x0 + 50.0f);
        EXPECT_FLOAT_EQ(probe("b2").pos().x, x0 + 50.0f + 20.0f);
        EXPECT_FLOAT_EQ(probe("after").pos().x, x0 + 50.0f + 30.0f + 10.0f);
    };
    m_h.renderFrame("root");
    placed();                            // on its first frame
    EXPECT_GT(secondsUntilFrame(), 0.0); // and settled
    m_h.renderFrames("root", 3);
    placed();
    EXPECT_TRUE(luaui::errors().empty());
}

// The same nested: a centered Column in a centered Column (placed by its width, and centering its children in it),
// and in a Column in a Row (as wide as its content there too).
TEST_F(LayoutTest, ANestedAlignedColumnAlignsInItsOwnWidth) {
    run(R"(
        n1 = Probe { w = 20, intrinsic = true } n2 = Probe { w = 40, intrinsic = true }
        c1 = Probe { w = 20, intrinsic = true } c2 = Probe { w = 40, intrinsic = true }
        after = Probe { w = 10, intrinsic = true }
        root = Column {
            Column { align = "center", Column { align = "center", n1, n2 } },
            Row { spacing = 0, Column { Column { align = "center", c1, c2 } }, after } })");
    const float x0 = ImGui::GetStyle().WindowPadding.x;
    m_h.renderFrame("root");
    renderWhileRequested("root");
    EXPECT_FLOAT_EQ(probe("n1").pos().x, x0 + (contentWidth() - 20.0f) * 0.5f);
    EXPECT_FLOAT_EQ(probe("n2").pos().x, x0 + (contentWidth() - 40.0f) * 0.5f);
    EXPECT_FLOAT_EQ(probe("c2").pos().x, x0);
    EXPECT_FLOAT_EQ(probe("c1").pos().x, x0 + 10.0f);
    EXPECT_FLOAT_EQ(probe("after").pos().x, x0 + 40.0f);
    EXPECT_TRUE(luaui::errors().empty());
}

// A bar chart: in a ScrollView, a Card holding a bottom-aligned, centered Row of bars, each a centered
// Column of a value, a bar (a Card whose height springs) and a label. The bars are as wide as their widest part and
// evenly spaced, and the layout settles in a frame or two (it used to change size for frames in a row and push the
// last bar far right).
TEST_F(LayoutTest, AChartOfAlignedColumnsInARowSettles) {
    run(R"(
        values = { 40, 90, 15, 60, 75, 30 }
        local bars = {}
        for i = 1, #values do
            _ENV["label" .. i] = Probe { w = 24, h = 14, intrinsic = true }
            bars[i] = Column { align = "center", spacing = 6,
                Text { text = function() return tostring(values[i]) end, style = "labelSmall" },
                Card { variant = "filled", width = 36, padding = 0, rounding = 8,
                       height = function() return math.max(4, values[i] * 2) end,
                       transition = { height = { stiffness = 220, damping = 0.75 } } },
                _ENV["label" .. i] }
        end
        root = ScrollView { Card {
            Row { spacing = 10, align = "end", justify = "center", table.unpack(bars) } } })");
    m_h.renderFrame("root");
    EXPECT_LE(renderWhileRequested("root"), 3);
    const auto label = [&](int i) { return probe("label" + std::to_string(i)).pos(); };
    for (int i = 2; i <= 6; ++i)
        EXPECT_FLOAT_EQ(label(i).x - label(i - 1).x, 36.0f + 10.0f) << i;
    // Centered in the window: as far from the left edge as the last bar is from the right one (within the card's
    // padding, the same on both sides).
    const float left = label(1).x - 6.0f, right = label(6).x + 30.0f;
    EXPECT_NEAR(left, 800.0f - right, 2.0f);
    // A value change springs the bar heights: the widths stay, and it settles again.
    run("values = { 10, 20, 30, 40, 50, 100 }");
    m_h.renderFrame("root");
    EXPECT_LE(renderWhileRequested("root", 200), 199);
    for (int i = 2; i <= 6; ++i)
        EXPECT_FLOAT_EQ(label(i).x - label(i - 1).x, 46.0f) << i;
    EXPECT_TRUE(luaui::errors().empty());
}

// A NavigationRail lays its header out in the rail's width: a centered header Column centers its children in the
// rail (it used to center them in the window, and widen the rail in a Row to the window's middle).
TEST_F(LayoutTest, ANavigationRailHeaderIsLaidOutInTheRailsWidth) {
    run(R"(
        h1 = Probe { w = 20, intrinsic = true } h2 = Probe { w = 40, intrinsic = true }
        g1 = Probe { w = 20, intrinsic = true } g2 = Probe { w = 40, intrinsic = true }
        after = Probe { w = 10, intrinsic = true }
        root = Column {
            Row { spacing = 0, align = "start",
                  NavigationRail { height = 300, header = Column { align = "center", h1, h2 },
                                   NavigationItem { "Home", icon = "home" } },
                  after },
            NavigationRail { height = 200, header = Column { align = "center", g1, g2 } } })");
    m_h.renderFrame("root");
    EXPECT_LE(renderWhileRequested("root"), 2);
    const float x0 = ImGui::GetStyle().WindowPadding.x;
    const float rail = 80.0f * dpiScale();
    for (const char* wide : {"h2", "g2"}) {
        EXPECT_FLOAT_EQ(probe(wide).pos().x, x0 + std::floor((rail - 40.0f) * 0.5f)) << wide;
    }
    EXPECT_FLOAT_EQ(probe("h1").pos().x, probe("h2").pos().x + 10.0f);
    EXPECT_FLOAT_EQ(probe("g1").pos().x, probe("g2").pos().x + 10.0f);
    EXPECT_FLOAT_EQ(probe("after").pos().x, x0 + rail);
    EXPECT_TRUE(luaui::errors().empty());
}

// A Text with a width and an `align` is a box of its own in a Row: as wide as its width, its text aligned in it.
TEST_F(LayoutTest, AnAlignedTextWithAWidthInARowTakesItsWidth) {
    run(R"(
        after = Probe { w = 10, intrinsic = true }
        root = Row { spacing = 0, Text { "Jan", width = 36, align = "center" }, after })");
    m_h.renderFrame("root");
    const float x0 = ImGui::GetStyle().WindowPadding.x;
    EXPECT_FLOAT_EQ(probe("after").pos().x, x0 + 36.0f);
    EXPECT_GT(secondsUntilFrame(), 0.0);
    EXPECT_TRUE(luaui::errors().empty());
}

// ------------------------------------------------------------------ cycles

namespace {

/// Whether a script error says the tree nested deeper than Renderer::maxDepth.
bool reportedTooDeep() {
    for (const std::string& e : luaui::errors())
        if (e.find("element tree nested deeper than") != std::string::npos) return true;
    return false;
}

} // namespace

// A tree that contains itself used to recurse until the native stack overflowed. The renderer stops at
// Renderer::maxDepth levels and reports it, for a cycle through containers, through Rows (which ask their children's
// fills and intrinsic sizes first), through Cards (child windows) and through inline containers (a Loader that shows
// its own ancestor, or itself).
TEST(RendererDepth, ACycleIsCutAndReported) {
    for (const char* code : {
             "a = Column {}; b = Column { a }; a[1] = b; root = Column { a }",
             "a = Row {}; b = Row { Text { 'x' }, a }; a[1] = b; root = a",
             "a = Card {}; b = Card { a }; a[1] = b; root = a",
             "root = Column { Text { 'x' }, Loader { item = function() return root end } }",
             "l = Loader { item = function() return l end }; root = Column { l }",
         }) {
        test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
        ASSERT_EQ(h.run(code), "") << code;
        h.renderFrames("root", 2);
        EXPECT_TRUE(reportedTooDeep()) << code;
    }
}

// A visual element cut at the limit still records a size, zero: a Row whose children are past it (it is at the limit
// itself, at one of these depths) aligns them by their expected sizes, which it used to wait for forever, asking for
// a frame on every frame. The frames stop at every depth around the limit.
TEST(RendererDepth, ARowWhoseChildrenArePastTheLimitSettles) {
    for (int depth = Renderer::maxDepth - 4; depth <= Renderer::maxDepth + 1; ++depth) {
        SCOPED_TRACE(depth);
        test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
        ASSERT_EQ(h.run("root = Row { Text { 'a' }, Text { 'b' } } for i = 1, " + std::to_string(depth) +
                        " do root = Column { root } end"),
                  "");
        h.renderFrame("root");
        int frames = 0;
        for (; frames < 20 && secondsUntilFrame() == 0.0; ++frames)
            h.renderFrame("root");
        EXPECT_LE(frames, 3);
        clearFrameRequests();
    }
}

// A deep tree that isn't a cycle renders whole, with no error. 120 levels: a debug build's levels take about 4 KiB of the
// native stack each, so 200 of them sat at the edge of a 1 MiB stack less the reserve, and the test failed on some runs.
TEST(RendererDepth, ADeepTreeBelowTheLimitRenders) {
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
    ASSERT_EQ(h.run(R"(
        root = Text { id = "leaf", "leaf" }
        for i = 1, 120 do root = (i % 2 == 0 and Column or Row) { root } end)"),
              "");
    h.renderFrames("root", 2);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    EXPECT_TRUE(h.syncElement("leaf") != nullptr);
}

namespace {

/// Calls fn() from deeper in the native stack, where at most `left` bytes of it remain (burnt in 16 KiB frames).
void withStackLeft(std::size_t left, const std::function<void()>& fn) {
    const std::optional<std::size_t> now = platform::stackRemaining();
    if (!now || *now <= left) {
        fn();
        return;
    }
    volatile char pad[16 * 1024];
    pad[0] = 1;
    pad[sizeof pad - 1] = 1;
    withStackLeft(left, fn);
    pad[0] = static_cast<char>(pad[0] + pad[sizeof pad - 1]); // used after the call: no tail call, no elided frame
}

} // namespace

TEST(RendererDepth, TheNativeStackIsMeasuredWhereTheCallerIs) {
    const std::optional<std::size_t> here = platform::stackRemaining();
    if (!here) GTEST_SKIP() << "the stack bounds aren't known on this platform";
    std::optional<std::size_t> deeper;
    withStackLeft(*here - 64 * 1024, [&] { deeper = platform::stackRemaining(); });
    ASSERT_TRUE(deeper.has_value());
    EXPECT_LE(*deeper, *here - 64 * 1024);
    EXPECT_GT(*deeper, std::size_t{0});
}

// A tree that fits maxDepth but not the stack the thread has left is cut where the stack runs low, and reported,
// instead of overflowing it (sanitized builds make every level several times larger; a host may render on a thread
// with a small stack).
TEST(RendererDepth, ATreeDeeperThanTheStackHoldsIsCutAndReported) {
    if (!platform::stackRemaining()) GTEST_SKIP() << "the stack bounds aren't known on this platform";
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
    ASSERT_EQ(h.run(R"(
        root = Text { id = "leaf", "leaf" }
        for i = 1, 120 do root = (i % 2 == 0 and Column or Row) { root } end)"),
              "");
    h.renderFrame("root"); // the window exists, the Lua state is warm
    luaui::clearErrors();
    withStackLeft(Renderer::stackReserve + 64 * 1024, [&] { h.renderFrame("root"); });
    bool cut = false;
    for (const std::string& e : luaui::errors())
        cut = cut || e.find("element tree nested deeper than the native stack holds") != std::string::npos;
    EXPECT_TRUE(cut);
    EXPECT_TRUE(reportedTooDeep());
    luaui::clearErrors();
    h.renderFrame("root"); // with the whole stack again, it renders whole
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// A Row's children keep the bottom of the box the Row is in (layout::boxTo): a fill height in a Row, at any depth,
// ends at a Column's bottom padding, not at the window's bottom edge (a grid and a details pane beside it ran 16dp
// past the window, which then scrolled by that much). The library's harness, so the ApplicationWindow is the window.
TEST(RowFillHeight, EndsAtTheEnclosingColumnsBottomPadding) {
    const std::string list =
        "ListView { id = 'fill', height = 'fill', model = 3, delegate = function() return Text { 'x' } end }";
    for (const std::string& content : std::vector<std::string>{
             "Column { height = 'fill', paddingBottom = 16, " + list + " }",                      // no Row: as before
             "Column { height = 'fill', paddingBottom = 16, Row { " + list + " } }",              // in a Row
             "Column { height = 'fill', paddingBottom = 16, Row { height = 'fill', " + list + " } }", // a filling Row
             "Column { height = 'fill', paddingBottom = 16, Row { align = 'start', Column { width = 200, "
             "Loader { item = function() return l end } }, Card { width = 100, height = 'fill' } } }", // a list beside a pane
         }) {
        imlui::testing::HeadlessFrame h{{.width = 400.0f, .height = 300.0f, .builtins = true, .rootWindow = false}};
        // The Loader's case builds the list apart (its item); the others inline.
        const std::string loaded = content.find("Loader") != std::string::npos ? "l = " + list + "; " : "";
        ASSERT_EQ(h.run(loaded + "root = ApplicationWindow { padding = 0, scrollable = false, " + content + " }"), "")
            << content;
        h.renderFrames("root", 4);
        EXPECT_EQ(h.run("local r = rectOf('fill'); assert(r, 'not on screen'); "
                        "assert(r.y + r.height == 284, 'ends at ' .. (r.y + r.height))"),
                  "")
            << content;
        EXPECT_TRUE(luaui::errors().empty()) << content << ": " << luaui::errors().front();
    }
}
