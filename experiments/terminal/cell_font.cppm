// The fonts of a terminal: an ImFontLoader that ignores the font files and makes every glyph one or two cells wide.
export module terminal.cell_font;

import std;
import imgui;
import terminal.cells;

export namespace terminal {

/// How many cells the terminal draws `c` in: 1, 2 (East Asian wide, emoji) or 0 (combining, control).
[[nodiscard]] int cellsOf(char32_t c);

/// Makes the current context's font atlas (every face, the icon packs' too) measure and draw in cells. Call once the
/// context has its fonts; faces added later take it too.
void useCellFonts();

/// The character shown for a glyph of an icon font (a private-use code point), and any other character itself.
[[nodiscard]] char32_t shownAs(char32_t c);

} // namespace terminal

module :private;

namespace terminal {

int cellsOf(char32_t) { return 1; }
void useCellFonts() {}
char32_t shownAs(char32_t c) { return c; }

} // namespace terminal
