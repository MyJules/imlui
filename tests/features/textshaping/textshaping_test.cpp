// The textshaping feature (FEATURES textshaping), in its own program: the core's Shaper is the feature's once it is
// linked, and it takes only the text ImGui would draw wrong; an Arabic word gets its joined forms, a Devanagari vowel
// sign goes before its consonant, Hebrew in an English line (and English in a Hebrew one) is put in display order;
// lines wrap and text is cut only between clusters; measuring agrees with drawing; a text is shaped once, whatever
// its size; a face's glyph font goes with it; a Text element draws shaped text; an editor's carets, hits and selections
// on a shaped line. The scripts' fonts are the system's, named in the theme's fallback as an app does (Segoe UI,
// Nirmala UI, Arial): a test is skipped where they aren't there.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.draw.primitives;
import imlui.features.linked;
import imlui.features.textshaping.layout;
import imlui.features.textshaping.shaper;
import imlui.features.textshaping.unicode;
import imlui.lua.errors;
import imlui.test.headless_frame;
import imlui.text.edit_buffer;
import imlui.text.shaping;
import imlui.text.text;
import imlui.theme.color_font;
import imlui.theme.font_library;
import imlui.theme.system_fonts;
import imlui.theme.theme;
import imlui.theme.typography;
import stb_truetype;

using namespace imlui;

namespace {

constexpr std::string_view segoeUi = "system:/fonts/segoeui.ttf";
constexpr std::string_view nirmala = "system:/fonts/Nirmala.ttc";
constexpr std::string_view arial = "system:/fonts/arial.ttf";

/// A glyph of a shaped line as the font has it: which of the face's sources, and its glyph there.
struct FontGlyph {
    int source = 0;
    int glyph = 0;
    friend bool operator==(const FontGlyph&, const FontGlyph&) = default;
};

class TextShapingTest : public ::testing::Test {
protected:
    std::function<void()> m_draw; ///< what a frame draws after the tree
    test::HeadlessFrame m_h{{.builtins = true, .systemFonts = true, .afterTree = [this] {
                                 if (m_draw) m_draw();
                             }}};

    void SetUp() override { ASSERT_EQ(m_h.run("root = Column {}"), ""); }

    /// The regular face with `fonts` (system font names) as the theme's fallback; null when one isn't on this machine.
    ImFont* faceWith(std::initializer_list<std::string_view> fonts) {
        // A theme leaves out a system font that isn't there without an error, so ask.
        if (!std::ranges::all_of(fonts, systemFontExists)) return nullptr;
        std::string list;
        for (const std::string_view f : fonts)
            list += std::format("'{}', ", f);
        luaui::clearErrors();
        if (!m_h.run(std::format("ui.theme {{ fonts = {{ fallback = {{ {} }} }} }}", list)).empty()) return nullptr;
        applyPendingTheme();
        if (!luaui::errors().empty()) return nullptr;
        return regularFace();
    }

    /// The glyphs of line `line` of `s` shaped in `face`, as the face's sources have them, in display order.
    static std::vector<FontGlyph> glyphsOf(ImFont* face, std::string_view s, std::size_t line = 0, float wrap = 0) {
        const std::optional<textshaping::ShapedText> shaped = textshaping::shapeText(face, s, wrap);
        std::vector<FontGlyph> out;
        if (!shaped || line >= shaped->lines.size()) return out;
        for (const textshaping::ShapedGlyph& g : shaped->lines[line].glyphs) {
            const std::optional<textshaping::GlyphOfCode> of = textshaping::glyphOfCode(face, g.code);
            out.push_back(of ? FontGlyph{of->source, of->glyph} : FontGlyph{-1, -1});
        }
        return out;
    }

    /// The glyph source `source` of `face` gives `c` alone (its cmap's: no joining, no reordering).
    static FontGlyph nominal(ImFont* face, int source, char32_t c) {
        const std::span<const std::byte> bytes = sourceFontBytes(*face->Sources[source]);
        stbtt::stbtt_fontinfo info{};
        const auto* data = reinterpret_cast<const unsigned char*>(bytes.data());
        if (bytes.empty()) return {source, -1};
        const int offset = stbtt::fontOffsetForIndex(data, static_cast<int>(face->Sources[source]->FontNo));
        if (offset < 0 || stbtt::initFont(&info, data, offset) == 0) return {source, -1};
        return {source, stbtt::findGlyphIndex(&info, static_cast<int>(c))};
    }

    /// The first of `face`'s sources that has `c`, as ImGui picks one for a character.
    static int sourceOf(ImFont* face, char32_t c) {
        for (int i = 0; i < face->Sources.Size; ++i)
            if (nominal(face, i, c).glyph > 0) return i;
        return -1;
    }

    /// `chars` as the face draws each alone, in this order.
    static std::vector<FontGlyph> nominals(ImFont* face, std::u32string_view chars) {
        std::vector<FontGlyph> out;
        for (const char32_t c : chars)
            out.push_back(nominal(face, sourceOf(face, c), c));
        return out;
    }
};

#define SKIP_WITHOUT(face, font)                                                                                       \
    if ((face) == nullptr) GTEST_SKIP() << (font) << " isn't on this machine"

/// Whether every line of `shaped` starts and ends between clusters of `s`.
bool linesAtClusters(const textshaping::ShapedText& shaped, std::string_view s) {
    for (const textshaping::ShapedLine& l : shaped.lines) {
        if (l.begin < s.size() && textshaping::clusterStartIn(s, l.begin) != l.begin) return false;
        if (l.end < s.size() && textshaping::clusterStartIn(s, l.end) != l.end) return false;
    }
    return true;
}

} // namespace

TEST_F(TextShapingTest, IsTheCoresShaperAndTakesOnlyTextThatNeedsIt) {
    ASSERT_NE(linkedFeature("textshaping"), nullptr);
    ASSERT_EQ(text::shaper(), &textshaping::shaper());
    ImFont* face = regularFace();
    const text::Shaper& s = textshaping::shaper();
    EXPECT_FALSE(s.takes(face, "Hello, world"));
    EXPECT_FALSE(s.takes(face, "Grüße, Привет, Ελλάδα, Việt")); // precomposed: ImGui draws them right
    EXPECT_TRUE(s.takes(face, "سلام"));
    EXPECT_TRUE(s.takes(face, "abc שלום"));
    EXPECT_TRUE(s.takes(face, "नमस्ते"));
    EXPECT_TRUE(s.takes(face, "e\xCC\x81"));                        // e + combining acute
    EXPECT_TRUE(s.takes(face, "\xF0\x9F\x87\xAB\xF0\x9F\x87\xB7")); // a flag
    // Untaken text is ImGui's: the same size, and no layout made.
    const std::size_t before = textshaping::shapeCount();
    EXPECT_EQ(text::textExtent(face, 20.0f, "Hello").x,
              face->CalcTextSizeA(20.0f, std::numeric_limits<float>::max(), 0.0f, "Hello").x);
    EXPECT_EQ(textshaping::shapeCount(), before);
}

// Beh three times: initial, medial and final forms, none of them the letter alone, right to left.
TEST_F(TextShapingTest, ArabicLettersJoin) {
    ImFont* face = faceWith({segoeUi});
    SKIP_WITHOUT(face, segoeUi);
    const std::vector<FontGlyph> glyphs = glyphsOf(face, "\u0628\u0628\u0628");
    ASSERT_EQ(glyphs.size(), 3u);
    const FontGlyph alone = nominal(face, sourceOf(face, U'\u0628'), U'\u0628');
    ASSERT_GT(alone.glyph, 0);
    for (const FontGlyph& g : glyphs) {
        EXPECT_EQ(g.source, alone.source);
        EXPECT_NE(g.glyph, alone.glyph);
    }
    EXPECT_NE(glyphs[0].glyph, glyphs[1].glyph);
    EXPECT_NE(glyphs[1].glyph, glyphs[2].glyph);
    EXPECT_NE(glyphs[0].glyph, glyphs[2].glyph);
    // Lam alef: joined, not the two letters alone.
    EXPECT_NE(glyphsOf(face, "\u0644\u0627"), nominals(face, U"\u0627\u0644"));
}

// In an English line the Hebrew word reads right to left; in a Hebrew line (its first strong letter) the English word
// is on the left of the Hebrew one.
TEST_F(TextShapingTest, HebrewAndEnglishAreInDisplayOrder) {
    ImFont* face = faceWith({segoeUi});
    SKIP_WITHOUT(face, segoeUi);
    const auto withoutSpaces = [&](std::vector<FontGlyph> glyphs) {
        std::erase_if(glyphs, [&](const FontGlyph& g) { return g == nominal(face, g.source, U' '); });
        return glyphs;
    };
    EXPECT_EQ(withoutSpaces(glyphsOf(face, "abc \u05D0\u05D1\u05D2 def")), nominals(face, U"abc\u05D2\u05D1\u05D0def"));
    EXPECT_EQ(withoutSpaces(glyphsOf(face, "\u05D0\u05D1\u05D2 abc")), nominals(face, U"abc\u05D2\u05D1\u05D0"));
    // Digits in Hebrew keep their own order (in the Hebrew letters' font, which has them).
    const int hebrew = sourceOf(face, U'\u05D0');
    EXPECT_EQ(withoutSpaces(glyphsOf(face, "\u05D0\u05D1 12")),
              (std::vector<FontGlyph>{nominal(face, hebrew, U'1'), nominal(face, hebrew, U'2'),
                                      nominal(face, hebrew, U'\u05D1'), nominal(face, hebrew, U'\u05D0')}));
}

// Devanagari: the vowel sign i is written after its consonant and drawn before it; ka virama ssa is one conjunct.
TEST_F(TextShapingTest, DevanagariVowelSignGoesFirst) {
    ImFont* face = faceWith({nirmala});
    SKIP_WITHOUT(face, nirmala);
    const std::vector<FontGlyph> glyphs = glyphsOf(face, "\u0915\u093F");
    ASSERT_EQ(glyphs.size(), 2u);
    EXPECT_EQ(glyphs[1], nominal(face, sourceOf(face, U'\u0915'), U'\u0915'));
    EXPECT_NE(glyphs[0], nominal(face, sourceOf(face, U'\u0915'), U'\u0915'));
    EXPECT_LT(glyphsOf(face, "\u0915\u094D\u0937").size(), 3u);
}

// A line too narrow for a word breaks it between clusters, never inside one, and ImGui's wrap position (the shaper's)
// agrees.
TEST_F(TextShapingTest, WrapsBetweenClusters) {
    ImFont* face = faceWith({nirmala, segoeUi});
    SKIP_WITHOUT(face, "Nirmala UI and Segoe UI");
    for (const std::string_view s : {"\u0915\u094D\u0937\u093F\u0915\u094D\u0937\u093F\u0915\u094D\u0937\u093F",
                                     "\u0628\u0650\u0628\u0650\u0628\u0650\u0628\u0650",
                                     "e\xCC\x81"
                                     "e\xCC\x81"
                                     "e\xCC\x81"}) {
        const std::optional<textshaping::ShapedText> one = textshaping::shapeText(face, s, 0.0f);
        ASSERT_TRUE(one.has_value());
        ASSERT_EQ(one->lines.size(), 1u);
        for (const float wrap : {0.01f, one->width / 3.0f, one->width / 2.0f}) {
            const std::optional<textshaping::ShapedText> wrapped = textshaping::shapeText(face, s, wrap);
            ASSERT_TRUE(wrapped.has_value());
            EXPECT_GT(wrapped->lines.size(), 1u) << s;
            EXPECT_TRUE(linesAtClusters(*wrapped, s)) << s;
            const char* at = text::wordWrapPosition(face, 20.0f, s, wrap * 20.0f);
            const auto offset = static_cast<std::size_t>(at - s.data());
            EXPECT_GT(offset, 0u);
            EXPECT_EQ(textshaping::clusterStartIn(s, offset), offset) << s;
        }
    }
}

// fitText cuts a line too long for its width between clusters (before the ellipsis).
TEST_F(TextShapingTest, FitTextCutsBetweenClusters) {
    ImFont* face = faceWith({nirmala});
    SKIP_WITHOUT(face, nirmala);
    const std::string s = "\u0915\u094D\u0937\u093F\u0915\u094D\u0937\u093F\u0915\u094D\u0937\u093F\u0915\u094D\u0937";
    const float full = draw::measure(TextStyle::BodyMedium, s).x;
    const std::string ellipsis = draw::ellipsis(TextStyle::BodyMedium);
    for (const float part : {0.3f, 0.5f, 0.8f}) {
        const std::string fit = draw::fitText(TextStyle::BodyMedium, s, full * part);
        ASSERT_TRUE(fit.ends_with(ellipsis)) << fit;
        const std::size_t cut = fit.size() - ellipsis.size();
        EXPECT_LT(cut, s.size());
        EXPECT_EQ(textshaping::clusterStartIn(s, cut), cut);
        EXPECT_LE(draw::measure(TextStyle::BodyMedium, fit).x, full * part + 1.0f);
    }
}

// The size measured is the layout's, and the glyphs drawn are inside it: one quad a visible glyph.
TEST_F(TextShapingTest, MeasuringAgreesWithDrawing) {
    ImFont* face = faceWith({segoeUi});
    SKIP_WITHOUT(face, segoeUi);
    constexpr std::string_view s = "abc \u05D0\u05D1\u05D2 \u0633\u0644\u0627\u0645";
    constexpr float size = 24.0f;
    const std::optional<textshaping::ShapedText> shaped = textshaping::shapeText(face, s, 0.0f);
    ASSERT_TRUE(shaped.has_value());
    const ImVec2 extent = text::textExtent(face, size, s);
    EXPECT_FLOAT_EQ(extent.x, shaped->width * size);
    EXPECT_FLOAT_EQ(extent.y, size);
    const ImVec2 wrapped = text::textExtent(face, size, s, shaped->width * size * 0.6f);
    const std::size_t lines = textshaping::shapeText(face, s, shaped->width * 0.6f)->lines.size();
    EXPECT_GE(lines, 2u);
    EXPECT_FLOAT_EQ(wrapped.y, static_cast<float>(lines) * size);
    std::size_t quads = 0;
    ImVec2 lo{std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
    ImVec2 hi{-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max()};
    m_draw = [&] {
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        const int before = dl->VtxBuffer.Size;
        text::addText(dl, face, size, {100.0f, 100.0f}, 0xFFFFFFFFu, s);
        for (int i = before; i < dl->VtxBuffer.Size; ++i) {
            lo = {std::min(lo.x, dl->VtxBuffer[i].pos.x), std::min(lo.y, dl->VtxBuffer[i].pos.y)};
            hi = {std::max(hi.x, dl->VtxBuffer[i].pos.x), std::max(hi.y, dl->VtxBuffer[i].pos.y)};
        }
        quads = static_cast<std::size_t>(dl->VtxBuffer.Size - before) / 4;
    };
    m_h.renderFrame("root");
    m_draw = nullptr;
    std::size_t visible = 0;
    for (const textshaping::ShapedGlyph& g : shaped->lines[0].glyphs) {
        const ImFontGlyph* glyph = shaped->glyphFont->GetFontBaked(size)->FindGlyph(g.code);
        if (glyph && glyph->Visible) ++visible;
    }
    EXPECT_EQ(quads, visible);
    EXPECT_GE(lo.x, 100.0f - 0.2f * size);
    EXPECT_LE(hi.x, 100.0f + extent.x + 0.2f * size);
    EXPECT_GE(lo.y, 100.0f - 0.2f * size);
    EXPECT_LE(hi.y, 100.0f + size + 0.2f * size);
}

// A text is shaped once: the layout serves every frame and every size, a new wrap (over the size) or text is another.
TEST_F(TextShapingTest, ShapesATextOnce) {
    ImFont* face = faceWith({segoeUi});
    SKIP_WITHOUT(face, segoeUi);
    const std::size_t start = textshaping::shapeCount();
    (void)text::textExtent(face, 20.0f, "\u05E9\u05DC\u05D5\u05DD once");
    EXPECT_EQ(textshaping::shapeCount(), start + 1);
    (void)text::textExtent(face, 20.0f, "\u05E9\u05DC\u05D5\u05DD once");
    (void)text::textExtent(face, 31.0f, "\u05E9\u05DC\u05D5\u05DD once");
    EXPECT_EQ(textshaping::shapeCount(), start + 1);
    (void)text::textExtent(face, 20.0f, "\u05E9\u05DC\u05D5\u05DD once", 40.0f);
    (void)text::textExtent(face, 40.0f, "\u05E9\u05DC\u05D5\u05DD once", 80.0f); // the same wrap over the size
    EXPECT_EQ(textshaping::shapeCount(), start + 2);
    (void)text::textExtent(face, 20.0f, "\u05E9\u05DC\u05D5\u05DD twice");
    EXPECT_EQ(textshaping::shapeCount(), start + 3);
    EXPECT_GE(textshaping::shapedCacheSize(), 3u);
}

// A face's glyph font is made on its first shaped text and removed with it, when the font library removes the face (a
// set after the last that used it).
TEST_F(TextShapingTest, AGlyphFontGoesWithItsFace) {
    ImFont* face = faceWith({segoeUi});
    SKIP_WITHOUT(face, segoeUi);
    ASSERT_NE(textshaping::shapeText(face, "\u05E9\u05DC\u05D5\u05DD", 0.0f), std::nullopt);
    ImFont* glyphs = textshaping::glyphFontOf(face);
    ASSERT_NE(glyphs, nullptr);
    ImFontAtlas* atlas = face->OwnerAtlas;
    EXPECT_TRUE(atlas->Fonts.contains(glyphs));
    const ImGuiID glyphsId = glyphs->FontId;
    ImFont* other = faceWith({nirmala});
    SKIP_WITHOUT(other, nirmala);
    ASSERT_NE(other, face);
    EXPECT_EQ(textshaping::glyphFontOf(face), glyphs); // the face is kept for a set more
    ASSERT_NE(faceWith({nirmala, segoeUi}), nullptr);
    EXPECT_EQ(textshaping::glyphFontOf(face), nullptr);
    for (ImFont* f : atlas->Fonts)
        EXPECT_NE(f->FontId, glyphsId);
    EXPECT_EQ(textshaping::shapedCacheSize(), 0u);
}

// A Text element measures and draws through the shaper.
TEST_F(TextShapingTest, TextElementIsShaped) {
    ImFont* face = faceWith({segoeUi});
    SKIP_WITHOUT(face, segoeUi);
    const std::size_t start = textshaping::shapeCount();
    ASSERT_EQ(m_h.run("root = Column { Text { text = 'abc \u05D0\u05D1\u05D2 \u0633\u0644\u0627\u0645' } }"), "");
    m_h.renderFrames("root", 2);
    EXPECT_GT(textshaping::shapeCount(), start);
    EXPECT_NE(textshaping::glyphFontOf(regularFace()), nullptr);
}

// A walk over a wrapped paragraph's lines (text::textLines(), the snackbar's) asks for each line's end with the rest of
// the paragraph: the paragraph is shaped once, and the lines are its layout's, not one layout for every rest.
TEST_F(TextShapingTest, AWrappedParagraphIsShapedOnceForItsLines) {
    ImFont* face = regularFace();
    std::string s;
    for (int i = 0; i < 60; ++i)
        s += "Cafe\u0301 cre\u0300me ";
    constexpr float size = 20.0f, wrapWidth = 150.0f;
    const std::size_t start = textshaping::shapeCount();
    std::vector<std::pair<std::size_t, std::size_t>> walked;
    for (int frame = 0; frame < 2; ++frame) {
        walked.clear();
        const char* p = s.data();
        const char* end = p + s.size();
        while (p < end) {
            const char* eol = text::wordWrapPosition(face, size, {p, static_cast<std::size_t>(end - p)}, wrapWidth);
            ASSERT_GT(eol, p);
            walked.emplace_back(static_cast<std::size_t>(p - s.data()), static_cast<std::size_t>(eol - s.data()));
            p = eol;
            while (p < end && *p == ' ')
                ++p;
        }
    }
    EXPECT_EQ(textshaping::shapeCount(), start + 1);
    const std::optional<textshaping::ShapedText> whole = textshaping::shapeText(face, s, wrapWidth / size);
    ASSERT_TRUE(whole.has_value());
    ASSERT_GT(whole->lines.size(), 10u);
    ASSERT_EQ(walked.size(), whole->lines.size());
    for (std::size_t i = 0; i < walked.size(); ++i) {
        EXPECT_EQ(walked[i].first, whole->lines[i].begin) << i;
        EXPECT_EQ(walked[i].second, whole->lines[i].end) << i;
    }
}

// text::textLines() decides once for the whole text who wraps it, instead of asking at every line with the rest of the
// text (which scanned the rest each time): a long text the shaper doesn't take wraps exactly as ImGui's walk wraps it,
// no layout made; in a text the shaper takes, every line is the shaper's, its plain paragraphs' too, as the text is
// measured and drawn.
TEST_F(TextShapingTest, TextLinesWrapsAWholeTextOneWay) {
    ImFont* face = font(TextStyle::BodyMedium);
    const float size = fontPixels(TextStyle::BodyMedium);
    constexpr float wrapWidth = 180.0f;
    std::string plain;
    for (int i = 0; i < 400; ++i)
        plain +=
            std::format("Word {} \u041F\u0440\u0438\u0432\u0435\u0442 and more words{}", i, i % 9 == 0 ? "\n" : " ");
    plain += "end";
    ASSERT_FALSE(text::shapes(face, plain));
    // ImGui's walk (ImFontCalcTextSizeEx), as textLines() made it with ImGui's wrap position.
    std::vector<std::string_view> imgui;
    {
        const char* p = plain.data();
        const char* end = p + plain.size();
        const char* start = p;
        const char* eol = nullptr;
        while (p < end) {
            if (!eol) eol = face->CalcWordWrapPosition(size, p, end, wrapWidth);
            if (p >= eol) {
                imgui.emplace_back(start, static_cast<std::size_t>(p - start));
                while (p < end && (*p == ' ' || *p == '\t'))
                    ++p;
                if (p < end && *p == '\n') ++p;
                start = p;
                eol = nullptr;
                continue;
            }
            const char c = *p++;
            while (p < end && (static_cast<unsigned char>(*p) & 0xC0) == 0x80)
                ++p;
            if (c == '\n') {
                imgui.emplace_back(start, static_cast<std::size_t>(p - 1 - start));
                start = p;
            }
        }
        imgui.emplace_back(start, static_cast<std::size_t>(p - start)); // "end"
    }
    ASSERT_GT(imgui.size(), 400u);

    std::string mixed = "cafe\u0301 first\n";
    for (int i = 0; i < 20; ++i)
        mixed += std::format("AVAVAV plain words to wrap {}{}", i, i % 5 == 4 ? "\n" : " ");
    mixed += "end";
    ASSERT_TRUE(text::shapes(face, mixed));
    ASSERT_FALSE(text::shapes(face, std::string_view{mixed}.substr(mixed.find('\n'))));

    std::vector<std::string_view> plainLines, mixedLines;
    std::size_t plainShapes = 0;
    m_draw = [&] {
        ImGui::PushFont(face, size);
        const std::size_t before = textshaping::shapeCount();
        plainLines = text::textLines(plain, wrapWidth);
        plainShapes = textshaping::shapeCount() - before;
        mixedLines = text::textLines(mixed, wrapWidth);
        ImGui::PopFont();
    };
    m_h.renderFrame("root");
    m_draw = nullptr;
    EXPECT_EQ(plainLines, imgui);
    EXPECT_EQ(plainShapes, 0u);
    const std::optional<textshaping::ShapedText> whole = textshaping::shapeText(face, mixed, wrapWidth / size);
    ASSERT_TRUE(whole.has_value());
    ASSERT_EQ(mixedLines.size(), whole->lines.size());
    for (std::size_t i = 0; i < mixedLines.size(); ++i) {
        EXPECT_EQ(static_cast<std::size_t>(mixedLines[i].data() - mixed.data()), whole->lines[i].begin) << i;
        EXPECT_EQ(static_cast<std::size_t>(mixedLines[i].data() - mixed.data()) + mixedLines[i].size(),
                  whole->lines[i].end)
            << i;
    }
}

// Regional indicators pair into flags from the start of their run however long it is, and what extends a cluster (a
// variation selector) between two doesn't end the run: cutting (clusterStartIn) and the layout's lines agree.
TEST_F(TextShapingTest, FlagsPairAlikeInARunOfAnyLength) {
    constexpr std::string_view indicator = "\U0001F1E6"; // four bytes
    std::string run;
    for (int i = 0; i < 151; ++i)
        run += indicator;
    for (std::size_t k = 0; k < 151; ++k)
        EXPECT_EQ(textshaping::clusterStartIn(run, 4 * k), 4 * (k - k % 2)) << k;
    const std::optional<textshaping::ShapedText> wrapped = textshaping::shapeText(regularFace(), run, 0.01f);
    ASSERT_TRUE(wrapped.has_value());
    EXPECT_EQ(wrapped->lines.size(), 76u);
    EXPECT_TRUE(linesAtClusters(*wrapped, run));
    const std::string selected = std::string{indicator} + "\uFE0F" + std::string{indicator};
    EXPECT_EQ(textshaping::clusterStartIn(selected, 7), 0u);
    const std::optional<textshaping::ShapedText> one = textshaping::shapeText(regularFace(), selected, 0.01f);
    ASSERT_TRUE(one.has_value());
    EXPECT_EQ(one->lines.size(), 1u);
}

// A shaped text's height counts the lines ImGui counts: a last line after a '\n' only when it takes room (not one of
// only '\r'), which is still drawn.
TEST_F(TextShapingTest, CountsTheLinesImGuiCounts) {
    ImFont* face = regularFace();
    for (const std::string_view s : {"e\u0301\n\r", "e\u0301\r\n\r", "e\u0301\n\r\r", "e\u0301\n", "e\u0301\n\n",
                                     "e\u0301\n\n\r", "e\u0301\n\re\u0301", "e\u0301\r"}) {
        ASSERT_TRUE(text::shaper()->takes(face, s));
        const float imgui =
            face->CalcTextSizeA(20.0f, std::numeric_limits<float>::max(), 0.0f, s.data(), s.data() + s.size()).y;
        EXPECT_EQ(text::textExtent(face, 20.0f, s).y, imgui) << testing::PrintToString(std::string{s});
    }
    const std::optional<textshaping::ShapedText> shaped = textshaping::shapeText(face, "e\u0301\n\r", 0.0f);
    ASSERT_TRUE(shaped.has_value());
    EXPECT_EQ(shaped->lines.size(), 2u);
    EXPECT_TRUE(shaped->lastUncounted);
}

// Every line of a text the shaper takes is drawn by it, a line it wouldn't take alone too: a plain Latin line of a
// wrapped paragraph is drawn kerned, as it was measured and wrapped, not wider by ImGui's advances.
TEST_F(TextShapingTest, EveryLineOfAShapedTextIsDrawnAsMeasured) {
    constexpr std::string_view first = "AVAVAVAVAVAVAVAVAVAVAVAVAV";
    const std::string s = std::string{first} + " cafe\u0301";
    ImFont* face = font(TextStyle::BodyMedium);
    const float size = fontPixels(TextStyle::BodyMedium);
    const float shaped = text::textExtent(face, size, first, 0.0f, text::Shaping::Always).x;
    const float plain = text::textExtent(face, size, first).x;
    ASSERT_GT(plain, shaped + 2.0f); // the font kerns AV
    constexpr ImVec2 at{20.0f, 20.0f};
    float right = 0.0f;
    std::size_t lines = 0;
    m_draw = [&] {
        ImGui::SetNextWindowPos({0.0f, 0.0f});
        ImGui::SetNextWindowSize({1000.0f, 600.0f});
        ImGui::Begin("shaped lines");
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const int before = dl->VtxBuffer.Size;
        ImGui::SetCursorScreenPos(at);
        text::textBlock(s, TextStyle::BodyMedium, shaped + 10.0f);
        for (int i = before; i < dl->VtxBuffer.Size; ++i)
            if (dl->VtxBuffer[i].pos.y < at.y + size) right = std::max(right, dl->VtxBuffer[i].pos.x);
        ImGui::End();
        ImGui::PushFont(face, size);
        lines = text::textLines(s, shaped + 10.0f).size();
        ImGui::PopFont();
    };
    m_h.renderFrame("root");
    m_draw = nullptr;
    EXPECT_EQ(lines, 2u);
    EXPECT_LE(right - at.x, shaped + 1.0f);
}

// Shaped text skips its lines outside the clip rect, as ImGui's AddText does; drawn unclipped (a Canvas's turned
// text), every line is.
TEST_F(TextShapingTest, LinesOutsideTheClipRectAreSkipped) {
    ImFont* face = regularFace();
    std::string s;
    for (int i = 0; i < 200; ++i)
        s += "cafe\u0301\n";
    constexpr float size = 20.0f;
    int clipped = 0, unclipped = 0;
    m_draw = [&] {
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        dl->PushClipRect({0.0f, 100.0f}, {1000.0f, 200.0f});
        int before = dl->VtxBuffer.Size;
        text::addText(dl, face, size, {10.0f, 0.0f}, 0xFFFFFFFFu, s);
        clipped = dl->VtxBuffer.Size - before;
        before = dl->VtxBuffer.Size;
        text::addTextUnclipped(dl, face, size, {10.0f, 0.0f}, 0xFFFFFFFFu, s);
        unclipped = dl->VtxBuffer.Size - before;
        dl->PopClipRect();
    };
    m_h.renderFrame("root");
    m_draw = nullptr;
    ASSERT_GT(unclipped, 0);
    EXPECT_EQ(unclipped % 200, 0) << "the same glyphs on every line";
    const int perLine = unclipped / 200;
    // Lines 4 to 10 reach into the clip rect from y 100 to 200 (a line from y = 20 i to 20 i + 20).
    EXPECT_EQ(clipped, 7 * perLine);
}

// A shaped text cut with an ellipsis is cut once for its width: the next frames' fitText() find the cut, and measure
// none of the prefixes the search measured (each a layout the shaper keeps): after the layouts are gone, only the
// text itself is shaped again.
TEST_F(TextShapingTest, FitTextKeepsAShapedCut) {
    std::string s;
    for (int i = 0; i < 20; ++i)
        s += "cafe\u0301 ";
    const float width = draw::measure(TextStyle::BodyMedium, s).x * 0.4f;
    const std::string first = draw::fitText(TextStyle::BodyMedium, s, width);
    ASSERT_FALSE(first.empty());
    const std::size_t shapes = textshaping::shapeCount();
    const std::size_t layouts = textshaping::shapedCacheSize();
    for (int frame = 0; frame < 3; ++frame)
        EXPECT_EQ(draw::fitText(TextStyle::BodyMedium, s, width), first);
    EXPECT_EQ(textshaping::shapeCount(), shapes);
    EXPECT_EQ(textshaping::shapedCacheSize(), layouts);
    textshaping::faceRemoved(nullptr); // the layouts forgotten, as when the cache starts over
    EXPECT_EQ(draw::fitText(TextStyle::BodyMedium, s, width), first);
    EXPECT_EQ(textshaping::shapeCount(), shapes + 1);
    EXPECT_NE(draw::fitText(TextStyle::BodyMedium, s, width * 0.5f), first); // another width, another cut
}

// ---------------------------------------------------------------- an editor's queries: carets, hits, selections

namespace {

/// The cluster boundaries of `s` (its end too): where a caret may be.
std::vector<std::size_t> caretStops(std::string_view s) {
    std::vector<std::size_t> stops;
    for (std::size_t o = 0; o < s.size(); ++o)
        if (textshaping::clusterStartIn(s, o) == o) stops.push_back(o);
    stops.push_back(s.size());
    return stops;
}

constexpr float caretSize = 20.0f;

float caretAt(ImFont* face, std::string_view s, std::size_t offset) {
    return text::caretX(face, caretSize, s, offset, text::Shaping::Always);
}

std::size_t hitAt(ImFont* face, std::string_view s, float x) {
    return text::offsetAtX(face, caretSize, s, x, text::Shaping::Always);
}

std::vector<text::XRange> spansOf(ImFont* face, std::string_view s, std::size_t from, std::size_t to) {
    std::vector<text::XRange> out;
    text::selectionSpans(face, caretSize, s, from, to, out, text::Shaping::Always);
    return out;
}

/// What hits the caret of every stop of `s` give: the stop itself, or (where two stops' carets are at one x, at a
/// change of direction) a stop whose caret is at that x.
void expectHitsRoundTrip(ImFont* face, std::string_view s) {
    for (const std::size_t o : caretStops(s)) {
        const float x = caretAt(face, s, o);
        const std::size_t hit = hitAt(face, s, x);
        EXPECT_TRUE(hit == s.size() || textshaping::clusterStartIn(s, hit) == hit) << hit;
        EXPECT_NEAR(caretAt(face, s, hit), x, 0.001f) << "offset " << o << " hit " << hit;
    }
}

} // namespace

// In left-to-right text the caret moves right at every cluster, the line's end is its width, and a hit at a caret
// gives its offset back; selections are one stretch.
TEST_F(TextShapingTest, CaretXGrowsInLeftToRightText) {
    ImFont* face = regularFace();
    constexpr std::string_view s = "Hello, cafe\u0301 AVA world";
    ASSERT_TRUE(text::shapes(face, s));
    float before = -1.0f;
    for (const std::size_t o : caretStops(s)) {
        const float x = caretAt(face, s, o);
        EXPECT_GT(x, before) << o;
        before = x;
        EXPECT_EQ(hitAt(face, s, x), o);
    }
    EXPECT_FLOAT_EQ(before, text::textExtent(face, caretSize, s, 0.0f, text::Shaping::Always).x);
    EXPECT_EQ(caretAt(face, s, 11), caretAt(face, s, 10)) << "inside e + acute: the cluster's start";
    EXPECT_EQ(hitAt(face, s, -100.0f), 0u);
    EXPECT_EQ(hitAt(face, s, 1.0e5f), s.size());
    const std::vector<text::XRange> spans = spansOf(face, s, 7, 13);
    ASSERT_EQ(spans.size(), 1u);
    EXPECT_FLOAT_EQ(spans[0].min, caretAt(face, s, 7));
    EXPECT_FLOAT_EQ(spans[0].max, caretAt(face, s, 13));
    // Without a shaper's layout, ImGui's advances: the same answers for text the shaper doesn't take.
    EXPECT_FLOAT_EQ(text::caretX(face, caretSize, "abc", 3), text::textExtent(face, caretSize, "abc").x);
}

// Hebrew in an English line: "abc " then the Hebrew word right to left then " def". The caret at the Hebrew word's
// start is at its right edge (its first letter's leading edge), where the space after it starts too.
TEST_F(TextShapingTest, CaretsInHebrewInsideEnglish) {
    ImFont* face = faceWith({segoeUi});
    SKIP_WITHOUT(face, segoeUi);
    constexpr std::string_view s = "abc \u05D0\u05D1\u05D2 def"; // alef 4, bet 6, gimel 8, space 10, def 11
    const auto x = [&](std::size_t o) { return caretAt(face, s, o); };
    EXPECT_EQ(x(0), 0.0f);
    EXPECT_LT(x(0), x(1));
    EXPECT_LT(x(2), x(3));
    EXPECT_LT(x(3), x(8)); // gimel's start is its right edge: the space before it and gimel itself are left of it
    EXPECT_LT(x(8), x(6));
    EXPECT_LT(x(6), x(4));
    EXPECT_FLOAT_EQ(x(4), x(10));
    EXPECT_LT(x(10), x(11));
    EXPECT_LT(x(13), x(14));
    EXPECT_FLOAT_EQ(x(14), text::textExtent(face, caretSize, s).x);
    // A hit at each caret: its offset, but at the Hebrew word's right edge, where the space's caret is too.
    for (const std::size_t o : {0u, 1u, 3u, 6u, 8u, 10u, 11u, 14u})
        EXPECT_EQ(hitAt(face, s, x(o)), o) << o;
    expectHitsRoundTrip(face, s);
    // Halfway into a Hebrew letter from the right: its start; from the left: its end.
    const float alefMid = (x(4) + x(6)) * 0.5f;
    EXPECT_EQ(hitAt(face, s, alefMid + 0.5f), 4u);
    EXPECT_EQ(hitAt(face, s, alefMid - 0.5f), 6u);
    // "c alef bet": c and the space, then (with gimel between, not selected) bet and alef: two stretches.
    const std::vector<text::XRange> spans = spansOf(face, s, 2, 8);
    ASSERT_EQ(spans.size(), 2u);
    EXPECT_FLOAT_EQ(spans[0].min, x(2));
    EXPECT_LT(spans[0].max, spans[1].min);
    EXPECT_FLOAT_EQ(spans[1].min, x(8));
    EXPECT_FLOAT_EQ(spans[1].max, x(4));
    // The Hebrew word and " def" are side by side: one stretch to the line's end.
    const std::vector<text::XRange> rest = spansOf(face, s, 4, 14);
    ASSERT_EQ(rest.size(), 1u);
    EXPECT_FLOAT_EQ(rest[0].max, x(14));
}

// English in a Hebrew line (its first strong letter is Hebrew): visually "abc", a space, bet, alef. The line's end
// (after "abc") is the trailing edge of c, its last cluster in logical order; a hit there gives it back, not the
// space's end, whose caret is at a's leading edge.
TEST_F(TextShapingTest, CaretsInEnglishInsideHebrew) {
    ImFont* face = faceWith({segoeUi});
    SKIP_WITHOUT(face, segoeUi);
    constexpr std::string_view s = "\u05D0\u05D1 abc"; // alef 0, bet 2, space 4, abc 5
    const auto x = [&](std::size_t o) { return caretAt(face, s, o); };
    const float width = text::textExtent(face, caretSize, s).x;
    EXPECT_FLOAT_EQ(x(0), width);
    EXPECT_EQ(x(5), 0.0f);
    EXPECT_LT(x(5), x(6));
    EXPECT_LT(x(6), x(7));
    EXPECT_LT(x(7), x(8));
    EXPECT_LT(x(8), x(4));
    EXPECT_LT(x(4), x(2));
    EXPECT_LT(x(2), x(0));
    for (const std::size_t o : caretStops(s))
        EXPECT_EQ(hitAt(face, s, x(o)), o) << o;
    expectHitsRoundTrip(face, s);
    // Bet, the space and a: a on the left, the space and bet together on its right.
    const std::vector<text::XRange> spans = spansOf(face, s, 2, 6);
    ASSERT_EQ(spans.size(), 2u);
    EXPECT_FLOAT_EQ(spans[0].min, 0.0f);
    EXPECT_FLOAT_EQ(spans[0].max, x(6));
    EXPECT_FLOAT_EQ(spans[1].min, x(8));
    EXPECT_FLOAT_EQ(spans[1].max, x(2));
}

// Lam alef is one glyph in Arial (two in Segoe UI), one HarfBuzz cluster of two clusters: each letter gets half of it,
// lam (first) the right half, so the caret between them is in its middle. Every caret of a joined Arabic word is a
// cluster boundary, right to left.
TEST_F(TextShapingTest, ALigatureIsSharedByItsClusters) {
    ImFont* face = faceWith({arial});
    SKIP_WITHOUT(face, arial);
    constexpr std::string_view lamAlef = "\u0644\u0627";
    ASSERT_EQ(glyphsOf(face, lamAlef).size(), 1u) << "the font has the lam alef ligature";
    const float width = text::textExtent(face, caretSize, lamAlef).x;
    EXPECT_FLOAT_EQ(caretAt(face, lamAlef, 0), width);
    EXPECT_NEAR(caretAt(face, lamAlef, 2), width * 0.5f, 0.001f);
    EXPECT_FLOAT_EQ(caretAt(face, lamAlef, 4), 0.0f);
    expectHitsRoundTrip(face, lamAlef);
    const std::vector<text::XRange> lam = spansOf(face, lamAlef, 0, 2);
    ASSERT_EQ(lam.size(), 1u);
    EXPECT_NEAR(lam[0].min, width * 0.5f, 0.001f);
    EXPECT_FLOAT_EQ(lam[0].max, width);
    constexpr std::string_view salam = "\u0633\u0644\u0627\u0645"; // seen, lam, alef, meem: lam alef inside
    float before = std::numeric_limits<float>::max();
    for (const std::size_t o : caretStops(salam)) {
        const float x = caretAt(face, salam, o);
        EXPECT_LT(x, before) << o;
        before = x;
        EXPECT_EQ(hitAt(face, salam, x), o) << o;
    }
}

// Devanagari: ki is one cluster (ka and the vowel sign drawn before it): one caret stop for it, whatever x is hit.
TEST_F(TextShapingTest, ADevanagariClusterIsOneCaretStop) {
    ImFont* face = faceWith({nirmala});
    SKIP_WITHOUT(face, nirmala);
    constexpr std::string_view s = "\u0915\u093F\u0915\u093F"; // two clusters of 6 bytes
    ASSERT_EQ(caretStops(s), (std::vector<std::size_t>{0, 6, 12}));
    const float width = text::textExtent(face, caretSize, s).x;
    EXPECT_EQ(caretAt(face, s, 0), 0.0f);
    EXPECT_GT(caretAt(face, s, 6), 0.0f);
    EXPECT_LT(caretAt(face, s, 6), width);
    EXPECT_FLOAT_EQ(caretAt(face, s, 12), width);
    for (float x = -5.0f; x < width + 5.0f; x += 0.5f) {
        const std::size_t hit = hitAt(face, s, x);
        EXPECT_TRUE(hit == 0 || hit == 6 || hit == 12) << x << ": " << hit;
    }
    expectHitsRoundTrip(face, s);
    const std::vector<text::XRange> first = spansOf(face, s, 0, 6);
    ASSERT_EQ(first.size(), 1u);
    EXPECT_FLOAT_EQ(first[0].max, caretAt(face, s, 6));
}

// A line's queries shape it once, with its clusters, and its drawing uses that layout too: a line measured first (an
// editor's new line after a keystroke: its width, then its caret) is made with its clusters, not shaped again for them.
TEST_F(TextShapingTest, AnEditedLineIsShapedOnce) {
    ImFont* face = regularFace();
    constexpr std::string_view s = "edited cafe\u0301 line";
    const std::size_t start = textshaping::shapeCount();
    (void)text::textExtent(face, caretSize, s, 0.0f, text::Shaping::Always); // its width, measured first
    for (int frame = 0; frame < 3; ++frame) {
        (void)caretAt(face, s, 7);
        (void)hitAt(face, s, 30.0f);
        (void)spansOf(face, s, 0, 6);
        (void)text::textExtent(face, caretSize, s, 0.0f, text::Shaping::Always);
    }
    EXPECT_EQ(textshaping::shapeCount(), start + 1);
    // Its caret first, then its width and drawing: once too.
    constexpr std::string_view other = "another edited cafe\u0301 line";
    (void)caretAt(face, other, 3);
    (void)text::textExtent(face, caretSize, other, 0.0f, text::Shaping::Always);
    EXPECT_EQ(textshaping::shapeCount(), start + 2);
}

// The layouts' cache is bounded (shapedCacheLimit layouts, shapedCacheBytes) and, when full, drops only what wasn't
// used lately, never every layout at once: a text drawn all the while keeps its layout however many come and go.
TEST_F(TextShapingTest, AFullCacheKeepsWhatIsUsed) {
    ImFont* face = regularFace();
    constexpr std::string_view kept = "kept cafe\u0301 drawn all the while";
    (void)text::textExtent(face, 20.0f, kept);
    const std::size_t start = textshaping::shapeCount();
    const std::size_t others = 3 * textshaping::shapedCacheLimit;
    std::size_t most = 0;
    for (std::size_t i = 0; i < others; ++i) {
        (void)text::textExtent(face, 20.0f, std::format("cafe\u0301 number {}", i));
        if (i % 64 == 0) (void)text::textExtent(face, 20.0f, kept);
        most = std::max(most, textshaping::shapedCacheSize());
    }
    EXPECT_EQ(textshaping::shapeCount(), start + others); // the kept text never again
    EXPECT_LE(most, textshaping::shapedCacheLimit);
    EXPECT_GT(textshaping::shapedCacheSize(), textshaping::shapedCacheLimit / 4); // not emptied
    // The text measured last is still there.
    (void)text::textExtent(face, 20.0f, std::format("cafe\u0301 number {}", others - 1));
    EXPECT_EQ(textshaping::shapeCount(), start + others);
}

// A joiner typed before an emoji makes one cluster of it and the letter before, the caret inside: Backspace erases back
// to that cluster's start, not the letter before it too.
TEST_F(TextShapingTest, BackspaceAfterAJoinerErasesOneCluster) {
    text::EditBuffer b;
    b.setText("ab\U0001F4BB");
    b.moveTo(2);
    ASSERT_TRUE(b.insert("\u200D"));
    ASSERT_NE(b.snap(b.caret()), b.caret()) << "inside a cluster";
    EXPECT_TRUE(b.eraseBackward());
    EXPECT_EQ(b.text(), "a\U0001F4BB");
}
