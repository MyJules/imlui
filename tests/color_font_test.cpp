// Color glyphs: the COLR and CPAL tables read from untrusted bytes (ColorTables), checkFont() on them and on the outlines
// of the layers, the color font loader drawing a theme's fallback with color glyphs into the atlas, the emoji font
// merged last into every text face and read only for the first emoji, and the variation selectors and joiners that
// draw as nothing. The fonts are built by imlui.test.color_font: the tests use no font of the system.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.resources;
import imlui.resources.mount;
import imlui.theme.color_font;
import imlui.theme.color_tables;
import imlui.theme.font_check;
import imlui.theme.font_library;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.test.color_font;
import imlui.test.headless_frame;
import imlui.test.memory_mount;

using namespace imlui;

namespace {

std::span<const std::byte> bytesOf(const std::string& s) { return std::as_bytes(std::span{s.data(), s.size()}); }

std::uint32_t u32At(const std::string& s, std::size_t at) {
    std::uint32_t v = 0;
    for (std::size_t i = 0; i < 4; ++i)
        v = (v << 8) | static_cast<unsigned char>(s[at + i]);
    return v;
}

void putU16At(std::string& s, std::size_t at, std::uint32_t v) {
    s[at] = static_cast<char>((v >> 8) & 0xFF);
    s[at + 1] = static_cast<char>(v & 0xFF);
}

void putU32At(std::string& s, std::size_t at, std::uint32_t v) {
    putU16At(s, at, v >> 16);
    putU16At(s, at + 2, v & 0xFFFF);
}

/// Where table `tag` of font `s` starts (its directory record's offset).
std::size_t tableAt(const std::string& s, std::string_view tag) {
    const std::size_t count = u32At(s, 4) >> 16;
    for (std::size_t i = 0; i < count; ++i)
        if (std::string_view{s}.substr(12 + 16 * i, 4) == tag) return u32At(s, 12 + 16 * i + 8);
    ADD_FAILURE() << "no table " << tag;
    return 0;
}

/// The directory record of table `tag`.
std::size_t recordAt(const std::string& s, std::string_view tag) {
    const std::size_t count = u32At(s, 4) >> 16;
    for (std::size_t i = 0; i < count; ++i)
        if (std::string_view{s}.substr(12 + 16 * i, 4) == tag) return 12 + 16 * i;
    ADD_FAILURE() << "no table " << tag;
    return 0;
}

/// What ColorTables::read() and checkFont() say of the font `spec`, which must be broken.
std::string brokenBecause(const test::FontSpec& spec) {
    const std::string font = test::buildFont(spec);
    const auto tables = ColorTables::read(bytesOf(font));
    EXPECT_FALSE(tables.has_value());
    const auto problem = checkFont(bytesOf(font));
    EXPECT_TRUE(problem.has_value());
    if (tables || !problem) return {};
    EXPECT_EQ(*problem, tables.error());
    return tables.error();
}

} // namespace

TEST(ColorTables, ReadsTheLayersAndThePalette) {
    const std::string font = test::buildFont(test::colorFontSpec());
    const auto tables = ColorTables::read(bytesOf(font));
    ASSERT_TRUE(tables.has_value()) << tables.error();
    EXPECT_FALSE(tables->empty());
    EXPECT_EQ(tables->baseGlyphCount(), 3u);
    EXPECT_EQ(tables->layersOf(1), (std::vector<ColorLayer>{{2, 0}, {3, 1}}));
    EXPECT_EQ(tables->layersOf(4), (std::vector<ColorLayer>{{5, foregroundColor}}));
    EXPECT_TRUE(tables->layersOf(7).empty()); // an ordinary glyph
    EXPECT_TRUE(tables->layersOf(-1).empty());
    EXPECT_TRUE(tables->layersOf(70000).empty());
    EXPECT_EQ(tables->layerGlyphs(), (std::vector<int>{2, 3, 5}));
    EXPECT_EQ(tables->color(0), (PaletteColor{255, 0, 0, 255}));
    EXPECT_EQ(tables->color(1), (PaletteColor{0, 0, 255, 255}));
    EXPECT_EQ(tables->color(foregroundColor), std::nullopt);
    EXPECT_EQ(checkFont(bytesOf(font)), std::nullopt);
    EXPECT_TRUE(hasColorGlyphs(bytesOf(font)));
}

TEST(ColorTables, AFontWithoutThemHasNoColorGlyphs) {
    test::FontSpec spec = test::colorFontSpec();
    spec.colorGlyphs.clear();
    const std::string font = test::buildFont(spec);
    const auto tables = ColorTables::read(bytesOf(font));
    ASSERT_TRUE(tables.has_value());
    EXPECT_TRUE(tables->empty());
    EXPECT_FALSE(hasColorGlyphs(bytesOf(font)));
    EXPECT_EQ(checkFont(bytesOf(font)), std::nullopt);
    // Not a font at all: no tables to read (checkFont() says why).
    EXPECT_TRUE(ColorTables::read(bytesOf(std::string(40, 'x')))->empty());
    EXPECT_TRUE(ColorTables::read({})->empty());
}

TEST(ColorTables, BrokenRecordsAreRejected) {
    {
        test::FontSpec spec = test::colorFontSpec();
        spec.colorGlyphs[0].layers[0].glyph = 99;
        EXPECT_EQ(brokenBecause(spec), "table 'COLR' is broken: a layer's glyph isn't in the font");
    }
    {
        test::FontSpec spec = test::colorFontSpec();
        spec.colorGlyphs[0].layers[1].palette = 2;
        EXPECT_EQ(brokenBecause(spec), "table 'COLR' is broken: a layer's color isn't in the palette");
    }
    {
        test::FontSpec spec = test::colorFontSpec();
        std::swap(spec.colorGlyphs[0], spec.colorGlyphs[1]);
        EXPECT_EQ(brokenBecause(spec), "table 'COLR' is broken: its base glyphs are out of order");
    }
    {
        test::FontSpec spec = test::colorFontSpec();
        spec.colorGlyphs[2].base = 8;
        EXPECT_EQ(brokenBecause(spec), "table 'COLR' is broken: a base glyph isn't in the font");
    }
    {
        test::FontSpec spec = test::colorFontSpec();
        spec.colorGlyphs[0].layers.assign(maxColorLayers + 1, {2, 0});
        EXPECT_EQ(brokenBecause(spec), "table 'COLR' is broken: a glyph has too many layers");
    }
    {
        test::FontSpec spec = test::colorFontSpec();
        spec.cpal = false;
        EXPECT_EQ(brokenBecause(spec), "table 'COLR' is broken: the font has no 'CPAL' table for its colors");
    }
}

TEST(ColorTables, OffsetsAndCountsPastTheirTableAreRejected) {
    const std::string good = test::buildFont(test::colorFontSpec());
    const auto broken = [&](auto change) {
        std::string font = good;
        change(font);
        const auto tables = ColorTables::read(bytesOf(font));
        EXPECT_FALSE(tables.has_value());
        EXPECT_TRUE(checkFont(bytesOf(font)).has_value());
        return tables ? std::string{} : tables.error();
    };
    const std::size_t colr = tableAt(good, "COLR"), cpal = tableAt(good, "CPAL");
    EXPECT_EQ(broken([&](std::string& f) { putU32At(f, colr + 4, 0xFFFFFFF0); }),
              "table 'COLR' is broken: its base glyphs lie outside it");
    EXPECT_EQ(broken([&](std::string& f) { putU16At(f, colr + 2, 0xFFFF); }),
              "table 'COLR' is broken: its base glyphs lie outside it");
    EXPECT_EQ(broken([&](std::string& f) { putU32At(f, colr + 8, 0x7FFFFFFF); }),
              "table 'COLR' is broken: its layers lie outside it");
    EXPECT_EQ(broken([&](std::string& f) { putU16At(f, colr + 12, 0xFFFF); }),
              "table 'COLR' is broken: its layers lie outside it");
    EXPECT_EQ(broken([&](std::string& f) { putU32At(f, recordAt(f, "COLR") + 12, 10); }),
              "table 'COLR' is broken: it is cut short");
    EXPECT_EQ(broken([&](std::string& f) { putU32At(f, recordAt(f, "COLR") + 8, 0xFFFFFF00); }),
              "table 'COLR' is broken: it is cut short");
    EXPECT_EQ(broken([&](std::string& f) { putU32At(f, cpal + 8, 0xFFFFFFF0); }),
              "table 'CPAL' is broken: its colors lie outside it");
    EXPECT_EQ(broken([&](std::string& f) { putU16At(f, cpal + 6, 0xFFFF); }),
              "table 'CPAL' is broken: its colors lie outside it");
    EXPECT_EQ(broken([&](std::string& f) { putU16At(f, cpal + 2, 3); }),
              "table 'CPAL' is broken: its first palette lies past its colors");
    EXPECT_EQ(broken([&](std::string& f) { putU16At(f, cpal + 4, 0); }), "table 'CPAL' is broken: it has no palette");
    EXPECT_EQ(broken([&](std::string& f) { putU16At(f, cpal + 4, 0x7FFF); }),
              "table 'CPAL' is broken: it has no palette");
}

// Found by the audit of December 2026. Color glyphs may share layer records, 65534 of them 1024 layers each from a file
// under a megabyte: all of them together have a limit too.
TEST(ColorTables, TheLayersOfAllGlyphsTogetherAreLimited) {
    const auto problem = [](int count) {
        test::FontSpec spec = test::colorFontSpec();
        spec.glyphs.assign(static_cast<std::size_t>(count) + 1, {{{0, 0, 10, 10}}, 500});
        spec.characters.clear();
        spec.colorGlyphs.clear();
        for (int glyph = 1; glyph <= count; ++glyph) {
            spec.characters.emplace_back(0xE000 + static_cast<char32_t>(glyph), glyph);
            spec.colorGlyphs.push_back({glyph, {}});
        }
        spec.colorGlyphs[0].layers.assign(maxColorLayers, {2, 0});
        std::string font = test::buildFont(spec);
        const std::size_t records = tableAt(font, "COLR") + 14;
        for (std::size_t i = 0; i < spec.colorGlyphs.size(); ++i) { // each with the first one's layers
            putU16At(font, records + 6 * i + 2, 0);
            putU16At(font, records + 6 * i + 4, maxColorLayers);
        }
        return checkFont(bytesOf(font)).value_or("(accepted)");
    };
    EXPECT_EQ(problem(100), "(accepted)");
    EXPECT_EQ(problem(1025), "table 'COLR' is broken: its glyphs have too many layers together");
}

// The layers aren't mapped to any character, but the loader rasterizes them: checkFont() checks their outlines as it
// checks those ImGui can draw, and a damaged one that no color glyph uses still harms nothing.
TEST(ColorTables, CheckFontChecksTheLayersOutlines) {
    const auto damageGlyph3 = [](std::string& font) {
        const std::size_t glyph = tableAt(font, "glyf") + u32At(font, tableAt(font, "loca") + 4 * 3);
        putU16At(font, glyph + 10, 0x7FFF); // its one contour ends at point 32767: far past its data
    };
    std::string font = test::buildFont(test::colorFontSpec());
    damageGlyph3(font);
    EXPECT_EQ(checkFont(bytesOf(font)), "the outline of glyph 3 is broken");

    test::FontSpec unused = test::colorFontSpec();
    unused.colorGlyphs[0].layers.pop_back(); // glyph 3 is no layer now
    font = test::buildFont(unused);
    damageGlyph3(font);
    EXPECT_EQ(checkFont(bytesOf(font)), std::nullopt);
}

// Each layer fits the atlas, but the bitmap of all of them together wouldn't.
TEST(ColorTables, AColorGlyphFarLargerThanTheFontIsRejected) {
    test::FontSpec spec = test::colorFontSpec();
    spec.glyphs[3].rects = {{14000, 14000, 15000, 15000}};
    EXPECT_EQ(checkFont(bytesOf(test::buildFont(spec))), "the color glyph 1 is far larger than the font");
}

// Each layer is within the font's size and they fit the atlas together, but 1024 of them, each 7.9 em square, took
// seconds to draw at 64 pixels: the area they cover together is what drawing them costs.
TEST(ColorTables, AColorGlyphCoveringTooMuchIsRejected) {
    test::FontSpec spec = test::colorFontSpec();
    spec.glyphs[2].rects = {{-3500, -3500, 4400, 4400}};
    spec.colorGlyphs[0].layers.assign(maxColorLayers, {2, 0});
    EXPECT_EQ(checkFont(bytesOf(test::buildFont(spec))), "the color glyph 1 is too complex");
    // Three of 3 em square cover 27: fine.
    spec.glyphs[2].rects = {{-1000, -1000, 2000, 2000}};
    spec.colorGlyphs[0].layers.resize(3);
    EXPECT_EQ(checkFont(bytesOf(test::buildFont(spec))), std::nullopt);
}

TEST(ColorFont, TheCharacterSets) {
    for (const char32_t c : {U'\U0001F600', U'\u2764', U'\u00A9', U'\u2122', U'\U0001F1FA', U'\U0001FAF8', U'\u20E3'})
        EXPECT_TRUE(isEmoji(c)) << static_cast<std::uint32_t>(c);
    for (const char32_t c : {U'A', U'0', U'#', U'\u4E2D', U'\uFE0F', U'\u200D', U'\u2026', U'\uFFFD'})
        EXPECT_FALSE(isEmoji(c)) << static_cast<std::uint32_t>(c);
    for (const char32_t c : {U'\uFE0F', U'\uFE0E', U'\u200D', U'\u200C', U'\u200B', U'\u2060', U'\uFEFF',
                             U'\U000E0067', U'\U000E007F', U'\U000E0100'})
        EXPECT_TRUE(isInvisibleJoiner(c)) << static_cast<std::uint32_t>(c);
    for (const char32_t c : {U' ', U'A', U'\U0001F600', U'\u00A0'})
        EXPECT_FALSE(isInvisibleJoiner(c)) << static_cast<std::uint32_t>(c);
}

namespace {

/// Sets the emoji fonts for the harnesses made while it lives, and the default ones back after.
class EmojiFontScope {
public:
    explicit EmojiFontScope(std::vector<std::string> names) : m_previous{emojiFonts()} {
        setEmojiFonts(std::move(names));
    }
    ~EmojiFontScope() { setEmojiFonts(m_previous); }
    EmojiFontScope(const EmojiFontScope&) = delete;
    EmojiFontScope& operator=(const EmojiFontScope&) = delete;

private:
    std::vector<std::string> m_previous;
};

/// The test's emoji font (ColorGlyphsTest).
constexpr std::string_view testEmoji = "app:/fonts/emoji.ttf";

constexpr float glyphPixels = 40.0f;

/// The atlas pixel (RGBA) at the fraction (fx, fy) of `glyph`'s bitmap.
std::array<std::uint8_t, 4> atlasPixel(const ImFontGlyph& glyph, float fx, float fy) {
    ImTextureData* tex = ImGui::GetIO().Fonts->TexData;
    const auto x = static_cast<int>((glyph.U0 + (glyph.U1 - glyph.U0) * fx) * static_cast<float>(tex->Width));
    const auto y = static_cast<int>((glyph.V0 + (glyph.V1 - glyph.V0) * fy) * static_cast<float>(tex->Height));
    EXPECT_EQ(tex->Format, ImTextureFormat_RGBA32);
    const auto* p = static_cast<const std::uint8_t*>(tex->GetPixelsAt(x, y));
    return {p[0], p[1], p[2], p[3]};
}

float widthOf(std::string_view text) {
    return regularFace()
        ->CalcTextSizeA(glyphPixels, 3.4e38f, 0.0f, text.data(), text.data() + text.size())
        .x;
}

/// A mount that counts how often each file is read.
class ReadCountingMount final : public Mount {
public:
    explicit ReadCountingMount(std::shared_ptr<const Mount> files) : m_files{std::move(files)} {}
    [[nodiscard]] std::optional<ResourceData> read(std::string_view path) const override {
        ++m_reads[std::string{path}];
        return m_files->read(path);
    }
    [[nodiscard]] bool exists(std::string_view path) const override { return m_files->exists(path); }
    [[nodiscard]] std::vector<std::string> list(std::string_view path) const override { return m_files->list(path); }
    [[nodiscard]] std::optional<ResourceTime> modified(std::string_view path) const override {
        return m_files->modified(path);
    }
    [[nodiscard]] std::string origin() const override { return m_files->origin(); }
    [[nodiscard]] bool mayChange() const override { return m_files->mayChange(); }
    [[nodiscard]] int reads(const std::string& path) const {
        const auto it = m_reads.find(path);
        return it != m_reads.end() ? it->second : 0;
    }

private:
    std::shared_ptr<const Mount> m_files;
    mutable std::map<std::string, int, std::less<>> m_reads;
};

/// A harness whose emoji font is the test's color font (`app:/fonts/emoji.ttf`), or the fonts given.
class ColorGlyphsTest : public ::testing::Test {
protected:
    explicit ColorGlyphsTest(std::vector<std::string> emoji = {std::string{testEmoji}}) : m_emoji{std::move(emoji)} {}

    void SetUp() override {
        m_h.resources().mount("app:/fonts/", m_fonts);
    }
    void TearDown() override {
        setTheme(Theme{});
        applyPendingTheme();
    }

    void apply(std::string_view code) {
        ASSERT_EQ(m_h.run(code), "");
        applyPendingTheme();
    }

    static const ImFontGlyph* glyphOf(char32_t c) {
        return regularFace()->GetFontBaked(glyphPixels)->FindGlyph(static_cast<ImWchar>(c));
    }

    /// colorFontSpec() with colorCharacter alone: an emoji font that lacks the others.
    static test::FontSpec onlyColorCharacter() {
        test::FontSpec spec = test::colorFontSpec();
        std::erase_if(spec.characters, [](const auto& c) { return c.first != test::colorCharacter; });
        return spec;
    }

    static std::shared_ptr<ReadCountingMount> fonts() {
        test::FontSpec spec = test::colorFontSpec();
        // A character Roboto has: its own glyph is drawn, never the emoji font's.
        spec.characters.insert(spec.characters.begin(), {U'\u00A9', 1});
        return std::make_shared<ReadCountingMount>(
            std::make_shared<test::MemoryMount>(std::initializer_list<std::pair<const std::string, std::string>>{
                {"emoji.ttf", test::buildFont(spec)},
                {"color.ttf", test::buildFont(test::colorFontSpec())},
                {"first.ttf", test::buildFont(onlyColorCharacter())},
                {"broken.ttf", "not a font at all"},
            }));
    }

    /// The colors of the vertices that draw `glyph` (by their texture coordinates) in the last frame.
    static std::set<ImU32> colorsOf(const ImFontGlyph& glyph) {
        std::set<ImU32> colors;
        for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
            for (const ImDrawVert& v : list->VtxBuffer)
                if (v.uv.x >= glyph.U0 && v.uv.x <= glyph.U1 && v.uv.y >= glyph.V0 && v.uv.y <= glyph.V1)
                    colors.insert(v.col);
        return colors;
    }

    EmojiFontScope m_emoji;
    std::shared_ptr<ReadCountingMount> m_fonts = fonts();
    test::HeadlessFrame m_h{{.builtins = true}};
};

class NoEmojiFontTest : public ColorGlyphsTest {
protected:
    NoEmojiFontTest() : ColorGlyphsTest{{}} {}
};

} // namespace

// A theme's fallback with color glyphs: drawn in color by the color loader, the palette's colors in the atlas.
TEST_F(NoEmojiFontTest, AFallbackWithColorGlyphsDrawsThemInColor) {
    apply(R"(ui.theme { fonts = { fallback = { "app:/fonts/color.ttf" } } })");
    const ImFontGlyph* color = glyphOf(test::colorCharacter);
    ASSERT_NE(color, nullptr);
    EXPECT_TRUE(color->Visible);
    EXPECT_TRUE(color->Colored);
    // The em is the size (1000 units), the advance one em.
    EXPECT_NEAR(color->AdvanceX, glyphPixels, 0.01f);
    // A red square with a blue one in its middle, each opaque.
    EXPECT_EQ(atlasPixel(*color, 0.5f, 0.5f), (std::array<std::uint8_t, 4>{0, 0, 255, 255}));
    EXPECT_EQ(atlasPixel(*color, 0.15f, 0.5f), (std::array<std::uint8_t, 4>{255, 0, 0, 255}));
    // Its box is the red square's: 800 by 800 units, 0 to 800 above the baseline.
    EXPECT_NEAR(color->X1 - color->X0, 0.8f * glyphPixels, 1.5f);
    EXPECT_NEAR(color->Y1 - color->Y0, 0.8f * glyphPixels, 1.5f);

    // Every layer in the text's color: drawn as text is, tinted.
    const ImFontGlyph* foreground = glyphOf(test::foregroundCharacter);
    EXPECT_TRUE(foreground->Visible);
    EXPECT_FALSE(foreground->Colored);
    EXPECT_EQ(atlasPixel(*foreground, 0.5f, 0.5f), (std::array<std::uint8_t, 4>{255, 255, 255, 255}));
    // Some layers in the text's color: those gray, as the text color isn't known when the glyph is rasterized.
    const ImFontGlyph* mixed = glyphOf(test::mixedCharacter);
    EXPECT_TRUE(mixed->Colored);
    EXPECT_EQ(atlasPixel(*mixed, 0.5f, 0.5f), (std::array<std::uint8_t, 4>{128, 128, 128, 255}));
    EXPECT_EQ(atlasPixel(*mixed, 0.02f, 0.5f), (std::array<std::uint8_t, 4>{255, 0, 0, 255}));
    // No layers: ImGui's own loader draws it.
    const ImFontGlyph* plain = glyphOf(test::plainCharacter);
    EXPECT_TRUE(plain->Visible);
    EXPECT_FALSE(plain->Colored);
    EXPECT_NE(plain, regularFace()->GetFontBaked(glyphPixels)->FindGlyph(0xFFFF)); // not the missing glyph
}

// A color glyph is drawn untinted but keeps the text's alpha: an element's opacity (and fading, disabled text) applies.
TEST_F(NoEmojiFontTest, AColorGlyphKeepsTheTextsAlpha) {
    apply(R"(ui.theme { fonts = { fallback = { "app:/fonts/color.ttf" } } })");
    ASSERT_EQ(m_h.run("root = Column { Text { text = '\\u{1F600}', size = 40, opacity = 0.5 } }"), "");
    m_h.renderFrame("root");
    m_h.renderFrame("root");
    const ImFontGlyph* color =
        regularFace()->GetFontBaked(fontPixels(40.0f))->FindGlyph(static_cast<ImWchar>(test::colorCharacter));
    ASSERT_TRUE(color->Colored);
    const std::set<ImU32> colors = colorsOf(*color);
    ASSERT_EQ(colors.size(), 1u);
    const ImU32 col = *colors.begin();
    EXPECT_EQ(col & 0x00FFFFFFu, 0x00FFFFFFu); // untinted
    EXPECT_NEAR(static_cast<double>(col >> imgui::colAlphaShift), 127.5, 1.0);
}

// The variation selectors and joiners of emoji sequences draw nothing and take no width, with or without an emoji
// font, so measuring, wrapping and drawing agree on them: ImGui reads every one from the glyph's advance.
// Also where the text font has a glyph of its own for one: Roboto's zero width joiner is a mark left of the caret.
TEST_F(NoEmojiFontTest, JoinersAndVariationSelectorsDrawNothing) {
    for (const char32_t c : {U'\uFE0F', U'\uFE0E', U'\u200D', U'\U000E0067'}) {
        const ImFontGlyph* glyph = glyphOf(c);
        ASSERT_NE(glyph, nullptr);
        EXPECT_FALSE(glyph->Visible) << static_cast<std::uint32_t>(c);
        EXPECT_EQ(glyph->AdvanceX, 0.0f) << static_cast<std::uint32_t>(c);
    }
    EXPECT_EQ(widthOf("A\uFE0F\u200DB"), widthOf("AB"));
    EXPECT_EQ(widthOf("A\uFE0EB"), widthOf("AB"));
    // Where a long line wraps.
    const std::string withJoiners = "lorem\u200D ipsum\uFE0F dolor sit amet";
    const std::string without = "lorem ipsum dolor sit amet";
    const float wrap = widthOf("lorem ipsum do");
    const auto wrapAt = [&](const std::string& s) {
        const char* end = regularFace()->CalcWordWrapPosition(glyphPixels, s.data(), s.data() + s.size(), wrap);
        return std::string_view{s.data(), end};
    };
    EXPECT_EQ(wrapAt(withJoiners), "lorem\u200D ipsum\uFE0F");
    EXPECT_EQ(wrapAt(without), "lorem ipsum");
    // No emoji was asked for: no font was looked for.
    EXPECT_FALSE(emojiFontRead(testEmoji));
}

TEST_F(ColorGlyphsTest, TheEmojiFontIsReadForTheFirstEmojiOnly) {
    ASSERT_EQ(m_h.run("root = Column { Text { text = 'Hello \\u{2026} \\u{4E2D} \\u{FE0F}' }, Button { text = 'OK' } }"),
              "");
    m_h.renderFrame("root");
    m_h.renderFrame("root");
    EXPECT_FALSE(emojiFontRead(testEmoji)); // text without emoji: never read
    EXPECT_FALSE(glyphOf(0xA9)->Colored); // Roboto's copyright sign, not the emoji font's
    EXPECT_FALSE(emojiFontRead(testEmoji));

    const std::size_t checks = fontCheckCount();
    const ImFontGlyph* color = glyphOf(test::colorCharacter);
    EXPECT_TRUE(emojiFontRead(testEmoji));
    EXPECT_EQ(m_fonts->reads("emoji.ttf"), 1);
    EXPECT_EQ(fontCheckCount(), checks + 1);
    ASSERT_NE(color, nullptr);
    EXPECT_TRUE(color->Colored);
    EXPECT_EQ(atlasPixel(*color, 0.5f, 0.5f), (std::array<std::uint8_t, 4>{0, 0, 255, 255}));
    EXPECT_NEAR(color->AdvanceX, glyphPixels, 0.01f);
    // A variation selector after it adds nothing.
    EXPECT_EQ(widthOf("\U0001F600\uFE0F"), widthOf("\U0001F600"));

    // Every text face has it, the Medium one too, read once.
    const ImFontGlyph* medium =
        mediumFace()->GetFontBaked(glyphPixels)->FindGlyph(static_cast<ImWchar>(test::colorCharacter));
    EXPECT_TRUE(medium->Colored);
    EXPECT_TRUE(regularFace()->GetFontBaked(2 * glyphPixels)->FindGlyph(static_cast<ImWchar>(test::colorCharacter))->Colored);
    EXPECT_EQ(m_fonts->reads("emoji.ttf"), 1);
    EXPECT_EQ(fontCheckCount(), checks + 1);
}

// A disabled element's emoji look disabled in every design: at most as opaque as ImGui's disabled alpha. Fluent's
// disabled text is an opaque gray, which a color glyph doesn't take. Its ordinary text keeps its disabled color.
TEST_F(NoEmojiFontTest, ADisabledElementsColorGlyphsAreFaded) {
    for (const std::string_view design : {"fluent", "material"}) {
        SCOPED_TRACE(design);
        apply(std::format(R"(ui.theme {{ design = "{}", fonts = {{ fallback = {{ "app:/fonts/color.ttf" }} }} }})",
                          design));
        const auto glyphs = [&](bool enabled) {
            const std::string code = std::format(
                "root = Column {{ Text {{ text = 'A\\u{{1F600}}', size = 40, enabled = {} }} }}", enabled);
            EXPECT_EQ(m_h.run(code), "");
            m_h.renderFrame("root");
            m_h.renderFrame("root");
            ImFontBaked* baked = regularFace()->GetFontBaked(fontPixels(40.0f));
            const ImFontGlyph* color = baked->FindGlyph(static_cast<ImWchar>(test::colorCharacter));
            const ImFontGlyph* letter = baked->FindGlyph(static_cast<ImWchar>('A'));
            EXPECT_TRUE(color->Colored);
            return std::pair{colorsOf(*color), colorsOf(*letter)};
        };
        const auto [enabledColor, enabledLetter] = glyphs(true);
        const auto [disabledColor, disabledLetter] = glyphs(false);
        ASSERT_EQ(enabledColor.size(), 1u);
        ASSERT_EQ(disabledColor.size(), 1u);
        EXPECT_EQ(*enabledColor.begin(), 0xFFFFFFFFu);
        const auto most = static_cast<ImU32>(ImGui::GetStyle().DisabledAlpha * 255.0f + 0.5f);
        EXPECT_LE(*disabledColor.begin() >> imgui::colAlphaShift, most);
        EXPECT_EQ(*disabledColor.begin() & 0x00FFFFFFu, 0x00FFFFFFu); // still untinted
        // The letter in the design's disabled text color, as without emoji.
        const std::string plain = "root = Column { Text { text = 'A', size = 40, enabled = false } }";
        ASSERT_EQ(m_h.run(plain), "");
        m_h.renderFrame("root");
        m_h.renderFrame("root");
        EXPECT_EQ(colorsOf(*regularFace()->GetFontBaked(fontPixels(40.0f))->FindGlyph(static_cast<ImWchar>('A'))),
                  disabledLetter);
        EXPECT_NE(disabledLetter, enabledLetter);
    }
}

// A disabled element after many enabled ones with emoji, in the same window (where they share a draw command): its
// emoji are faded, and none of those before it is. Also inside a ScrollView (a child window of its own). The fade
// looks only at what the element drew, from the index its mark counted on.
TEST_F(NoEmojiFontTest, OnlyTheDisabledElementsColorGlyphsAreFadedAfterManyOthers) {
    apply(R"(ui.theme { fonts = { fallback = { "app:/fonts/color.ttf" } } })");
    constexpr int enabledTexts = 15;
    constexpr int emojiPerText = 3;
    for (const std::string_view wrap : {"root = Column(rows)", "rows.height = 500; root = Column { ScrollView(rows) }"}) {
        SCOPED_TRACE(wrap);
        ASSERT_EQ(m_h.run(std::format(R"(
            local rows = {{}}
            for i = 1, {} do rows[#rows + 1] = Text {{ text = 'A\u{{1F600}}\u{{1F600}}\u{{1F600}}', size = 20 }} end
            rows[#rows + 1] = Text {{ text = 'A\u{{1F600}}', size = 20, enabled = false }}
            {})",
                                      enabledTexts, wrap)),
                  "");
        m_h.renderFrame("root");
        m_h.renderFrame("root");
        const ImFontGlyph* color =
            regularFace()->GetFontBaked(fontPixels(20.0f))->FindGlyph(static_cast<ImWchar>(test::colorCharacter));
        ASSERT_TRUE(color->Colored);
        // How many of the glyph's vertices have each color.
        std::map<ImU32, int> vertices;
        for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
            for (const ImDrawVert& v : list->VtxBuffer)
                if (v.uv.x >= color->U0 && v.uv.x <= color->U1 && v.uv.y >= color->V0 && v.uv.y <= color->V1)
                    ++vertices[v.col];
        EXPECT_EQ(vertices[0xFFFFFFFFu], enabledTexts * emojiPerText * 4); // the enabled ones' emoji, untouched
        const auto most = static_cast<ImU32>(ImGui::GetStyle().DisabledAlpha * 255.0f + 0.5f);
        int faded = 0;
        for (const auto& [col, count] : vertices) {
            if (col == 0xFFFFFFFFu) continue;
            EXPECT_LE(col >> imgui::colAlphaShift, most) << std::hex << col;
            EXPECT_EQ(col & 0x00FFFFFFu, 0x00FFFFFFu) << std::hex << col; // still untinted
            faded += count;
        }
        EXPECT_EQ(faded, 4); // the disabled one's emoji: one quad
    }
}

// A transparent texel of a color glyph takes its neighbours' color, so a glyph sampled between texels (a fractional
// scale) has no dark edge, and none is pure white: that is what tells a color glyph's quad from a text one's.
TEST_F(NoEmojiFontTest, AColorGlyphsTexelsAreNeitherBlackAtItsEdgesNorWhite) {
    test::FontSpec spec = test::colorFontSpec();
    spec.glyphs[2].rects = {{100, 0, 300, 800}}; // red at the left
    spec.glyphs[3].rects = {{700, 0, 900, 800}}; // and white at the right, transparent between
    spec.palette[1] = {255, 255, 255, 255};
    m_h.resources().mount("app:/strips/", std::make_shared<test::MemoryMount>(
                                              std::initializer_list<std::pair<const std::string, std::string>>{
                                                  {"strips.ttf", test::buildFont(spec)},
                                              }));
    apply(R"(ui.theme { fonts = { fallback = { "app:/strips/strips.ttf" } } })");
    const ImFontGlyph* glyph = glyphOf(test::colorCharacter);
    ASSERT_TRUE(glyph->Colored);
    ImTextureData* tex = ImGui::GetIO().Fonts->TexData;
    const int x0 = static_cast<int>(glyph->U0 * static_cast<float>(tex->Width) + 0.5f);
    const int x1 = static_cast<int>(glyph->U1 * static_cast<float>(tex->Width) + 0.5f);
    const int y = static_cast<int>((glyph->V0 + glyph->V1) * 0.5f * static_cast<float>(tex->Height));
    const auto texel = [&](int x) {
        const auto* p = static_cast<const std::uint8_t*>(tex->GetPixelsAt(x, y));
        return std::array<std::uint8_t, 4>{p[0], p[1], p[2], p[3]};
    };
    // The clear run between the strips.
    int firstClear = x0;
    while (firstClear < x1 && texel(firstClear)[3] == 0) // a clear edge left of the red strip, if any
        ++firstClear;
    while (firstClear < x1 && texel(firstClear)[3] != 0)
        ++firstClear;
    int lastClear = firstClear;
    while (lastClear + 1 < x1 && texel(lastClear + 1)[3] == 0)
        ++lastClear;
    ASSERT_GT(firstClear, x0);
    ASSERT_LT(lastClear, x1 - 1);
    EXPECT_EQ(texel(firstClear - 1), (std::array<std::uint8_t, 4>{255, 0, 0, 255}));
    EXPECT_EQ(texel(firstClear), (std::array<std::uint8_t, 4>{255, 0, 0, 0}));
    EXPECT_EQ(texel(lastClear + 1), (std::array<std::uint8_t, 4>{255, 255, 254, 255}));
    EXPECT_EQ(texel(lastClear), (std::array<std::uint8_t, 4>{255, 255, 254, 0}));
}

// At any size a color glyph's bitmap stays within the loader's bound: larger, it is drawn at a lower resolution and
// stretched to its size, and its advance is the one measured before it was drawn.
TEST_F(NoEmojiFontTest, AHugeColorGlyphIsDrawnAtALowerResolution) {
    test::FontSpec spec = test::colorFontSpec();
    spec.glyphs[2].rects = {{-2000, -2000, 3000, 3000}}; // 5 em square
    m_h.resources().mount("app:/huge/", std::make_shared<test::MemoryMount>(
                                            std::initializer_list<std::pair<const std::string, std::string>>{
                                                {"huge.ttf", test::buildFont(spec)},
                                            }));
    apply(R"(ui.theme { fonts = { fallback = { "app:/huge/huge.ttf" } } })");
    constexpr float pixels = 400.0f; // 2000 pixels square
    ImFontBaked* baked = regularFace()->GetFontBaked(pixels);
    const float advance = baked->GetCharAdvance(static_cast<ImWchar>(test::colorCharacter));
    const ImFontGlyph* glyph = baked->FindGlyph(static_cast<ImWchar>(test::colorCharacter));
    ASSERT_TRUE(glyph->Colored);
    EXPECT_EQ(glyph->AdvanceX, advance);
    EXPECT_NEAR(glyph->X1 - glyph->X0, 5.0f * pixels, 0.02f * 5.0f * pixels);
    const ImTextureData* tex = ImGui::GetIO().Fonts->TexData;
    EXPECT_LE((glyph->U1 - glyph->U0) * static_cast<float>(tex->Width), 1024.5f);
    EXPECT_LE((glyph->V1 - glyph->V0) * static_cast<float>(tex->Height), 1024.5f);
    EXPECT_GT((glyph->U1 - glyph->U0) * static_cast<float>(tex->Width), 900.0f);
}

// After a theme's own fallbacks: a fallback that has the character draws it.
TEST_F(ColorGlyphsTest, TheThemesFallbacksComeFirst) {
    test::FontSpec spec = test::colorFontSpec();
    spec.colorGlyphs.clear(); // the same glyphs, without color
    m_h.resources().mount("app:/plain/", std::make_shared<test::MemoryMount>(
                                             std::initializer_list<std::pair<const std::string, std::string>>{
                                                 {"plain.ttf", test::buildFont(spec)},
                                             }));
    apply(R"(ui.theme { fonts = { fallback = { "app:/plain/plain.ttf" } } })");
    const ImFontGlyph* glyph = glyphOf(test::colorCharacter);
    EXPECT_TRUE(glyph->Visible);
    EXPECT_FALSE(glyph->Colored);
    EXPECT_FALSE(emojiFontRead(testEmoji));
}

namespace {

class MissingEmojiFontTest : public ColorGlyphsTest {
protected:
    MissingEmojiFontTest() : ColorGlyphsTest{{"system:/fonts/no-such-emoji.ttf"}} {}
};

} // namespace

// The emoji font isn't there (another OS, system fonts off as in every test): the emoji shows as missing, quietly,
// and the joiners still draw nothing.
TEST_F(MissingEmojiFontTest, NoEmojiFontMeansMissingGlyphs) {
    const ImFontBaked* baked = regularFace()->GetFontBaked(glyphPixels);
    ::testing::internal::CaptureStderr();
    const ImFontGlyph* glyph = glyphOf(test::colorCharacter);
    EXPECT_EQ(::testing::internal::GetCapturedStderr(), "");
    EXPECT_TRUE(emojiFontRead("system:/fonts/no-such-emoji.ttf"));
    EXPECT_EQ(glyph, &baked->Glyphs[baked->FallbackGlyphIndex]);
    EXPECT_EQ(glyphOf(0xFE0F)->AdvanceX, 0.0f);
}

namespace {

class MissingAppEmojiFontTest : public ColorGlyphsTest {
protected:
    MissingAppEmojiFontTest() : ColorGlyphsTest{{"app:/fonts/no-such-emoji.ttf"}} {}
};

} // namespace

// One the app names that isn't there is a mistake: said once.
TEST_F(MissingAppEmojiFontTest, AMissingFontTheAppNamesIsLogged) {
    ::testing::internal::CaptureStderr();
    EXPECT_FALSE(glyphOf(test::colorCharacter)->Colored);
    EXPECT_FALSE(mediumFace()->GetFontBaked(glyphPixels)->FindGlyph(static_cast<ImWchar>(test::colorCharacter))->Colored);
    const std::string printed = ::testing::internal::GetCapturedStderr();
    EXPECT_NE(printed.find("the emoji font: font 'app:/fonts/no-such-emoji.ttf' not found"), std::string::npos)
        << printed;
    EXPECT_EQ(printed.find("emoji font"), printed.rfind("emoji font")) << printed;
}

// setEmojiFonts() applies from the next resetFontLibrary(): the fonts loaded before read the ones named then.
TEST_F(ColorGlyphsTest, TheEmojiFontNamedLaterIsReadAfterTheNextReset) {
    setEmojiFonts({"app:/fonts/no-such-emoji.ttf"});
    EXPECT_TRUE(glyphOf(test::colorCharacter)->Colored);
    EXPECT_EQ(m_fonts->reads("emoji.ttf"), 1);
}

namespace {

/// Two emoji fonts: first.ttf has colorCharacter alone, emoji.ttf (after it) all of colorFontSpec()'s.
class TwoEmojiFontsTest : public ColorGlyphsTest {
protected:
    TwoEmojiFontsTest() : ColorGlyphsTest{{"app:/fonts/first.ttf", std::string{testEmoji}}} {}
};

} // namespace

// An emoji comes from the first font that has it; each font is read when it is first asked for one, so the second only
// for an emoji the first lacks.
TEST_F(TwoEmojiFontsTest, EachIsReadOnlyForWhatTheOnesBeforeItLack) {
    ASSERT_EQ(m_h.run("root = Column { Text { text = 'Hello \\u{FE0F}' } }"), "");
    m_h.renderFrame("root");
    EXPECT_FALSE(emojiFontRead("app:/fonts/first.ttf"));
    EXPECT_FALSE(emojiFontRead(testEmoji));

    EXPECT_TRUE(glyphOf(test::colorCharacter)->Colored);
    EXPECT_TRUE(emojiFontRead("app:/fonts/first.ttf"));
    EXPECT_FALSE(emojiFontRead(testEmoji));
    EXPECT_EQ(m_fonts->reads("first.ttf"), 1);
    EXPECT_EQ(m_fonts->reads("emoji.ttf"), 0);

    // One the first lacks: from the second, which is read now, once.
    EXPECT_TRUE(glyphOf(test::mixedCharacter)->Colored);
    EXPECT_TRUE(mediumFace()->GetFontBaked(glyphPixels)->FindGlyph(static_cast<ImWchar>(test::mixedCharacter))->Colored);
    EXPECT_TRUE(emojiFontRead(testEmoji));
    EXPECT_EQ(m_fonts->reads("emoji.ttf"), 1);
    EXPECT_EQ(m_fonts->reads("first.ttf"), 1);
}

namespace {

/// The first of two emoji fonts missing or broken: `first` (in app:/fonts/), then emoji.ttf.
class FirstEmojiFontUnusableTest : public ColorGlyphsTest, public ::testing::WithParamInterface<const char*> {
protected:
    FirstEmojiFontUnusableTest() : ColorGlyphsTest{{std::string{"app:/fonts/"} + GetParam(), std::string{testEmoji}}} {}
};

} // namespace

// The first emoji font can't be used (missing, or not a font): the emoji come from the second, read once. (That the
// first is logged is AMissingFontTheAppNamesIsLogged's: both go through the same read.)
TEST_P(FirstEmojiFontUnusableTest, TheSecondDrawsTheEmoji) {
    EXPECT_TRUE(glyphOf(test::colorCharacter)->Colored);
    EXPECT_TRUE(glyphOf(test::mixedCharacter)->Colored);
    EXPECT_TRUE(emojiFontRead(std::string{"app:/fonts/"} + GetParam()));
    EXPECT_TRUE(emojiFontRead(testEmoji));
    EXPECT_EQ(m_fonts->reads(GetParam()), 1);
    EXPECT_EQ(m_fonts->reads("emoji.ttf"), 1);
}

INSTANTIATE_TEST_SUITE_P(MissingOrBroken, FirstEmojiFontUnusableTest,
                         ::testing::Values("no-such-emoji.ttf", "broken.ttf"));
