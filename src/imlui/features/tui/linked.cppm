// The tui feature as the programs that link it see it (linkedBackends(), imlui.features.linked).
module;

#include "imgui.h"

export module imlui.features.tui.linked;

import std;

import imlui.platform.window;
import imlui.features.tui.cell_font;
import imlui.features.tui.cell_renderer;
import imlui.features.tui.cells;
import imlui.features.tui.screen;
import imlui.features.tui.window;

export namespace imlui::terminal {

/// What the frame's cells show, for the UI tests.
[[nodiscard]] std::vector<std::string> frameCells(int columns, int rows);

inline constexpr imlui::platform::CharacterScreen characterScreen{
    .cellWidth = cellWidth, .cellHeight = cellHeight, .columns = 80, .rows = 24, .useFonts = &useCellFonts,
    .cells = &frameCells, .watch = &watchTerminal, .lastWords = &setLastWords};

inline constexpr imlui::platform::Backend linkedBackend{
    .name = "tui",
    .makeWindow = [] -> std::unique_ptr<imlui::platform::Window> { return std::make_unique<TerminalWindow>(); },
    .design = "terminal",
    .characters = &characterScreen};

} // namespace imlui::terminal

module :private;

namespace imlui::terminal {

std::vector<std::string> frameCells(int columns, int rows) {
    Grid grid{columns, rows};
    drawCells(*ImGui::GetDrawData(), grid);
    std::vector<std::string> out;
    for (int y = 0; y < grid.rows(); ++y) {
        for (int x = 0; x < grid.columns(); ++x) {
            std::string& cell = out.emplace_back();
            if (const char32_t c = grid.at(x, y).ch; c != 0) appendUtf8(cell, c);
        }
    }
    return out;
}

} // namespace imlui::terminal
