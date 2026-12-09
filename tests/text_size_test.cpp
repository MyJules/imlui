// Text is drawn at its em size: what a font size means in the design specs, CSS and Android, whatever the font's
// ascender and descender (imlui.theme.font_check's fontMetrics(), applied by the font library). Measured on what ImGui
// bakes and draws, against the units in the font files; and what follows from it: lines that don't clip their letters,
// and multi-line inputs on their line heights.
#include <gtest/gtest.h>

import std;

import imgui;
import stb_truetype;
import imlui.lua.errors;
import imlui.resources;
import imlui.resources.directory_mount;
import imlui.test.headless_frame;
import imlui.test.temp_dir;
import imlui.theme.dpi;
import imlui.theme.font_check;
import imlui.theme.font_library;
import imlui.theme.theme;
import imlui.theme.typography;

using namespace imlui;

namespace {

/// A single TrueType font's bytes, its tables read (and patched) directly.
struct FontFile {
    std::string bytes;

    [[nodiscard]] std::uint32_t u16(std::size_t at) const {
        return std::uint32_t{static_cast<unsigned char>(bytes[at])} << 8 | static_cast<unsigned char>(bytes[at + 1]);
    }
    [[nodiscard]] std::uint32_t u32(std::size_t at) const { return u16(at) << 16 | u16(at + 2); }
    void set16(std::size_t at, int v) {
        bytes[at] = static_cast<char>(v >> 8 & 0xFF);
        bytes[at + 1] = static_cast<char>(v & 0xFF);
    }
    [[nodiscard]] std::size_t table(std::string_view tag) const {
        for (std::size_t i = 0; i < u16(4); ++i)
            if (std::string_view{bytes}.substr(12 + 16 * i, 4) == tag) return u32(12 + 16 * i + 8);
        ADD_FAILURE() << "no table " << tag;
        return 0;
    }
    [[nodiscard]] float unitsPerEm() const { return static_cast<float>(u16(table("head") + 18)); }
    void setUnitsPerEm(int v) { set16(table("head") + 18, v); }
    void setHeight(int ascender, int descender) {
        set16(table("hhea") + 4, ascender);
        set16(table("hhea") + 6, descender);
    }
    /// hhea's ascender - descender, what ImGui scales to the font size by itself.
    [[nodiscard]] float height() const {
        const std::size_t hhea = table("hhea");
        return static_cast<float>(static_cast<std::int16_t>(u16(hhea + 4)) - static_cast<std::int16_t>(u16(hhea + 6)));
    }
    [[nodiscard]] std::span<const std::byte> span() const { return std::as_bytes(std::span{bytes}); }

    [[nodiscard]] stbtt::stbtt_fontinfo info() const {
        stbtt::stbtt_fontinfo i{};
        EXPECT_NE(stbtt::initFont(&i, reinterpret_cast<const unsigned char*>(bytes.data()), 0), 0);
        return i;
    }
    /// A character's advance in font units.
    [[nodiscard]] float advance(int codepoint) const {
        const stbtt::stbtt_fontinfo i = info();
        const auto glyph = static_cast<std::uint32_t>(stbtt::findGlyphIndex(&i, codepoint));
        EXPECT_NE(glyph, 0u) << codepoint;
        const std::uint32_t longMetrics = u16(table("hhea") + 34);
        return static_cast<float>(u16(table("hmtx") + 4 * std::size_t{std::min(glyph, longMetrics - 1)}));
    }
    [[nodiscard]] float advance(std::string_view ascii) const {
        float w = 0;
        for (const char c : ascii)
            w += advance(c);
        return w;
    }
    /// The height of a character's box over the baseline, in font units.
    [[nodiscard]] float top(int codepoint) const {
        const stbtt::stbtt_fontinfo i = info();
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        stbtt::getGlyphBox(&i, stbtt::findGlyphIndex(&i, codepoint), &x0, &y0, &x1, &y1);
        return static_cast<float>(y1);
    }
};

constexpr std::string_view sample = "Hamburgefonstiv 0123";

float widthAt(ImFont* f, float px, std::string_view s) {
    return f->CalcTextSizeA(px, 3.4e38f, 0.0f, s.data(), s.data() + s.size()).x;
}

const ImFontGlyph& glyphAt(ImFont* f, float px, unsigned codepoint) {
    const ImFontGlyph* g = f->GetFontBaked(px)->FindGlyphNoFallback(static_cast<ImWchar>(codepoint));
    EXPECT_NE(g, nullptr) << codepoint;
    static const ImFontGlyph none{};
    return g ? *g : none;
}

class TextSizeTest : public ::testing::Test {
protected:
    TextSizeTest() { m_h.resources().mount("app:/", std::make_shared<DirectoryMount>(m_dir.path())); }
    ~TextSizeTest() override {
        setContentScale(1.0f);
        setTheme(Theme{});
        applyPendingTheme();
    }

    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void apply(std::string_view theme) {
        run(theme);
        applyPendingTheme();
    }
    FontFile file(std::string_view name) {
        const auto bytes = m_h.resources().read(name);
        EXPECT_TRUE(bytes) << name;
        return {bytes ? std::string{bytes->text()} : std::string{}};
    }
    /// The atlas font of `f`, as the theme's regular face.
    ImFont* load(const FontFile& f) {
        const std::string name = std::format("font{}.ttf", m_fonts++);
        m_dir.write(name, f.bytes);
        FontSet set;
        set.regular = "app:/" + name;
        useFontSet(set);
        EXPECT_NE(regularFace(), nullptr);
        return regularFace();
    }

    /// Where the last frame drew `codepoint` of `face` at `px` whole: each quad with the whole glyph's texture
    /// coordinates (ImGui cuts them with a glyph it clips) that its command's clip rect doesn't cut either.
    static std::vector<ImVec2> drawnWhole(ImFont* face, float px, unsigned codepoint) {
        const ImFontGlyph g = glyphAt(face, px, codepoint);
        std::vector<ImVec2> out;
        for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
            for (const ImDrawCmd& cmd : list->CmdBuffer)
                for (unsigned i = 0; i + 2 < cmd.ElemCount; i += 3) {
                    const auto at = [&](unsigned k) -> const ImDrawVert& {
                        return list->VtxBuffer[static_cast<int>(
                            cmd.VtxOffset + list->IdxBuffer[static_cast<int>(cmd.IdxOffset + i + k)])];
                    };
                    const ImDrawVert &a = at(0), &b = at(2);
                    if (a.uv.x != g.U0 || a.uv.y != g.V0 || b.uv.x != g.U1 || b.uv.y != g.V1) continue;
                    if (a.pos.y < cmd.ClipRect.y || b.pos.y > cmd.ClipRect.w) continue;
                    out.push_back(a.pos);
                }
        return out;
    }

    test::TempDir m_dir;
    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
    int m_fonts = 0;
};

} // namespace

// 14dp text has a 14dp em under both designs and at every scale: its advances and its cap height are the font's units,
// scaled by the size over unitsPerEm. The line stays as high as the size.
TEST_F(TextSizeTest, TheEmIsTheFontSize) {
    struct Design {
        std::string_view name, regular, medium;
    };
    for (const Design& d :
         {Design{"material", "imlui:/fonts/Roboto-Regular.ttf", "imlui:/fonts/Roboto-Medium.ttf"},
          Design{"fluent", "imlui:/fonts/Selawik-Regular.ttf", "imlui:/fonts/Selawik-Semibold.ttf"}}) {
        for (const float scale : {1.0f, 1.25f, 1.5f, 2.0f, 3.0f}) {
            SCOPED_TRACE(std::format("{} at {}", d.name, scale));
            setContentScale(scale);
            apply(std::format(R"(theme {{ design = "{}" }})", d.name));
            reapplyTheme();
            for (const auto& [style, name] :
                 {std::pair{TextStyle::BodyMedium, d.regular}, std::pair{TextStyle::LabelLarge, d.medium}}) {
                const FontFile f = file(name);
                const float px = fontPixels(style), em = f.unitsPerEm();
                ASSERT_FLOAT_EQ(px, 14.0f * scale);
                EXPECT_NEAR(widthAt(font(style), px, sample), f.advance(sample) * px / em, 0.05f);
                EXPECT_FLOAT_EQ(font(style)->CalcTextSizeA(px, 3.4e38f, 0.0f, "H").y, px);
                // The bitmap of 'H' reaches from the cap height to the baseline, in whole pixels.
                const ImFontGlyph& h = glyphAt(font(style), px, 'H');
                const float drawnEm = font(style)->GetFontBaked(px)->Size;
                EXPECT_NEAR(h.Y1 - h.Y0, f.top('H') * drawnEm / em, 1.0f);
            }
        }
    }
    // At a size where a pixel is a percent: 0.711 of the size for Roboto, not the 0.539 of its ascender to descender.
    setContentScale(1.0f);
    apply(R"(theme { design = "material" })");
    reapplyTheme();
    const ImFontGlyph& h = glyphAt(regularFace(), 100.0f, 'H');
    EXPECT_NEAR(h.Y1 - h.Y0, 71.0f, 1.0f);
}

// A fallback is scaled by its own ratio and sits on the face's baseline: Selawik with Roboto's U+1EA4 merged in.
TEST_F(TextSizeTest, AMergedFallbackHasTheSameEmAndBaseline) {
    const FontFile selawik = file("imlui:/fonts/Selawik-Regular.ttf"), roboto = file("imlui:/fonts/Roboto-Regular.ttf");
    constexpr unsigned accented = 0x1EA4; // Ấ
    const stbtt::stbtt_fontinfo info = selawik.info();
    ASSERT_EQ(stbtt::findGlyphIndex(&info, accented), 0);
    FontSet set;
    set.regular = "imlui:/fonts/Selawik-Regular.ttf";
    set.fallback = {"imlui:/fonts/Roboto-Regular.ttf"};
    useFontSet(set);
    ImFont* f = regularFace();
    for (const float px : {14.0f, 28.0f, 100.0f}) {
        const ImFontGlyph &own = glyphAt(f, px, 'H'), &merged = glyphAt(f, px, accented);
        EXPECT_NEAR(own.AdvanceX, selawik.advance('H') * px / selawik.unitsPerEm(), 0.01f);
        EXPECT_NEAR(merged.AdvanceX, roboto.advance(accented) * px / roboto.unitsPerEm(), 0.01f);
        EXPECT_NEAR(merged.Y1 - merged.Y0, roboto.top(accented) * px / roboto.unitsPerEm(), 1.0f);
        EXPECT_NEAR(merged.Y1, own.Y1, 1.0f) << px; // both stand on the baseline
    }
}

// A font that doesn't give a usable em is drawn at ImGui's size (its height, ascender to descender): unitsPerEm 0 or
// outside the format's range, or a height that has nothing to do with it.
TEST_F(TextSizeTest, AFontWithoutAUsableEmIsDrawnByItsHeight) {
    const FontFile roboto = file("imlui:/fonts/Roboto-Regular.ttf");
    EXPECT_FLOAT_EQ(fontMetrics(roboto.span()).emScale, roboto.height() / roboto.unitsPerEm());
    std::vector<FontFile> odd;
    for (const int em : {0, 15, 16385, 65535, 64, 8192}) {
        odd.push_back(roboto);
        odd.back().setUnitsPerEm(em);
    }
    odd.push_back(roboto);
    odd.back().setHeight(8000, -1000); // 4.4 em
    odd.push_back(roboto);
    odd.back().setHeight(900, -100); // 0.49 em
    for (const FontFile& f : odd) {
        SCOPED_TRACE(std::format("unitsPerEm {}, height {}", f.unitsPerEm(), f.height()));
        ASSERT_EQ(checkFont(f.span()), std::nullopt);
        EXPECT_EQ(fontMetrics(f.span()).emScale, 1.0f);
        EXPECT_NEAR(widthAt(load(f), 14.0f, sample), f.advance(sample) * 14.0f / f.height(), 0.05f);
    }
    // Any other em is the font's: half of it makes the letters twice as large.
    FontFile half = roboto;
    half.setUnitsPerEm(1024);
    EXPECT_NEAR(widthAt(load(half), 14.0f, sample), half.advance(sample) * 14.0f / 1024.0f, 0.05f);

    // A collection's first font, and data that is no font.
    std::string collection{"ttcf\0\1\0\0\0\0\0\1\0\0\0\x10", 16};
    FontFile moved = roboto;
    for (std::size_t i = 0; i < moved.u16(4); ++i) {
        const std::size_t at = 12 + 16 * i + 8;
        const std::uint32_t offset = moved.u32(at) + 16;
        moved.set16(at, static_cast<int>(offset >> 16));
        moved.set16(at + 2, static_cast<int>(offset & 0xFFFF));
    }
    collection += moved.bytes;
    const FontFile ttc{collection};
    EXPECT_EQ(checkFont(ttc.span()), std::nullopt);
    EXPECT_FLOAT_EQ(fontMetrics(ttc.span()).emScale, fontMetrics(roboto.span()).emScale);
    EXPECT_FLOAT_EQ(fontMetrics(ttc.span()).baseline, fontMetrics(roboto.span()).baseline);
    const std::size_t read = std::max(roboto.table("head") + 20, roboto.table("hhea") + 8); // what it reads, last
    for (std::size_t size = 0; size < read; ++size)
        EXPECT_EQ(fontMetrics(roboto.span().first(size)).emScale, 1.0f) << size;
}

// The largest glyph checkFont() lets through, a flat one almost 14 em long (an Arabic font's U+FDFD is up to 12.1),
// fits ImGui's atlas at the largest text size, after other glyphs of that size.
TEST_F(TextSizeTest, TheLongestGlyphFitsTheAtlasAtTheLargestSize) {
    // Roboto with a longer box for its three-em dash: ImGui sizes a glyph's bitmap by it.
    FontFile f = file("imlui:/fonts/Roboto-Regular.ttf");
    const stbtt::stbtt_fontinfo info = f.info();
    constexpr int longDash = 0x2E3B;
    const auto glyph = static_cast<std::size_t>(stbtt::findGlyphIndex(&info, longDash));
    const std::size_t box = f.table("glyf") + f.u32(f.table("loca") + 4 * glyph) + 2; // xMin, yMin, xMax, yMax
    f.set16(box, 0);
    f.set16(box + 4, 14 * 2048 + 1);
    EXPECT_NE(checkFont(f.span()).value_or("").find("is far larger than the font"), std::string::npos);
    f.set16(box + 4, 14 * 2048 - 200);
    ASSERT_EQ(checkFont(f.span()), std::nullopt);
    ImFont* face = load(f);
    for (unsigned c = 'A'; c <= 'H'; ++c)
        glyphAt(mediumFace(), maxTextPixels, c);
    const ImFontGlyph& dash = glyphAt(face, maxTextPixels, longDash);
    EXPECT_NEAR(dash.X1 - dash.X0, (14.0f * 2048.0f - 200.0f) * maxTextPixels / 2048.0f, 1.0f);
}

// A single-line input, a Text with a width and a Fluent field's label clip their text to a box, which leaves room for
// what reaches outside the line: an accent and a descender are drawn whole.
TEST_F(TextSizeTest, AccentsAndDescendersArentClipped) {
    for (const std::string_view design : {"material", "fluent"}) {
        for (const float scale : {1.0f, 1.5f, 2.0f}) {
            SCOPED_TRACE(std::format("{} at {}", design, scale));
            setContentScale(scale);
            apply(std::format(R"(theme {{ design = "{}" }})", design));
            reapplyTheme();
            const auto expectWhole = [&](std::string_view element, TextStyle style) {
                run(std::format("root = Column {{ {} }}", element));
                m_h.renderFrames("root", 3);
                const float px = linePixels(style);
                EXPECT_EQ(drawnWhole(font(style), px, 0xC5).size(), 1u) << element; // Å
                EXPECT_EQ(drawnWhole(font(style), px, 'g').size(), 1u) << element;
            };
            const TextStyle body = design == "fluent" ? TextStyle::BodyMedium : TextStyle::BodyLarge;
            expectWhole(R"(TextField { text = "iÅg", width = 200 })", body);
            expectWhole(R"(TextField { label = "x", text = "iÅg", width = 200 })", body);
            expectWhole(R"(Text { "iÅg", width = 100 })", TextStyle::BodyLarge);
            expectWhole(R"(Text { "iÅg\no", width = 100 })", TextStyle::BodyLarge);
            expectWhole(R"(Text { "iÅg and more than there is room for", width = 60 })", TextStyle::BodyLarge);
            // At the edges of a scroll area without padding.
            expectWhole(R"(ScrollView { height = 36, Text { "iÅg", style = "displaySmall" } })",
                        TextStyle::DisplaySmall);
            if (design == "fluent") expectWhole(R"(TextField { label = "iÅg", width = 200 })", body);
        }
    }
    EXPECT_TRUE(luaui::errors().empty());
}

// A TextArea's lines are its design's line heights apart (ImGui's input has only its font size: the font library gives
// it the face on higher lines), in letters of the same size as everywhere, centered in their lines.
TEST_F(TextSizeTest, AMultilineInputTakesTheLineHeight) {
    struct Design {
        std::string_view name;
        TextStyle style;
        float line;
    };
    for (const Design& d :
         {Design{"material", TextStyle::BodyLarge, 24.0f}, Design{"fluent", TextStyle::BodyMedium, 20.0f}}) {
        for (const float scale : {1.0f, 1.5f, 2.0f}) {
            SCOPED_TRACE(std::format("{} at {}", d.name, scale));
            setContentScale(scale);
            apply(std::format(R"(theme {{ design = "{}" }})", d.name));
            reapplyTheme();
            run(R"(root = Column { TextArea { text = "Hg\nHg\nHg", width = 200, height = 120 } })");
            m_h.renderFrames("root", 3);
            const float line = multilinePixels(d.style), px = linePixels(d.style);
            EXPECT_FLOAT_EQ(line, d.line * scale);
            ImFont* lined = faceOnLines(font(d.style), line / px);
            ASSERT_NE(lined, nullptr);
            EXPECT_EQ(faceOnLines(font(d.style), line / px), lined); // one per line height
            EXPECT_NEAR(widthAt(lined, line, sample), widthAt(font(d.style), px, sample), 0.1f);
            m_h.renderFrame("root"); // the atlas, and with it the texture coordinates, may have moved since
            const std::vector<ImVec2> h = drawnWhole(lined, line, 'H');
            ASSERT_EQ(h.size(), 3u);
            EXPECT_FLOAT_EQ(h[1].y - h[0].y, line);
            EXPECT_FLOAT_EQ(h[2].y - h[1].y, line);
            EXPECT_EQ(drawnWhole(lined, line, 'g').size(), 3u);
            // The capitals are in the middle of the line, within a pixel and a half (both baselines are whole pixels).
            const ImFontGlyph& g = glyphAt(lined, line, 'H');
            EXPECT_NEAR((g.Y0 + g.Y1) * 0.5f, line * 0.5f, 0.06f * line + 1.0f);
        }
    }
    EXPECT_EQ(faceOnLines(regularFace(), 1.0f), nullptr);
    EXPECT_EQ(faceOnLines(nullptr, 1.5f), nullptr);
}

// The faces on higher lines go with their face when a theme no longer uses it.
TEST_F(TextSizeTest, TheFacesOnLinesGoWithTheirFace) {
    const int before = ImGui::GetIO().Fonts->Fonts.Size;
    ImFont* face = load(file("imlui:/fonts/Selawik-Regular.ttf"));
    ASSERT_NE(faceOnLines(face, 1.5f), nullptr);
    ASSERT_NE(faceOnLines(face, 1.25f), nullptr);
    EXPECT_EQ(ImGui::GetIO().Fonts->Fonts.Size, before + 3);
    useFontSet({});
    useFontSet({});
    EXPECT_EQ(ImGui::GetIO().Fonts->Fonts.Size, before);
}

// Text under half a pixel, by its `size` or by the zoom and the fontScale, is drawn and measured at one pixel as
// ImGui's own text is: ImGui asserts on a font size it rounds to 0. Too long for its box, so it is cut too.
TEST_F(TextSizeTest, TextUnderAPixelIsAPixelLarge) {
    for (const auto& [size, zoom, scale] : {std::tuple{0.25f, 1.0f, 1.0f}, std::tuple{3.0f, 0.5f, 0.25f}}) {
        SCOPED_TRACE(std::format("size {} at zoom {}, fontScale {}", size, zoom, scale));
        apply(std::format("theme {{ fontScale = {} }}", scale));
        setZoom(zoom);
        reapplyTheme();
        {
            const TextSizeScope sized{size};
            EXPECT_EQ(fontPixels(TextStyle::BodyMedium), 1.0f);
            EXPECT_EQ(linePixels(TextStyle::BodyMedium), 1.0f);
        }
        run(std::format(R"(
            local long = string.rep("word", 200)
            root = Column {{
                Text {{ text = long, size = {0}, width = 24 }},
                Text {{ text = long, size = {0}, width = 24, wrap = true }},
                Text {{ text = long, size = {0} }},
                Text {{ size = {0}, width = 24, spans = {{ {{ "code", code = true }}, {{ text = long }} }} }},
                Text {{ width = 24, spans = {{ {{ text = "a" }}, {{ text = long, size = {0} }} }} }},
            }})",
                        size));
        m_h.renderFrames("root", 3);
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    }
    setZoom(1.0f);
}
