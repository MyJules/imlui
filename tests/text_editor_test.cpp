// imlui's own single-line text editor (imlui.widgets.text_editor), as an ImGui item drawn in a window of its own after
// the tree, and through a TextField: typing, the caret's keys, selecting by keys and the mouse, the clipboard, undo,
// Escape and Enter, Tab, password and read-only fields, the hint, scrolling, reloads, arrow keys, the keys it owns, the
// IME data, the frames the caret's blink asks for, and its state's lifetime (imlui.input.text_edit_state).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.controls;
import imlui.input.text_edit_state;
import imlui.lua.errors;
import imlui.runtime.frame_request;
import imlui.widgets.text_editor;
import imlui.test.headless_frame;
import imlui.test.last_item_probe;

using namespace imlui;

namespace {

/// A field in a window over the tree, edited through ImGui's io as a user would.
class TextEditorTest : public ::testing::Test {
protected:
    void SetUp() override { ASSERT_EQ(m_h.run("root = Column {}"), ""); }

    /// What a frame of the field gave.
    struct Seen {
        bool changed = false;
        bool accepted = false;
        bool canceled = false;
        ArrowKey arrow = ArrowKey::None;
    };

    void frames(int n = 1) { m_h.renderFrames("root", n); }

    /// A press and release of `keys` (modifiers first), a frame each.
    void press(std::initializer_list<ImGuiKey> keys) {
        ImGuiIO& io = ImGui::GetIO();
        for (const ImGuiKey k : keys)
            io.AddKeyEvent(k, true);
        frames();
        for (const ImGuiKey k : keys)
            io.AddKeyEvent(k, false);
        frames();
    }
    void type(const char* utf8) {
        ImGui::GetIO().AddInputCharactersUTF8(utf8);
        frames();
    }
    /// The screen x of byte `offset` of the value (ASCII), in the field as it is not scrolled.
    [[nodiscard]] float xAt(std::size_t offset) const { return m_textX + m_prefix[offset]; }
    [[nodiscard]] float midY() const { return (m_min.y + m_max.y) * 0.5f; }
    void mouseTo(float x, float y) {
        ImGui::GetIO().AddMousePosEvent(x, y);
        frames();
    }
    void mouseButton(bool down) {
        ImGui::GetIO().AddMouseButtonEvent(0, down);
        frames();
    }
    void click(float x, float y) {
        mouseTo(x, y);
        mouseButton(true);
        mouseButton(false);
    }
    /// Activates the field with a click at its end.
    void activate() {
        frames();
        click(m_max.x - 4.0f, midY());
        frames();
        ASSERT_TRUE(active());
    }
    [[nodiscard]] bool active() const { return ImGui::GetActiveID() == m_id && m_id != 0; }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true, .afterTree = [this] { draw(); }}};
    std::string m_value = "hello world";
    widgets::TextEditorOptions m_options;
    float m_width = 300.0f;
    Seen m_seen;         ///< since the test last cleared it
    ImGuiID m_id = 0;    ///< the field's
    ImVec2 m_min, m_max; ///< the field's frame
    float m_textX = 0.0f;
    std::vector<float> m_prefix; ///< the width of the value's first n bytes, for each n
    ImGuiPlatformImeData m_ime{};
    int m_drawVertices = 0; ///< the window's vertices after the field
    /// The window's vertices after the field: where each is, and what of the font atlas it shows (its glyph).
    std::vector<std::array<float, 4>> m_drawn;

private:
    void draw() {
        ImGui::SetNextWindowPos({0.0f, 300.0f});
        ImGui::SetNextWindowSize({400.0f, 120.0f});
        ImGui::Begin("editors", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
        const ImGuiStyle& style = ImGui::GetStyle();
        m_prefix.clear();
        for (std::size_t n = 0; n <= m_value.size(); ++n)
            m_prefix.push_back(n == 0 ? 0.0f : ImGui::CalcTextSize(m_value.c_str(), m_value.c_str() + n).x);
        const widgets::TextEditorResult r = widgets::textEditor("##field", m_value, m_width, m_options);
        m_id = ImGui::GetItemID();
        m_min = ImGui::GetItemRectMin();
        m_max = ImGui::GetItemRectMax();
        m_textX = m_min.x + style.FramePadding.x;
        m_ime = ImGui::GetCurrentContext()->PlatformImeData;
        m_drawVertices = ImGui::GetWindowDrawList()->VtxBuffer.Size;
        m_drawn.clear();
        for (const ImDrawVert& v : ImGui::GetWindowDrawList()->VtxBuffer)
            m_drawn.push_back({v.pos.x, v.pos.y, v.uv.x, v.uv.y});
        m_seen.changed |= r.changed;
        m_seen.accepted |= r.accepted;
        m_seen.canceled |= r.canceled;
        if (r.arrow != ArrowKey::None) m_seen.arrow = r.arrow;
        ImGui::End();
    }
};

} // namespace

TEST_F(TextEditorTest, TypingWritesTheValueBack) {
    m_value.clear();
    activate();
    type("hi");
    EXPECT_EQ(m_value, "hi");
    EXPECT_TRUE(m_seen.changed);
    m_seen = {};
    frames(3);
    EXPECT_FALSE(m_seen.changed) << "no edit, no change";
    type("\t\x7F"); // a tab and DEL are not typed in a single line
    EXPECT_EQ(m_value, "hi");
}

TEST_F(TextEditorTest, CaretKeysMoveAndSelect) {
    activate(); // the caret at the end
    press({ImGuiKey_Home});
    type("A");
    EXPECT_EQ(m_value, "Ahello world");
    press({ImGuiKey_End});
    press({ImGuiKey_LeftArrow});
    type("B");
    EXPECT_EQ(m_value, "Ahello worlBd");
    press({ImGuiMod_Ctrl, ImGuiKey_LeftArrow}); // a word back: before "worlBd"
    type("C");
    EXPECT_EQ(m_value, "Ahello CworlBd");
    press({ImGuiMod_Shift, ImGuiKey_Home}); // selects back to the start
    type("D");
    EXPECT_EQ(m_value, "DworlBd");
    press({ImGuiKey_Backspace});
    EXPECT_EQ(m_value, "worlBd");
    press({ImGuiKey_Delete});
    EXPECT_EQ(m_value, "orlBd");
}

TEST_F(TextEditorTest, WordErasing) {
    activate();
    press({ImGuiMod_Ctrl, ImGuiKey_Backspace});
    EXPECT_EQ(m_value, "hello ");
    type("there");
    press({ImGuiKey_Home});
    press({ImGuiMod_Ctrl, ImGuiKey_Delete}); // to the next word's start
    EXPECT_EQ(m_value, "there");
}

TEST_F(TextEditorTest, AClickPutsTheCaret) {
    activate();
    click(xAt(5), midY());
    type("X");
    EXPECT_EQ(m_value, "helloX world");
}

TEST_F(TextEditorTest, ADragSelects) {
    activate();
    mouseTo(xAt(0) + 1.0f, midY());
    mouseButton(true);
    mouseTo(xAt(5), midY());
    mouseButton(false);
    type("Y");
    EXPECT_EQ(m_value, "Y world");
}

TEST_F(TextEditorTest, ADoubleClickSelectsAWordAndATripleClickAll) {
    activate();
    frames(30); // the activating click isn't counted in
    const float x = xAt(8);
    click(x, midY());
    click(x, midY());
    type("Z");
    EXPECT_EQ(m_value, "hello Z");

    frames(30);
    click(xAt(2), midY());
    click(xAt(2), midY());
    click(xAt(2), midY());
    type("all");
    EXPECT_EQ(m_value, "all");
}

TEST_F(TextEditorTest, AShiftClickExtendsTheSelection) {
    activate();
    click(xAt(2), midY());
    frames(30);
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, true);
    click(xAt(8), midY());
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, false);
    frames();
    type("-");
    EXPECT_EQ(m_value, "he-rld");
}

TEST_F(TextEditorTest, ClipboardCopyCutAndPaste) {
    activate();
    press({ImGuiMod_Ctrl, ImGuiKey_A});
    press({ImGuiMod_Ctrl, ImGuiKey_C});
    EXPECT_EQ(test::HeadlessFrame::clipboardText(), "hello world");
    press({ImGuiKey_End});
    press({ImGuiMod_Shift, ImGuiMod_Ctrl, ImGuiKey_LeftArrow}); // "world"
    press({ImGuiMod_Ctrl, ImGuiKey_X});
    EXPECT_EQ(m_value, "hello ");
    EXPECT_EQ(test::HeadlessFrame::clipboardText(), "world");
    press({ImGuiKey_Home});
    press({ImGuiMod_Ctrl, ImGuiKey_V});
    EXPECT_EQ(m_value, "worldhello ");
    press({ImGuiMod_Shift, ImGuiKey_Insert}); // the other paste
    EXPECT_EQ(m_value, "worldworldhello ");
}

TEST_F(TextEditorTest, UndoAndRedo) {
    m_value.clear();
    activate();
    type("one");
    m_h.advanceTime(2.0); // a pause: what follows is a step of its own
    type(" two");
    press({ImGuiMod_Ctrl, ImGuiKey_Z});
    EXPECT_EQ(m_value, "one");
    press({ImGuiMod_Ctrl, ImGuiKey_Z});
    EXPECT_EQ(m_value, "");
    press({ImGuiMod_Ctrl, ImGuiKey_Y});
    EXPECT_EQ(m_value, "one");
    press({ImGuiMod_Ctrl, ImGuiMod_Shift, ImGuiKey_Z});
    EXPECT_EQ(m_value, "one two");
}

TEST_F(TextEditorTest, EscapeRestoresTheTextAndEnds) {
    activate();
    type("!");
    EXPECT_EQ(m_value, "hello world!");
    m_seen = {};
    press({ImGuiKey_Escape});
    EXPECT_EQ(m_value, "hello world");
    EXPECT_TRUE(m_seen.canceled);
    EXPECT_TRUE(m_seen.changed);
    EXPECT_FALSE(m_seen.accepted);
    EXPECT_FALSE(active());
}

TEST_F(TextEditorTest, EnterAcceptsAndEnds) {
    activate();
    type("!");
    m_seen = {};
    press({ImGuiKey_Enter});
    EXPECT_TRUE(m_seen.accepted);
    EXPECT_FALSE(m_seen.canceled);
    EXPECT_EQ(m_value, "hello world!");
    EXPECT_FALSE(active());
}

TEST_F(TextEditorTest, APasswordShowsBulletsAndCopiesNothing) {
    m_options.password = true;
    m_value = "secret";
    activate();
    type("!");
    EXPECT_EQ(m_value, "secret!");
    press({ImGuiMod_Ctrl, ImGuiKey_A});
    press({ImGuiMod_Ctrl, ImGuiKey_C});
    press({ImGuiMod_Ctrl, ImGuiKey_X});
    EXPECT_EQ(test::HeadlessFrame::clipboardText(), "");
    EXPECT_EQ(m_value, "secret!") << "nothing cut";
    press({ImGuiMod_Ctrl, ImGuiKey_LeftArrow}); // over the whole text
    type("<");
    EXPECT_EQ(m_value, "<secret!");
}

// A line break set from outside (typed or pasted, none gets into a single line) doesn't show the characters.
TEST_F(TextEditorTest, APasswordWithALineBreakShowsBulletsWhileEdited) {
    ImGui::GetIO().ConfigInputTextCursorBlink = false;
    m_options.password = true;
    m_value = "secret\n";
    activate();
    frames();
    const std::vector<std::array<float, 4>> secret = m_drawn;
    m_value = "MMMMMM\n";
    m_options.reload = FieldReload::KeepCaret;
    frames();
    m_options.reload = FieldReload::None;
    frames();
    ASSERT_TRUE(active());
    EXPECT_EQ(m_drawn, secret) << "as many characters: the same bullets";
}

TEST_F(TextEditorTest, AReadOnlyFieldSelectsAndCopiesButDoesntChange) {
    m_options.readOnly = true;
    activate();
    type("x");
    press({ImGuiKey_Backspace});
    press({ImGuiMod_Ctrl, ImGuiKey_X});
    EXPECT_EQ(m_value, "hello world");
    EXPECT_FALSE(m_seen.changed);
    press({ImGuiMod_Ctrl, ImGuiKey_A});
    press({ImGuiMod_Ctrl, ImGuiKey_C});
    EXPECT_EQ(test::HeadlessFrame::clipboardText(), "hello world");
    EXPECT_FALSE(m_ime.WantTextInput) << "no text input for a field that takes none";
}

// Its value isn't its own to edit: a new one shows without a reload, made valid, and isn't written back.
TEST_F(TextEditorTest, AReadOnlyFieldShowsTheValueItIsGiven) {
    m_options.readOnly = true;
    activate();
    for (const auto& [value, shown] : {std::pair{"other", "other"}, std::pair{"a\r\nb", "a\nb"},
                                       std::pair{"a\xFF", "a\uFFFD"}, std::pair{"", ""}, std::pair{"a\rb", "a\nb"}}) {
        m_value = value;
        for (int i = 0; i < 3; ++i) {
            frames();
            EXPECT_EQ(text_edit::text(), std::optional<std::string_view>{shown});
        }
        EXPECT_EQ(m_value, value);
    }
    EXPECT_FALSE(m_seen.changed);
}

TEST_F(TextEditorTest, TheHintShowsWhileTheTextIsEmpty) {
    m_value.clear();
    frames(2);
    const int without = m_drawVertices;
    m_options.hint = "Search";
    frames();
    EXPECT_GT(m_drawVertices, without);
    activate();
    EXPECT_GT(m_drawVertices, without) << "while edited too";
    type("a");
    EXPECT_EQ(m_value, "a");
}

TEST_F(TextEditorTest, ScrollingKeepsTheCaretInView) {
    m_width = 60.0f;
    m_value.clear();
    activate();
    type("the quick brown fox jumps over the lazy dog");
    frames();
    EXPECT_GE(m_ime.InputPos.x + 1.0f, m_min.x);
    EXPECT_LE(m_ime.InputPos.x + 1.0f, m_max.x) << "the caret at the end, in view";
    press({ImGuiKey_Home});
    EXPECT_GE(m_ime.InputPos.x + 1.0f, m_min.x);
    EXPECT_LE(m_ime.InputPos.x + 1.0f, m_min.x + 10.0f) << "back at the start";
}

TEST_F(TextEditorTest, AReloadKeepsTheCaretOrSelectsAll) {
    activate();
    press({ImGuiKey_Home});
    press({ImGuiKey_RightArrow});
    m_value = "HELLO WORLD";
    m_options.reload = FieldReload::KeepCaret;
    frames();
    m_options.reload = FieldReload::None;
    type("_");
    EXPECT_EQ(m_value, "H_ELLO WORLD");

    m_value = "new";
    m_options.reload = FieldReload::SelectAll;
    frames();
    m_options.reload = FieldReload::None;
    type("z");
    EXPECT_EQ(m_value, "z");
}

TEST_F(TextEditorTest, AValueSetWithoutAReloadIsOverwritten) {
    activate();
    m_value = "outside";
    frames();
    EXPECT_EQ(m_value, "hello world") << "the editor's text is written back, as ImGui's live edit";
}

TEST_F(TextEditorTest, ReportedArrowsLeaveTheCaret) {
    m_options.reportArrows = true;
    m_options.ownVerticalArrows = true;
    activate();
    press({ImGuiKey_LeftArrow});
    EXPECT_EQ(m_seen.arrow, ArrowKey::Left);
    press({ImGuiKey_DownArrow});
    EXPECT_EQ(m_seen.arrow, ArrowKey::Down);
    EXPECT_TRUE(active()) << "Down didn't move the focus";
    type("!");
    EXPECT_EQ(m_value, "hello world!");
}

TEST_F(TextEditorTest, TheImeDataFollowTheCaretWhileActive) {
    frames(2);
    EXPECT_FALSE(m_ime.WantTextInput);
    activate();
    EXPECT_TRUE(m_ime.WantTextInput);
    EXPECT_TRUE(m_ime.WantVisible);
    EXPECT_NEAR(m_ime.InputPos.x, xAt(m_value.size()) - 1.0f, 1.0f);
    EXPECT_GE(m_ime.InputPos.y, m_min.y);
    EXPECT_GT(m_ime.InputLineHeight, 0.0f);
    EXPECT_TRUE(ImGui::GetIO().WantTextInput);
}

// An idle field with the focus renders a frame where its caret turns off or on, not one every 100 ms (the engine's
// blanket request it replaced): the caret is shown 0.8 s of every 1.2 s, and held on 0.3 s after it moved.
TEST_F(TextEditorTest, TheCaretAsksForAFrameOnlyWhereItBlinks) {
    activate(); // the caret just put by the click: held on
    frames();
    const int on = m_drawVertices;
    const double toOff = secondsUntilFrame();
    EXPECT_GT(toOff, 0.9) << "the hold and the shown part of the period, less the frames since the click";
    EXPECT_LT(toOff, 1.11);

    const auto dt = static_cast<double>(m_h.deltaTime());
    m_h.advanceTime(toOff - dt); // the frame lands where it was asked for
    frames();
    EXPECT_LT(m_drawVertices, on) << "the caret is off";
    const double toOn = secondsUntilFrame();
    EXPECT_NEAR(toOn, 0.4, 0.002) << "off for the rest of the period";

    m_h.advanceTime(toOn - dt);
    frames();
    EXPECT_EQ(m_drawVertices, on) << "the caret is on again";
    EXPECT_NEAR(secondsUntilFrame(), 0.8, 0.002) << "on for 0.8 s: nothing asked for meanwhile";

    // Not blinking: shown, and no frame asked for.
    ImGui::GetIO().ConfigInputTextCursorBlink = false;
    m_h.advanceTime(1.0); // past the frame it asked for, where it would be off
    frames();
    EXPECT_EQ(m_drawVertices, on);
    EXPECT_TRUE(std::isinf(secondsUntilFrame()));
}

TEST_F(TextEditorTest, TheStateIsKeptAWhileAfterTheEditingThenDropped) {
    activate();
    EXPECT_TRUE(text_edit::editing(m_id));
    EXPECT_EQ(text_edit::activeId(), m_id);
    EXPECT_EQ(text_edit::text(), std::optional<std::string_view>{"hello world"});
    EXPECT_FALSE(text_edit::multiline());
    press({ImGuiKey_Enter});
    EXPECT_EQ(text_edit::activeId(), 0u);
    EXPECT_TRUE(text_edit::editing(m_id)) << "kept, to come back to";
    frames(130);
    EXPECT_FALSE(text_edit::editing(m_id));
}

TEST_F(TextEditorTest, TheMirrorSetsTheTextAndTheSelection) {
    activate();
    EXPECT_TRUE(text_edit::select(0, 5));
    frames();
    type("bye");
    EXPECT_EQ(m_value, "bye world");
    EXPECT_TRUE(text_edit::setText("abc", 1, 1));
    frames();
    EXPECT_EQ(m_value, "abc");
    type("-");
    EXPECT_EQ(m_value, "a-bc");
}

// ------------------------------------------------------------------ an input method's composition

namespace {

/// The field, with an input method's composition the platform would report (text_edit::setComposition), none left
/// from another test.
class TextEditorCompositionTest : public TextEditorTest {
protected:
    void SetUp() override {
        TextEditorTest::SetUp();
        text_edit::endComposition();
        (void)text_edit::takeCompositionCancel();
    }
    void TearDown() override {
        text_edit::endComposition();
        (void)text_edit::takeCompositionCancel();
    }
    void compose(const char* utf8, int cursor = -1, int length = 0) {
        text_edit::setComposition(utf8, cursor, length);
        frames();
    }
    /// The input method commits `utf8`: its composition ends and the text comes typed, in one frame (as SDL sends
    /// them).
    void commit(const char* utf8) {
        text_edit::endComposition();
        type(utf8);
    }
    [[nodiscard]] static float width(std::string_view s) {
        return ImGui::CalcTextSize(s.data(), s.data() + s.size()).x;
    }
};

/// The vertices of a filled rectangle: an underline.
constexpr int rectVertices = 4;

} // namespace

TEST_F(TextEditorCompositionTest, TheConversionOfCharactersToBytes) {
    text_edit::setComposition("\u304b\u306a", 1, 1); // two kana, the second being converted
    EXPECT_EQ(text_edit::composition().caret, 3u);
    EXPECT_EQ(text_edit::composition().targetBegin, 3u);
    EXPECT_EQ(text_edit::composition().targetEnd, 6u);
    const std::uint64_t revision = text_edit::compositionRevision();
    text_edit::setComposition("\u304b\u306a", 1, 1);
    EXPECT_EQ(text_edit::compositionRevision(), revision) << "the same: no change";
    text_edit::setComposition("ab", -1, 0);
    EXPECT_EQ(text_edit::composition().caret, 2u);
    EXPECT_EQ(text_edit::composition().targetBegin, text_edit::composition().targetEnd);
    text_edit::setComposition("ab", 5, 2); // past its end
    EXPECT_EQ(text_edit::composition().caret, 2u);
    EXPECT_EQ(text_edit::composition().targetEnd, 2u);
    text_edit::setComposition("", 0, 0);
    EXPECT_TRUE(text_edit::composition().text.empty());
    EXPECT_GT(text_edit::compositionRevision(), revision);
}

TEST_F(TextEditorCompositionTest, ItShowsInlineUnderlinedButIsntTheValue) {
    activate();
    frames();
    const int plain = m_drawVertices;
    m_seen = {};
    compose("ka");
    EXPECT_EQ(m_value, "hello world");
    EXPECT_FALSE(m_seen.changed);
    EXPECT_EQ(text_edit::text(), std::optional<std::string_view>{"hello world"});
    const int composing = m_drawVertices;
    EXPECT_GT(composing, plain) << "its letters and its line";
    // The candidates show at its start.
    EXPECT_NEAR(m_ime.InputPos.x, xAt(m_value.size()) - 1.0f, 1.0f);
    compose("kana", 2, 2); // "na" being converted: the candidates show there, and it has a thick line
    EXPECT_NEAR(m_ime.InputPos.x, xAt(m_value.size()) + width("ka") - 1.0f, 1.0f);
    commit("ka");
    frames(); // the value written back during the last one: measured again
    EXPECT_EQ(m_value, "hello worldka");
    EXPECT_TRUE(m_seen.changed);
    EXPECT_EQ(composing - m_drawVertices, rectVertices) << "the same letters, without the line";
    EXPECT_NEAR(m_ime.InputPos.x, xAt(m_value.size()) - 1.0f, 1.0f) << "the caret again";
}

TEST_F(TextEditorCompositionTest, TheConvertedPartHasItsThickLineAtTheTextsEnd) {
    for (const char* text : {"", "hello world"}) {
        SCOPED_TRACE(text);
        m_value = text;
        activate();
        press({ImGuiKey_End});
        compose("kana");
        const int thin = m_drawVertices;
        compose("kana", 0, 4); // all of it being converted
        EXPECT_EQ(m_drawVertices - thin, rectVertices);
        press({ImGuiKey_Escape});
        press({ImGuiKey_Escape});
        ASSERT_FALSE(active());
        (void)text_edit::takeCompositionCancel();
    }
}

TEST_F(TextEditorCompositionTest, ACommitIsOneUndoStep) {
    activate();
    type("x");
    compose("a");
    compose("ab");
    EXPECT_EQ(m_value, "hello worldx");
    commit("ab");
    EXPECT_EQ(m_value, "hello worldxab");
    type("y"); // no pause, but a step of its own after the commit
    EXPECT_EQ(m_value, "hello worldxaby");
    press({ImGuiMod_Ctrl, ImGuiKey_Z});
    EXPECT_EQ(m_value, "hello worldxab");
    press({ImGuiMod_Ctrl, ImGuiKey_Z});
    EXPECT_EQ(m_value, "hello worldx");
    press({ImGuiMod_Ctrl, ImGuiKey_Z});
    EXPECT_EQ(m_value, "hello world");
}

TEST_F(TextEditorCompositionTest, ACanceledOneLeavesTheTextAsItWas) {
    activate();
    frames();
    const int plain = m_drawVertices;
    compose("ab");
    EXPECT_GT(m_drawVertices, plain);
    text_edit::endComposition(); // nothing committed
    frames();
    EXPECT_EQ(m_value, "hello world");
    EXPECT_EQ(m_drawVertices, plain);
    EXPECT_FALSE(text_edit::takeCompositionCancel()) << "the input method's own end";
}

TEST_F(TextEditorCompositionTest, ItTakesThePlaceOfTheSelection) {
    activate();
    press({ImGuiMod_Ctrl, ImGuiKey_A});
    compose("ab");
    EXPECT_EQ(m_value, "hello world");
    text_edit::endComposition();
    frames();
    ASSERT_TRUE(text_edit::selection().has_value());
    EXPECT_EQ(text_edit::selection()->begin(), 0u) << "canceled, the selection is still there";
    EXPECT_EQ(text_edit::selection()->end(), m_value.size());
    compose("ab");
    commit("ab");
    EXPECT_EQ(m_value, "ab");
    press({ImGuiMod_Ctrl, ImGuiKey_Z});
    EXPECT_EQ(m_value, "hello world");
}

TEST_F(TextEditorCompositionTest, TheInputMethodOwnsTheKeysWhileItComposes) {
    activate();
    compose("ab");
    const int composing = m_drawVertices;
    press({ImGuiKey_Backspace});
    press({ImGuiKey_LeftArrow});
    press({ImGuiKey_Enter});
    EXPECT_TRUE(active()) << "Enter is the input method's";
    EXPECT_FALSE(m_seen.accepted);
    EXPECT_EQ(m_value, "hello world");
    EXPECT_EQ(m_drawVertices, composing) << "still composing, the caret where it was";
    EXPECT_FALSE(text_edit::takeCompositionCancel());
    press({ImGuiKey_Escape}); // drops the composition, not the editing
    EXPECT_TRUE(active());
    EXPECT_FALSE(m_seen.canceled);
    EXPECT_TRUE(text_edit::composition().text.empty());
    EXPECT_TRUE(text_edit::takeCompositionCancel()) << "the input method's canceled too";
    press({ImGuiKey_Escape});
    EXPECT_FALSE(active());
    EXPECT_EQ(m_value, "hello world");
}

TEST_F(TextEditorCompositionTest, AClickCancelsIt) {
    activate();
    compose("ab");
    click(xAt(5), midY()); // in the field: the caret goes there
    EXPECT_TRUE(active());
    EXPECT_TRUE(text_edit::takeCompositionCancel());
    type("_");
    EXPECT_EQ(m_value, "hello_ world");
    compose("cd");
    click(m_max.x + 50.0f, midY()); // elsewhere: the editing ends
    EXPECT_FALSE(active());
    EXPECT_EQ(m_value, "hello_ world");
    EXPECT_TRUE(text_edit::takeCompositionCancel());
}

// The click is on the text as it is shown, the composition in it: the caret goes where it was aimed in the text.
TEST_F(TextEditorCompositionTest, AClickPutsTheCaretWhereItWasAimed) {
    activate();
    press({ImGuiKey_Home});
    compose("kana");
    click(xAt(6) + width("kana"), midY()); // past it: before "world"
    type("_");
    EXPECT_EQ(m_value, "hello _world");

    frames(30); // the next click isn't a double click
    press({ImGuiKey_Home});
    compose("kana");
    click(xAt(0) + width("ka"), midY()); // in it: where it was being typed
    type("<");
    EXPECT_EQ(m_value, "<hello _world");

    frames(30);
    ASSERT_TRUE(text_edit::select(0, 6)); // "<hello"
    frames();
    compose("ab"); // shown in place of the selection
    click(xAt(0) + width("ab _wo"), midY());
    type("-");
    EXPECT_EQ(m_value, "<hello _wo-rld");
}

// The composition's text goes with the press, so the text shifts under the mouse: moving on with the button held isn't a
// drag. The next press is as any other.
TEST_F(TextEditorCompositionTest, ThePressThatCancelsItDoesntDrag) {
    activate();
    press({ImGuiKey_Home});
    compose("kana");
    mouseTo(xAt(6) + width("kana"), midY()); // before "world"
    mouseButton(true);
    mouseTo(xAt(6) + width("kana") + 3.0f, midY());
    mouseTo(xAt(2), midY());
    EXPECT_EQ(text_edit::selection()->begin(), text_edit::selection()->end());
    mouseButton(false);
    type("_");
    EXPECT_EQ(m_value, "hello _world");

    frames(30); // the next press isn't a double click
    mouseTo(xAt(0) + 1.0f, midY());
    mouseButton(true);
    mouseTo(xAt(5), midY());
    mouseButton(false);
    type("Y");
    EXPECT_EQ(m_value, "Y _world");
}

// A finger's long press selects the word it is on, and moving on doesn't select more.
TEST_F(TextEditorCompositionTest, TheLongPressThatCancelsItDoesntDrag) {
    activate();
    frames(30);
    press({ImGuiKey_Home});
    compose("kana");
    ImGui::GetIO().AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
    mouseTo(xAt(8) + width("kana"), midY()); // in "world"
    mouseButton(true);
    frames(40); // more than half a second
    EXPECT_EQ(text_edit::selection()->begin(), 6u);
    EXPECT_EQ(text_edit::selection()->end(), 11u);
    mouseTo(xAt(2), midY());
    EXPECT_EQ(text_edit::selection()->begin(), 6u);
    EXPECT_EQ(text_edit::selection()->end(), 11u);
    mouseButton(false);
    ImGui::GetIO().AddMouseSourceEvent(ImGuiMouseSource_Mouse);
    frames();
}

TEST_F(TextEditorCompositionTest, OneOfBeforeIsntShownInAFieldActivatedLater) {
    activate();
    frames();
    const int plain = m_drawVertices;
    click(m_max.x + 50.0f, midY()); // ends the editing
    ASSERT_FALSE(active());
    text_edit::setComposition("ab", -1, 0); // no field takes it
    frames();
    EXPECT_TRUE(text_edit::takeCompositionCancel()) << "no text input being edited: canceled";
    text_edit::setComposition("ab", -1, 0);
    activate();
    frames();
    EXPECT_EQ(m_drawVertices, plain);
    EXPECT_EQ(m_value, "hello world");
}

TEST_F(TextEditorCompositionTest, APasswordFieldDoesntShowIt) {
    m_options.password = true;
    m_value = "secret";
    activate();
    frames();
    const int plain = m_drawVertices;
    compose("ab");
    EXPECT_EQ(m_drawVertices, plain) << "not even as bullets";
    EXPECT_EQ(m_value, "secret");
    EXPECT_FALSE(text_edit::takeCompositionCancel()) << "the input method goes on";
    commit("ab");
    EXPECT_EQ(m_value, "secretab");
}

TEST_F(TextEditorCompositionTest, AReadOnlyFieldTakesNone) {
    m_options.readOnly = true;
    activate();
    frames();
    const int plain = m_drawVertices;
    compose("ab");
    EXPECT_EQ(m_drawVertices, plain);
    EXPECT_EQ(m_value, "hello world");
}

// ------------------------------------------------------------------ through a TextField

namespace {

class TextEditorFieldTest : public ::testing::Test {
protected:
    void SetUp() override { m_h.registerType<test::LastItemProbe>("Probe"); }
    void run(const std::string& code) { ASSERT_EQ(m_h.run(code), ""); }
    void frames(int n = 1) { m_h.renderFrames("root", n); }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

TEST_F(TextEditorFieldTest, AShortcutDoesntFireForAKeyTheFieldOwns) {
    run(R"(
        s = state { t = "text" }
        fired = 0
        root = Column { Probe { TextField { id = "f", text = bind(s, "t") } },
                        Shortcut { "Ctrl+A", onActivated = function() fired = fired + 1 end },
                        Shortcut { "Home", onActivated = function() fired = fired + 10 end } })");
    frames(2);
    run("f:focus()");
    frames(3);
    ImGuiIO& io = ImGui::GetIO();
    for (const ImGuiKey k : {ImGuiKey_Home, ImGuiKey_A}) {
        if (k == ImGuiKey_A) io.AddKeyEvent(ImGuiMod_Ctrl, true);
        io.AddKeyEvent(k, true);
        frames();
        io.AddKeyEvent(k, false);
        io.AddKeyEvent(ImGuiMod_Ctrl, false);
        frames();
    }
    io.AddInputCharacter('x');
    frames(2);
    run(R"(assert(fired == 0, fired); assert(s.t == "x", s.t))"); // Ctrl+A selected all: replaced
    EXPECT_TRUE(luaui::errors().empty());
}

// (Tab goes through imlui's own tab_focus, around the tree: a field drawn after it isn't reached.)
TEST_F(TextEditorFieldTest, TabMovesOnAndSelectsTheNextText) {
    run(R"(
        s = state { a = "first", b = "second" }
        root = Column { TextField { id = "f", text = bind(s, "a") }, TextField { id = "g", text = bind(s, "b") } })");
    frames(2);
    run("f:focus()");
    frames(3);
    ImGuiIO& io = ImGui::GetIO();
    io.AddKeyEvent(ImGuiKey_End, true);
    frames();
    io.AddKeyEvent(ImGuiKey_End, false);
    io.AddInputCharacter('!');
    frames(2);
    io.AddKeyEvent(ImGuiKey_Tab, true);
    frames();
    io.AddKeyEvent(ImGuiKey_Tab, false);
    frames(2);
    io.AddInputCharacter('x');
    frames(2);
    run(R"(assert(s.a == "first!", s.a); assert(s.b == "x", s.b))"); // the second's text was selected: replaced
    // Shift+Tab back: selected again, the state kept being the second field's (ImGui keeps one too).
    io.AddKeyEvent(ImGuiMod_Shift, true);
    io.AddKeyEvent(ImGuiKey_Tab, true);
    frames();
    io.AddKeyEvent(ImGuiKey_Tab, false);
    io.AddKeyEvent(ImGuiMod_Shift, false);
    frames(2);
    io.AddInputCharacter('?');
    frames(2);
    run(R"(assert(s.a == "?", s.a))");
}

// What an input method composes isn't the field's text until it commits it: no onTextChanged, the bound value as it
// was.
TEST_F(TextEditorFieldTest, ACompositionChangesNothingUntilItIsCommitted) {
    text_edit::endComposition();
    (void)text_edit::takeCompositionCancel();
    run(R"(
        s = state { t = "" }
        changes = 0
        root = Column { TextField { id = "f", text = bind(s, "t"),
                                    onTextChanged = function() changes = changes + 1 end } })");
    frames(2);
    run("f:focus()");
    frames(3);
    text_edit::setComposition("ni", -1, 0);
    frames(2);
    text_edit::setComposition("\u306b", -1, 0);
    frames(2);
    run(R"(assert(s.t == "", s.t); assert(changes == 0, changes))");
    text_edit::endComposition();
    ImGui::GetIO().AddInputCharactersUTF8("\u306b");
    frames(2);
    run(R"(assert(s.t == "\u{306b}", s.t); assert(changes == 1, changes))");
    EXPECT_TRUE(luaui::errors().empty());
}
