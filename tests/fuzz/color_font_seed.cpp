// Writes the color glyph tests' font (imlui.test.color_font) to the file named by its argument: a seed of the `font`
// fuzz target with COLR and CPAL tables, built at build time (CMakeLists.txt) rather than kept as a font in the repo.
import std;

import imlui.test.color_font;

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::string font = imlui::test::buildFont(imlui::test::colorFontSpec());
    std::ofstream out{argv[1], std::ios::binary};
    out.write(font.data(), static_cast<std::streamsize>(font.size()));
    return out ? 0 : 1;
}
