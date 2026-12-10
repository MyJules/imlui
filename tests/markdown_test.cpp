// Inline Markdown as text spans (imlui.widgets.markdown): the subset it reads, what it leaves as typed, and that any
// input is read in time proportional to its length.
#include <gtest/gtest.h>

import std;

import imlui.text.markdown;
import imlui.text.text_span;

using namespace imlui;

namespace {

/// The spans as text: {b:bold}, {c:code}, {s:struck}, {l=target:link}, together ({bl=x:...}); what has no look as it
/// is.
std::string show(std::string_view markdown) {
    std::string out;
    for (const text::TextSpan& s : text::markdownSpans(markdown)) {
        std::string look;
        if (s.bold) look += 'b';
        if (s.code) look += 'c';
        if (s.strikethrough) look += 's';
        if (!s.link.empty()) look += "l=" + s.link;
        out += look.empty() ? s.text : "{" + look + ":" + s.text + "}";
    }
    return out;
}

} // namespace

TEST(MarkdownTest, ReadsItsSubset) {
    EXPECT_EQ(show(""), "");
    EXPECT_EQ(show("plain text"), "plain text");
    EXPECT_EQ(show("a **bold** b"), "a {b:bold} b");
    EXPECT_EQ(show("a __bold__ b"), "a {b:bold} b");
    EXPECT_EQ(show("in**si**de"), "in{b:si}de");
    EXPECT_EQ(show("~~old~~ new"), "{s:old} new");
    EXPECT_EQ(show("**~~both~~**"), "{bs:both}");
    EXPECT_EQ(show("`code`"), "{c:code}");
    EXPECT_EQ(show("``a ` b``"), "{c:a ` b}");
    EXPECT_EQ(show("`` ` ``"), "{c:`}");
    EXPECT_EQ(show("`**not bold** [x](y) \\*`"), "{c:**not bold** [x](y) \\*}");
    EXPECT_EQ(show("see [the docs](https://example.com/a?b=c#d)."), "see {l=https://example.com/a?b=c#d:the docs}.");
    EXPECT_EQ(show("[a **b** `c`](t)"), "{l=t:a }{bl=t:b}{l=t: }{cl=t:c}");
    EXPECT_EQ(show("**[a](t)**"), "{bl=t:a}");
    EXPECT_EQ(show("[a](w(x)y)"), "{l=w(x)y:a}");
    EXPECT_EQ(show("[a](<b c>)"), "{l=b c:a}");
    EXPECT_EQ(show("a\nb"), "a\nb");
    EXPECT_EQ(show("\\*\\*a\\*\\* \\[b](c) \\\\"), "**a** [b](c) \\");
}

TEST(MarkdownTest, LeavesTheRestAsTyped) {
    for (const char* text : {"*a* and _b_",
                             "snake__case__name",
                             "2 ** 3 ** 4",
                             "** a **",
                             "**a",
                             "a**",
                             "****",
                             "~~~~",
                             "~a~",
                             "`a",
                             "``a`",
                             "[a]",
                             "[a] (b)",
                             "[](b)",
                             "[a]()",
                             "[a](b c)",
                             "[a](b",
                             "[a](<b)",
                             "# heading",
                             "- item",
                             "> quote",
                             "<b>x</b>",
                             "https://example.com",
                             "a\\b",
                             "\\",
                             "]",
                             "[",
                             "**a\n\nb**",
                             "[a\n\nb](c)"})
        EXPECT_EQ(show(text), text);
    EXPECT_EQ(show("[a [b](c) d](e)"), "[a {l=c:b} d](e)"); // no link in a link
    EXPECT_EQ(show(std::string{"[a]("} + std::string(text::maxLinkTarget + 1, 'x') + ")").substr(0, 4), "[a](");
}

TEST(MarkdownTest, MergesPartsThatLookTheSame) {
    EXPECT_EQ(text::markdownSpans("a \\* b [c] **").size(), 1u);
    for (const text::TextSpan& s : text::markdownSpans("**a** ** `` `x` [](y) ~~ ~~"))
        EXPECT_FALSE(s.text.empty());
}

// Anything goes in, and what a pathological input costs grows with its length, not with its square: with a
// marker that searches the rest of the text, these would take minutes.
TEST(MarkdownTest, AnyInputIsReadInLinearTime) {
    std::string backticks;
    for (std::size_t n = 1; backticks.size() < 300'000; ++n)
        backticks += std::string(n % 1400 + 1, '`') + " ";
    EXPECT_FALSE(text::markdownSpans(backticks).empty());
    for (const std::string_view unit : {"**", "**a", "__a ", "~~a", "[", "]", "[a](", "[a](b)", "[a](<b", "(", "`a",
                                        "\\", "***a** ", "\n\n**", "[**", "\xFF", "\xE2\x82"}) {
        std::string text;
        while (text.size() < 300'000)
            text += unit;
        std::size_t shown = 0;
        for (const text::TextSpan& s : text::markdownSpans(text))
            shown += s.text.size();
        EXPECT_LE(shown, text.size()) << unit;
    }
}

TEST(MarkdownTest, RandomMarkupNeverLosesText) {
    std::mt19937 random{7};
    constexpr std::array<std::string_view, 16> pieces{"**", "__", "~~", "`", "``", "[", "](x)",     "]",
                                                      "(",  ")",  "\\", " ", "\n", "a", "\xC3\xA9", "\n\n"};
    for (int i = 0; i < 3000; ++i) {
        std::string text;
        for (std::uint32_t n = random() % 24; n > 0; --n)
            text += pieces[random() % pieces.size()];
        std::string letters, shown;
        for (const char c : text)
            if (c == 'a' || static_cast<unsigned char>(c) >= 0x80) letters += c;
        for (const text::TextSpan& s : text::markdownSpans(text))
            for (const char c : s.text)
                if (c == 'a' || static_cast<unsigned char>(c) >= 0x80) shown += c;
        EXPECT_EQ(shown, letters) << text;
    }
}
