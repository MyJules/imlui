// TextLayout (imlui.widgets.text_layout): a text in one font has the lines text::text() gives it, parts don't change
// where a text wraps, the parts of a line share a baseline, and offsets and positions agree.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.test.headless_frame;
import imlui.theme.dpi;
import imlui.theme.font_library;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.widgets;
import imlui.text.text_layout;

using namespace imlui;

namespace {

class TextLayoutTest : public ::testing::TestWithParam<float> {
protected:
    void SetUp() override {
        setContentScale(GetParam());
        m_h = std::make_unique<test::HeadlessFrame>();
        reapplyTheme(); // the content scale in ImGui's style
        ImGui::NewFrame();
        pushFont(TextStyle::BodyMedium);
    }
    void TearDown() override {
        ImGui::PopFont();
        ImGui::Render();
        m_h.reset();
        setContentScale(1.0f);
    }

    static text::TextRun run(std::size_t begin, std::size_t end, ImFont* face = font(TextStyle::BodyMedium),
                             float size = linePixels(TextStyle::BodyMedium)) {
        text::TextRun r;
        r.begin = static_cast<std::uint32_t>(begin);
        r.end = static_cast<std::uint32_t>(end);
        r.font = face;
        r.size = size;
        r.ascent = text::textAscent(face, size);
        r.advance = std::round(size * 20.0f / 14.0f);
        return r;
    }
    /// `text` cut into runs of the same font at `cuts`.
    static text::TextLayout layout(std::string_view text, float wrap, std::vector<std::size_t> cuts = {}) {
        std::vector<text::TextRun> runs;
        std::size_t at = 0;
        cuts.push_back(text.size());
        for (const std::size_t cut : cuts) {
            if (cut > at) runs.push_back(run(at, cut));
            at = std::max(at, cut);
        }
        text::TextRun base = run(0, 0);
        base.advance = lineAdvance(TextStyle::BodyMedium);
        for (text::TextRun& r : runs)
            r.advance = base.advance;
        text::TextLayout l;
        l.build(text, std::move(runs), base, wrap);
        return l;
    }
    static std::vector<std::string> linesOf(std::string_view text, const text::TextLayout& l) {
        std::vector<std::string> out;
        for (const text::TextLayout::Line& line : l.lines())
            out.emplace_back(text.substr(line.begin, line.end - line.begin));
        return out;
    }

    std::unique_ptr<test::HeadlessFrame> m_h;
};

std::string scaleName(const ::testing::TestParamInfo<float>& info) {
    return info.param == 1.0f ? "1x" : info.param == 1.5f ? "1_5x" : "2x";
}

} // namespace

INSTANTIATE_TEST_SUITE_P(Scales, TextLayoutTest, ::testing::Values(1.0f, 1.5f, 2.0f), scaleName);

TEST_P(TextLayoutTest, WrapsLikePlainTextWhereverThePartsAre) {
    std::mt19937 random{11};
    constexpr std::array<std::string_view, 18> pieces{"word",
                                                      "a",
                                                      "longerword",
                                                      " ",
                                                      " ",
                                                      " ",
                                                      "  ",
                                                      "\t",
                                                      "\n",
                                                      ".",
                                                      ", ",
                                                      "3.14",
                                                      "\xC3\xA9t\xC3\xA9",
                                                      "\xE4\xB8\xAD\xE6\x96\x87",
                                                      "!",
                                                      "\"x\"",
                                                      "\r\n",
                                                      "averyverylongwordthatfitsnoline"};
    for (int i = 0; i < 2500; ++i) {
        std::string text;
        std::vector<std::size_t> cuts;
        for (std::uint32_t n = random() % 30; n > 0; --n) {
            text += pieces[random() % pieces.size()];
            if (random() % 3 == 0) cuts.push_back(text.size());
            // A cut inside a word, between characters.
            if (text.size() > 2 && random() % 4 == 0 && static_cast<unsigned char>(text[text.size() - 1]) < 0x80)
                cuts.push_back(text.size() - 1);
        }
        std::ranges::sort(cuts);
        const float wrap = random() % 5 == 0 ? 0.0f : dp(static_cast<float>(random() % 160 + 1));
        std::vector<std::string> expected;
        for (const std::string_view line : text::textLines(text, wrap))
            expected.emplace_back(line);
        const text::TextLayout l = layout(text, wrap, cuts);
        ASSERT_EQ(linesOf(text, l), expected) << "wrapped at " << wrap << ": " << text;
        const ImVec2 size = text::textBlockSize(text, TextStyle::BodyMedium, wrap);
        ASSERT_NEAR(l.size().x, size.x, 1.0f) << text;
        ASSERT_EQ(l.size().y, size.y) << text;
    }
}

TEST_P(TextLayoutTest, APartBoundaryInAWordIsNoPlaceToWrap) {
    const std::string text = "aaaa bbbbcccc dddd";
    const float wide = ImGui::CalcTextSize("aaaa bbbbcc").x;
    EXPECT_EQ(linesOf(text, layout(text, wide, {9})), (std::vector<std::string>{"aaaa", "bbbbcccc", "dddd"}));
    // The blanks at the end of a part, and at the start of the next one, end the line.
    const std::string blanks = "aaaa  bbbb";
    EXPECT_EQ(linesOf(blanks, layout(blanks, ImGui::CalcTextSize("aaaa b").x, {5})),
              (std::vector<std::string>{"aaaa", "bbbb"}));
}

TEST_P(TextLayoutTest, PartsOfOneLineShareABaseline) {
    const std::string text = "small BIG small\nnext";
    const float big = std::round(dp(40));
    std::vector<text::TextRun> runs{run(0, 6), run(6, 9, mediumFace(), big), run(9, text.size())};
    const text::TextRun base = run(0, 0);
    text::TextLayout l;
    l.build(text, runs, base, 0.0f);
    ASSERT_EQ(l.lines().size(), 2u);
    const text::TextLayout::Line& first = l.lines()[0];
    EXPECT_EQ(first.baseline, text::textAscent(mediumFace(), big)); // the big part reaches the top
    EXPECT_GT(first.above, base.ascent);
    EXPECT_EQ(first.fragments, 3u);
    EXPECT_EQ(std::floor(first.baseline), first.baseline);
    // The next line is clear of the big part, and of the first one's own spacing.
    EXPECT_GE(l.lines()[1].baseline - l.lines()[1].above, first.baseline + first.below);
    EXPECT_GE(l.lines()[1].baseline - first.baseline, base.advance);
}

TEST_P(TextLayoutTest, OffsetsAndPositionsAgree) {
    const std::string text = "The quick \xC3\xA9 brown f\xE4\xB8\xAD fox\njumps over\n\nthe lazy dog.";
    const text::TextLayout l = layout(text, dp(80), {4, 6, 20});
    for (std::size_t line = 0; line < l.lines().size(); ++line) {
        const text::TextLayout::Line& at = l.lines()[line];
        const auto [top, bottom] = l.band(line);
        EXPECT_EQ(l.lineAt((top + bottom) * 0.5f), line);
        float last = -1.0f;
        for (std::uint32_t o = at.begin; o <= at.end; ++o) {
            if (o < text.size() && (static_cast<unsigned char>(text[o]) & 0xC0) == 0x80) continue;
            const float x = l.xAt(text, line, o);
            EXPECT_GT(x, last);
            last = x;
            EXPECT_EQ(l.offsetAt(text, line, x), o) << "line " << line;
            if (o < at.end) EXPECT_EQ(l.lineOf(o), line);
        }
        EXPECT_EQ(l.offsetAt(text, line, -100.0f), at.begin);
        EXPECT_EQ(l.offsetAt(text, line, 1.0e6f), at.end);
        EXPECT_NEAR(last, at.width, 0.01f);
    }
    EXPECT_EQ(l.lineAt(-100.0f), 0u);
    EXPECT_EQ(l.lineAt(1.0e6f), l.lines().size() - 1);
}
