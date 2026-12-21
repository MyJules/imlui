// The textshaping feature with Twemoji (FEATURES textshaping twemoji), so the emoji are the same on every machine:
// joined emoji are one glyph of the emoji font (a family joined by zero width joiners, a flag, a skin tone, a keycap),
// a variation selector picks the emoji or the text look, the glyphs are drawn in color, and wrapping never splits one.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.features.textshaping.layout;
import imlui.features.textshaping.unicode;
import imlui.test.headless_frame;
import imlui.text.shaping;
import imlui.theme.font_library;

using namespace imlui;

namespace {

constexpr std::string_view family = "\U0001F468\u200D\U0001F469\u200D\U0001F467";
constexpr std::string_view france = "\U0001F1EB\U0001F1F7";
constexpr std::string_view germany = "\U0001F1E9\U0001F1EA";
constexpr std::string_view thumbsUpMedium = "\U0001F44D\U0001F3FD";
constexpr std::string_view keycapOne = "1\uFE0F\u20E3";

class TextShapingEmojiTest : public ::testing::Test {
protected:
    test::HeadlessFrame m_h{{.builtins = true}};

    void SetUp() override { ASSERT_EQ(m_h.run("root = Column {}"), ""); }

    /// The first line of `s` shaped in the regular face.
    static std::vector<textshaping::ShapedGlyph> glyphsOf(std::string_view s) {
        const std::optional<textshaping::ShapedText> shaped = textshaping::shapeText(regularFace(), s, 0.0f);
        if (!shaped || shaped->lines.empty()) return {};
        return shaped->lines[0].glyphs;
    }

    /// Whether glyph `g` comes from an emoji font.
    static bool fromEmojiFont(const textshaping::ShapedGlyph& g) {
        const std::optional<textshaping::GlyphOfCode> of = textshaping::glyphOfCode(regularFace(), g.code);
        return of && of->emoji;
    }

    /// Whether `s` is one glyph, of an emoji font, drawn in color.
    static ::testing::AssertionResult oneColorEmoji(std::string_view s) {
        const std::vector<textshaping::ShapedGlyph> glyphs = glyphsOf(s);
        if (glyphs.size() != 1) return ::testing::AssertionFailure() << glyphs.size() << " glyphs";
        if (!fromEmojiFont(glyphs[0])) return ::testing::AssertionFailure() << "not from an emoji font";
        const ImFontGlyph* glyph =
            textshaping::glyphFontOf(regularFace())->GetFontBaked(40.0f)->FindGlyph(glyphs[0].code);
        if (glyph == nullptr || !glyph->Colored) return ::testing::AssertionFailure() << "not in color";
        return ::testing::AssertionSuccess();
    }
};

} // namespace

TEST_F(TextShapingEmojiTest, AZwjFamilyIsOneGlyph) {
    EXPECT_TRUE(text::shaper()->takes(regularFace(), family));
    EXPECT_TRUE(oneColorEmoji(family));
}

TEST_F(TextShapingEmojiTest, AFlagIsOneGlyph) {
    EXPECT_TRUE(oneColorEmoji(france));
    // Two flags in a row: two glyphs, the regional indicators paired from the start.
    const std::string two = std::string{france} + std::string{germany};
    EXPECT_EQ(glyphsOf(two).size(), 2u);
    EXPECT_EQ(textshaping::clusterStartIn(two, france.size() + 4), france.size());
}

TEST_F(TextShapingEmojiTest, ASkinToneIsOneGlyph) { EXPECT_TRUE(oneColorEmoji(thumbsUpMedium)); }

TEST_F(TextShapingEmojiTest, AKeycapIsOneGlyph) { EXPECT_TRUE(oneColorEmoji(keycapOne)); }

// U+00A9 (©) is in the text font: alone or with variation selector 15 it is the text glyph, with 16 the emoji.
TEST_F(TextShapingEmojiTest, VariationSelectorsPickTheLook) {
    EXPECT_TRUE(oneColorEmoji("\u00A9\uFE0F"));
    const std::vector<textshaping::ShapedGlyph> text = glyphsOf("\u00A9\uFE0E");
    ASSERT_EQ(text.size(), 1u);
    EXPECT_FALSE(fromEmojiFont(text[0]));
    // A character of no script after an emoji is in the text font, not the emoji font before it.
    const std::vector<textshaping::ShapedGlyph> after = glyphsOf("\u00A9\uFE0F \u00A9");
    ASSERT_EQ(after.size(), 3u);
    EXPECT_TRUE(fromEmojiFont(after[0]));
    EXPECT_FALSE(fromEmojiFont(after[1]));
    EXPECT_FALSE(fromEmojiFont(after[2]));
    // And text around an emoji stays in the text font.
    const std::vector<textshaping::ShapedGlyph> mixed = glyphsOf(std::string{"a"} + std::string{family} + "b");
    ASSERT_EQ(mixed.size(), 3u);
    EXPECT_FALSE(fromEmojiFont(mixed[0]));
    EXPECT_TRUE(fromEmojiFont(mixed[1]));
    EXPECT_FALSE(fromEmojiFont(mixed[2]));
}

// Joined emoji too wide for a line together go on lines of their own, each whole.
TEST_F(TextShapingEmojiTest, WrappingKeepsAnEmojiWhole) {
    const std::string s = std::string{family} + std::string{family} + std::string{france} + std::string{thumbsUpMedium};
    const std::optional<textshaping::ShapedText> one = textshaping::shapeText(regularFace(), s, 0.0f);
    ASSERT_TRUE(one.has_value());
    const std::optional<textshaping::ShapedText> wrapped =
        textshaping::shapeText(regularFace(), s, one->width / 4.0f * 1.5f);
    ASSERT_TRUE(wrapped.has_value());
    ASSERT_EQ(wrapped->lines.size(), 4u);
    for (const textshaping::ShapedLine& l : wrapped->lines) {
        EXPECT_EQ(l.glyphs.size(), 1u);
        EXPECT_EQ(textshaping::clusterStartIn(s, l.begin), l.begin);
    }
    EXPECT_EQ(wrapped->lines[1].begin, family.size());
    EXPECT_EQ(wrapped->lines[2].begin, 2 * family.size());
}

// A family joined by zero width joiners is one caret stop: the caret goes from before it to after it, and no x hits
// inside it.
TEST_F(TextShapingEmojiTest, AZwjFamilyIsOneCaretStop) {
    ImFont* face = regularFace();
    const std::string s = std::string{"a"} + std::string{family} + "b";
    const std::size_t after = 1 + family.size();
    constexpr float size = 20.0f;
    const float width = text::textExtent(face, size, s).x;
    const float x0 = text::caretX(face, size, s, 1), x1 = text::caretX(face, size, s, after);
    EXPECT_GT(x0, 0.0f);
    EXPECT_GT(x1, x0);
    EXPECT_LT(x1, width);
    for (float x = -2.0f; x < width + 2.0f; x += 0.5f) {
        const std::size_t hit = text::offsetAtX(face, size, s, x);
        EXPECT_TRUE(hit == 0 || hit == 1 || hit == after || hit == s.size()) << x << ": " << hit;
    }
    EXPECT_EQ(text::offsetAtX(face, size, s, x1 - 1.0f), after);
    EXPECT_EQ(text::offsetAtX(face, size, s, x0 + 1.0f), 1u);
}
