// EditBuffer (imlui.text.edit_buffer): text made valid as it comes in, moving and erasing by clusters and by ImGui's
// words, the selection's rules, maxLength, the filter, read-only and one-line buffers, the undo history and its bounds,
// and an input method's composition.
#include <gtest/gtest.h>

import std;

import imlui.text.edit_buffer;
import imlui.text.shaping;

using namespace imlui;
using Buffer = text::EditBuffer;

namespace {

// Pieces of text: 2, 3 and 4 bytes a character, a letter with a combining accent, and two emoji joined by a ZWJ.
constexpr std::string_view eAcute = "\xC3\xA9";
constexpr std::string_view han = "\xE4\xB8\xAD";
constexpr std::string_view grin = "\xF0\x9F\x98\x80";
constexpr std::string_view eCombining = "e\xCC\x81";
constexpr std::string_view family = "\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7";
constexpr std::string_view replacement = "\xEF\xBF\xBD";

/// The code point at `at` of valid UTF-8, and its size.
std::pair<char32_t, std::size_t> pointAt(std::string_view s, std::size_t at) {
    const auto b = [&](std::size_t i) { return static_cast<char32_t>(static_cast<unsigned char>(s[at + i])); };
    if (b(0) < 0x80) return {b(0), 1};
    if (b(0) < 0xE0) return {((b(0) & 0x1F) << 6) | (b(1) & 0x3F), 2};
    if (b(0) < 0xF0) return {((b(0) & 0x0F) << 12) | ((b(1) & 0x3F) << 6) | (b(2) & 0x3F), 3};
    return {((b(0) & 0x07) << 18) | ((b(1) & 0x3F) << 12) | ((b(2) & 0x3F) << 6) | (b(3) & 0x3F), 4};
}

/// A shaper's clusters, enough for the tests: a combining accent, a ZWJ and what it joins belong to the cluster before.
std::size_t testClusterStart(std::string_view s, std::size_t at) {
    std::vector<std::size_t> starts;
    bool joined = false;
    for (std::size_t i = 0; i < s.size();) {
        const auto [c, n] = pointAt(s, i);
        const bool continues = i > 0 && ((c >= 0x300 && c <= 0x36F) || c == 0x200D || joined);
        if (!continues) starts.push_back(i);
        joined = c == 0x200D;
        i += n;
    }
    const auto it = std::ranges::upper_bound(starts, at);
    return it == starts.begin() ? 0 : *(it - 1);
}

class EditBufferTest : public ::testing::Test {
protected:
    // The program links the textshaping feature: whether its shaper is set depends on the tests before. These tests
    // set the one they mean.
    void SetUp() override {
        m_shaper = text::shaper();
        text::setShaper(nullptr);
    }
    void TearDown() override { text::setShaper(m_shaper); }

    static void useTestShaper() {
        static const text::Shaper clusters{.clusterStart = testClusterStart};
        text::setShaper(&clusters);
    }
    static Buffer with(std::string_view s) {
        Buffer b;
        b.setText(s);
        return b;
    }
    /// Types `s` a character at a time, as keys do.
    static void type(Buffer& b, std::string_view s) {
        for (std::size_t i = 0; i < s.size();) {
            const std::size_t n = pointAt(s, i).second;
            b.insert(s.substr(i, n));
            i += n;
        }
    }

    const text::Shaper* m_shaper = nullptr;
};

std::string cat(std::initializer_list<std::string_view> parts) {
    std::string s;
    for (const std::string_view p : parts)
        s += p;
    return s;
}

} // namespace

TEST_F(EditBufferTest, MovesAndErasesByCodePointWithoutAShaper) {
    const std::string s = cat({"a", eAcute, grin, "b"});
    Buffer b = with(s);
    EXPECT_EQ(b.length(), 4u);
    std::vector<std::uint32_t> stops;
    for (int i = 0; i < 5; ++i) {
        b.moveToNextCluster();
        stops.push_back(b.caret());
    }
    EXPECT_EQ(stops, (std::vector<std::uint32_t>{1, 3, 7, 8, 8}));
    b.moveToPreviousCluster();
    EXPECT_EQ(b.caret(), 7u);
    b.moveToPreviousCluster();
    EXPECT_EQ(b.caret(), 3u);
    // The middle of a character is snapped back to its start.
    b.moveTo(5);
    EXPECT_EQ(b.caret(), 3u);
    EXPECT_EQ(b.snap(2), 1u);
    EXPECT_EQ(b.snap(100), 8u);

    b.moveToTextEnd();
    EXPECT_TRUE(b.eraseBackward());
    EXPECT_TRUE(b.eraseBackward()); // the emoji, all four bytes
    EXPECT_EQ(b.text(), cat({"a", eAcute}));
    EXPECT_EQ(b.length(), 2u);
    b.moveToTextStart();
    EXPECT_TRUE(b.eraseForward());
    EXPECT_EQ(b.text(), eAcute);
    EXPECT_FALSE(b.eraseBackward()); // at the start
    b.moveToTextEnd();
    EXPECT_FALSE(b.eraseForward()); // at the end

    // Without a shaper a combining accent is a character of its own.
    Buffer accent = with(eCombining);
    accent.moveToNextCluster();
    EXPECT_EQ(accent.caret(), 1u);
}

TEST_F(EditBufferTest, MovesAndErasesByTheShapersClusters) {
    useTestShaper();
    const std::string s = cat({eCombining, "x", family});
    Buffer b = with(s);
    b.moveToNextCluster();
    EXPECT_EQ(b.caret(), 3u);
    b.moveToNextCluster();
    EXPECT_EQ(b.caret(), 4u);
    b.moveToNextCluster();
    EXPECT_EQ(b.caret(), s.size());
    b.moveTo(2);
    EXPECT_EQ(b.caret(), 0u); // inside the accented letter
    b.moveToTextEnd();
    EXPECT_TRUE(b.eraseBackward()); // the family whole
    EXPECT_EQ(b.text(), cat({eCombining, "x"}));
    b.moveToTextStart();
    EXPECT_TRUE(b.eraseForward());
    EXPECT_EQ(b.text(), "x");

    // maxLength cuts a paste at a cluster's start: the accent's letter would fit, the accent wouldn't.
    Buffer limited{{.maxLength = 2}};
    EXPECT_TRUE(limited.insert(cat({"a", eCombining}), Buffer::Input::Pasted));
    EXPECT_EQ(limited.text(), "a");
}

// Typing what joins the character after it leaves the caret inside a cluster: back is to that cluster's start.
TEST_F(EditBufferTest, BackFromInsideAClusterIsToItsStart) {
    useTestShaper();
    Buffer b = with(cat({"ab", grin}));
    b.moveTo(2);
    ASSERT_TRUE(b.insert("\xE2\x80\x8D")); // a ZWJ: b, it and the emoji are one now
    ASSERT_EQ(b.caret(), 5u);
    EXPECT_EQ(b.previousCluster(b.caret()), 1u);
    EXPECT_TRUE(b.eraseBackward());
    EXPECT_EQ(b.text(), cat({"a", grin}));
    EXPECT_TRUE(b.undo());
    EXPECT_EQ(b.caret(), 5u);
    b.moveToPreviousCluster();
    EXPECT_EQ(b.caret(), 1u);
}

TEST_F(EditBufferTest, MovesByWordsAsImGui) {
    const std::string s = "hello, world  foo.bar";
    Buffer b = with(s);
    const auto walk = [&](bool forward) {
        std::vector<std::uint32_t> stops;
        for (int i = 0; i < 7; ++i) {
            if (forward)
                b.moveToNextWord();
            else
                b.moveToPreviousWord();
            stops.push_back(b.caret());
        }
        return stops;
    };
    EXPECT_EQ(walk(true), (std::vector<std::uint32_t>{5, 7, 14, 17, 18, 21, 21}));
    EXPECT_EQ(walk(false), (std::vector<std::uint32_t>{18, 17, 14, 7, 5, 0, 0}));

    b.setOptions({.wordEnds = true}); // macOS: Option + Right stops at a word's end
    b.moveToTextStart();
    EXPECT_EQ(walk(true), (std::vector<std::uint32_t>{6, 12, 18, 21, 21, 21, 21}));

    Buffer lines = with("foo\nbar");
    lines.moveToNextWord();
    EXPECT_EQ(lines.caret(), 3u);
    lines.moveToNextWord();
    EXPECT_EQ(lines.caret(), 4u);

    // A password is one word: nothing about what is hidden shows.
    Buffer password{{.password = true}};
    password.setText(s);
    password.moveToNextWord();
    EXPECT_EQ(password.caret(), s.size());
    password.moveToPreviousWord();
    EXPECT_EQ(password.caret(), 0u);
    password.selectWordAt(3);
    EXPECT_EQ(password.selectedText(), s);
}

TEST_F(EditBufferTest, ErasesByWords) {
    Buffer b = with("hello, world  foo.bar");
    b.moveToTextEnd();
    EXPECT_TRUE(b.eraseWordBackward());
    EXPECT_EQ(b.text(), "hello, world  foo.");
    EXPECT_TRUE(b.eraseWordBackward());
    EXPECT_EQ(b.text(), "hello, world  foo");
    b.moveToTextStart();
    EXPECT_TRUE(b.eraseWordForward());
    EXPECT_EQ(b.text(), ", world  foo");
    EXPECT_TRUE(b.eraseWordForward());
    EXPECT_EQ(b.text(), "world  foo");
    // With a selection, the selection.
    b.select(0, 2);
    EXPECT_TRUE(b.eraseWordForward());
    EXPECT_EQ(b.text(), "rld  foo");
}

TEST_F(EditBufferTest, SelectsWordsAndParagraphs) {
    Buffer b = with("one two,,  three\nnext line\n");
    b.selectWordAt(5);
    EXPECT_EQ(b.selectedText(), "two");
    b.selectWordAt(7);
    EXPECT_EQ(b.selectedText(), ",,");
    b.selectWordAt(9);
    EXPECT_EQ(b.selectedText(), "  ");
    b.selectWordAt(16); // at the line break: the word before it
    EXPECT_EQ(b.selectedText(), "three");
    b.selectWordAt(27); // the empty last line
    EXPECT_FALSE(b.hasSelection());
    b.selectParagraphAt(3);
    EXPECT_EQ(b.selectedText(), "one two,,  three\n");
    b.selectParagraphAt(20);
    EXPECT_EQ(b.selectedText(), "next line\n");
    b.selectAll();
    EXPECT_EQ(b.selectedText(), b.text());
}

TEST_F(EditBufferTest, ASelectionCollapsesToTheEndMovedTowards) {
    Buffer b = with("abcdef");
    b.select(2, 4);
    b.moveToPreviousCluster();
    EXPECT_EQ(b.selection(), (Buffer::Selection{2, 2}));
    b.select(4, 2);
    b.moveToNextCluster();
    EXPECT_EQ(b.selection(), (Buffer::Selection{4, 4}));
    b.select(4, 2);
    b.moveToPreviousWord();
    EXPECT_EQ(b.selection(), (Buffer::Selection{2, 2}));
    b.select(2, 4);
    b.moveToNextWord();
    EXPECT_EQ(b.selection(), (Buffer::Selection{4, 4}));
    // Extending moves the caret and keeps the anchor.
    b.select(2, 4);
    b.moveToNextCluster(true);
    EXPECT_EQ(b.selection(), (Buffer::Selection{2, 5}));
    b.moveToTextStart(true);
    EXPECT_EQ(b.selection(), (Buffer::Selection{2, 0}));
    EXPECT_EQ(b.selectedText(), "ab");

    Buffer lines = with("ab\ncd\nef");
    lines.select(4, 1);
    lines.moveToParagraphEnd(); // from the selection's end
    EXPECT_EQ(lines.selection(), (Buffer::Selection{5, 5}));
    lines.select(1, 4);
    lines.moveToParagraphStart(); // from its start
    EXPECT_EQ(lines.selection(), (Buffer::Selection{0, 0}));
    lines.moveTo(4);
    lines.moveToParagraphEnd(true);
    EXPECT_EQ(lines.selectedText(), "d");
}

TEST_F(EditBufferTest, InsertReplacesTheSelection) {
    Buffer b = with("hello world");
    b.select(0, 5);
    EXPECT_TRUE(b.insert("bye"));
    EXPECT_EQ(b.text(), "bye world");
    EXPECT_EQ(b.selection(), (Buffer::Selection{3, 3}));
    b.select(3, 9);
    EXPECT_TRUE(b.eraseSelection());
    EXPECT_EQ(b.text(), "bye");
    EXPECT_FALSE(b.eraseSelection());
}

TEST_F(EditBufferTest, MaxLengthCountsCharacters) {
    Buffer b{{.maxLength = 5}};
    EXPECT_TRUE(b.insert(cat({"a", eAcute, han})));
    EXPECT_EQ(b.length(), 3u);
    EXPECT_TRUE(b.insert(cat({grin, "xyz"}), Buffer::Input::Pasted)); // cut to the room for two
    EXPECT_EQ(b.text(), cat({"a", eAcute, han, grin, "x"}));
    EXPECT_FALSE(b.insert("q"));
    // What a selection frees counts.
    b.selectAll();
    EXPECT_TRUE(b.insert("zz"));
    EXPECT_EQ(b.text(), "zz");
    // setText isn't held to it.
    EXPECT_TRUE(b.setText("abcdefgh"));
    EXPECT_EQ(b.length(), 8u);
    b.moveToTextEnd();
    EXPECT_FALSE(b.insert("i"));
}

TEST_F(EditBufferTest, TheFilterRefusesCharacters) {
    Buffer b{{.filter = [](char32_t c) { return c >= '0' && c <= '9'; }}};
    EXPECT_TRUE(b.insert("a1b2", Buffer::Input::Pasted));
    EXPECT_EQ(b.text(), "12");
    EXPECT_FALSE(b.insert("abc"));
    EXPECT_EQ(b.text(), "12");
    EXPECT_FALSE(b.canRedo());
}

TEST_F(EditBufferTest, AReadOnlyBufferSelectsButDoesNotEdit) {
    Buffer b{{.readOnly = true}};
    EXPECT_TRUE(b.setText("fixed text"));
    b.moveToTextEnd();
    EXPECT_FALSE(b.insert("x"));
    EXPECT_FALSE(b.eraseBackward());
    EXPECT_FALSE(b.eraseWordBackward());
    b.selectWordAt(1);
    EXPECT_EQ(b.selectedText(), "fixed");
    EXPECT_FALSE(b.eraseSelection());
    EXPECT_FALSE(b.insert("x"));
    b.setComposition("x", 1);
    EXPECT_FALSE(b.composing());
    EXPECT_FALSE(b.commitComposition("x"));
    EXPECT_FALSE(b.undo());
    EXPECT_EQ(b.text(), "fixed text");
}

TEST_F(EditBufferTest, OneLineTakesLineBreaksAsImGuiDoes) {
    Buffer b{{.singleLine = true}};
    EXPECT_TRUE(b.insert("one\ntwo\r\nthree\rfour", Buffer::Input::Pasted));
    EXPECT_EQ(b.text(), "one two three four");
    b.selectAll();
    EXPECT_TRUE(b.insert("a\nb")); // typed: Enter isn't a character
    EXPECT_EQ(b.text(), "ab");
    EXPECT_FALSE(b.insert("\n"));
    EXPECT_TRUE(b.setText("x\ny")); // the app's value is kept
    EXPECT_EQ(b.text(), "x\ny");
}

TEST_F(EditBufferTest, TextComingInIsMadeValid) {
    Buffer b;
    b.setText("a\r\nb\rc\n");
    EXPECT_EQ(b.text(), "a\nb\nc\n");
    b.setText("a\xFF"
              "b");
    EXPECT_EQ(b.text(), cat({"a", replacement, "b"}));
    b.setText("\xE2\x82"
              "x"); // a character cut short: one replacement
    EXPECT_EQ(b.text(), cat({replacement, "x"}));
    b.setText(std::string_view{"ab\0cd", 5}); // a NUL ends the text
    EXPECT_EQ(b.text(), "ab");

    b.setText("");
    EXPECT_TRUE(b.insert("1\r\n2\x01\t3\x7F", Buffer::Input::Pasted)); // control characters but tab and line break go
    EXPECT_EQ(b.text(), "1\n2\t3");
    EXPECT_TRUE(b.insert("\xC3"));
    EXPECT_EQ(b.text(), cat({"1\n2\t3", replacement}));
    EXPECT_EQ(b.length(), 6u);
}

TEST_F(EditBufferTest, SetTextKeepsTheCaret) {
    Buffer b = with("hello");
    b.moveTo(4);
    EXPECT_TRUE(b.setText("hello world"));
    EXPECT_EQ(b.caret(), 4u);
    EXPECT_TRUE(b.setText("hi"));
    EXPECT_EQ(b.caret(), 2u);
    b.moveTo(2);
    EXPECT_TRUE(b.setText(cat({"a", eAcute})));
    EXPECT_EQ(b.caret(), 1u); // inside the é: its start

    // The same text changes nothing, the history included; another one clears it.
    b.moveToTextEnd();
    b.insert("x");
    const std::uint64_t revision = b.revision();
    EXPECT_FALSE(b.setText(b.text()));
    EXPECT_EQ(b.revision(), revision);
    EXPECT_TRUE(b.canUndo());
    EXPECT_TRUE(b.setText("other"));
    EXPECT_FALSE(b.canUndo());
    EXPECT_GT(b.revision(), revision);

    EXPECT_TRUE(b.setTextSelectAll("all of it"));
    EXPECT_EQ(b.selectedText(), "all of it");
    EXPECT_FALSE(b.setTextSelectAll("all of it"));
    EXPECT_EQ(b.selectedText(), "all of it");
}

TEST_F(EditBufferTest, TypingIsUndoneAWordAtATime) {
    Buffer b;
    type(b, "hello world");
    EXPECT_TRUE(b.undo());
    EXPECT_EQ(b.text(), "hello");
    EXPECT_EQ(b.caret(), 5u);
    EXPECT_TRUE(b.undo());
    EXPECT_EQ(b.text(), "");
    EXPECT_FALSE(b.undo());
    EXPECT_TRUE(b.redo());
    EXPECT_EQ(b.text(), "hello");
    EXPECT_TRUE(b.redo());
    EXPECT_EQ(b.text(), "hello world");
    EXPECT_EQ(b.caret(), 11u);
    EXPECT_FALSE(b.redo());
}

TEST_F(EditBufferTest, AMoveAPasteAnEraseOrABreakEndsATypingStep) {
    Buffer b;
    type(b, "ab");
    b.moveToPreviousCluster();
    b.moveToNextCluster();
    type(b, "c");
    b.breakUndo();
    type(b, "d");
    b.insert("ef", Buffer::Input::Pasted);
    type(b, "g");
    b.eraseBackward();
    type(b, "h");
    const std::vector<std::string> expected{"abcdef", "abcdefg", "abcdef", "abcd", "abc", "ab", ""};
    std::vector<std::string> seen;
    while (b.undo())
        seen.push_back(b.text());
    EXPECT_EQ(seen, expected);
}

TEST_F(EditBufferTest, ErasingCoalescesAndRestoresTheSelection) {
    Buffer b = with("abcdef");
    b.moveToTextEnd();
    b.eraseBackward();
    b.eraseBackward();
    b.eraseBackward();
    EXPECT_EQ(b.text(), "abc");
    EXPECT_TRUE(b.undo());
    EXPECT_EQ(b.text(), "abcdef");
    EXPECT_EQ(b.caret(), 6u);
    EXPECT_FALSE(b.canUndo());

    b.moveToTextStart();
    b.eraseForward();
    b.eraseForward();
    EXPECT_EQ(b.text(), "cdef");
    EXPECT_TRUE(b.undo());
    EXPECT_EQ(b.text(), "abcdef");
    EXPECT_FALSE(b.canUndo());

    // Typing over a selection: undo brings the selection back.
    b.select(1, 4);
    type(b, "XY");
    EXPECT_EQ(b.text(), "aXYef");
    EXPECT_TRUE(b.undo());
    EXPECT_EQ(b.text(), "abcdef");
    EXPECT_EQ(b.selection(), (Buffer::Selection{1, 4}));
    EXPECT_TRUE(b.redo());
    EXPECT_EQ(b.text(), "aXYef");
    EXPECT_EQ(b.selection(), (Buffer::Selection{3, 3}));
}

TEST_F(EditBufferTest, ANewEditClearsRedo) {
    Buffer b;
    type(b, "a");
    b.undo();
    EXPECT_TRUE(b.canRedo());
    type(b, "b");
    EXPECT_FALSE(b.canRedo());
    EXPECT_EQ(b.historySteps(), 1u);
}

TEST_F(EditBufferTest, TheHistoryIsBounded) {
    Buffer b{{.historySteps = 3}};
    for (const char c : std::string_view{"abcde"}) {
        b.insert(std::string(1, c), Buffer::Input::Pasted);
    }
    EXPECT_EQ(b.historySteps(), 3u);
    int undone = 0;
    while (b.undo())
        ++undone;
    EXPECT_EQ(undone, 3);
    EXPECT_EQ(b.text(), "ab");

    Buffer bytes{{.historyBytes = 1000}};
    const std::string piece(300, 'x');
    for (int i = 0; i < 5; ++i)
        bytes.insert(piece, Buffer::Input::Pasted);
    EXPECT_LE(bytes.historyBytes(), 1000u);
    EXPECT_GE(bytes.historySteps(), 1u);
    EXPECT_LT(bytes.historySteps(), 5u);
    // The newest step stays, whatever its size.
    bytes.insert(std::string(5000, 'y'), Buffer::Input::Pasted);
    EXPECT_EQ(bytes.historySteps(), 1u);
    EXPECT_TRUE(bytes.undo());
    EXPECT_EQ(bytes.text().size(), 1500u);

    Buffer none{{.historySteps = 0}};
    none.insert("a");
    EXPECT_FALSE(none.canUndo());
    EXPECT_EQ(none.historyBytes(), 0u);

    // Lowering the bound trims what is kept.
    Buffer lowered;
    for (int i = 0; i < 4; ++i)
        lowered.insert("z", Buffer::Input::Pasted);
    lowered.setOptions({.historySteps = 2});
    EXPECT_EQ(lowered.historySteps(), 2u);
}

TEST_F(EditBufferTest, ACompositionIsNotAnEditUntilCommitted) {
    Buffer b;
    type(b, "ab");
    b.breakUndo();
    const std::uint64_t revision = b.revision();
    b.setComposition("\xE3\x81\x8B", 3); // か
    EXPECT_TRUE(b.composing());
    EXPECT_EQ(b.text(), "ab");
    EXPECT_EQ(b.displayText(), "ab\xE3\x81\x8B");
    EXPECT_EQ(b.compositionRange(), (Buffer::Range{2, 5}));
    EXPECT_EQ(b.displaySelection(), (Buffer::Selection{5, 5}));
    EXPECT_GT(b.revision(), revision);
    EXPECT_EQ(b.historySteps(), 1u);

    EXPECT_TRUE(b.commitComposition("\xE5\xAE\xB6")); // 家
    EXPECT_FALSE(b.composing());
    EXPECT_EQ(b.text(), "ab\xE5\xAE\xB6");
    EXPECT_EQ(b.displayText(), b.text());
    EXPECT_TRUE(b.undo());
    EXPECT_EQ(b.text(), "ab");

    // Cancelled: nothing changed, nothing to undo.
    b.clearHistory();
    b.setComposition("x", 1);
    EXPECT_EQ(b.displayText(), "abx");
    b.cancelComposition();
    EXPECT_EQ(b.displayText(), "ab");
    EXPECT_FALSE(b.canUndo());

    // In place of a selection, which the commit replaces.
    b.setText("hello");
    b.select(1, 4);
    b.setComposition("XY", 1);
    EXPECT_EQ(b.displayText(), "hXYo");
    EXPECT_EQ(b.displaySelection(), (Buffer::Selection{2, 2}));
    EXPECT_EQ(b.text(), "hello");
    EXPECT_TRUE(b.commitComposition("Z"));
    EXPECT_EQ(b.text(), "hZo");

    // A move ends it.
    b.setComposition("q", 0);
    b.moveToTextStart();
    EXPECT_FALSE(b.composing());
    EXPECT_EQ(b.displayText(), "hZo");
}

TEST_F(EditBufferTest, TheRevisionCountsChangesOnly) {
    Buffer b;
    const std::uint64_t start = b.revision();
    b.insert("abc");
    EXPECT_EQ(b.revision(), start + 1);
    b.moveToTextStart();
    b.selectAll();
    EXPECT_EQ(b.revision(), start + 1);
    EXPECT_FALSE(b.insert("\x01"));
    EXPECT_EQ(b.revision(), start + 1);
    b.undo();
    EXPECT_EQ(b.revision(), start + 2);
}
