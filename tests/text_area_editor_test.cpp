// imlui's own multi-line text editor (imlui.widgets.text_editor's textAreaEditor), as an ImGui item drawn in a window
// of its own after the tree: line breaks, the keys that move by lines (Up and Down keeping their x, Home and End on a
// wrapped line, paging), the mouse across lines (a drag scrolling the view, a triple click's paragraph), wrapping and
// the scrollbar, the view kept on the caret and where it was scrolled, the lines measured, read-only, a reload, Escape,
// undo and the IME data. The shaper's lines in both editors are at the end.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.controls;
import imlui.features.textshaping.shaper;
import imlui.input.text_edit_state;
import imlui.text.shaping;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.widgets.text_editor;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

/// A TextArea's editor in a window over the tree, edited through ImGui's io as a user would.
class TextAreaEditorTest : public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_EQ(m_h.run("root = Column {}"), "");
        frames();
    }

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
    void mouseTo(float x, float y) {
        ImGui::GetIO().AddMousePosEvent(x, y);
        frames();
    }
    void mouseButton(bool down) {
        ImGui::GetIO().AddMouseButtonEvent(0, down);
        frames();
    }
    void click(ImVec2 at) {
        mouseTo(at.x, at.y);
        mouseButton(true);
        mouseButton(false);
    }
    /// The screen position of the middle of line `line` (from the text's first), `x` pixels into it, as it is
    /// scrolled now.
    [[nodiscard]] ImVec2 at(std::size_t line, float x = 1.0f) const {
        return {m_origin.x + x, m_origin.y - m_scrollY + static_cast<float>(line) * m_advance + m_advance * 0.5f};
    }
    /// The width of `s` in the field's font.
    [[nodiscard]] static float width(std::string_view s) {
        return ImGui::CalcTextSize(s.data(), s.data() + s.size()).x;
    }
    /// Activates the field with a click on its first line.
    void activate() {
        click(at(0));
        frames();
        ASSERT_TRUE(active());
    }
    [[nodiscard]] bool active() const { return ImGui::GetActiveID() == m_id && m_id != 0; }
    [[nodiscard]] std::uint32_t caret() const {
        const auto s = text_edit::selection();
        return s ? s->caret : 0u;
    }
    [[nodiscard]] std::string selected() const {
        const auto s = text_edit::selection();
        return s ? m_value.substr(s->begin(), s->end() - s->begin()) : std::string{};
    }
    /// The visual lines the field's text takes, from its child window's content height.
    [[nodiscard]] int lines() const {
        const float pad = ImGui::GetStyle().FramePadding.y;
        return static_cast<int>(std::lround((m_child->ContentSize.y - pad * 2.0f) / m_advance));
    }
    /// "line 0\nline 1\n..." of `n` lines.
    static std::string numbered(int n) {
        std::string s;
        for (int i = 0; i < n; ++i)
            s += std::format("{}line {}", i == 0 ? "" : "\n", i);
        return s;
    }
    /// The field `n` lines high (in its line advance), with the frame padding.
    void linesHigh(float n) { m_size.y = n * m_advance + ImGui::GetStyle().FramePadding.y * 2.0f; }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true, .afterTree = [this] { draw(); }}};
    std::string m_value = "first line\nsecond line\nthird line";
    widgets::TextEditorOptions m_options;
    ImVec2 m_size{300.0f, 0.0f};
    bool m_shown = true;
    struct Seen {
        bool changed = false;
        bool accepted = false;
        bool canceled = false;
    } m_seen;
    ImGuiID m_id = 0;
    ImGuiWindow* m_child = nullptr;
    ImVec2 m_origin{}; ///< the text's top left on the screen, not scrolled
    float m_scrollY = 0.0f;
    float m_advance = 0.0f;
    ImGuiPlatformImeData m_ime{};

private:
    void draw() {
        ImGui::SetNextWindowPos({0.0f, 200.0f});
        ImGui::SetNextWindowSize({500.0f, 300.0f});
        ImGui::Begin("areas", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
        if (m_options.lineAdvance == 0.0f) m_options.lineAdvance = std::round(ImGui::GetFontSize() * 1.5f);
        m_advance = m_options.lineAdvance;
        if (m_size.y == 0.0f) linesHigh(5.0f);
        if (m_shown) {
            const widgets::TextEditorResult r = widgets::textAreaEditor("##area", m_value, m_size, m_options);
            m_id = ImGui::GetItemID();
            m_child = ImGui::GetCurrentWindow()->DC.ChildWindows.back();
            const ImVec2 pad = ImGui::GetStyle().FramePadding;
            m_origin = {m_child->Pos.x + pad.x, m_child->Pos.y + pad.y};
            m_scrollY = m_child->Scroll.y;
            m_ime = ImGui::GetCurrentContext()->PlatformImeData;
            m_seen.changed |= r.changed;
            m_seen.accepted |= r.accepted;
            m_seen.canceled |= r.canceled;
        }
        ImGui::Button("elsewhere", {100.0f, 20.0f});
        ImGui::End();
        m_options.reload = FieldReload::None; // a reload asked for one frame
    }
};

} // namespace

TEST_F(TextAreaEditorTest, EnterTypesALineBreakAndCtrlEnterEnds) {
    m_value = "ab";
    activate();
    press({ImGuiKey_End});
    press({ImGuiKey_Enter});
    type("c");
    press({ImGuiKey_KeypadEnter});
    press({ImGuiMod_Shift, ImGuiKey_Enter});
    type("d");
    EXPECT_EQ(m_value, "ab\nc\n\nd");
    EXPECT_TRUE(text_edit::multiline());
    EXPECT_FALSE(m_seen.accepted);
    press({ImGuiMod_Ctrl, ImGuiKey_Enter});
    EXPECT_TRUE(m_seen.accepted);
    EXPECT_FALSE(active());
    EXPECT_EQ(m_value, "ab\nc\n\nd");
}

// An Enter held since before the field was active (the one that ended another field, held on) types nothing until it
// is let go: a second of ImGui's key repeat made line breaks.
TEST_F(TextAreaEditorTest, AnEnterHeldFromBeforeDoesntRepeatIntoIt) {
    m_value = "ab";
    ImGuiIO& io = ImGui::GetIO();
    io.AddKeyEvent(ImGuiKey_Enter, true);
    frames();
    activate();
    frames(60); // past ImGui's repeat delay, at its rate
    EXPECT_EQ(m_value, "ab");
    EXPECT_TRUE(active());
    io.AddKeyEvent(ImGuiKey_Enter, false);
    frames();
    press({ImGuiKey_End});
    press({ImGuiKey_Enter});
    EXPECT_EQ(m_value, "ab\n");
}

TEST_F(TextAreaEditorTest, UpAndDownKeepTheirXOverShortLines) {
    m_value = "abcdefgh\nab\nabcdefgh";
    activate();
    press({ImGuiKey_Home});
    for (int i = 0; i < 6; ++i)
        press({ImGuiKey_RightArrow});
    ASSERT_EQ(caret(), 6u);
    press({ImGuiKey_DownArrow});
    EXPECT_EQ(caret(), 11u) << "the short line's end";
    press({ImGuiKey_DownArrow});
    EXPECT_EQ(caret(), 18u) << "back to the x the first move started from";
    press({ImGuiKey_UpArrow});
    press({ImGuiKey_UpArrow});
    EXPECT_EQ(caret(), 6u);
    // A move sideways forgets the x.
    press({ImGuiKey_DownArrow});
    press({ImGuiKey_LeftArrow});
    press({ImGuiKey_DownArrow});
    EXPECT_EQ(caret(), 13u);
    // Up on the first line goes to its start, Down on the last to its end.
    press({ImGuiMod_Ctrl, ImGuiKey_Home});
    press({ImGuiKey_RightArrow});
    press({ImGuiKey_UpArrow});
    EXPECT_EQ(caret(), 0u);
    press({ImGuiMod_Ctrl, ImGuiKey_End});
    press({ImGuiKey_LeftArrow});
    press({ImGuiKey_DownArrow});
    EXPECT_EQ(caret(), m_value.size());
}

TEST_F(TextAreaEditorTest, HomeAndEndGoToTheEndsOfAWrappedLine) {
    m_value = "aaaa bbbb cccc dddd eeee";
    // Wraps after "aaaa bbbb " and "cccc dddd ".
    m_size.x = width("aaaa bbbb cc") + ImGui::GetStyle().FramePadding.x; // the text starts the padding in
    activate();
    ASSERT_EQ(lines(), 3);
    press({ImGuiMod_Ctrl, ImGuiKey_Home});
    press({ImGuiKey_End});
    EXPECT_EQ(caret(), 10u);
    EXPECT_FLOAT_EQ(m_ime.InputPos.y, std::trunc(m_origin.y)) << "on the first line still, at its end";
    EXPECT_GT(m_ime.InputPos.x, m_origin.x + width("aaaa bbbb") - 2.0f);
    press({ImGuiKey_End}); // stays
    EXPECT_EQ(caret(), 10u);
    EXPECT_FLOAT_EQ(m_ime.InputPos.y, std::trunc(m_origin.y));
    press({ImGuiKey_Home});
    EXPECT_EQ(caret(), 0u);
    press({ImGuiKey_DownArrow});
    EXPECT_EQ(caret(), 10u);
    EXPECT_FLOAT_EQ(m_ime.InputPos.y, std::trunc(m_origin.y + m_advance)) << "the second line's start";
    press({ImGuiKey_End});
    EXPECT_EQ(caret(), 20u);
    press({ImGuiKey_Home});
    EXPECT_EQ(caret(), 10u) << "the visual line's start, not the paragraph's";
    press({ImGuiMod_Shift, ImGuiKey_End});
    EXPECT_EQ(selected(), "cccc dddd ");
    type("X");
    EXPECT_EQ(m_value, "aaaa bbbb Xeeee");
}

TEST_F(TextAreaEditorTest, PageDownAndUpMoveByTheViewsLines) {
    m_value = numbered(40);
    linesHigh(5.0f);
    activate();
    press({ImGuiMod_Ctrl, ImGuiKey_Home});
    press({ImGuiKey_PageDown});
    const auto lineOf = [&] { return std::ranges::count(m_value.substr(0, caret()), '\n'); };
    EXPECT_EQ(lineOf(), 5);
    EXPECT_FLOAT_EQ(m_scrollY, 5.0f * m_advance);
    press({ImGuiKey_PageDown});
    EXPECT_EQ(lineOf(), 10);
    press({ImGuiMod_Shift, ImGuiKey_PageUp});
    EXPECT_EQ(lineOf(), 5);
    EXPECT_EQ(selected(), m_value.substr(caret(), selected().size()));
    EXPECT_EQ(std::ranges::count(selected(), '\n'), 5);
    press({ImGuiKey_PageUp});
    press({ImGuiKey_PageUp});
    EXPECT_EQ(caret(), 0u);
    EXPECT_FLOAT_EQ(m_scrollY, 0.0f);
}

TEST_F(TextAreaEditorTest, TheViewKeepsTheCaretInView) {
    m_value = numbered(40);
    activate();
    press({ImGuiMod_Ctrl, ImGuiKey_End});
    EXPECT_GT(m_scrollY, 0.0f);
    EXPECT_FLOAT_EQ(m_scrollY, m_child->ScrollMax.y);
    press({ImGuiMod_Ctrl, ImGuiKey_Home});
    EXPECT_FLOAT_EQ(m_scrollY, 0.0f);
    for (int i = 0; i < 6; ++i)
        press({ImGuiKey_DownArrow});
    // The caret's line (the seventh) is the last one in view.
    const float pad = ImGui::GetStyle().FramePadding.y;
    EXPECT_FLOAT_EQ(m_scrollY, 7.0f * m_advance - (m_size.y - pad * 2.0f));
    // Ctrl + Up scrolls a line, the caret staying.
    const std::uint32_t was = caret();
    press({ImGuiMod_Ctrl, ImGuiKey_UpArrow});
    EXPECT_EQ(caret(), was);
    EXPECT_FLOAT_EQ(m_scrollY, 6.0f * m_advance - (m_size.y - pad * 2.0f));
}

TEST_F(TextAreaEditorTest, ADragAcrossLinesSelectsAndScrollsPastTheEdge) {
    m_value = numbered(40);
    activate();
    mouseTo(at(1).x, at(1).y);
    mouseButton(true);
    mouseTo(at(3, 20.0f).x, at(3).y);
    EXPECT_EQ(selected().substr(0, 6), "line 1");
    EXPECT_EQ(std::ranges::count(selected(), '\n'), 2);
    // Held below the view: it scrolls and selects on, each frame.
    mouseTo(at(0).x, m_child->Pos.y + m_size.y + 20.0f);
    const float scrolled = m_scrollY;
    frames(10);
    EXPECT_GT(m_scrollY, scrolled);
    EXPECT_GT(std::ranges::count(selected(), '\n'), 8);
    mouseButton(false);
    const std::string kept = selected();
    frames(5);
    EXPECT_EQ(selected(), kept);
}

TEST_F(TextAreaEditorTest, AFingerScrollsTheTextBeingEditedAndLeavesTheCaret) {
    m_value = numbered(40);
    activate();
    const std::uint32_t was = caret();
    // A finger dragged up over the text, a frame a step, lifted where it stopped: a scroll, not a tap.
    const ImVec2 from = at(4, 20.0f);
    constexpr float step = 12.0f;
    constexpr int steps = 8;
    ASSERT_EQ(m_h.run(std::format("native.injectTouch(1, 'down', {}, {})", from.x, from.y)), "");
    frames(2);
    for (int i = 1; i <= steps; ++i) {
        ASSERT_EQ(m_h.run(std::format("native.injectTouch(1, 'move', {}, {})", from.x,
                                      from.y - step * static_cast<float>(i))),
                  "");
        frames();
    }
    ASSERT_EQ(m_h.run(std::format("native.injectTouch(1, 'up', {}, {})", from.x, from.y - step * steps)), "");
    // The view flings on a moment, the editing held, and goes on once it stops.
    frames(120);
    EXPECT_GT(m_scrollY, 0.0f);
    EXPECT_TRUE(active());
    EXPECT_EQ(caret(), was);
    EXPECT_EQ(selected(), "");
    // A tap puts the caret where it was, once the finger is let go.
    const std::size_t line = 2 + static_cast<std::size_t>(m_scrollY / m_advance);
    const ImVec2 tap = at(line, 0.5f);
    ASSERT_EQ(m_h.run(std::format("native.injectTouch(1, 'down', {}, {})", tap.x, tap.y)), "");
    frames(2);
    EXPECT_EQ(caret(), was);
    ASSERT_EQ(m_h.run(std::format("native.injectTouch(1, 'up', {}, {})", tap.x, tap.y)), "");
    frames(2);
    EXPECT_TRUE(active());
    const std::string tapped = std::format("line {}", line);
    EXPECT_EQ(m_value.substr(caret(), tapped.size()), tapped);
}

TEST_F(TextAreaEditorTest, ATripleClickSelectsAParagraphAndADragGoesByParagraphs) {
    m_value = "one two\nthree four\nfive six";
    activate();
    frames(30); // the activating click isn't counted in
    const ImVec2 p = at(1, width("thr"));
    click(p);
    click(p);
    EXPECT_EQ(selected(), "three");
    mouseTo(p.x, p.y);
    mouseButton(true);
    EXPECT_EQ(selected(), "three four\n");
    mouseTo(at(2, 2.0f).x, at(2).y);
    EXPECT_EQ(selected(), "three four\nfive six");
    mouseButton(false);
    type("X");
    EXPECT_EQ(m_value, "one two\nX");
}

TEST_F(TextAreaEditorTest, LongLinesWrapUnlessWrapIsOff) {
    m_value = std::string(400, 'w');
    for (std::size_t i = 5; i < m_value.size(); i += 6)
        m_value[i] = ' ';
    frames(2);
    EXPECT_GT(lines(), 3) << "wrapped by default";
    EXPECT_FLOAT_EQ(m_child->ScrollMax.x, 0.0f);
    m_options.wrap = false;
    frames(2);
    EXPECT_EQ(lines(), 1);
    // Unwrapped, the caret at the end scrolls the line sideways; inactive, it shows its start again.
    activate();
    press({ImGuiKey_End});
    EXPECT_GT(m_ime.InputPos.x, m_origin.x);
    EXPECT_LT(m_ime.InputPos.x, m_origin.x + m_size.x);
    press({ImGuiKey_Escape});
    EXPECT_FALSE(active());
}

// The wrap width is the view's less a vertical scrollbar, which ImGui shows from the last frame's content: a narrower
// width never makes fewer lines, so the scrollbar can't come and go.
TEST_F(TextAreaEditorTest, TheScrollbarAndTheWrapSettle) {
    m_value.clear();
    for (int i = 0; i < 60; ++i)
        m_value += i % 7 == 6 ? "wrapping\n" : "words ";
    linesHigh(10.0f);
    for (float w = 150.0f; w <= 320.0f; w += 2.5f) {
        m_size.x = w;
        frames(3);
        const bool scrollbar = m_child->ScrollbarY;
        const int count = lines();
        for (int i = 0; i < 4; ++i) {
            frames();
            ASSERT_EQ(m_child->ScrollbarY, scrollbar) << w;
            ASSERT_EQ(lines(), count) << w;
        }
    }
}

TEST_F(TextAreaEditorTest, OnlyTheLinesInViewAreLaidOut) {
    m_value = numbered(20000);
    m_options.wrap = false;
    frames(2);
    const std::size_t first = widgets::textAreaParagraphsMeasured(m_id);
    EXPECT_GT(first, 0u);
    EXPECT_LT(first, 40u) << "unwrapped: no paragraph counted";
    frames(10);
    EXPECT_EQ(widgets::textAreaParagraphsMeasured(m_id), first) << "kept between frames";
    // Wrapped, each paragraph's lines are counted once, and then only those in view are laid out.
    m_options.wrap = true;
    frames(2);
    const std::size_t counted = widgets::textAreaParagraphsMeasured(m_id);
    EXPECT_GE(counted, 20000u);
    EXPECT_LT(counted, 20000u + 40u);
    frames(10);
    EXPECT_EQ(widgets::textAreaParagraphsMeasured(m_id), counted);
    // Edited: the editor's layout, the same way.
    activate();
    press({ImGuiMod_Ctrl, ImGuiKey_End});
    const std::size_t editing = widgets::textAreaParagraphsMeasured(m_id);
    type("x");
    EXPECT_LT(widgets::textAreaParagraphsMeasured(m_id) - editing, 20000u + 80u);
    EXPECT_EQ(m_value.substr(m_value.size() - 11), "line 19999x");
}

TEST_F(TextAreaEditorTest, WhereItIsScrolledIsKeptWhenTheEditingEndsAndBegins) {
    m_value = numbered(40);
    activate();
    for (int i = 0; i < 15; ++i)
        press({ImGuiKey_DownArrow});
    const float scrolled = m_scrollY;
    ASSERT_GT(scrolled, 0.0f);
    // A click elsewhere ends the editing: the view stays.
    click({60.0f, m_child->Pos.y + m_size.y + 10.0f});
    EXPECT_FALSE(active());
    frames(3);
    EXPECT_FLOAT_EQ(m_scrollY, scrolled);
    // A click on the text puts the caret there, the view where it is.
    click(at(15, 0.5f));
    EXPECT_TRUE(active());
    EXPECT_FLOAT_EQ(m_scrollY, scrolled);
    EXPECT_EQ(m_value.substr(caret(), 7), "line 15");
    // The wheel scrolls it while it isn't edited.
    press({ImGuiKey_Escape});
    ImGui::GetIO().AddMouseWheelEvent(0.0f, 1.0f);
    frames(3);
    EXPECT_LT(m_scrollY, scrolled);
}

TEST_F(TextAreaEditorTest, AReadOnlyFieldSelectsCopiesAndScrollsButDoesntChange) {
    m_value = numbered(40);
    m_options.readOnly = true;
    activate();
    type("x");
    press({ImGuiKey_Enter});
    press({ImGuiKey_Backspace});
    EXPECT_EQ(m_value, numbered(40));
    press({ImGuiMod_Shift, ImGuiKey_DownArrow});
    press({ImGuiMod_Ctrl, ImGuiKey_C});
    EXPECT_EQ(test::HeadlessFrame::clipboardText(), "line 0\n");
    press({ImGuiMod_Ctrl, ImGuiKey_End});
    EXPECT_GT(m_scrollY, 0.0f);
    EXPECT_TRUE(active());
    EXPECT_FALSE(m_ime.WantTextInput) << "no IME for a field that takes no text";
}

TEST_F(TextAreaEditorTest, AReloadKeepsTheCaretOnItsLine) {
    activate();
    press({ImGuiKey_DownArrow});
    const std::uint32_t was = caret();
    m_value = "FIRST LINE\nsecond line\nthird line";
    m_options.reload = FieldReload::KeepCaret;
    frames();
    EXPECT_EQ(caret(), was);
    type("!");
    EXPECT_EQ(m_value, "FIRST LINE\n!second line\nthird line");
}

TEST_F(TextAreaEditorTest, EscapePutsTheLinesBack) {
    const std::string was = m_value;
    activate();
    press({ImGuiKey_Enter});
    type("new");
    press({ImGuiKey_Enter});
    EXPECT_NE(m_value, was);
    m_seen = {};
    press({ImGuiKey_Escape});
    EXPECT_EQ(m_value, was);
    EXPECT_TRUE(m_seen.canceled);
    EXPECT_FALSE(active());
}

TEST_F(TextAreaEditorTest, UndoGoesBackOverLines) {
    m_value.clear();
    activate();
    type("one");
    press({ImGuiKey_Enter});
    type("two");
    m_h.advanceTime(2.0); // a pause: what follows is a step of its own
    press({ImGuiKey_Enter});
    type("three");
    EXPECT_EQ(m_value, "one\ntwo\nthree");
    press({ImGuiMod_Ctrl, ImGuiKey_Z});
    EXPECT_EQ(m_value, "one\ntwo");
    // On back to the start, a step or a few (a line break may end one), and forward again.
    int steps = 1;
    for (; steps < 6 && !m_value.empty(); ++steps)
        press({ImGuiMod_Ctrl, ImGuiKey_Z});
    EXPECT_EQ(m_value, "");
    for (int i = 0; i < steps; ++i)
        press({ImGuiMod_Ctrl, ImGuiKey_Y});
    EXPECT_EQ(m_value, "one\ntwo\nthree");
}

TEST_F(TextAreaEditorTest, TheImeDataAreOnTheCaretsLine) {
    activate();
    press({ImGuiMod_Ctrl, ImGuiKey_Home});
    press({ImGuiKey_DownArrow});
    press({ImGuiKey_DownArrow});
    press({ImGuiKey_End});
    EXPECT_TRUE(m_ime.WantTextInput);
    EXPECT_FLOAT_EQ(m_ime.InputLineHeight, m_advance);
    EXPECT_FLOAT_EQ(m_ime.InputPos.y, std::trunc(m_origin.y + 2.0f * m_advance));
    EXPECT_NEAR(m_ime.InputPos.x, std::trunc(m_origin.x + width("third line")) - 1.0f, 1.0f);
    EXPECT_TRUE(text_edit::multiline());
    EXPECT_EQ(text_edit::text(), std::optional<std::string_view>{m_value});
}

TEST_F(TextAreaEditorTest, APasswordKeepsItsLinesAndDoesntWrap) {
    m_value = "secret one two three four five six seven\nnext";
    m_options.password = true;
    frames(2);
    EXPECT_EQ(lines(), 2);
    activate();
    press({ImGuiMod_Ctrl, ImGuiKey_A});
    press({ImGuiMod_Ctrl, ImGuiKey_C});
    EXPECT_NE(test::HeadlessFrame::clipboardText(), m_value);
}

// An input method's composition in a wrapped line is laid out with the text, its candidates at its start, on its line;
// a field going away while it composes has the input method's canceled.
TEST_F(TextAreaEditorTest, ACompositionWrapsWithTheLineAndEndsWithTheField) {
    text_edit::endComposition();
    (void)text_edit::takeCompositionCancel();
    m_value = "one\ntwo";
    activate();
    press({ImGuiMod_Ctrl, ImGuiKey_End});
    frames();
    EXPECT_EQ(lines(), 2);
    const std::string composed(80, 'x'); // more than a line's width
    text_edit::setComposition(composed, -1, 0);
    frames(2);
    EXPECT_GT(lines(), 2) << "the layout follows the text shown";
    EXPECT_EQ(m_value, "one\ntwo");
    EXPECT_FLOAT_EQ(m_ime.InputPos.y, std::trunc(m_origin.y + m_advance)) << "its start's line";
    EXPECT_NEAR(m_ime.InputPos.x, std::trunc(m_origin.x + width("two")) - 1.0f, 1.0f);
    EXPECT_FALSE(text_edit::takeCompositionCancel());
    m_shown = false; // the field goes away while it composes
    frames(2);
    EXPECT_TRUE(text_edit::takeCompositionCancel());
    EXPECT_TRUE(text_edit::composition().text.empty());
    EXPECT_EQ(m_value, "one\ntwo");
}

// The shaper's lines: the editors measure, hit, select and draw each line as the shaper (the textshaping feature's)
// draws it, with Segoe UI as the fallback for Hebrew.
class ShapedTextEditorTest : public ::testing::Test {
protected:
    void SetUp() override {
        m_shaper = text::shaper();
        text::setShaper(&textshaping::shaper());
        ASSERT_EQ(m_h.run("root = Column {}"), "");
        (void)m_h.run("ui.theme { fonts = { fallback = { 'system:/fonts/segoeui.ttf' } } }");
        frames(2);
    }
    void TearDown() override { text::setShaper(m_shaper); }

    void frames(int n = 1) { m_h.renderFrames("root", n); }
    void press(std::initializer_list<ImGuiKey> keys) {
        ImGuiIO& io = ImGui::GetIO();
        for (const ImGuiKey k : keys)
            io.AddKeyEvent(k, true);
        frames();
        for (const ImGuiKey k : keys)
            io.AddKeyEvent(k, false);
        frames();
    }
    void click(ImVec2 p) {
        ImGuiIO& io = ImGui::GetIO();
        io.AddMousePosEvent(p.x, p.y);
        frames();
        io.AddMouseButtonEvent(0, true);
        frames();
        io.AddMouseButtonEvent(0, false);
        frames();
    }
    /// The shaper's caret x of byte `offset` of `line`, in the field's font.
    [[nodiscard]] float caretX(std::string_view line, std::size_t offset) const {
        return text::caretX(m_font, m_fontSize, line, offset, text::Shaping::Always);
    }
    /// The selection rectangles drawn in the field: each four vertices of ImGuiCol_TextSelectedBg.
    [[nodiscard]] int selectionRects() const { return m_selectionVertices / 4; }

    test::HeadlessFrame m_h{
        test::HeadlessFrame::Options{.builtins = true, .systemFonts = true, .afterTree = [this] { draw(); }}};
    bool m_multiline = false;
    std::string m_value = "abc \u05D0\u05D1\u05D2 def"; // alef 4, bet 6, gimel 8, space 10
    ImGuiID m_id = 0;
    ImVec2 m_min{};
    ImFont* m_font = nullptr;
    float m_fontSize = 0.0f;
    float m_textX = 0.0f;
    float m_textY = 0.0f;
    int m_selectionVertices = 0;
    ImGuiPlatformImeData m_ime{};
    const text::Shaper* m_shaper = nullptr;

private:
    void draw() {
        ImGui::SetNextWindowPos({0.0f, 200.0f});
        ImGui::SetNextWindowSize({500.0f, 200.0f});
        ImGui::Begin("shaped", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
        pushFont(TextStyle::BodyMedium);
        m_font = ImGui::GetFont();
        m_fontSize = ImGui::GetFontSize();
        const ImVec2 pad = ImGui::GetStyle().FramePadding;
        ImDrawList* dl = nullptr;
        int before = 0;
        if (m_multiline) {
            (void)widgets::textAreaEditor("##shaped", m_value, {300.0f, 100.0f});
            ImGuiWindow* child = ImGui::GetCurrentWindow()->DC.ChildWindows.back();
            dl = child->DrawList;
            m_textX = child->Pos.x + pad.x;
            m_textY = child->Pos.y + pad.y;
        } else {
            dl = ImGui::GetWindowDrawList();
            before = dl->VtxBuffer.Size;
            (void)widgets::textEditor("##shaped", m_value, 300.0f);
            m_textX = ImGui::GetItemRectMin().x + pad.x;
            m_textY = ImGui::GetItemRectMin().y + pad.y;
        }
        m_id = ImGui::GetItemID();
        m_min = ImGui::GetItemRectMin();
        const ImU32 selection = ImGui::GetColorU32(ImGuiCol_TextSelectedBg);
        m_selectionVertices = 0;
        for (int i = before; i < dl->VtxBuffer.Size; ++i)
            m_selectionVertices += dl->VtxBuffer[i].col == selection ? 1 : 0;
        m_ime = ImGui::GetCurrentContext()->PlatformImeData;
        ImGui::PopFont();
        ImGui::End();
    }
};

TEST_F(ShapedTextEditorTest, TheCaretIsWhereTheShaperPutsIt) {
    for (const bool multiline : {false, true}) {
        SCOPED_TRACE(multiline ? "several lines" : "a single line");
        m_multiline = multiline;
        m_value = "abc \u05D0\u05D1\u05D2 def";
        frames(2);
        click({m_textX + 2.0f, m_textY + m_fontSize * 0.5f});
        ASSERT_EQ(ImGui::GetActiveID(), m_id);
        press({ImGuiKey_Home});
        for (const std::uint32_t offset : {4u, 6u, 10u, 14u}) {
            press({ImGuiKey_Home});
            // Right moves by clusters, logically: count them to the offset.
            for (std::uint32_t at = 0; at < offset;) {
                press({ImGuiKey_RightArrow});
                at = text_edit::selection()->caret;
                ASSERT_LE(at, offset);
            }
            EXPECT_NEAR(m_ime.InputPos.x, std::trunc(m_textX + caretX(m_value, offset)) - 1.0f, 1.0f) << offset;
        }
        press({ImGuiKey_Escape});
    }
}

TEST_F(ShapedTextEditorTest, ASelectionOverTheDirectionChangeIsTwoRectangles) {
    for (const bool multiline : {false, true}) {
        SCOPED_TRACE(multiline ? "several lines" : "a single line");
        m_multiline = multiline;
        frames(2);
        click({m_textX + 2.0f, m_textY + m_fontSize * 0.5f});
        ASSERT_EQ(ImGui::GetActiveID(), m_id);
        ASSERT_TRUE(text_edit::select(2, 6)); // "c alef": the c and the space on the left, the alef on the right
        frames(2);
        EXPECT_EQ(selectionRects(), 2);
        ASSERT_TRUE(text_edit::select(0, 3));
        frames(2);
        EXPECT_EQ(selectionRects(), 1);
        press({ImGuiKey_Escape});
    }
}

TEST_F(ShapedTextEditorTest, BackspaceErasesAWholeCluster) {
    for (const bool multiline : {false, true}) {
        SCOPED_TRACE(multiline ? "several lines" : "a single line");
        m_multiline = multiline;
        m_value = "a\u05D1\u05BC"; // bet with a dagesh: one cluster
        frames(2);
        click({m_textX + 2.0f, m_textY + m_fontSize * 0.5f});
        ASSERT_EQ(ImGui::GetActiveID(), m_id);
        press({ImGuiKey_End});
        press({ImGuiKey_Backspace});
        EXPECT_EQ(m_value, "a");
        press({ImGuiKey_Escape});
    }
}
