// What a Grid cell draws at its edges shows in every column and row. An outlined field, card or button in the first or
// last column, or the last row, draws the pixels the same one draws in a middle cell: its outline's outer pixels, and
// with the cell spacing what reaches past its rect (a focus ring, an outlined field's notch) too. Without spacing, and
// flush against a ScrollView's edges, what is inside its rect shows whole. Each tree is rendered headless and drawn on
// the CPU as a GPU backend draws it (imlui.testing.rasterizer: the scissor rounded as imgui_impl_opengl3 and
// imgui_impl_sdlgpu3 round it), so a clip rect that cuts an edge shows as missing pixels.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.test.last_item_probe;
import imlui.testing.headless_frame;
import imlui.testing.rasterizer;
import imlui.theme.theme;

using namespace imlui;
namespace harness = imlui::testing;

namespace {

constexpr int columns = 3;
constexpr float spacing = 16.0f; // dp: half of it on each side of a cell is room an edge may draw into
constexpr float cellWidth = 232.0f;
constexpr int margin = 6;  ///< how far past an element's rect its pixels are compared (a focus ring, an outline)
constexpr int settle = 20; ///< frames for a change to settle (the fades)

/// The elements compared, by design: `%` is where the cell's id goes (a `focus()` target needs one).
struct Case {
    const char* name;
    const char* element;
    bool shadow = false; ///< draws a shadow past its rect: without spacing, it falls into a diagonal neighbour's
};

constexpr std::array materialCases{
    Case{"outlined field at rest", R"(TextField { id = "%", variant = "outlined", label = "Label" })"},
    Case{"outlined field, floating label",
         R"(TextField { id = "%", variant = "outlined", label = "Label", text = "x" })"},
    Case{"outlined field, no label", R"(TextField { id = "%", variant = "outlined", text = "x" })"},
    Case{"outlined field, trailing icon",
         R"(TextField { id = "%", variant = "outlined", label = "Label", text = "x", trailingIcon = "close" })"},
    Case{"outlined field, error, icon, supporting text",
         R"(TextField { id = "%", variant = "outlined", label = "Label", text = "x", error = true, icon = "mail",
                        supportingText = "Supporting" })"},
    Case{"filled field", R"(TextField { id = "%", label = "Label", text = "x" })"},
    Case{"outlined text area", R"(TextArea { id = "%", variant = "outlined", label = "Label", text = "x" })"},
    Case{"outlined combo box", R"(ComboBox { id = "%", variant = "outlined", label = "Label", options = { "a", "b" },
                                             value = "a", width = "fill" })"},
    Case{"outlined spin box", R"(SpinBox { id = "%", variant = "outlined", label = "Label", width = "fill" })"},
    Case{"color picker", R"(ColorPicker { id = "%", label = "Label", color = "#336699", width = "fill" })"},
    Case{"outlined date field",
         R"(DatePicker { id = "%", variant = "outlined", label = "Label", date = "2026-01-15", width = "fill" })"},
    Case{"outlined card", R"(Card { id = "%", variant = "outlined", Text { "Card" } })"},
    Case{"outlined button", R"(Button { "Button", id = "%", variant = "outlined", width = "fill" })"},
    // A field under the button that clips what it draws (its notch): its column draws more than one command, so ImGui
    // doesn't merge them into one clipped to the view (TableMergeDrawChannels), and the column's own clip rect is
    // what would cut the button's focus ring.
    Case{"button over a field", R"(Column { Button { "Button", id = "%", variant = "outlined", width = "fill" },
                                            TextField { variant = "outlined", label = "Label", text = "x" } })"},
};

constexpr std::array fluentCases{
    Case{"field", R"(TextField { id = "%", label = "Label", text = "x" })"},
    Case{"field, trailing icon", R"(TextField { id = "%", text = "x", trailingIcon = "close" })"},
    Case{"text area", R"(TextArea { id = "%", label = "Label", text = "x" })"},
    Case{"combo box", R"(ComboBox { id = "%", label = "Label", options = { "a", "b" }, value = "a", width = "fill" })"},
    Case{"spin box", R"(SpinBox { id = "%", label = "Label", width = "fill" })"},
    Case{"color picker", R"(ColorPicker { id = "%", label = "Label", color = "#336699", width = "fill" })"},
    Case{"date field", R"(DatePicker { id = "%", label = "Label", date = "2026-01-15", width = "fill" })"},
    Case{"card", R"(Card { id = "%", Text { "Card" } })", true},
    Case{"outline button", R"(Button { "Button", id = "%", variant = "outlined", width = "fill" })"},
    Case{"button over a field", R"(Column { Button { "Button", id = "%", width = "fill" }, TextArea { text = "x" } })"},
};

/// A pixel rect.
struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
};

/// The pixels of `a` and `b` that differ by more than 2/255 in a channel: how many, and the first; "" when none do.
std::string differences(const harness::RasterImage& a, const harness::RasterImage& b) {
    if (a.width != b.width || a.height != b.height)
        return std::format("sizes differ: {}x{} and {}x{}", a.width, a.height, b.width, b.height);
    int count = 0, firstX = -1, firstY = -1;
    for (int y = 0; y < a.height; ++y)
        for (int x = 0; x < a.width; ++x) {
            const auto at = static_cast<std::size_t>((y * a.width + x) * 4);
            for (std::size_t c = 0; c < 3; ++c)
                if (std::abs(int{a.rgba[at + c]} - int{b.rgba[at + c]}) > 2) {
                    if (count++ == 0) firstX = x, firstY = y;
                    break;
                }
        }
    return count == 0 ? std::string{}
                      : std::format("{} pixels of {}x{} differ, the first at ({}, {})", count, a.width, a.height,
                                    firstX, firstY);
}

/// What the visible cells drew, by cell: unfocused, and each with its element keyboard-focused.
struct Shots {
    std::map<int, harness::RasterImage> rest, focused;
};

/// Every cell.
bool all(int) { return true; }
/// A checkerboard's cells: no two visible ones side by side or one above the other, so with no spacing none draws
/// into another's rect (a floating label on the top edge).
bool checkerboard(int i) { return (i / columns + i % columns) % 2 == 0; }
/// The middle cell of the first row.
bool middle(int i) { return i == columns / 2; }

class GridCellEdgesTest : public ::testing::TestWithParam<const char*> {
protected:
    GridCellEdgesTest() {
        m_h.registerType<test::LastItemProbe>("Probe");
        run(std::format(R"(theme {{ design = "{}", dark = false }})", GetParam()));
    }
    ~GridCellEdgesTest() override {
        setTheme(Theme{});
        applyPendingTheme();
    }

    void run(const std::string& code) { ASSERT_EQ(m_h.run(code), "") << code; }

    /// `element` in the cells of a Grid of `rows` rows (columns `cellWidth` wide, `gap` dp apart), the Grid in `around`
    /// (`%` where it goes). Only the cells `shown` says are visible; the others keep their (empty) place.
    void show(std::string_view element, std::string_view around, float gap, int rows, bool (*shown)(int)) {
        ++m_tree; // new ids: the last tree's elements may not be collected yet
        m_cells = columns * rows;
        std::string grid = std::format("Grid {{ columns = {}, spacing = {}, width = {}", columns, gap,
                                       static_cast<float>(columns) * cellWidth + static_cast<float>(columns - 1) * gap);
        for (int i = 0; i < m_cells; ++i) {
            std::string el{element};
            el.replace(el.find('%'), 1, std::format("c{}_{}", m_tree, i));
            grid += std::format(", Probe {{ id = \"p{}_{}\", visible = {}, {} }}", m_tree, i, shown(i), el);
        }
        grid += " }";
        std::string tree{around};
        tree.replace(tree.find('%'), 1, grid);
        run("root = " + tree);
        m_h.renderFrames("root", 2 * settle); // the theme, the fonts, the fades
    }

    /// The visible cells' pixels (their elements' rects, `by` pixels larger), as drawn, and with each element focused
    /// in turn (as by Tab: element:focus()).
    Shots shoot(int by, bool (*shown)(int)) {
        Shots s;
        const harness::RasterImage image = capture();
        for (int i = 0; i < m_cells; ++i)
            if (shown(i)) s.rest[i] = crop(image, rectOf(i, by));
        for (int i = 0; i < m_cells; ++i) {
            if (!shown(i)) continue;
            run(std::format("c{}_{}:focus()", m_tree, i));
            m_h.renderFrames("root", settle);
            s.focused[i] = crop(capture(), rectOf(i, by));
        }
        return s;
    }

    /// The pixels of `element` in the middle cell of a spaced Grid: what it is to draw in any cell (its rect, `by`
    /// pixels larger).
    Shots reference(std::string_view element, int by) {
        show(element, "Column { padding = 24, %, Text { \"after\" } }", spacing, 1, middle);
        return shoot(by, middle);
    }

    /// Expects each cell's pixels in `s` to be cell `refCell`'s in `ref`.
    static void expectSame(std::string_view what, const Shots& s, const Shots& ref, int refCell) {
        for (const auto& [i, image] : s.rest)
            EXPECT_EQ(differences(image, ref.rest.at(refCell)), "")
                << what << ": row " << i / columns << ", column " << i % columns;
        for (const auto& [i, image] : s.focused)
            EXPECT_EQ(differences(image, ref.focused.at(refCell)), "")
                << what << ", focused: row " << i / columns << ", column " << i % columns;
    }

    static void expectNoErrors(std::string_view what) {
        for (const std::string& e : luaui::errors())
            ADD_FAILURE() << what << ": " << e;
        luaui::clearErrors();
    }

    [[nodiscard]] std::span<const Case> cases() const {
        return std::string_view{GetParam()} == "material" ? std::span<const Case>{materialCases}
                                                          : std::span<const Case>{fluentCases};
    }

private:
    /// Renders a frame and draws it.
    harness::RasterImage capture() {
        m_capture = true;
        m_h.renderFrame("root");
        m_capture = false;
        return m_image;
    }

    /// Cell `i`'s element's rect, `by` pixels larger on each side.
    Rect rectOf(int i, int by) {
        const test::LastItemProbe* p = m_h.instance<test::LastItemProbe>(std::format("p{}_{}", m_tree, i));
        EXPECT_NE(p, nullptr);
        if (!p) return {};
        const int x = static_cast<int>(std::floor(p->min().x)), y = static_cast<int>(std::floor(p->min().y));
        const int r = static_cast<int>(std::ceil(p->max().x)), b = static_cast<int>(std::ceil(p->max().y));
        return {x - by, y - by, r - x + 2 * by, b - y + 2 * by};
    }

    static harness::RasterImage crop(const harness::RasterImage& image, Rect r) {
        return harness::cropImage(image, r.x, r.y, r.w, r.h);
    }

    int m_tree = 0;  ///< the trees show() made
    int m_cells = 0; ///< the last one's cells
    bool m_capture = false;
    harness::RasterImage m_image;
    harness::HeadlessFrame m_h{harness::HeadlessFrame::Options{
        .width = 820.0f,
        .height = 760.0f,
        .builtins = true,
        .afterRender =
            [this] {
                if (m_capture) m_image = harness::rasterize(*ImGui::GetDrawData(), m_h.textures());
            },
    }};
};

INSTANTIATE_TEST_SUITE_P(Designs, GridCellEdgesTest, ::testing::Values("material", "fluent"),
                         [](const auto& design) { return std::string{design.param}; });

} // namespace

// In a page, two rows of cells 16dp apart: each cell draws what the middle one of the first row draws, its outline's
// outer pixels and what reaches past its rect (a focus ring, a notched outline's ends) included.
TEST_P(GridCellEdgesTest, TheOuterCellsDrawWhatAMiddleOneDraws) {
    for (const Case& c : cases()) {
        show(c.element, "Column { padding = 24, %, Text { \"after\" } }", spacing, 2, all);
        const Shots s = shoot(margin, all);
        expectSame(c.name, s, s, columns / 2);
        expectNoErrors(c.name);
    }
}

// The cells side by side with no spacing: each one's rect shows whole, at the Grid's edges too. (Not a card with a
// shadow, which with no spacing falls on the corners of the cards diagonally below it.)
TEST_P(GridCellEdgesTest, WithoutSpacingTheOuterCellsKeepTheirEdges) {
    for (const Case& c : cases()) {
        if (c.shadow) continue;
        const Shots ref = reference(c.element, 0);
        show(c.element, "Column { padding = 24, %, Text { \"after\" } }", 0.0f, 3, checkerboard);
        expectSame(c.name, shoot(0, checkerboard), ref, columns / 2);
        expectNoErrors(c.name);
    }
}

// A Grid flush against a ScrollView's edges (its padding 0): each cell's rect shows whole, its outline's outer pixels
// included; what reaches past it there is the view's to clip.
TEST_P(GridCellEdgesTest, FlushAgainstAScrollViewTheOuterCellsKeepTheirEdges) {
    for (const Case& c : cases()) {
        const Shots ref = reference(c.element, 0);
        show(c.element,
             std::format("Column {{ padding = 24, ScrollView {{ padding = 0, width = {}, height = 600, % }} }}",
                         static_cast<float>(columns) * cellWidth + static_cast<float>(columns - 1) * spacing),
             spacing, 3, checkerboard);
        expectSame(c.name, shoot(0, checkerboard), ref, columns / 2);
        expectNoErrors(c.name);
    }
}

// The cause underneath: a clip rect from 10.5 to 20 (and 12.25 to 30) shows the pixels 10 to 19 (and 12 to 29), as
// the Direct3D backends draw it, also where the scissor is sized from the rect's size (OpenGL, SDL GPU, Vulkan; the
// rasterizer draws it as OpenGL does), which before imgui::alignClipRects ended at 18 (and, OpenGL counting from the
// bottom, began at 13).
TEST(ClipRectEdgesTest, AClipRectStartingAtAFractionOfAPixelKeepsItsLastPixels) {
    harness::RasterImage image;
    harness::HeadlessFrame h{harness::HeadlessFrame::Options{
        .width = 64.0f,
        .height = 64.0f,
        .builtins = true,
        .afterTree =
            [] {
                ImDrawList* dl = ImGui::GetForegroundDrawList();
                dl->PushClipRect({10.5f, 12.25f}, {20.0f, 30.0f});
                dl->AddRectFilled({0.0f, 0.0f}, {64.0f, 64.0f}, 0xffffffffu);
                dl->PopClipRect();
            },
        .afterRender = [&image] { image = harness::rasterize(*ImGui::GetDrawData()); },
    }};
    ASSERT_EQ(h.run("root = Column {}"), "");
    h.renderFrame("root");
    const auto white = [&image](int x, int y) {
        return image.rgba[static_cast<std::size_t>((y * image.width + x) * 4)] == 255;
    };
    EXPECT_TRUE(white(10, 20));
    EXPECT_TRUE(white(19, 20)) << "the last column";
    EXPECT_FALSE(white(20, 20));
    EXPECT_FALSE(white(9, 20));
    EXPECT_TRUE(white(15, 12));
    EXPECT_TRUE(white(15, 29)) << "the last row";
    EXPECT_FALSE(white(15, 30));
    EXPECT_FALSE(white(15, 11));
}
