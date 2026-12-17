// Fuzz target `font`: font data from untrusted bytes (an app's font resource). checkFont() decides; a font it accepts
// goes to stb_truetype, read the way ImGui reads it (imlui.fuzz.truetype), which must not crash, assert or read out
// of bounds: stb_truetype trusts the data, and checkFont() is what stands between it and a damaged font. The color
// same holds for the copy with its glyph boxes corrected (withWholeBoxes()), which the font library checks again. The color
// tables (ColorTables) are read from every input, accepted or not: they must read only inside the bytes on their own.
import std;

import imlui.theme.color_tables;
import imlui.theme.font_check;
import imlui.theme.glyph_boxes;
import imlui.fuzz.truetype;

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    // A copy of exactly `size` bytes, so ASan sees any read past the end (the fuzzer's buffer may be larger).
    const auto* first = reinterpret_cast<const std::byte*>(data);
    const std::vector<std::byte> bytes{first, first + size};
    if (const auto colors = imlui::ColorTables::read(bytes)) {
        for (const int glyph : colors->layerGlyphs()) {
            for (const imlui::ColorLayer& layer : colors->layersOf(glyph))
                static_cast<void>(colors->color(layer.palette));
            static_cast<void>(colors->layersOf(glyph + 1));
        }
    } else if (colors.error().empty()) {
        std::abort();
    }
    const auto whole = imlui::withWholeBoxes(bytes);
    if (const auto problem = imlui::checkFont(bytes)) {
        if (problem->empty()) std::abort();
        return 0;
    }
    imlui::fuzz::readFontLikeImGui(bytes);
    if (whole && !imlui::checkFont(*whole)) imlui::fuzz::readFontLikeImGui(*whole);
    return 0;
}
