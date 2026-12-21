// EditLayout (imlui.text.edit_layout): an editor's lines, caret, hit testing and selection agree with each other and
// with ImGui's measuring and wrapping, and a long text answers about one place without measuring the rest.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.test.headless_frame;
import imlui.theme.font_library;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.widgets;
import imlui.text.edit_layout;
import imlui.text.text;

using namespace imlui;
using Layout = text::EditLayout;
using Position = Layout::Position;
using Affinity = Layout::Affinity;

namespace {

class EditLayoutTest : public ::testing::Test {
protected:
    void SetUp() override {
        m_h = std::make_unique<test::HeadlessFrame>();
        reapplyTheme();
        ImGui::NewFrame();
        pushFont(TextStyle::BodyMedium);
    }
    void TearDown() override {
        ImGui::PopFont();
        ImGui::Render();
        m_h.reset();
    }

    static Layout::Style style(float wrap = 0.0f, unsigned int bullet = 0) {
        return {.font = font(TextStyle::BodyMedium),
                .size = linePixels(TextStyle::BodyMedium),
                .lineAdvance = lineAdvance(TextStyle::BodyMedium),
                .wrapWidth = wrap,
                .bullet = bullet};
    }
    static Layout layout(std::string_view text, float wrap = 0.0f, unsigned int bullet = 0) {
        Layout l;
        l.update(text, 1, style(wrap, bullet));
        return l;
    }
    /// The sum of ImGui's advances of the characters of text[begin, end).
    static float advances(std::string_view text, std::size_t begin, std::size_t end) {
        ImFontBaked* baked = font(TextStyle::BodyMedium)->GetFontBaked(linePixels(TextStyle::BodyMedium));
        const float scale = linePixels(TextStyle::BodyMedium) / baked->Size;
        float x = 0.0f;
        for (std::size_t at = begin; at < end;) {
            unsigned int c = 0;
            at += static_cast<std::size_t>(ImTextCharFromUtf8(&c, text.data() + at, text.data() + end));
            x += baked->GetCharAdvance(static_cast<ImWchar>(c)) * scale;
        }
        return x;
    }
    static bool boundary(std::string_view text, std::size_t at) {
        return at >= text.size() || (static_cast<unsigned char>(text[at]) & 0xC0) != 0x80;
    }
    static std::vector<std::string> linesOf(std::string_view text, const Layout& l) {
        std::vector<std::string> out;
        for (std::size_t line = 0; line < l.lineCount(); ++line) {
            const Layout::LineRange r = l.lineRange(line);
            out.emplace_back(text.substr(r.begin, r.end - r.begin));
        }
        return out;
    }
    static float advance() { return lineAdvance(TextStyle::BodyMedium); }

    std::unique_ptr<test::HeadlessFrame> m_h;
};

} // namespace

TEST_F(EditLayoutTest, CaretXIsTheSumOfTheAdvances) {
    const std::string text = "Caf\xC3\xA9 \xE4\xB8\xAD\xE6\x96\x87 x\xE2\x82\xAC!";
    const Layout l = layout(text);
    ASSERT_EQ(l.lineCount(), 1u);
    for (std::uint32_t o = 0; o <= text.size(); ++o) {
        if (!boundary(text, o)) continue;
        const Layout::Caret c = l.caretPos({.offset = o});
        EXPECT_NEAR(c.x, advances(text, 0, o), 0.001f) << o;
        EXPECT_EQ(c.y, 0.0f);
        EXPECT_EQ(c.height, linePixels(TextStyle::BodyMedium));
    }
    EXPECT_NEAR(l.size().x, advances(text, 0, text.size()), 0.001f);
    EXPECT_EQ(l.size().y, linePixels(TextStyle::BodyMedium));
}

TEST_F(EditLayoutTest, OffsetAtRoundTripsTheCaret) {
    const std::string text = "The \xC3\xA9t\xC3\xA9 of \xE4\xB8\xAD\xE6\x96\x87 and words\nnext line here\n\nlast";
    for (const float wrap : {0.0f, ImGui::CalcTextSize("The \xC3\xA9t\xC3\xA9 o").x}) {
        const Layout l = layout(text, wrap);
        for (std::uint32_t o = 0; o <= text.size(); ++o) {
            if (!boundary(text, o)) continue;
            for (const Affinity a : {Affinity::Downstream, Affinity::Upstream}) {
                const Layout::Caret c = l.caretPos({.offset = o, .affinity = a});
                const Position back = l.offsetAt(c.x, c.y + 1.0f);
                EXPECT_EQ(back.offset, o) << "wrap " << wrap;
                // Only the end of a wrapped line is Upstream: there the same offset Downstream is the next line's.
                if (back.affinity != a) EXPECT_EQ(l.lineOf(back), l.lineOf({.offset = o, .affinity = a}));
            }
        }
        EXPECT_EQ(l.offsetAt(-50.0f, -50.0f).offset, 0u);
        EXPECT_EQ(l.offsetAt(1.0e6f, 1.0e6f).offset, text.size());
    }
}

TEST_F(EditLayoutTest, ParagraphsMapToLines) {
    const std::string text = "first\nsecond line\n\nfourth";
    const Layout l = layout(text);
    ASSERT_EQ(l.lineCount(), 4u);
    EXPECT_EQ(linesOf(text, l), (std::vector<std::string>{"first", "second line", "", "fourth"}));
    EXPECT_EQ(l.lineRange(1).begin, 6u);
    EXPECT_EQ(l.lineRange(1).next, 18u);
    EXPECT_EQ(l.lineRange(2).begin, 18u);
    EXPECT_EQ(l.lineRange(2).end, 18u);
    EXPECT_EQ(l.lineRange(3).next, text.size());
    EXPECT_EQ(l.lineRange(3).y, 3.0f * advance());
    EXPECT_EQ(l.lineOf({.offset = 5}), 0u); // the end of "first", before its '\n'
    EXPECT_EQ(l.lineOf({.offset = 6}), 1u);
    EXPECT_EQ(l.lineOf({.offset = 18, .affinity = Affinity::Upstream}), 2u); // no soft wrap: affinity doesn't matter
    EXPECT_EQ(l.caretPos({.offset = 18}).y, 2.0f * advance());
    EXPECT_EQ(l.caretPos({.offset = 18}).x, 0.0f);
    EXPECT_EQ(l.lineEnd({.offset = 7}), (Position{.offset = 17}));
    EXPECT_EQ(l.lineStart({.offset = 10}), (Position{.offset = 6}));
    EXPECT_EQ(l.offsetAt(1.0e6f, advance() * 1.5f).offset, 17u);
    EXPECT_EQ(l.size().y, 3.0f * advance() + linePixels(TextStyle::BodyMedium));
}

TEST_F(EditLayoutTest, EmptyTextAndATrailingLineBreak) {
    const Layout empty = layout("");
    EXPECT_EQ(empty.lineCount(), 1u);
    EXPECT_EQ(empty.caretPos({}).x, 0.0f);
    EXPECT_EQ(empty.caretPos({}).y, 0.0f);
    EXPECT_EQ(empty.offsetAt(100.0f, 100.0f), Position{});
    EXPECT_EQ(empty.lineEnd({}), Position{});

    const std::string text = "abc\n";
    const Layout l = layout(text);
    ASSERT_EQ(l.lineCount(), 2u); // an empty last line the caret can be on
    EXPECT_EQ(l.lineOf({.offset = 4}), 1u);
    EXPECT_EQ(l.caretPos({.offset = 4}).y, advance());
    EXPECT_EQ(l.caretPos({.offset = 4}).x, 0.0f);
    EXPECT_EQ(l.offsetBelow({.offset = 1}, l.caretPos({.offset = 1}).x).offset, 4u);
    EXPECT_EQ(l.offsetAt(50.0f, advance() * 5.0f).offset, 4u);
    EXPECT_EQ(l.lineRange(1).begin, 4u);
    EXPECT_EQ(l.lineRange(1).end, 4u);
}

TEST_F(EditLayoutTest, WrapsAsImGuiWrapsEachParagraph) {
    std::mt19937 random{7};
    constexpr std::array<std::string_view, 14> pieces{"word",
                                                      "a",
                                                      "longerword",
                                                      " ",
                                                      "  ",
                                                      "\t",
                                                      "\n",
                                                      ".",
                                                      ", ",
                                                      "3.14",
                                                      "\xC3\xA9t\xC3\xA9",
                                                      "\xE4\xB8\xAD\xE6\x96\x87",
                                                      "\"x\"",
                                                      "averyverylongwordthatfitsnoline"};
    for (int i = 0; i < 1500; ++i) {
        std::string text;
        for (std::uint32_t n = random() % 25; n > 0; --n)
            text += pieces[random() % pieces.size()];
        const float wrap = static_cast<float>(random() % 200 + 1);
        std::vector<std::string> expected;
        for (const std::string_view line : text::textLines(text, wrap))
            expected.emplace_back(line);
        if (!text.empty() && text.back() == '\n') expected.emplace_back(); // the editor's empty last line
        const Layout l = layout(text, wrap);
        ASSERT_EQ(linesOf(text, l), expected) << "wrapped at " << wrap << ": " << text;
        for (std::size_t line = 0; line < l.lineCount(); ++line) {
            const Layout::LineRange r = l.lineRange(line);
            EXPECT_TRUE(boundary(text, r.begin));
            EXPECT_TRUE(boundary(text, r.end));
            EXPECT_NEAR(r.width, advances(text, r.begin, r.end), 0.001f);
            if (line + 1 < l.lineCount()) {
                EXPECT_EQ(l.lineRange(line + 1).begin, r.next);
            } else {
                EXPECT_EQ(r.next, text.size());
            }
        }
    }
}

TEST_F(EditLayoutTest, AWordLongerThanTheWidthIsCutBetweenCharacters) {
    const std::string text = "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9";
    const float wrap = ImGui::CalcTextSize("\xC3\xA9\xC3\xA9\xC3\xA9").x + 1.0f;
    const Layout l = layout(text, wrap);
    EXPECT_EQ(linesOf(text, l),
              (std::vector<std::string>{"\xC3\xA9\xC3\xA9\xC3\xA9", "\xC3\xA9\xC3\xA9\xC3\xA9", "\xC3\xA9\xC3\xA9"}));
    // Narrower than one character: still a character a line.
    const Layout narrow = layout(text, 1.0f);
    EXPECT_EQ(narrow.lineCount(), 8u);
    for (std::size_t line = 0; line < narrow.lineCount(); ++line)
        EXPECT_EQ(narrow.lineRange(line).end - narrow.lineRange(line).begin, 2u);
}

TEST_F(EditLayoutTest, AffinityAtASoftWrap) {
    const std::string text = "hello world";
    const Layout l = layout(text, ImGui::CalcTextSize("hello wo").x);
    ASSERT_EQ(l.lineCount(), 2u);
    EXPECT_EQ(l.lineRange(0).end, 5u);  // what it shows: without the blank it wrapped at
    EXPECT_EQ(l.lineRange(0).next, 6u); // the blank hangs on it
    // End stays on the line, after the blank; the same offset Downstream is the next line's start.
    const Position end = l.lineEnd({.offset = 2});
    EXPECT_EQ(end, (Position{.offset = 6, .affinity = Affinity::Upstream}));
    EXPECT_EQ(l.lineOf(end), 0u);
    EXPECT_EQ(l.caretPos(end).y, 0.0f);
    EXPECT_NEAR(l.caretPos(end).x, advances(text, 0, 6), 0.001f);
    EXPECT_EQ(l.lineOf({.offset = 6}), 1u);
    EXPECT_EQ(l.caretPos({.offset = 6}).x, 0.0f);
    EXPECT_EQ(l.caretPos({.offset = 6}).y, advance());
    EXPECT_EQ(l.lineStart({.offset = 6}), (Position{.offset = 6}));
    EXPECT_EQ(l.lineStart(end), (Position{.offset = 0}));
    // Clicking right of the first line gives its end, Upstream; at the start of the second, Downstream.
    EXPECT_EQ(l.offsetAt(1.0e5f, 1.0f), end);
    EXPECT_EQ(l.offsetAt(-1.0f, advance() + 1.0f), (Position{.offset = 6}));
    // The last line's end is the text's.
    EXPECT_EQ(l.lineEnd({.offset = 7}), (Position{.offset = 11}));
}

TEST_F(EditLayoutTest, UpAndDownKeepTheDesiredX) {
    const std::string text = "short\na much longer line\nmid";
    const Layout l = layout(text);
    const Position longEnd{.offset = 24};
    const float x = l.caretPos(longEnd).x;
    const Position up = l.offsetAbove(longEnd, x);
    EXPECT_EQ(up.offset, 5u); // the end of "short": x is past it
    const Position down = l.offsetBelow(up, x);
    EXPECT_EQ(down, longEnd);                                 // back where it was with the same desired x
    EXPECT_EQ(l.offsetBelow(longEnd, x).offset, text.size()); // past "mid"'s end
    EXPECT_EQ(l.offsetAbove({.offset = 3}, 0.0f).offset, 0u); // from the first line up: the start
    EXPECT_EQ(l.offsetBelow({.offset = 26}, 0.0f).offset, text.size());
    // A column in the middle lands on the closest boundary.
    const float mid = l.caretPos({.offset = 9}).x;
    EXPECT_EQ(l.offsetBelow({.offset = 2}, mid).offset, 9u);
    // A page: as many lines as the height holds, then the text's end.
    EXPECT_EQ(l.offsetPaged({.offset = 0}, 0.0f, advance() * 2.0f).offset, 25u);
    EXPECT_EQ(l.offsetPaged({.offset = 25}, 0.0f, advance() * 10.0f).offset, 25u + 3u);
    EXPECT_EQ(l.offsetPaged({.offset = 28}, 0.0f, -advance() * 10.0f).offset, 0u);
}

TEST_F(EditLayoutTest, SelectionRectsAcrossLinesAndInABand) {
    const std::string text = "abc\ndefgh\nij\nlast";
    const Layout l = layout(text);
    ImFontBaked* baked = font(TextStyle::BodyMedium)->GetFontBaked(linePixels(TextStyle::BodyMedium));
    const float eol = std::trunc(baked->GetCharAdvance(' ') * linePixels(TextStyle::BodyMedium) / baked->Size * 0.5f);
    std::vector<Layout::Rect> rects;
    l.selectionRects(1, 11, -1000.0f, 1000.0f, rects); // "bc\ndefgh\ni"
    ASSERT_EQ(rects.size(), 3u);
    EXPECT_NEAR(rects[0].min.x, advances(text, 0, 1), 0.001f);
    EXPECT_NEAR(rects[0].max.x, advances(text, 0, 3) + eol, 0.001f);
    EXPECT_EQ(rects[0].min.y, 0.0f);
    EXPECT_EQ(rects[0].max.y, advance());
    EXPECT_EQ(rects[1].min.x, 0.0f);
    EXPECT_NEAR(rects[1].max.x, advances(text, 4, 9) + eol, 0.001f);
    EXPECT_EQ(rects[1].min.y, advance());
    EXPECT_NEAR(rects[2].max.x, advances(text, 10, 11), 0.001f);
    EXPECT_EQ(rects[2].min.y, 2.0f * advance());
    // The same order backwards.
    std::vector<Layout::Rect> backwards;
    l.selectionRects(11, 1, -1000.0f, 1000.0f, backwards);
    ASSERT_EQ(backwards.size(), 3u);
    EXPECT_EQ(backwards[2].max.x, rects[2].max.x);
    // Only the lines in the band.
    rects.clear();
    l.selectionRects(1, 11, advance() + 1.0f, 2.0f * advance() - 1.0f, rects);
    ASSERT_EQ(rects.size(), 1u);
    EXPECT_EQ(rects[0].min.y, advance());
    // An empty selected line shows its line break.
    const std::string blank = "a\n\nb";
    const Layout lb = layout(blank);
    rects.clear();
    lb.selectionRects(0, 4, -1000.0f, 1000.0f, rects);
    ASSERT_EQ(rects.size(), 3u);
    EXPECT_EQ(rects[1].min.x, 0.0f);
    EXPECT_EQ(rects[1].max.x, eol);
    rects.clear();
    lb.selectionRects(2, 2, -1000.0f, 1000.0f, rects);
    EXPECT_TRUE(rects.empty());
}

TEST_F(EditLayoutTest, VisibleLines) {
    std::string text;
    for (int i = 0; i < 100; ++i)
        text += "line\n";
    const Layout l = layout(text);
    ASSERT_EQ(l.lineCount(), 101u);
    const Layout::Lines all = l.visibleLines(-10.0f, 1.0e6f);
    EXPECT_EQ(all.first, 0u);
    EXPECT_EQ(all.last, 101u);
    const Layout::Lines band = l.visibleLines(advance() * 10.0f, advance() * 20.0f);
    EXPECT_EQ(band.first, 10u);
    EXPECT_EQ(band.last, 20u);
    const Layout::Lines partly = l.visibleLines(advance() * 10.0f + 1.0f, advance() * 20.0f + 1.0f);
    EXPECT_EQ(partly.first, 10u);
    EXPECT_EQ(partly.last, 21u);
    std::string scratch;
    EXPECT_EQ(l.lineText(15, scratch), "line");
}

TEST_F(EditLayoutTest, PasswordMeasuresEveryClusterAsABullet) {
    const std::string text = "a\xC3\xA9\xE4\xB8\xAD b";
    constexpr unsigned int bullet = 0x2022;
    const Layout l = layout(text, 50.0f, bullet); // no wrapping with a password
    ASSERT_EQ(l.lineCount(), 1u);
    ImFontBaked* baked = font(TextStyle::BodyMedium)->GetFontBaked(linePixels(TextStyle::BodyMedium));
    const float w =
        baked->GetCharAdvance(static_cast<ImWchar>(bullet)) * linePixels(TextStyle::BodyMedium) / baked->Size;
    const std::array<std::uint32_t, 6> offsets{0, 1, 3, 6, 7, 8};
    for (std::size_t i = 0; i < offsets.size(); ++i) {
        EXPECT_NEAR(l.caretPos({.offset = offsets[i]}).x, w * static_cast<float>(i), 0.001f);
        EXPECT_EQ(l.offsetAt(w * static_cast<float>(i) + 0.1f, 1.0f).offset, offsets[i]);
    }
    EXPECT_NEAR(l.lineRange(0).width, w * 5.0f, 0.001f);
    std::string scratch;
    EXPECT_EQ(l.lineText(0, scratch), "\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2");
}

TEST_F(EditLayoutTest, ALongTextAnswersAboutItsMiddleWithoutMeasuringTheRest) {
    std::string text;
    constexpr std::size_t lines = 200000;
    text.reserve(lines * 12);
    for (std::size_t i = 0; i < lines; ++i)
        text += std::format("line {:06}\n", i);
    Layout l;
    l.update(text, 1, style());
    EXPECT_EQ(l.lineCount(), lines + 1);
    EXPECT_EQ(l.paragraphsMeasured(), 0u);
    const auto middle = static_cast<std::uint32_t>(text.find("line 100000") + 5);
    EXPECT_EQ(l.lineOf({.offset = middle}), 100000u);
    const Layout::Caret c = l.caretPos({.offset = middle});
    EXPECT_EQ(c.y, 100000.0f * advance());
    EXPECT_NEAR(c.x, advances(text, middle - 5, middle), 0.001f);
    EXPECT_EQ(l.offsetAt(c.x, c.y + 1.0f).offset, middle);
    EXPECT_EQ(l.offsetBelow({.offset = middle}, c.x).offset, middle + 12);
    const Layout::Lines view = l.visibleLines(c.y, c.y + advance() * 30.0f);
    std::string scratch;
    for (std::size_t line = view.first; line < view.last; ++line)
        EXPECT_EQ(l.lineText(line, scratch), std::format("line {:06}", line));
    EXPECT_LE(l.paragraphsMeasured(), 32u);
    // The same revision again: nothing is redone.
    const std::size_t before = l.paragraphsMeasured();
    l.update(text, 1, style());
    EXPECT_EQ(l.lineOf({.offset = middle}), 100000u);
    EXPECT_EQ(l.paragraphsMeasured(), before);
}

TEST_F(EditLayoutTest, ARevisionOrAWidthLaysOutAgain) {
    std::string text = "one two three four";
    Layout l;
    l.update(text, 1, style());
    EXPECT_EQ(l.lineCount(), 1u);
    l.update(text, 1, style(ImGui::CalcTextSize("one two").x));
    EXPECT_GT(l.lineCount(), 1u);
    text += "\nfive";
    l.update(text, 2, style());
    EXPECT_EQ(l.lineCount(), 2u);
    EXPECT_EQ(l.lineRange(1).begin, 19u);
}
