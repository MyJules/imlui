// The terminal feature as the programs that link it see it (linkedBackends(), imlui.features.linked).
module;

#include "imgui.h"

export module imlui.features.terminal.linked;

import std;

import imlui.platform.window;
import imlui.features.terminal.cell_font;
import imlui.features.terminal.cell_renderer;
import imlui.features.terminal.cells;
import imlui.features.terminal.window;

export namespace imlui::terminal {

/// What the frame's cells show, for the UI tests.
[[nodiscard]] std::vector<std::string> frameCells(int columns, int rows);

inline constexpr imlui::platform::CharacterScreen characterScreen{
    .cellWidth = cellWidth, .cellHeight = cellHeight, .columns = 80, .rows = 24, .useFonts = &useCellFonts,
    .cells = &frameCells};

inline constexpr imlui::platform::Backend linkedBackend{
    .name = "terminal",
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
