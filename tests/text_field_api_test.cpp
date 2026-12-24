// The Lua API of TextField and TextArea over imlui's text editor: the selection (selectionStart, selectionEnd,
// select(), onSelectionChanged) in Lua's 1-based inclusive bytes, maxLength, inputFilter, and undo() / redo() with
// canUndo / canRedo, through the headless frame harness and injected input, as a script and a user use them.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.test.headless_frame;
import imlui.test.last_item_probe;
import imlui.text.shaping;
import imlui.theme.theme;
import imlui.ui.elements.text_field;

using namespace imlui;

namespace {

using Probe = test::LastItemProbe;

class TextFieldApiTest : public ::testing::Test {
protected:
    void SetUp() override {
        luaui::clearErrors();
        m_h.registerType<Probe>("Probe");
    }
    void TearDown() override { luaui::clearErrors(); }

    void run(const std::string& code) { ASSERT_EQ(m_h.run(code), ""); }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    /// A click in the middle of the probe `id`'s item.
    void clickProbe(const std::string& id) {
        const Probe* p = m_h.instance<Probe>(id);
        ASSERT_NE(p, nullptr) << id;
        const ImVec2 a = p->min(), b = p->max();
        m_h.click("root", (a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
        frames(2);
    }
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
        frames(2);
    }
    void paste(const char* utf8) {
        ImGui::SetClipboardText(utf8);
        press({ImGuiMod_Ctrl, ImGuiKey_V});
    }
    /// `f:focus()` and the frames it takes to be edited.
    void focus(const std::string& id) {
        run(id + ":focus()");
        frames(3);
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

// ------------------------------------------------------------------ the selection

TEST_F(TextFieldApiTest, TheSelectionPropsStartAtTheTextsStartAndFollowTheEditing) {
    run(R"(
        calls = {}
        root = Column { TextField { id = "f", text = "hello",
            onSelectionChanged = function(_, s, e) calls[#calls + 1] = s .. "," .. e end } })");
    run(R"(assert(f.selectionStart == 1 and f.selectionEnd == 0, "before the first frame"))");
    run(R"(assert(f.canUndo == false and f.canRedo == false))");
    frames(2);
    run(R"(assert(#calls == 0, #calls))");
    focus("f"); // a single line brought in by the keyboard: all selected
    run(R"(assert(f.selectionStart == 1 and f.selectionEnd == 5, f.selectionStart .. "," .. f.selectionEnd))");
    run(R"(assert(#calls == 1 and calls[1] == "1,5", table.concat(calls, " ")))");
    press({ImGuiKey_End});
    run(R"(assert(f.selectionStart == 6 and f.selectionEnd == 5, "the caret at the end"))");
    press({ImGuiMod_Shift, ImGuiKey_LeftArrow});
    press({ImGuiMod_Shift, ImGuiKey_LeftArrow});
    run(R"(assert(f.text:sub(f.selectionStart, f.selectionEnd) == "lo", f.selectionStart .. "," .. f.selectionEnd))");
    frames(10); // once per change, not per frame
    run(R"(assert(#calls == 4, table.concat(calls, " ")))");
    type("p!");
    run(R"(assert(f.text == "help!" and f.selectionStart == 6 and f.selectionEnd == 5, f.text))");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors()[0];
}

// The selection is kept when the editing ends, as an HTML input keeps it.
TEST_F(TextFieldApiTest, TheSelectionIsKeptWhenTheEditingEnds) {
    run(R"(root = Column { Probe { id = "p", TextField { id = "f", text = "hello world" } }, Button { "x" } })");
    frames(2);
    focus("f");
    press({ImGuiKey_Home});
    press({ImGuiMod_Shift, ImGuiKey_RightArrow});
    press({ImGuiKey_Tab}); // on to the button
    frames(130);           // past the editor's own state
    run(R"(assert(f.selectionStart == 1 and f.selectionEnd == 1, f.selectionStart .. "," .. f.selectionEnd))");
}

TEST_F(TextFieldApiTest, SelectWhileTheFieldIsEditedShowsAtOnceAndKeepsTheCaretsEnd) {
    run(R"(root = Column { TextField { id = "f", text = "hello" } })");
    frames(2);
    focus("f");
    run(R"(f:select(2, 4))");
    run(R"(assert(f.selectionStart == 2 and f.selectionEnd == 4))"); // a method publishes at once
    frames(2);
    // The caret after `to`: Shift + Right grows the selection to the right.
    press({ImGuiMod_Shift, ImGuiKey_RightArrow});
    run(R"(assert(f.selectionStart == 2 and f.selectionEnd == 5, f.selectionStart .. "," .. f.selectionEnd))");
    // From past `to + 1`: the caret before `to`, so Shift + Right takes from the start.
    run(R"(f:select(4, 2))");
    run(R"(assert(f.selectionStart == 2 and f.selectionEnd == 4, f.selectionStart .. "," .. f.selectionEnd))");
    frames(2);
    press({ImGuiMod_Shift, ImGuiKey_RightArrow});
    run(R"(assert(f.selectionStart == 3 and f.selectionEnd == 4, f.selectionStart .. "," .. f.selectionEnd))");
    // An empty one: the caret before byte 3.
    run(R"(f:select(3, 2))");
    frames(2);
    type("X");
    run(R"(assert(f.text == "heXllo", f.text))");
    // Clamped to the text.
    run(R"(f:select(-5, 100))");
    run(R"(assert(f.selectionStart == 1 and f.selectionEnd == 6, f.selectionStart .. "," .. f.selectionEnd))");
    run(R"(f:select(100, 99))");
    run(R"(assert(f.selectionStart == 7 and f.selectionEnd == 6, f.selectionStart .. "," .. f.selectionEnd))");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors()[0];
}

// A field not being edited keeps a selection a script makes, for when it is: the keyboard's focus doesn't select all
// of it then (a click still puts the caret where it clicks).
TEST_F(TextFieldApiTest, SelectWhileTheFieldIsntEditedIsKeptForItsEditing) {
    run(R"(
        calls = 0
        root = Column { TextField { id = "f", text = "hello", onSelectionChanged = function() calls = calls + 1 end } })");
    frames(2);
    run(R"(f:select(2, 3))");
    run(R"(assert(f.selectionStart == 2 and f.selectionEnd == 3 and calls == 1, calls))");
    frames(5);
    run(R"(assert(f.selectionStart == 2 and f.selectionEnd == 3 and calls == 1, calls))");
    focus("f");
    run(R"(assert(f.selectionStart == 2 and f.selectionEnd == 3, f.selectionStart .. "," .. f.selectionEnd))");
    type("Z");
    run(R"(assert(f.text == "hZlo", f.text))");
}

// The view shows a selection made before the editing, as one made during it.
TEST_F(TextFieldApiTest, ASelectionMadeBeforeTheEditingIsScrolledIntoView) {
    run(R"(
        long = ("word "):rep(200) .. "end"
        many = ("line\n"):rep(100) .. "end"
        root = Column { Probe { id = "lineProbe", TextField { id = "f", text = long } },
                        Probe { id = "areaProbe", TextArea { id = "area", text = many, height = 120 } } })");
    frames(2);
    for (const auto& [id, probe] : {std::pair{"f", "lineProbe"}, std::pair{"area", "areaProbe"}}) {
        SCOPED_TRACE(id);
        run(std::format("{0}:select(#{0}.text - 2, #{0}.text)", id));
        focus(id);
        const Probe* p = m_h.instance<Probe>(probe);
        ASSERT_NE(p, nullptr);
        const ImVec2 caret = ImGui::GetCurrentContext()->PlatformImeData.InputPos;
        EXPECT_GE(caret.x, p->min().x);
        EXPECT_LE(caret.x, p->max().x);
        EXPECT_GE(caret.y, p->min().y);
        EXPECT_LE(caret.y, p->max().y);
    }
}

// focus() on the field being edited (a Shortcut's handler, while the user types) does nothing: the next key goes in
// where the caret is, a selection stays as it is.
TEST_F(TextFieldApiTest, FocusOnTheFieldBeingEditedDoesNothing) {
    run(R"(root = Column { TextField { id = "line", text = "hello" }, TextArea { id = "area", text = "hello" } })");
    frames(2);
    for (const std::string id : {"line", "area"}) {
        SCOPED_TRACE(id);
        focus(id);
        press({ImGuiKey_Home});
        press({ImGuiKey_RightArrow});
        focus(id);
        type("X");
        run(std::format(R"(assert({0}.text == "hXello", {0}.text))", id));
        press({ImGuiMod_Shift, ImGuiKey_RightArrow});
        press({ImGuiMod_Shift, ImGuiKey_RightArrow});
        focus(id);
        run(std::format(R"(assert({0}.selectionStart == 3 and {0}.selectionEnd == 4,
            {0}.selectionStart .. "," .. {0}.selectionEnd))",
                        id));
        press({ImGuiMod_Shift, ImGuiKey_LeftArrow}); // the caret still at the selection's end
        type("-");
        run(std::format(R"(assert({0}.text == "hX-llo", {0}.text))", id));
    }
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors()[0];
}

TEST_F(TextFieldApiTest, FocusOnTheAreaBeingEditedKeepsTheScrollPosition) {
    run(R"(root = Column { Probe { id = "p",
        TextArea { id = "scrolled", text = ("line\n"):rep(100) .. "end", height = 120 } } })");
    frames(2);
    run("scrolled:select(#scrolled.text + 1, #scrolled.text)");
    focus("scrolled");
    const auto scroll = [] {
        float y = 0.0f;
        for (const ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
            if (w->WasActive) y = std::max(y, w->Scroll.y);
        return y;
    };
    const float atCaret = scroll();
    ASSERT_GT(atCaret, 0.0f);
    const Probe* p = m_h.instance<Probe>("p");
    ASSERT_NE(p, nullptr);
    ImGui::GetIO().AddMousePosEvent((p->min().x + p->max().x) * 0.5f, (p->min().y + p->max().y) * 0.5f);
    frames();
    ImGui::GetIO().AddMouseWheelEvent(0.0f, 5.0f); // the caret, at the end, goes out of view
    frames(60);
    const float scrolled = scroll();
    ASSERT_LT(scrolled, atCaret);
    focus("scrolled");
    EXPECT_EQ(scroll(), scrolled);
    type("!");
    run(R"(assert(scrolled.text:sub(-4) == "end!", scrolled.text:sub(-10)))");
}

// A selection or a text the script sets just before the focus() shows, as without it.
TEST_F(TextFieldApiTest, FocusOnTheFieldBeingEditedKeepsWhatTheScriptJustSet) {
    run(R"(root = Column { TextField { id = "oneLine", text = "hello" }, TextArea { id = "lines", text = "hello" } })");
    frames(2);
    for (const std::string id : {"oneLine", "lines"}) {
        SCOPED_TRACE(id);
        focus(id);
        run(std::format("{0}:select(2, 3); {0}:focus()", id));
        frames(3);
        run(std::format(R"(assert({0}.selectionStart == 2 and {0}.selectionEnd == 3,
            {0}.selectionStart .. "," .. {0}.selectionEnd))",
                        id));
        type("Z");
        run(std::format(R"(assert({0}.text == "hZlo", {0}.text))", id));
        run(std::format(R"({0}.text = "other"; {0}:focus())", id)); // the caret where it was
        frames(3);
        type("+");
        run(std::format(R"(assert({0}.text == "ot+her", {0}.text))", id));
    }
}

// The props are settable, as the method: each keeps the other end (moved along when it would cross it).
TEST_F(TextFieldApiTest, TheSelectionPropsAreSettable) {
    run(R"(
        s = state { from = 1, to = 0 }
        root = Column { TextField { id = "f", text = "hello world",
                                    selectionStart = bind(s, "from"), selectionEnd = bind(s, "to") } })");
    frames(2);
    run(R"(s.from = 7; s.to = 11)");
    frames(2);
    run(R"(assert(f.text:sub(s.from, s.to) == "world"))");
    run(R"(s.from = 3)"); // the end kept
    frames(2);
    run(R"(assert(s.from == 3 and s.to == 11, s.from .. "," .. s.to))");
    run(R"(s.to = 1)"); // before the start: an empty selection at 2, written back (two-way)
    frames(2);
    run(R"(assert(s.from == 2 and s.to == 1, s.from .. "," .. s.to))");
    // The user's selection is written back too.
    focus("f");
    run(R"(assert(s.from == 2 and s.to == 1, s.from .. "," .. s.to))");
    press({ImGuiMod_Shift, ImGuiKey_End});
    run(R"(assert(s.from == 2 and s.to == 11, s.from .. "," .. s.to))");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors()[0];
}

// Positions are bytes, as Lua's strings count them, never inside a character: a position inside one takes it in.
TEST_F(TextFieldApiTest, PositionsAreBytesSnappedToCharacters) {
    // a (1), é (2-3), 日 (4-6), 𝄞 (7-10), e + U+0301 (11-13), 😀 (14-17)
    run(R"(
        t = "a\u{E9}\u{65E5}\u{1D11E}e\u{301}\u{1F600}"
        root = Column { TextField { id = "f", text = t } })");
    frames(2);
    run(R"(function selected(from, to) f:select(from, to); return f.text:sub(f.selectionStart, f.selectionEnd) end)");
    run(R"(assert(selected(3, 5) == "\u{E9}\u{65E5}", "inside both: both taken in"))");
    run(R"(assert(selected(8, 8) == "\u{1D11E}"))");
    run(R"(assert(selected(15, 16) == "\u{1F600}"))");
    run(R"(assert(selected(1, 1) == "a" and selected(2, 3) == "\u{E9}"))");
    // The combining mark: a character of its own without the shaper's clusters, one with its letter with them.
    const bool clusters = text::clusterStart("e\u0301", 1) == 0;
    run(std::format(R"(assert(selected(12, 12) == "{}"))", clusters ? "e\\u{301}" : "\\u{301}"));
    // An empty selection inside a character: the caret before it.
    run(R"(f:select(5, 4))");
    run(R"(assert(f.selectionStart == 4 and f.selectionEnd == 3, f.selectionStart .. "," .. f.selectionEnd))");
    // While edited: the caret moves over whole characters.
    focus("f");
    press({ImGuiKey_Home});
    press({ImGuiKey_RightArrow});
    press({ImGuiMod_Shift, ImGuiKey_RightArrow});
    run(R"(assert(f.selectionStart == 2 and f.selectionEnd == 3, f.selectionStart .. "," .. f.selectionEnd))");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors()[0];
}

// A password's positions are its real text's; a read-only field selects.
TEST_F(TextFieldApiTest, APasswordAndAReadOnlyFieldSelect) {
    run(R"(root = Column { TextField { id = "p", text = "secret", password = true },
                           TextField { id = "r", text = "fixed", readOnly = true } })");
    frames(2);
    run(R"(p:select(2, 4); r:select(1, 3))");
    run(R"(assert(p.text:sub(p.selectionStart, p.selectionEnd) == "ecr"))");
    run(R"(assert(r.text:sub(r.selectionStart, r.selectionEnd) == "fix"))");
    focus("r");
    press({ImGuiMod_Shift, ImGuiKey_RightArrow});
    run(R"(assert(r.selectionStart == 1 and r.selectionEnd == 4, r.selectionStart .. "," .. r.selectionEnd))");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors()[0];
}

// onSelectionChanged once per change; a selection its handler makes is published without calling it again.
TEST_F(TextFieldApiTest, TheHandlerIsntCalledAgainForItsOwnSelection) {
    run(R"(
        calls = 0
        root = Column { TextField { id = "f", text = "hello",
            onSelectionChanged = function(self, s, e)
                calls = calls + 1
                if e >= s then self:select(e + 1, e) end -- a selection collapses to its end
            end } })");
    frames(2);
    run(R"(f:select(2, 3))");
    run(R"(assert(calls == 1, calls))");
    run(R"(assert(f.selectionStart == 4 and f.selectionEnd == 3, f.selectionStart .. "," .. f.selectionEnd))");
    frames(5);
    run(R"(assert(calls == 1, calls))");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors()[0];
}

// A script's text keeps the selection in it, at most at its end.
TEST_F(TextFieldApiTest, AScriptsTextKeepsTheSelectionInIt) {
    run(R"(root = Column { TextField { id = "f", text = "hello world" } })");
    frames(2);
    run(R"(f:select(7, 11))");
    run(R"(f.text = "hey")");
    frames(2);
    run(R"(assert(f.selectionStart == 4 and f.selectionEnd == 3, f.selectionStart .. "," .. f.selectionEnd))");
}

// Set while the field is edited, it shows with the caret where it was and nothing selected; a selection the script then
// makes in it stays.
TEST_F(TextFieldApiTest, AnInlineCompletionStaysSelected) {
    run(R"(
        calls = {}
        root = Column { TextField { id = "f", text = "",
            onTextChanged = function(self, t)
                if t == "he" then
                    self.text = "hello"
                    self:select(#t + 1, #self.text)
                end
            end,
            onSelectionChanged = function(_, s, e) calls[#calls + 1] = s .. "," .. e end } })");
    frames(2);
    focus("f");
    type("he");
    run(R"(assert(f.text == "hello", f.text))");
    run(R"(assert(f.selectionStart == 3 and f.selectionEnd == 5, f.selectionStart .. "," .. f.selectionEnd))");
    frames(5);
    run(R"(assert(f.selectionStart == 3 and f.selectionEnd == 5, f.selectionStart .. "," .. f.selectionEnd))");
    run(R"(assert(calls[#calls] == "3,5", table.concat(calls, " ")))");
    type("y"); // typed over the completion
    run(R"(assert(f.text == "hey", f.text))");

    press({ImGuiMod_Ctrl, ImGuiKey_A});
    run(R"(f.text = "howdy")"); // no selection made in it
    frames(2);
    run(R"(assert(f.selectionStart == 4 and f.selectionEnd == 3, f.selectionStart .. "," .. f.selectionEnd))");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors()[0];
}

// ------------------------------------------------------------------ a text the editor makes valid

// Line breaks other than "\n" and invalid UTF-8 are made valid in the editor's copy; the field's own `text` stays as
// the script set it until an edit.
TEST_F(TextFieldApiTest, FocusingATextMadeValidIsntAnEdit) {
    int n = 0;
    for (const char* element : {"TextField", "TextArea"})
        for (const char* bytes : {"a\\r\\nb", "a\\rb", "a\\xFFb"}) {
            SCOPED_TRACE(std::format("{} {}", element, bytes));
            const std::string id = std::format("f{}", ++n);
            run(std::format(R"(
                raw = "{}"
                changes = 0
                root = Column {{ {} {{ id = "{}", text = raw, onTextChanged = function() changes = changes + 1 end }},
                                Button {{ "x" }} }}
                f = {}
            )",
                            bytes, element, id, id));
            frames(2);
            focus(id);
            press({ImGuiKey_End});
            run("assert(changes == 0 and f.text == raw, changes)");
            press({ImGuiKey_Tab});
            frames(2);
            run("assert(changes == 0 and f.text == raw, changes)");
            focus(id);
            press({ImGuiMod_Ctrl, ImGuiKey_End});
            type("!");
            const std::string valid = std::string_view{bytes}.contains("xFF") ? "a\\u{FFFD}b!" : "a\\nb!";
            run(std::format(R"(assert(changes == 1 and f.text == "{}", changes))", valid));
            press({ImGuiKey_Backspace}); // erased again: still the edited text
            run(std::format(R"(assert(changes == 2 and f.text .. "!" == "{}", changes))", valid));
        }
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors()[0];
}

// Escape puts back the text as the script set it, not as the editor made it valid: also when the edits were taken back.
TEST_F(TextFieldApiTest, EscapePutsBackTheTextBeforeItWasMadeValid) {
    int n = 0;
    for (const char* element : {"TextField", "TextArea"})
        for (const char* bytes : {"a\\r\\nb", "a\\rb", "a\\xFFb"})
            for (const bool erased : {false, true}) {
                SCOPED_TRACE(std::format("{} {} {}", element, bytes, erased));
                const std::string id = std::format("e{}", ++n);
                run(std::format(R"(
                    raw = "{}"
                    changes, cancels, last = 0, 0, nil
                    root = Column {{ {} {{ id = "{}", text = raw,
                                          onTextChanged = function(_, t) changes = changes + 1; last = t end,
                                          onCanceled = function() cancels = cancels + 1 end }},
                                    Button {{ "x" }} }}
                    f = {}
                )",
                                bytes, element, id, id));
                frames(2);
                focus(id);
                press({ImGuiKey_Escape}); // nothing edited: nothing changes
                run("assert(changes == 0 and cancels == 1 and f.text == raw, changes)");
                focus(id);
                press({ImGuiMod_Ctrl, ImGuiKey_End});
                type("!");
                if (erased) press({ImGuiKey_Backspace});
                run("assert(f.text ~= raw); before = changes");
                press({ImGuiKey_Escape});
                run("assert(f.text == raw, f.text)");
                run("assert(changes == before + 1 and last == raw and cancels == 2, changes)");
                frames(3);
                run("assert(changes == before + 1 and f.text == raw, changes)");
            }
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors()[0];
}

// Shift + Tab back to such a field keeps its caret, as to any other.
TEST_F(TextFieldApiTest, ComingBackToATextMadeValidKeepsTheCaret) {
    int n = 0;
    for (const char* bytes : {"abc", "a\\xFFc"}) {
        SCOPED_TRACE(bytes);
        const std::string id = std::format("f{}", ++n);
        run(std::format(R"(root = Column {{ TextField {{ id = "{0}", text = "{1}" }}, Button {{ "x" }} }}
                           f = {0})",
                        id, bytes));
        frames(2);
        focus(id);
        press({ImGuiKey_Home});
        press({ImGuiKey_Tab});
        press({ImGuiMod_Shift, ImGuiKey_Tab});
        frames(2);
        run(R"(assert(f.selectionStart == 1 and f.selectionEnd == 0, f.selectionStart .. "," .. f.selectionEnd))");
    }
}

// ------------------------------------------------------------------ maxLength

TEST_F(TextFieldApiTest, MaxLengthCountsCharactersAndCutsAPaste) {
    run(R"(
        s = state { t = "" }
        root = Column { TextField { id = "f", text = bind(s, "t"), maxLength = 3 } })");
    frames(2);
    focus("f");
    type("abcd");
    run(R"(assert(s.t == "abc", s.t))");
    press({ImGuiMod_Ctrl, ImGuiKey_A});
    paste("\u00E9\u65E5\U0001D11E\U0001F600x"); // 2-, 3-, 4-byte characters and an emoji: code points
    run(R"(assert(s.t == "\u{E9}\u{65E5}\u{1D11E}", s.t))");
    press({ImGuiMod_Ctrl, ImGuiKey_A});
    paste("e\u0301\U0001F600x"); // a letter and its mark are two
    run(R"(assert(s.t == "e\u{301}\u{1F600}", s.t))");
    // Over the limit by a script: shown whole, only erasing changes it.
    run(R"(s.t = "abcdef")");
    frames(2);
    press({ImGuiKey_End});
    type("g");
    run(R"(assert(s.t == "abcdef", s.t))");
    press({ImGuiKey_Backspace});
    run(R"(assert(s.t == "abcde", s.t))");
    // Unset: no limit.
    run(R"(f.maxLength = nil)");
    frames(2);
    type("fgh");
    run(R"(assert(s.t == "abcdefgh", s.t))");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors()[0];
}

// ------------------------------------------------------------------ inputFilter

TEST_F(TextFieldApiTest, TheInputFilterFiltersTypingAndPastingNotTheScript) {
    run(R"(
        s = state { t = "" }
        asked = {}
        root = Column { TextField { id = "f", text = bind(s, "t"), inputFilter = function(c)
            asked[#asked + 1] = c
            return c:match("^%d$") ~= nil
        end } })");
    frames(2);
    focus("f");
    type("a1\u00E92"); // \u takes four digits: a 2 after the é
    run(R"(assert(s.t == "12", s.t))");
    run(R"(assert(table.concat(asked, " ") == "a 1 \u{E9} 2", table.concat(asked, " ")))");
    paste("3x\U0001F6004");
    run(R"(assert(s.t == "1234", s.t))");
    run(R"(assert(asked[#asked] == "4" and asked[#asked - 1] == "\u{1F600}", asked[#asked - 1]))");
    run(R"(s.t = "abc")"); // not the user's input
    frames(2);
    EXPECT_EQ(m_h.instance<TextField>("f")->text(), "abc");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors()[0];
}

// An error in the filter is reported and lets the character in; the filter can't edit the field it filters for.
TEST_F(TextFieldApiTest, AnErrorInTheFilterIsReportedAndLetsTheCharacterIn) {
    run(R"(
        s = state { t = "" }
        refused = nil
        root = Column { TextField { id = "f", text = bind(s, "t"), inputFilter = function(c)
            if c == "x" then error("no x here") end
            if c == "u" then refused = not pcall(function() f:undo() end) end
            return c ~= "y"
        end } })");
    frames(2);
    focus("f");
    type("xyz");
    run(R"(assert(s.t == "xz", s.t))");
    ASSERT_FALSE(luaui::errors().empty());
    EXPECT_NE(luaui::errors()[0].find("no x here"), std::string::npos) << luaui::errors()[0];
    luaui::clearErrors();
    type("u");
    run(R"(assert(refused == true and s.t == "xzu", s.t))");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors()[0];
}

// ------------------------------------------------------------------ undo and redo

// The Undo and Redo buttons of a toolbar: a click takes the focus from the area, and each one still goes a step back
// or forth, however long the app waited between them; the buttons follow canUndo and canRedo.
TEST_F(TextFieldApiTest, UndoAndRedoButtonsStepThroughTheAreasEditing) {
    run(R"(
        s = state { t = "" }
        changes, undos = 0, 0
        root = Column {
            Probe { id = "areaProbe", TextArea { id = "area", text = bind(s, "t"), height = 120,
                                                 onTextChanged = function() changes = changes + 1 end } },
            Row {
                Probe { id = "undoProbe", Button { "Undo", onClicked = function() undos = undos + 1; area:undo() end,
                                                   enabled = function() return area.canUndo end } },
                Probe { id = "redoProbe", Button { "Redo", onClicked = function() area:redo() end,
                                                   enabled = function() return area.canRedo end } } } })");
    frames(2);
    clickProbe("areaProbe");
    type("one two three"); // three steps: a word typed after a blank starts one
    run(R"(assert(s.t == "one two three" and area.canUndo and not area.canRedo, s.t))");
    run(R"(changes = 0)");
    frames(200); // the editor's own state is long gone: the area keeps its history
    clickProbe("undoProbe");
    run(R"(assert(s.t == "one two" and changes == 1, s.t))");
    run(R"(assert(area.canUndo and area.canRedo))");
    clickProbe("undoProbe");
    run(R"(assert(s.t == "one", s.t))");
    clickProbe("undoProbe");
    run(R"(assert(s.t == "" and not area.canUndo and area.canRedo, s.t))");
    frames(2);
    clickProbe("undoProbe"); // disabled (enabled = canUndo): not clicked
    run(R"(assert(s.t == "" and undos == 3, undos))");
    clickProbe("redoProbe");
    run(R"(assert(s.t == "one", s.t))");
    clickProbe("redoProbe");
    clickProbe("redoProbe");
    run(R"(assert(s.t == "one two three" and area.canUndo and not area.canRedo, s.t))");
    run(R"(assert(changes == 6, changes))");
    // Ctrl + Z in the area goes on from there: it is the same history.
    clickProbe("areaProbe");
    press({ImGuiMod_Ctrl, ImGuiKey_Z});
    run(R"(assert(s.t == "one two", s.t))");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors()[0];
}

// A text the script sets starts a new history: nothing to undo.
TEST_F(TextFieldApiTest, AScriptsTextClearsTheHistory) {
    run(R"(
        s = state { t = "" }
        canUndo = {}
        root = Column { TextField { id = "f", text = bind(s, "t"),
                                    onCanUndoChanged = function(_, on) canUndo[#canUndo + 1] = on end } })");
    frames(2);
    focus("f");
    type("abc");
    run(R"(assert(f.canUndo and #canUndo == 1 and canUndo[1] == true))");
    run(R"(s.t = "new")");
    frames(2);
    run(R"(assert(not f.canUndo and #canUndo == 2 and canUndo[2] == false))");
    run(R"(f:undo())");
    run(R"(assert(s.t == "new", s.t))");
}

// A read-only field has nothing to undo; the methods do nothing.
TEST_F(TextFieldApiTest, AReadOnlyFieldUndoesNothing) {
    run(R"(
        s = state { t = "" }
        root = Column { TextField { id = "f", text = bind(s, "t") } })");
    frames(2);
    focus("f");
    type("abc");
    run(R"(f.readOnly = true)");
    frames(2);
    run(R"(assert(not f.canUndo, "read-only"))");
    run(R"(f:undo())");
    run(R"(assert(s.t == "abc", s.t))");
    run(R"(f.readOnly = false)");
    frames(2);
    run(R"(assert(f.canUndo, "editable again"))");
    run(R"(f:undo())");
    run(R"(assert(s.t == "", s.t))");
}

// ------------------------------------------------------------------ in each design

namespace {

/// The same through Material's and Fluent's text fields (the terminal's: TerminalTextField.UndoAndSelectFromAScript):
/// they all edit through widgets::textFieldInput.
class TextFieldApiDesignTest : public TextFieldApiTest, public ::testing::WithParamInterface<const char*> {
protected:
    ~TextFieldApiDesignTest() override {
        setTheme(Theme{});
        applyPendingTheme();
    }
    void SetUp() override {
        TextFieldApiTest::SetUp();
        run(std::format(R"(theme {{ design = "{}" }})", GetParam()));
        ASSERT_TRUE(applyPendingTheme());
    }
};

} // namespace

TEST_P(TextFieldApiDesignTest, SelectionMaxLengthFilterAndUndo) {
    run(R"(
        s = state { t = "" }
        root = Column { TextField { id = "f", text = bind(s, "t"), maxLength = 5,
                                    inputFilter = function(c) return c ~= "-" end },
                        Probe { id = "undoProbe", Button { "Undo", onClicked = function() f:undo() end } } })");
    frames(2);
    focus("f");
    type("ab-c de-fg");
    run(R"(assert(s.t == "abc d", s.t))");
    clickProbe("undoProbe");
    run(R"(assert(s.t == "abc", s.t))");
    run(R"(f:select(2, 2))");
    focus("f");
    type("X");
    run(R"(assert(s.t == "aXc" and f.selectionStart == 3 and f.selectionEnd == 2, s.t))");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors()[0];
}

INSTANTIATE_TEST_SUITE_P(Designs, TextFieldApiDesignTest, ::testing::Values("material", "fluent"),
                         [](const auto& info) { return std::string{info.param}; });

// ------------------------------------------------------------------ the props' check

// The constructor's check of props knows them (no "has no prop" warning).
TEST(TextFieldApiProps, TheCheckOfPropsKnowsThem) {
    std::vector<std::string> said;
    test::HeadlessFrame h{test::HeadlessFrame::Options{
        .builtins = true, .checkProps = true, .firstWarning = [&said](std::string_view warning) {
            said.emplace_back(warning);
            return true;
        }}};
    EXPECT_EQ(h.run(R"lua(
        TextField { maxLength = 3, inputFilter = function() return true end, selectionStart = 1, selectionEnd = 0,
                    onSelectionChanged = function() end }
        TextArea { maxLength = 3, inputFilter = function() return true end, selectionStart = 1, selectionEnd = 0,
                   onSelectionChanged = function() end }
        TextField { maxLenght = 3 }
    )lua"),
              "");
    ASSERT_EQ(said.size(), 1u) << said[0];
    EXPECT_NE(said[0].find("did you mean 'maxLength'"), std::string::npos) << said[0];
}
