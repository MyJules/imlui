// The cell fonts and the cell renderer: what a frame's text and shapes become in the grid.
#include <gtest/gtest.h>

import std;
import imgui;
import imlui.color;
import imlui.draw.primitives;
import imlui.testing.headless_frame;
import imlui.theme.font_library;
import imlui.theme.icons;
import imlui.theme.typography;
import imlui.features.tui.cell_font;
import imlui.features.tui.cell_renderer;
import imlui.features.tui.cells;

namespace terminal = imlui::terminal;

namespace {

using terminal::Cell;
using terminal::Grid;
using terminal::Rgb;

constexpr int columns = 40;
constexpr int rows = 12;
constexpr ImU32 white = 0xFFFFFFFFu;
constexpr ImU32 red = 0xFF0000FFu; ///< ABGR

/// A frame with what a test draws on top of an empty app, in cells.
class TerminalCells : public testing::Test {
protected:
    TerminalCells() : m_frame{options(this)} { terminal::useCellFonts(); }

    /// The cells of a frame in which `draw` draws, after `script`'s root.
    const Grid& show(std::function<void(ImDrawList*)> draw, int frames = 1) {
        m_draw = std::move(draw);
        if (!m_started) EXPECT_EQ(m_frame.run("root = ApplicationWindow {}"), "");
        m_started = true;
        m_frame.renderFrames("root", frames);
        terminal::drawCells(*ImGui::GetDrawData(), m_grid);
        return m_grid;
    }
    const Grid& showApp(std::string_view script, int frames = 5) {
        EXPECT_EQ(m_frame.run(script), "");
        m_started = true;
        return show({}, frames);
    }

    /// Row `y` as text.
    [[nodiscard]] std::string row(int y) const {
        const std::string all = m_grid.text();
        auto lines = std::views::split(all, '\n');
        const auto line = std::ranges::next(lines.begin(), y);
        return {(*line).begin(), (*line).end()};
    }
    /// Where `text` starts in the grid.
    [[nodiscard]] std::optional<std::pair<int, int>> find(std::string_view text) const {
        for (int y = 0; y < rows; ++y)
            if (const std::size_t x = row(y).find(text); x != std::string::npos)
                return std::pair{static_cast<int>(x), y};
        return std::nullopt;
    }

    static void text(ImDrawList* dl, float x, float y, std::string_view s, ImU32 color = white, float size = 16.0f) {
        dl->AddText(imlui::regularFace(), size, {x, y}, color, s.data(), s.data() + s.size());
    }

    imlui::testing::HeadlessFrame m_frame;
    Grid m_grid{columns, rows};

private:
    static imlui::testing::HeadlessFrame::Options options(TerminalCells* self) {
        imlui::testing::HeadlessFrame::Options o;
        o.width = columns * terminal::cellWidth;
        o.height = rows * terminal::cellHeight;
        o.builtins = true;
        o.rootWindow = false;
        o.textureBackend = true;
        o.afterTree = [self, o] {
            if (!self->m_draw) return;
            ImDrawList* dl = ImGui::GetForegroundDrawList();
            dl->AddRectFilled({0, 0}, {o.width, o.height}, 0xFF000000u); // over the app
            self->m_draw(dl);
        };
        return o;
    }

    std::function<void(ImDrawList*)> m_draw;
    bool m_started = false;
};

TEST_F(TerminalCells, TextMeasuresWholeCellsAtEverySize) {
    show([](ImDrawList*) {
        for (const float size : {8.0f, 11.0f, 14.0f, 16.0f, 22.0f, 24.0f, 57.0f, 130.0f, 200.0f})
            for (ImFont* font : {imlui::regularFace(), imlui::mediumFace(), imlui::iconPackFont("material")}) {
                const auto width = [&](const char* s) { return font->CalcTextSizeA(size, 1e9f, 0.0f, s).x; };
                EXPECT_EQ(width("Hello, world"), 12 * 8.0f) << size;
                EXPECT_EQ(width("iiWW"), 4 * 8.0f) << size;
                EXPECT_EQ(width("日本"), 4 * 8.0f) << size;
                EXPECT_EQ(width("é…"), 2 * 8.0f) << size;
                EXPECT_EQ(width("\t"), 4 * 8.0f) << size;
                EXPECT_EQ(width(""), 8.0f) << size;
            }
        for (int i = 0; i < static_cast<int>(imlui::TextStyle::Count); ++i)
            EXPECT_EQ(imlui::draw::measure(static_cast<imlui::TextStyle>(i), "Width 10").x, 8 * 8.0f) << i;
    });
}

TEST_F(TerminalCells, FacesAddedLaterAreInCellsToo) {
    show([](ImDrawList*) {});
    // A face the atlas didn't have (a new fallback list makes another font of the same file).
    imlui::FontSet later;
    later.regular = "imlui:/fonts/Roboto-Medium.ttf";
    later.fallback = {"imlui:/fonts/Roboto-Regular.ttf"};
    ImFont* before = imlui::regularFace();
    EXPECT_TRUE(imlui::loadFontSet(later).empty());
    imlui::useFontSet(later);
    ASSERT_NE(imlui::regularFace(), before);
    show([](ImDrawList*) { EXPECT_EQ(imlui::regularFace()->CalcTextSizeA(16.0f, 1e9f, 0.0f, "abc").x, 3 * 8.0f); });
}

TEST_F(TerminalCells, KnowsHowWideCharactersAre) {
    for (const char32_t c : U"aé─│✓►•…▏█�")
        if (c) EXPECT_EQ(terminal::cellsOf(c), 1) << static_cast<int>(c);
    for (const char32_t c : std::u32string_view{U"日本語한ｱ😀ＡあⅫ"})
        EXPECT_EQ(terminal::cellsOf(c), c == U'ｱ' || c == U'Ⅻ' ? 1 : 2) << static_cast<int>(c);
    for (const char32_t c : {U'́', U'‍', U'️', U'\n', U'\u007F'})
        EXPECT_EQ(terminal::cellsOf(c), 0);
}

TEST_F(TerminalCells, EveryIconIsOneCell) {
    EXPECT_EQ(terminal::shownAs(U'a'), U'a');
    EXPECT_EQ(terminal::shownAs(U''), U'×');
    EXPECT_EQ(terminal::shownAs(U'' + 0x10), U'•');
    for (char32_t c = 0xE000; c <= 0xF8FF; ++c)
        EXPECT_EQ(terminal::cellsOf(terminal::shownAs(c)), 1) << static_cast<int>(c);
}

TEST_F(TerminalCells, TextLandsInItsCells) {
    show([](ImDrawList* dl) {
        text(dl, 16, 32, "Hello", red);
        dl->AddText(imlui::mediumFace(), 16.0f, {0, 64}, white, "Bold");
        text(dl, 20, 96, "between cells"); // centered on half a cell
        text(dl, 0, 128, "size 24", white, 24.0f);
    });
    EXPECT_EQ(row(2), "  Hello");
    EXPECT_EQ(m_grid.at(2, 2), (Cell{.ch = U'H', .fg = {255, 0, 0}}));
    EXPECT_EQ(row(4), "Bold");
    EXPECT_TRUE(m_grid.at(0, 4).bold);
    EXPECT_FALSE(m_grid.at(2, 2).bold);
    EXPECT_EQ(row(6), "   between cells");
    EXPECT_EQ(row(8), "size 24");
}

// The renderer keeps its map of the atlas's glyphs between frames: a character first drawn on a later frame (baked
// then), and a size first drawn then (another baked font), land in their cells too.
TEST_F(TerminalCells, CharactersFirstDrawnOnALaterFrameLandInTheirCells) {
    show([](ImDrawList* dl) { text(dl, 0, 0, "Hello"); });
    EXPECT_EQ(row(0), "Hello");
    show([](ImDrawList* dl) {
        text(dl, 0, 0, "Hello");
        text(dl, 0, 32, "QXZ jqvk");
        text(dl, 0, 64, "Wavy", white, 24.0f);
    });
    EXPECT_EQ(row(0), "Hello");
    EXPECT_EQ(row(2), "QXZ jqvk");
    EXPECT_EQ(row(4), "Wavy");
    show([](ImDrawList* dl) { text(dl, 0, 0, "Hello"); }); // the same glyphs again: drawn from the map kept
    EXPECT_EQ(row(0), "Hello");
    EXPECT_EQ(row(2), "");
}

TEST_F(TerminalCells, WideCharactersTakeTwoCells) {
    show([](ImDrawList* dl) {
        text(dl, 0, 0, "日本x");
        text(dl, 0, 16, "日本x");
        text(dl, 8, 16, "a"); // over the right half of the first
        text(dl, 0, 32, "日本x");
        text(dl, 16, 32, "b"); // over the left half of the second
    });
    EXPECT_EQ(row(0), "日本x");
    EXPECT_EQ(m_grid.at(0, 0).ch, U'日');
    EXPECT_EQ(m_grid.at(1, 0).ch, 0u);
    EXPECT_EQ(m_grid.at(4, 0).ch, U'x');
    EXPECT_EQ(row(1), " a本x");
    EXPECT_EQ(row(2), "日b x");
}

TEST_F(TerminalCells, ClipsByCellCenters) {
    show([](ImDrawList* dl) {
        dl->PushClipRect({11, 0}, {45, 40});
        text(dl, 0, 0, "0123456789");
        dl->AddRectFilled({0, 16}, {320, 192}, red);
        dl->PopClipRect();
        // Cut on the CPU, as ImGui's own text in a small frame is.
        const ImVec4 fine{11, 64, 45, 80};
        dl->AddText(imlui::regularFace(), 16.0f, {0, 64}, white, "0123456789", nullptr, 0.0f, &fine);
        dl->PushClipRect({0, 80}, {24, 96});
        text(dl, 0, 80, "a日本"); // the second would stick out
        dl->PopClipRect();
    });
    EXPECT_EQ(row(0), " 12345"); // 1: centered at 12, 5: at 44
    EXPECT_EQ(m_grid.at(1, 1).bg, (Rgb{255, 0, 0}));
    EXPECT_EQ(m_grid.at(5, 1).bg, (Rgb{255, 0, 0})) << "its center is at 40";
    EXPECT_EQ(m_grid.at(0, 1).bg, Rgb{});
    EXPECT_EQ(m_grid.at(6, 1).bg, Rgb{});
    EXPECT_EQ(m_grid.at(1, 3).bg, Rgb{});
    EXPECT_EQ(row(4), " 12345");
    EXPECT_EQ(row(5), "a日");
}

TEST_F(TerminalCells, AnOpaqueFillErases) {
    show([](ImDrawList* dl) {
        text(dl, 0, 0, "abcdef");
        dl->AddRectFilled({8, 0}, {24, 16}, red);
        text(dl, 0, 16, "日本語");
        dl->AddRectFilled({8, 16}, {32, 32}, red); // the halves of two
        imlui::draw::fillRoundRect(dl, {0, 64}, {160, 128}, 12.0f, imlui::Color{1, 0, 0, 1});
        text(dl, 16, 80, "on it");
    });
    EXPECT_EQ(row(0), "a  def");
    EXPECT_EQ(m_grid.at(0, 0).bg, Rgb{});
    EXPECT_EQ(m_grid.at(1, 0).bg, (Rgb{255, 0, 0}));
    EXPECT_EQ(m_grid.at(3, 0).bg, Rgb{});
    EXPECT_EQ(row(1), "    語");
    for (int x = 1; x < 19; ++x)
        for (int y = 4; y < 8; ++y)
            EXPECT_EQ(m_grid.at(x, y).bg, (Rgb{255, 0, 0})) << x << ", " << y;
    EXPECT_EQ(m_grid.at(20, 5).bg, Rgb{});
    EXPECT_EQ(row(5), "  on it");
}

TEST_F(TerminalCells, AScrimDimsTheTextUnderIt) {
    show([](ImDrawList* dl) {
        dl->AddRectFilled({0, 0}, {320, 192}, 0xFF646464u);
        text(dl, 0, 0, "dim");
        dl->AddRectFilled({0, 0}, {320, 192}, 0x80000000u);
    });
    EXPECT_EQ(row(0), "dim");
    const int half = 255 - 128;
    for (int y = 0; y < rows; ++y)
        for (int x = 0; x < columns; ++x) // once everywhere, also on the rect's diagonal
            EXPECT_NEAR(m_grid.at(x, y).bg.r, 100 * half / 255, 1) << x << ", " << y;
    EXPECT_NEAR(m_grid.at(0, 0).fg.r, half, 1);
}

TEST_F(TerminalCells, TranslucentTextBlendsOverItsCell) {
    show([](ImDrawList* dl) {
        dl->AddRectFilled({0, 0}, {16, 16}, red);
        text(dl, 0, 0, "t", 0x80FFFFFFu);
    });
    EXPECT_NEAR(m_grid.at(0, 0).fg.g, 128, 1);
    EXPECT_EQ(m_grid.at(0, 0).fg.r, 255);
}

TEST_F(TerminalCells, ThinStrokesDontShow) {
    show([](ImDrawList* dl) {
        text(dl, 0, 0, "under");
        dl->AddLine({0, 8}, {320, 8}, red, 1.0f); // through the centers of a row
        dl->AddLine({12, 0}, {12, 192}, red, 2.0f);
        dl->AddRectFilled({0, 23}, {320, 25}, red);
        imlui::draw::strokeRoundRect(dl, {4, 40}, {108, 152}, 6.0f, imlui::Color{1, 0, 0, 1}, 1.0f);
        imlui::draw::strokeRoundRect(dl, {3, 39}, {109, 153}, 0.0f, imlui::Color{1, 0, 0, 1}, 2.0f);
        imlui::draw::strokeCircle(dl, {268, 72}, 30.0f, imlui::Color{1, 0, 0, 1}, 3.0f);
        imlui::draw::fillCircle(dl, {268, 72}, 4.0f, imlui::Color{1, 0, 0, 1}); // small, but no stroke
    });
    EXPECT_EQ(row(0), "under");
    for (int y = 0; y < rows; ++y)
        for (int x = 0; x < columns; ++x)
            EXPECT_EQ(m_grid.at(x, y).bg, (x == 33 && y == 4 ? Rgb{255, 0, 0} : Rgb{})) << x << ", " << y;
}

TEST_F(TerminalCells, TheFieldsCaretIsTheCursor) {
    showApp(R"(root = ApplicationWindow { Column { padding = 16,
        TextField { id = "field", label = "Name", width = 200 }, Text { text = "below" } } })");
    EXPECT_FALSE(m_grid.cursor.has_value());
    const auto label = find("Name");
    ASSERT_TRUE(label.has_value()) << m_grid.text();
    m_frame.click("root", (static_cast<float>(label->first) + 2.0f) * terminal::cellWidth,
                  (static_cast<float>(label->second) + 0.5f) * terminal::cellHeight);
    ImGui::GetIO().AddInputCharactersUTF8("abc");
    for (int i = 0; i < 40; ++i) { // the caret blinks: the cursor stays, and the text whole
        show({}, 1);
        if (i < 5) continue;
        const auto at = find("abc");
        ASSERT_TRUE(at.has_value()) << m_grid.text();
        ASSERT_TRUE(m_grid.cursor.has_value());
        EXPECT_EQ(*m_grid.cursor, (std::pair{at->first + 3, at->second})) << m_grid.text();
    }
}

} // namespace
