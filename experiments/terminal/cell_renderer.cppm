// ImGui's draw data as cells.
export module terminal.cell_renderer;

import std;
import imgui;
import terminal.cell_font;
import terminal.cells;

export namespace terminal {

/// Draws a frame over `grid`, whose size is the display's in cells, from `background` on every cell. Between
/// ImGui::Render and the next NewFrame, in the context that drew it, with useCellFonts().
void drawCells(const ImDrawData& data, Grid& grid, Rgb background = {});

} // namespace terminal

module :private;

namespace terminal {

void drawCells(const ImDrawData&, Grid& grid, Rgb background) {
    for (int y = 0; y < grid.rows(); ++y)
        for (int x = 0; x < grid.columns(); ++x)
            grid.at(x, y) = Cell{.bg = background};
}

} // namespace terminal
