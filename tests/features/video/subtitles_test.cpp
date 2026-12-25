// Tests for the subtitles' reader (imlui.features.video.subtitles): both formats as they should be and as they come,
// which cues a time has, and files that are cut short, damaged or made to do harm.
#include <gtest/gtest.h>

import std;

import imlui.features.video.subtitles;

using namespace imlui::video;

namespace {

/// The cues as `start-end text`, bold in `*`, underlined in `_`.
std::vector<std::string> cuesOf(std::string_view file) {
    const auto read = Subtitles::parse(file);
    if (!read) return {"error: " + read.error()};
    std::vector<std::string> out;
    for (const Cue& cue : read->cues()) {
        std::string line = std::format("{}-{} ", cue.start, cue.end);
        for (const CuePart& part : cue.parts)
            line += std::format("{0}{1}{2}{1}{0}", part.bold ? "*" : "", part.underline ? "_" : "", part.text);
        out.push_back(std::move(line));
    }
    return out;
}
using Cues = std::vector<std::string>;

std::string textAt(const Subtitles& subtitles, double seconds) {
    std::vector<std::size_t> current;
    subtitles.at(seconds, current);
    std::string out;
    for (const std::size_t i : current) out += (out.empty() ? "" : "|") + subtitles.cues()[i].parts[0].text;
    return out;
}

/// What whoever uses it does with a file: nothing of it may crash, hang or break these.
void useIt(std::string_view file) {
    const auto read = Subtitles::parse(file);
    if (!read) {
        ASSERT_FALSE(read.error().empty());
        return;
    }
    double before = 0;
    std::vector<std::size_t> current;
    for (const Cue& cue : read->cues()) {
        ASSERT_GE(cue.start, before);
        ASSERT_GT(cue.end, cue.start);
        ASSERT_TRUE(std::isfinite(cue.end));
        ASSERT_FALSE(cue.parts.empty());
        for (const CuePart& part : cue.parts) ASSERT_FALSE(part.text.empty());
        before = cue.start;
    }
    for (std::size_t i = 0; i < read->cues().size(); i += read->cues().size() / 50 + 1) {
        const double start = read->cues()[i].start;
        read->at(start, current);
        ASSERT_FALSE(current.empty());
        ASSERT_LE(current.size(), Subtitles::maxAtOnce);
        ASSERT_GT(read->nextChange(start), start);
    }
}

constexpr std::string_view subRip = "1\r\n00:00:01,000 --> 00:00:02,500\r\nHello\r\nthere\r\n\r\n"
                                    "2\r\n00:01:00,250 --> 01:00:00,000 X1:10 X2:20\r\n- <i>Who?</i>\r\n- {\\an8}<b>Me</b>\r\n";
constexpr std::string_view webVtt = "WEBVTT - a title\nKind: captions\n\nNOTE\nnothing --> to see\n\n"
                                    "STYLE\n::cue(b) { color: red }\n\nREGION\nid:fred\n\n"
                                    "intro\n00:01.000 --> 00:02.500 position:10%,line-left align:left\n"
                                    "<v.loud Someone>Hello &amp; <c.big>good</c> <u>day</u></v>\n\n"
                                    "100:00:00.000 --> 100:00:01.000\n<lang en>1 &lt; 2&nbsp;&#x416;&#33;</lang> "
                                    "<00:00:01.000>now\n";

} // namespace

TEST(SubtitlesTest, ReadsSubRip) {
    EXPECT_EQ(cuesOf(subRip), (Cues{"1-2.5 Hello\nthere", "60.25-3600 - Who?\n- *Me*"}));
    // With a byte order mark, other line ends, no last one.
    EXPECT_EQ(cuesOf("\xEF\xBB\xBF" "1\r00:00:01,000 --> 00:00:02,000\rA\r\r2\r00:00:03,000 --> 00:00:04,000\rB"),
              (Cues{"1-2 A", "3-4 B"}));
    // As they come: short fields, no hours, a point, no blanks, no numbers, more empty lines, blanks in them.
    EXPECT_EQ(cuesOf("\n\n0:0:1,5-->0:0:2.25\nA\n \t\n\n\n1:03 --> 1:04\n  B  \n"), (Cues{"1.5-2.25 A", "63-64 B"}));
    // The empty line between two is missing: the number is the next one's.
    EXPECT_EQ(cuesOf("1\n00:01,000 --> 00:02,000\nA\n2\n00:03,000 --> 00:04,000\nB\n00:05,000 --> 00:06,000\n7\n"),
              (Cues{"1-2 A", "3-4 B", "5-6 7"}));
    // Out of order, over each other, of no length, without text.
    EXPECT_EQ(cuesOf("00:05,0 --> 00:09,0\nB\n\n00:01,0 --> 00:06,0\nA\n\n00:05,0 --> 00:06,0\nC\n\n"
                     "00:07,0 --> 00:07,0\nD\n\n00:08,0 --> 00:07,0\nE\n\n00:08,0 --> 00:09,0\n\n"),
              (Cues{"1-6 A", "5-9 B", "5-6 C"}));
}

TEST(SubtitlesTest, ReadsWebVtt) {
    EXPECT_EQ(cuesOf(webVtt), (Cues{"1-2.5 Hello & good _day_", "360000-360001 1 < 2\u00A0\u0416! now"}));
    EXPECT_EQ(cuesOf("WEBVTT"), Cues{}) << "none is fine";
    EXPECT_EQ(cuesOf("WEBVTT\n\n00:01.000 --> 00:02.000\n&unknown; &#xFFFFFFFFF; &#0; &;&"),
              (Cues{"1-2 &unknown; &#xFFFFFFFFF; \uFFFD &;&"}));
}

TEST(SubtitlesTest, TakesTheMarkupOut) {
    const auto shown = [](std::string_view text) {
        const Cues cues = cuesOf(std::format("00:01,0 --> 00:02,0\n{}\n", text));
        return cues.empty() ? std::string{} : cues[0].substr(4);
    };
    EXPECT_EQ(shown("<font color=\"#ff0000\">red</font> <B>big <u>and</U></b> plain"), "red *big **_and_* plain");
    EXPECT_EQ(shown("I <3 you, 1 < 2 > 0, <- ->, <b"), "I <3 you, 1 < 2 > 0, <- ->, <b");
    EXPECT_EQ(shown("{\\an8}{\\pos(1,2)}up {there} {\\"), "up {there} {\\");
    EXPECT_EQ(shown("</b></b>a<b>b"), "a*b*");
    EXPECT_EQ(shown("&amp; stays"), "&amp; stays"); // SubRip has none
    EXPECT_EQ(cuesOf("00:01,0 --> 00:02,0\n<i></i>\n\n00:03,0 --> 00:04,0\nA"), Cues{"3-4 A"});
    EXPECT_EQ(shown("<b> </b>\xD0\x96\xE6\xBC\xA2\xF0\x9F\x98\x80 "), "\xD0\x96\xE6\xBC\xA2\xF0\x9F\x98\x80");
}

TEST(SubtitlesTest, ReadsUtf16) {
    const auto wide = [](std::u16string_view text, bool bigEndian) {
        std::string out;
        for (const char16_t c : text) {
            const auto high = static_cast<char>(c >> 8), low = static_cast<char>(c & 0xFF);
            out += bigEndian ? high : low;
            out += bigEndian ? low : high;
        }
        return out;
    };
    constexpr std::u16string_view text = u"\uFEFF1\n00:01,0 --> 00:02,0\n\u0416\u6F22\U0001F600\n";
    EXPECT_EQ(cuesOf(wide(text, false)), Cues{"1-2 \u0416\u6F22\U0001F600"});
    EXPECT_EQ(cuesOf(wide(text, true)), Cues{"1-2 \u0416\u6F22\U0001F600"});
    EXPECT_EQ(cuesOf(wide(u"\uFEFF00:01,0 --> 00:02,0\nA\xD83D", false) + "x"), Cues{"1-2 A\uFFFD"}) << "cut short";
}

TEST(SubtitlesTest, SaysWhatATimeHas) {
    const auto read = Subtitles::parse("00:01,0 --> 00:05,0\nlong\n\n00:02,0 --> 00:03,0\nA\n\n"
                                       "00:03,0 --> 00:04,0\nB\n\n00:07,0 --> 00:08,0\nC\n");
    ASSERT_TRUE(read);
    EXPECT_EQ(textAt(*read, 0), "");
    EXPECT_EQ(textAt(*read, 1), "long");
    EXPECT_EQ(textAt(*read, 2.5), "long|A");
    EXPECT_EQ(textAt(*read, 3), "long|B");
    EXPECT_EQ(textAt(*read, 4.5), "long");
    EXPECT_EQ(textAt(*read, 5), "");
    EXPECT_EQ(textAt(*read, 7.999), "C");
    EXPECT_EQ(textAt(*read, 100), "");
    EXPECT_EQ(textAt(*read, std::numeric_limits<double>::quiet_NaN()), "");
    double at = 0;
    for (const double next : {1, 2, 3, 4, 5, 7, 8}) EXPECT_EQ(at = read->nextChange(at), next);
    EXPECT_TRUE(std::isinf(read->nextChange(8)));
    EXPECT_TRUE(std::isinf(Subtitles{}.nextChange(0)));
}

TEST(SubtitlesTest, RefusesWhatIsNone) {
    EXPECT_FALSE(Subtitles::parse(""));
    EXPECT_FALSE(Subtitles::parse("Dear reader,\n\n1:30 --> later\n"));
    EXPECT_FALSE(Subtitles::parse("99999999999:00:01,0 --> 99999999999:00:02,0\nA\n"));
    EXPECT_FALSE(Subtitles::parse(std::string(Subtitles::maxBytes + 1, 'a')));
}

TEST(SubtitlesTest, BrokenFilesDoNoHarm) {
    // Cut short anywhere.
    for (const std::string_view file : {subRip, webVtt})
        for (std::size_t n = 0; n <= file.size(); ++n) ASSERT_NO_FATAL_FAILURE(useIt(file.substr(0, n))) << n;
    // Bytes changed, taken out, doubled.
    std::mt19937 random{7};
    const auto below = [&](std::size_t n) { return random() % n; };
    constexpr std::string_view telling = "<>{}\\&;#x/-:,.0919\n\r \t\0\xFF\xFE\xEF\xC2";
    for (int round = 0; round < 20000; ++round) {
        std::string file{round % 2 == 0 ? subRip : webVtt};
        for (std::size_t changes = below(12) + 1; changes > 0 && !file.empty(); --changes) {
            const std::size_t at = below(file.size());
            switch (below(4)) {
            case 0: file[at] = static_cast<char>(random()); break;
            case 1: file[at] = telling[below(telling.size())]; break;
            case 2: file.erase(at, below(20)); break;
            default: file.insert(at, file.substr(below(file.size()), below(40)));
            }
        }
        ASSERT_NO_FATAL_FAILURE(useIt(file)) << "round " << round << ":\n" << file;
    }
    // Noise.
    for (int round = 0; round < 2000; ++round) {
        std::string file(below(300), '\0');
        for (char& c : file) c = static_cast<char>(random());
        ASSERT_NO_FATAL_FAILURE(useIt(file));
        ASSERT_NO_FATAL_FAILURE(useIt("\xFF\xFE" + file));
    }
}

TEST(SubtitlesTest, LargeOnesMadeToHoldItUpDoNot) {
    const auto repeated = [](std::string_view what, std::string_view before = "00:01,0 --> 09:00,0\n") {
        std::string file{before};
        while (file.size() + what.size() <= Subtitles::maxBytes) file += what;
        return file;
    };
    const auto began = std::chrono::steady_clock::now();
    for (const std::string_view what : {"<b", "<a>", "{\\", "&", "a", "-->", "\n", "1\n", "00:01,0 --> 09:00,0\nA\n\n",
                                        "00:01,0 -->", "\xF0", "00:01,0 --> 09:00,0\n<b<b<b<b<b<b<b<b<b<b<b<b<b<b\n\n"})
        ASSERT_NO_FATAL_FAILURE(useIt(repeated(what))) << what;
    // Far more than any of them takes, in a debug build on a busy machine.
    EXPECT_LT(std::chrono::steady_clock::now() - began, std::chrono::seconds{60});
    // A cue is cut between characters.
    const auto read = Subtitles::parse(repeated("\xE6\xBC\xA2"));
    ASSERT_TRUE(read);
    const std::string& text = read->cues()[0].parts[0].text;
    EXPECT_LE(text.size(), Subtitles::maxCueBytes);
    EXPECT_GT(text.size(), Subtitles::maxCueBytes - 4);
    EXPECT_EQ(text.size() % 3, 0U);
}
