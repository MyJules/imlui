// Tests for imlui.draw.dots: lines in a terminal's cells as braille dots (docs/terminal.md, "Charts and canvas lines").
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.draw.dots;

using imlui::draw::brailleBit;
using imlui::draw::brailleOf;
using imlui::draw::DotGrid;

namespace {

constexpr ImU32 red = 0xFF0000FFu, blue = 0xFFFF0000u;

/// A grid over `columns` x `rows` cells from the corner of the display.
DotGrid gridOf(int columns, int rows) {
    DotGrid g;
    g.begin({0.0f, 0.0f}, {0.0f, 0.0f}, {static_cast<float>(columns) * 8.0f, static_cast<float>(rows) * 16.0f});
    return g;
}

/// The grid's cells as braille, a line per row, trailing spaces dropped.
std::string picture(const DotGrid& g, int columns, int rows) {
    std::string out;
    for (int row = 0; row < rows; ++row) {
        std::string line;
        for (int column = 0; column < columns; ++column) {
            const std::uint8_t bits = g.bitsAt(column, row);
            if (bits == 0) {
                line += ' ';
                continue;
            }
            const char32_t c = brailleOf(bits);
            line += static_cast<char>(0xE0 | (c >> 12));
            line += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            line += static_cast<char>(0x80 | (c & 0x3F));
        }
        line.erase(line.find_last_not_of(' ') + 1);
        out += line + "\n";
    }
    return out;
}

bool on(const DotGrid& g, int x, int y) { return (g.bitsAt(x / 2, y / 4) & brailleBit(x % 2, y % 4)) != 0; }

} // namespace

TEST(Dots, BrailleBitsAreTheUnicodeDotNumbers) {
    EXPECT_EQ(brailleOf(brailleBit(0, 0)), U'⠁'); // dot 1
    EXPECT_EQ(brailleOf(brailleBit(0, 2)), U'⠄'); // dot 3
    EXPECT_EQ(brailleOf(brailleBit(1, 0)), U'⠈'); // dot 4
    EXPECT_EQ(brailleOf(brailleBit(0, 3)), U'⡀'); // dot 7
    EXPECT_EQ(brailleOf(brailleBit(1, 3)), U'⢀'); // dot 8
    EXPECT_EQ(brailleOf(0xFF), U'⣿');
}

// A pixel's dot: 4 x 4 pixels each, a line through the middle of the pixels at its ends.
TEST(Dots, AHorizontalAndAVerticalLine) {
    DotGrid g = gridOf(4, 2);
    g.line({0.5f, 4.5f}, {31.5f, 4.5f}, red);
    g.line({0.5f, 16.5f}, {0.5f, 31.5f}, red);
    EXPECT_EQ(picture(g, 4, 2), "⠒⠒⠒⠒\n⡇\n");
}

TEST(Dots, ADiagonalLine) {
    DotGrid g = gridOf(4, 2);
    g.moveTo(0, 0, red);
    g.lineTo(7, 7, red);
    EXPECT_EQ(picture(g, 4, 2), "⠑⢄\n  ⠑⢄\n");
}

// One dot in every row of a steep line, and in every column of a flat one: no gaps.
TEST(Dots, SteepAndFlatLinesHaveNoGaps) {
    DotGrid g = gridOf(10, 4);
    g.moveTo(0, 0, red);
    g.lineTo(3, 15, red);
    for (int y = 0; y < 16; ++y) {
        int count = 0;
        for (int x = 0; x < 20; ++x)
            count += on(g, x, y) ? 1 : 0;
        EXPECT_EQ(count, 1) << "row " << y;
    }
    DotGrid flat = gridOf(10, 4);
    flat.moveTo(0, 0, red);
    flat.lineTo(19, 2, red);
    for (int x = 0; x < 20; ++x) {
        int count = 0;
        for (int y = 0; y < 16; ++y)
            count += on(flat, x, y) ? 1 : 0;
        EXPECT_EQ(count, 1) << "column " << x;
    }
}

// A curve's points join smoothly: each dot of a circle has two neighbours on it, no more (no doubled dot at a step);
// a rect's corner is one and stays.
TEST(Dots, ACurveHasNoDoubledDotsAndARectKeepsItsCorners) {
    DotGrid g = gridOf(20, 10);
    std::vector<ImVec2> circle;
    for (int i = 0; i < 90; ++i) {
        const float a = static_cast<float>(i) / 90.0f * 2.0f * std::numbers::pi_v<float>;
        circle.push_back({80.0f + std::cos(a) * 60.0f, 80.0f + std::sin(a) * 60.0f});
    }
    g.polyline(circle, true, red);
    int dots = 0;
    for (int y = 0; y < 40; ++y)
        for (int x = 0; x < 40; ++x) {
            if (!on(g, x, y)) continue;
            ++dots;
            int neighbours = 0;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    if ((dx != 0 || dy != 0) && x + dx >= 0 && y + dy >= 0 && on(g, x + dx, y + dy)) ++neighbours;
            EXPECT_EQ(neighbours, 2) << "dot " << x << ", " << y << "\n" << picture(g, 20, 10);
        }
    EXPECT_GT(dots, 60);

    DotGrid rect = gridOf(3, 1);
    const std::array<ImVec2, 4> corners{{{0.5f, 0.5f}, {19.5f, 0.5f}, {19.5f, 15.5f}, {0.5f, 15.5f}}};
    rect.polyline(corners, true, red);
    EXPECT_EQ(picture(rect, 3, 1), "⣏⣉⡇\n");
}

// Dots outside the clip rect are dropped, a part of a cell's too; a line far outside costs nothing.
TEST(Dots, ClippedToTheRect) {
    DotGrid g;
    g.begin({0.0f, 0.0f}, {8.0f, 0.0f}, {30.0f, 16.0f}); // three cells, the last one's right half cut
    g.line({0.5f, 0.5f}, {63.5f, 0.5f}, red);
    g.line({-1.0e9f, 8.5f}, {1.0e9f, 8.5f}, red);
    EXPECT_EQ(g.bitsAt(0, 0), 0);
    EXPECT_EQ(g.bitsAt(1, 0), brailleBit(0, 0) | brailleBit(1, 0) | brailleBit(0, 2) | brailleBit(1, 2));
    EXPECT_EQ(g.bitsAt(3, 0), brailleBit(0, 0) | brailleBit(0, 2));
    EXPECT_EQ(g.bitsAt(4, 0), 0);
}

// One color per cell: the last stroke's, with every dot kept.
TEST(Dots, TheLastColorInACellWins) {
    DotGrid g = gridOf(2, 1);
    g.line({0.5f, 0.5f}, {15.5f, 0.5f}, red);
    g.line({0.5f, 12.5f}, {7.5f, 12.5f}, blue);
    EXPECT_EQ(picture(g, 2, 1), "⣉⠉\n");
    EXPECT_EQ(g.colorAt(0, 0), blue);
    EXPECT_EQ(g.colorAt(1, 0), red);
}
