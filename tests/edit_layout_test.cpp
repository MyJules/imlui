// EditLayout (imlui.text.edit_layout): an editor's lines, caret, hit testing and selection agree with each other and
// with ImGui's measuring and wrapping, and a long text answers about one place without measuring the rest. A paragraph
// the shaper takes (the textshaping feature's, which this program links) is the shaper's: wrapped as text::textLines()
// wraps it, its lines measured, hit and selected as the shaper draws each alone, several rectangles where a selection
// crosses a change of direction.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.features.textshaping.shaper;
import imlui.test.headless_frame;
import imlui.theme.font_library;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.widgets;
import imlui.text.edit_buffer;
import imlui.text.edit_layout;
import imlui.text.shaping;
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

/// With the textshaping feature's shaper (whether it is set depends on the tests before) and Segoe UI as the fallback
/// font, for Hebrew and Arabic glyphs (where it isn't there, they are the fallback character's: the layout must agree
/// with the shaper all the same).
class ShapedEditLayoutTest : public EditLayoutTest {
protected:
    void SetUp() override {
        m_shaper = text::shaper();
        text::setShaper(&textshaping::shaper());
        m_h =
            std::make_unique<test::HeadlessFrame>(test::HeadlessFrame::Options{.builtins = true, .systemFonts = true});
        ASSERT_EQ(m_h->run("root = Column {}"), "");
        (void)m_h->run("ui.theme { fonts = { fallback = { 'system:/fonts/segoeui.ttf' } } }");
        applyPendingTheme();
        ImGui::NewFrame();
        pushFont(TextStyle::BodyMedium);
    }
    void TearDown() override {
        EditLayoutTest::TearDown();
        text::setShaper(m_shaper);
    }

    static std::string_view paragraphOf(std::string_view text, const Layout& l, std::size_t line) {
        const Layout::LineRange r = l.lineRange(line);
        std::size_t begin = text.rfind('\n', r.begin == 0 ? std::string_view::npos : r.begin - 1);
        begin = begin == std::string_view::npos || r.begin == 0 ? 0 : begin + 1;
        const std::size_t end = std::min(text.find('\n', r.begin), text.size());
        return text.substr(begin, end - begin);
    }
    static float size() { return linePixels(TextStyle::BodyMedium); }
    static float caretOnLine(std::string_view lineText, std::size_t offset) {
        return text::caretX(font(TextStyle::BodyMedium), size(), lineText, offset, text::Shaping::Always);
    }

    const text::Shaper* m_shaper = nullptr;
};

constexpr std::string_view hebrewInEnglish = "abc \u05D0\u05D1\u05D2 def"; // alef 4, bet 6, gimel 8, space 10
constexpr std::string_view arabicWord = "\u0633\u0644\u0627\u0645";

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

// With a wrap width, an edit counts again only the paragraphs it changed, and whatever the edit (typing and erasing
// anywhere, line breaks added and removed so paragraphs split and merge, a paste of several paragraphs, undo and redo,
// an input method's composition) the layout is the one laid out afresh for the new text.
TEST_F(EditLayoutTest, AnEditRecountsOnlyTheParagraphsItChanged) {
    const float wrap = ImGui::CalcTextSize("words and more").x;
    std::string first;
    for (int i = 0; i < 40; ++i)
        first += std::format("paragraph {} has some words to wrap\n", i);
    first += "the last one without a line break";
    text::EditBuffer buffer;
    ASSERT_TRUE(buffer.setText(first));
    Layout l;
    l.update(buffer.displayText(), buffer.revision(), style(wrap));
    const auto same = [&](std::string_view what) {
        l.update(buffer.displayText(), buffer.revision(), style(wrap));
        const Layout fresh = layout(buffer.displayText(), wrap);
        ASSERT_EQ(l.paragraphCount(), fresh.paragraphCount()) << what;
        ASSERT_EQ(l.lineCount(), fresh.lineCount()) << what;
        for (std::size_t line = 0; line < fresh.lineCount(); ++line) {
            const Layout::LineRange a = l.lineRange(line), b = fresh.lineRange(line);
            ASSERT_EQ(a.begin, b.begin) << what << ", line " << line;
            ASSERT_EQ(a.end, b.end) << what << ", line " << line;
            ASSERT_EQ(a.next, b.next) << what << ", line " << line;
            ASSERT_EQ(a.y, b.y) << what << ", line " << line;
        }
    };
    const auto at = [&](std::string_view s) { return static_cast<std::uint32_t>(buffer.text().find(s)); };

    // A keystroke in the middle measures its paragraph only.
    buffer.moveTo(at("paragraph 20") + 5);
    ASSERT_TRUE(buffer.insert("x"));
    const std::size_t before = l.paragraphsMeasured();
    l.update(buffer.displayText(), buffer.revision(), style(wrap));
    EXPECT_EQ(l.paragraphsMeasured(), before + 1);
    same("typed in the middle");

    ASSERT_TRUE(buffer.insert(" more words that make it wrap once more"));
    same("a line more");
    for (int i = 0; i < 3; ++i)
        ASSERT_TRUE(buffer.eraseBackward());
    same("erased backward");
    ASSERT_TRUE(buffer.eraseForward());
    same("erased forward");
    buffer.moveToTextStart();
    ASSERT_TRUE(buffer.insert("start "));
    same("typed at the start");
    buffer.moveToTextEnd();
    ASSERT_TRUE(buffer.insert(" end"));
    same("typed at the end");
    ASSERT_TRUE(buffer.insert("\n"));
    same("a line break at the end");
    ASSERT_TRUE(buffer.eraseBackward());
    same("the line break at the end erased");
    buffer.moveTo(at("paragraph 7") + 9);
    ASSERT_TRUE(buffer.insert("\n"));
    same("a paragraph split");
    ASSERT_TRUE(buffer.eraseBackward());
    same("the paragraphs merged again");
    buffer.moveTo(at("paragraph 12"));
    ASSERT_TRUE(buffer.eraseBackward());
    same("a paragraph merged with the one before");
    buffer.select(at("paragraph 3") + 4, at("paragraph 6") + 8);
    ASSERT_TRUE(buffer.eraseSelection());
    same("a selection over paragraphs erased");
    ASSERT_TRUE(
        buffer.insert("one\ntwo words in the second pasted paragraph\n\nthree", text::EditBuffer::Input::Pasted));
    same("paragraphs pasted");
    ASSERT_TRUE(buffer.undo());
    same("the paste undone");
    ASSERT_TRUE(buffer.undo());
    same("the erase undone");
    ASSERT_TRUE(buffer.redo());
    same("the erase redone");
    buffer.moveTo(at("paragraph 30") + 3);
    buffer.setComposition("compo\xC3\xA9", 2);
    same("a composition");
    buffer.setComposition("a longer composition with spaces to wrap\xC3\xA9", 3);
    same("the composition grown");
    buffer.cancelComposition();
    same("the composition canceled");
    buffer.selectAll();
    ASSERT_TRUE(buffer.eraseSelection());
    same("everything erased");
    ASSERT_TRUE(buffer.insert(first, text::EditBuffer::Input::Pasted));
    same("everything pasted");

    // Random edits.
    std::mt19937 random{7};
    constexpr std::array<std::string_view, 8> pieces{
        "w", " ", "\n", "\n\n", "word ", "two words\nand", "averyverylongwordthatfitsnoline", "\xC3\xA9t\xC3\xA9 "};
    for (int i = 0; i < 400; ++i) {
        const auto size = static_cast<std::uint32_t>(buffer.text().size());
        buffer.moveTo(size > 0 ? static_cast<std::uint32_t>(random() % (size + 1)) : 0);
        switch (random() % 7) {
        case 0:
        case 1: (void)buffer.insert(pieces[random() % pieces.size()]); break;
        case 2: (void)buffer.eraseBackward(); break;
        case 3: (void)buffer.eraseForward(); break;
        case 4:
            buffer.select(buffer.caret(), size > 0 ? static_cast<std::uint32_t>(random() % (size + 1)) : 0);
            (void)buffer.eraseSelection();
            break;
        case 5: (void)buffer.undo(); break;
        default: (void)buffer.redo(); break;
        }
        same(std::format("random edit {}", i));
        if (HasFatalFailure()) return;
    }
}

// Each paragraph the shaper takes wraps as text::textLines() wraps it (and plain ones as ImGui does, in the same text),
// its lines drawn and measured by the shaper (Shaping::Always).
TEST_F(ShapedEditLayoutTest, ShapedParagraphsWrapAsTextLines) {
    std::mt19937 random{11};
    constexpr std::array<std::string_view, 13> pieces{"word",
                                                      " ",
                                                      "  ",
                                                      "\n",
                                                      "longerword",
                                                      "\u05E9\u05DC\u05D5\u05DD",
                                                      "\u05D0\u05D1\u05D2\u05D3\u05D4\u05D5\u05D6",
                                                      arabicWord,
                                                      "cafe\u0301",
                                                      "e\u0301e\u0301e\u0301e\u0301e\u0301e\u0301",
                                                      ", ",
                                                      "\u0915\u093F",
                                                      "averyverylongwordthatfitsnoline"};
    ImFont* f = font(TextStyle::BodyMedium);
    std::size_t shapedLines = 0;
    for (int i = 0; i < 300; ++i) {
        std::string text;
        for (std::uint32_t n = random() % 16; n > 0; --n)
            text += pieces[random() % pieces.size()];
        const float wrap = static_cast<float>(random() % 200 + 1);
        // The lines of each paragraph alone: text::textLines() of the whole text would wrap a plain paragraph with
        // the shaper when another one needs it (it decides once for the whole text).
        std::vector<std::string> expected;
        for (std::size_t begin = 0;;) {
            const std::size_t end = std::min(text.find('\n', begin), text.size());
            const std::string_view paragraph = std::string_view{text}.substr(begin, end - begin);
            const std::vector<std::string_view> lines = text::textLines(paragraph, wrap);
            for (const std::string_view line : lines)
                expected.emplace_back(line);
            if (lines.empty()) expected.emplace_back();
            if (end >= text.size()) break;
            begin = end + 1;
        }
        const Layout l = layout(text, wrap);
        ASSERT_EQ(linesOf(text, l), expected) << "wrapped at " << wrap << ": " << text;
        std::string scratch;
        for (std::size_t line = 0; line < l.lineCount(); ++line) {
            const Layout::LineRange r = l.lineRange(line);
            const bool shaped = text::shapes(f, paragraphOf(text, l, line));
            ASSERT_EQ(r.shaping, shaped ? text::Shaping::Always : text::Shaping::Auto) << line << ": " << text;
            if (!shaped) continue;
            ++shapedLines;
            const std::string_view shown = l.lineText(line, scratch);
            EXPECT_FLOAT_EQ(r.width, text::textExtent(f, size(), shown, 0.0f, text::Shaping::Always).x);
        }
    }
    EXPECT_GT(shapedLines, 100u);
}

// A blank that a mark joins starts its cluster: a line wrapped there starts with the blank, not with the mark.
TEST_F(ShapedEditLayoutTest, LinesStartAtClusters) {
    for (const std::string_view text : {"cafe\u0301 \u0301word more words", "cafe\u0301  \u0301word more words"})
        for (float wrap = 1.0f; wrap < 200.0f; wrap += 1.0f) {
            const Layout l = layout(text, wrap);
            for (std::size_t line = 0; line < l.lineCount(); ++line) {
                const std::uint32_t begin = l.lineRange(line).begin;
                ASSERT_EQ(text::clusterStart(text, begin), begin) << "line " << line << " wrapped at " << wrap;
            }
        }
}

// On a shaped line the caret is the shaper's (logical: the leading edge of the cluster at the offset), and a hit at
// a caret gives a position whose caret is there, on the same line, whether the line wraps or not.
TEST_F(ShapedEditLayoutTest, CaretsAndHitsOnShapedLines) {
    const std::string text = std::string{hebrewInEnglish} + "\nplain line\n" + std::string{arabicWord} + " and " +
                             std::string{hebrewInEnglish} + " cafe\u0301 end";
    const Layout one = layout(text);
    ASSERT_EQ(one.lineCount(), 3u);
    EXPECT_EQ(one.lineRange(0).shaping, text::Shaping::Always);
    EXPECT_EQ(one.lineRange(1).shaping, text::Shaping::Auto);
    EXPECT_EQ(one.lineRange(2).shaping, text::Shaping::Always);
    for (const std::uint32_t o : {0u, 3u, 4u, 6u, 8u, 10u, 14u})
        EXPECT_FLOAT_EQ(one.caretPos({.offset = o}).x, caretOnLine(hebrewInEnglish, o)) << o;
    EXPECT_LT(one.caretPos({.offset = 8}).x, one.caretPos({.offset = 6}).x);     // right to left
    EXPECT_NEAR(one.caretPos({.offset = 20}).x, advances(text, 15, 20), 0.001f); // the plain line: ImGui's
    for (const float wrap : {0.0f, 140.0f, 90.0f}) {
        const Layout l = layout(text, wrap);
        std::string scratch;
        for (std::uint32_t o = 0; o <= text.size(); ++o) {
            if (o < text.size() && text::clusterStart(text, o) != o) continue;
            for (const Affinity a : {Affinity::Downstream, Affinity::Upstream}) {
                const Position at{.offset = o, .affinity = a};
                const Layout::Caret c = l.caretPos(at);
                const Position back = l.offsetAt(c.x, c.y + 1.0f);
                EXPECT_EQ(l.lineOf(back), l.lineOf(at)) << "wrap " << wrap << " offset " << o;
                EXPECT_NEAR(l.caretPos(back).x, c.x, 0.001f) << "wrap " << wrap << " offset " << o;
                EXPECT_TRUE(back.offset == text.size() || text::clusterStart(text, back.offset) == back.offset);
            }
        }
        for (std::size_t line = 0; line < l.lineCount(); ++line) {
            const Layout::LineRange r = l.lineRange(line);
            const std::string_view shown = l.lineText(line, scratch);
            if (r.shaping != text::Shaping::Always) continue;
            // What a line shows is measured as the shaper draws it alone.
            for (std::uint32_t o = r.begin; o <= r.end; ++o)
                if (o == r.end || text::clusterStart(text, o) == o)
                    EXPECT_FLOAT_EQ(
                        l.caretPos({.offset = o, .affinity = o == r.end ? Affinity::Upstream : Affinity::Downstream}).x,
                        caretOnLine(shown, o - r.begin))
                        << "wrap " << wrap << " offset " << o;
        }
    }
}

// A selection crossing a change of direction is two rectangles on the line; one reaching past the line's end adds its
// line break at the line's right end.
TEST_F(ShapedEditLayoutTest, SelectionRectsOnAShapedLine) {
    const std::string text = std::string{hebrewInEnglish} + "\nnext";
    const Layout l = layout(text);
    std::vector<Layout::Rect> rects;
    l.selectionRects(2, 8, -1000.0f, 1000.0f, rects); // c, the space, alef, bet: gimel between them isn't selected
    ASSERT_EQ(rects.size(), 2u);
    std::vector<text::XRange> spans;
    text::selectionSpans(font(TextStyle::BodyMedium), size(), hebrewInEnglish, 2, 8, spans, text::Shaping::Always);
    ASSERT_EQ(spans.size(), 2u);
    for (std::size_t i = 0; i < 2; ++i) {
        EXPECT_FLOAT_EQ(rects[i].min.x, spans[i].min);
        EXPECT_FLOAT_EQ(rects[i].max.x, spans[i].max);
        EXPECT_EQ(rects[i].min.y, 0.0f);
        EXPECT_EQ(rects[i].max.y, advance());
    }
    EXPECT_LT(rects[0].max.x, rects[1].min.x);
    EXPECT_FLOAT_EQ(rects[1].max.x, l.caretPos({.offset = 4}).x);
    // From c over the line break: one stretch to the line's right end, and the break's half space.
    ImFontBaked* baked = font(TextStyle::BodyMedium)->GetFontBaked(size());
    const float eol = std::trunc(baked->GetCharAdvance(' ') * size() / baked->Size * 0.5f);
    rects.clear();
    l.selectionRects(2, 16, -1000.0f, 1000.0f, rects);
    ASSERT_EQ(rects.size(), 2u);
    EXPECT_FLOAT_EQ(rects[0].min.x, l.caretPos({.offset = 2}).x);
    EXPECT_FLOAT_EQ(rects[0].max.x, l.lineRange(0).width + eol);
    EXPECT_EQ(rects[1].min.x, 0.0f);
    EXPECT_EQ(rects[1].min.y, advance());
    // Only the Hebrew word: one rectangle, from its left (gimel's) to its right (alef's) edge.
    rects.clear();
    l.selectionRects(4, 10, -1000.0f, 1000.0f, rects);
    ASSERT_EQ(rects.size(), 1u);
    EXPECT_FLOAT_EQ(rects[0].max.x, l.caretPos({.offset = 4}).x);
}

// A paragraph the shaper doesn't take, and a password, keep ImGui's metrics; invalidate() lays the text out again.
TEST_F(ShapedEditLayoutTest, PlainParagraphsAndPasswordsAreNotShaped) {
    const std::string text = "plain AVAV\n" + std::string{hebrewInEnglish};
    const Layout l = layout(text);
    EXPECT_EQ(l.lineRange(0).shaping, text::Shaping::Auto);
    EXPECT_NEAR(l.lineRange(0).width, advances(text, 0, 10), 0.001f);
    EXPECT_EQ(l.lineRange(1).shaping, text::Shaping::Always);
    constexpr unsigned int bullet = 0x2022;
    const Layout password = layout(hebrewInEnglish, 0.0f, bullet);
    EXPECT_EQ(password.lineRange(0).shaping, text::Shaping::Auto);
    ImFontBaked* baked = font(TextStyle::BodyMedium)->GetFontBaked(size());
    const float w = baked->GetCharAdvance(static_cast<ImWchar>(bullet)) * size() / baked->Size;
    EXPECT_NEAR(password.caretPos({.offset = 6}).x, 5.0f * w, 0.001f); // logical order: the fifth cluster
    EXPECT_NEAR(password.lineRange(0).width, 11.0f * w, 0.001f);

    Layout again;
    again.update(text, 1, style(100.0f));
    const std::size_t measured = again.paragraphsMeasured();
    again.update(text, 1, style(100.0f));
    EXPECT_EQ(again.paragraphsMeasured(), measured);
    again.invalidate();
    again.update(text, 1, style(100.0f));
    EXPECT_EQ(again.paragraphsMeasured(), measured + 2); // both paragraphs' lines counted again
}
