// The on-screen keyboard in a browser (imlui.platform.web_keyboard), without one: the page's field is a MirroredText
// here. What the keyboard does to it reaches the text input being edited, and the other way round.
#include <gtest/gtest.h>

import std;

import imgui;
import lua;
import imlui.input.keyboard;
import imlui.lua.errors;
import imlui.platform.web_keyboard;
import imlui.testing.headless_frame;

using namespace imlui;
using platform::MirroredText;
using platform::textEdit;
using platform::TextEdit;

namespace {

class WebKeyboardTest : public ::testing::Test {
protected:
    void SetUp() override {
        luaui::clearErrors();
        keyboard::reset();
        run(R"(
            field = TextField { label = "A", text = "hello wrold" }
            other = TextField { label = "B", text = "b" }
            area = TextArea { label = "C", height = 100 }
            root = ApplicationWindow { padding = 16, field, other, area })");
        m_h.renderFrames("root", 2);
        tap("field");
    }
    void TearDown() override {
        keyboard::reset();
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    }

    void run(const std::string& code) { ASSERT_EQ(m_h.run(code), "") << code; }
    std::string text(const std::string& element) {
        EXPECT_EQ(m_h.run("_G.__result = " + element + ".text"), "");
        lua::State* state = m_h.state();
        lua::getglobal(state, "__result");
        std::string v{lua::tostring(state, -1)};
        lua::pop(state);
        return v;
    }
    double number(const std::string& expr) {
        EXPECT_EQ(m_h.run("_G.__result = " + expr), "") << expr;
        lua::State* state = m_h.state();
        lua::getglobal(state, "__result");
        const double v = lua::tonumber(state, -1);
        lua::pop(state);
        return v;
    }
    void tap(const std::string& element) {
        m_h.click("root", static_cast<float>(number("ui.rectOf(" + element + ").x") + 300.0),
                  static_cast<float>(number("ui.rectOf(" + element + ").y") + 30.0), 2);
        frames();
    }
    /// Frames as the platform runs them: each first carries the changes over.
    void frames(int n = 8) {
        for (int i = 0; i < n; ++i) {
            if (auto now = m_mirror.sync(std::exchange(m_typed, std::nullopt))) {
                m_page = *now;
                ++m_set;
            }
            m_h.renderFrames("root", 1);
        }
    }
    /// The keyboard leaves the page's field like this.
    void type(MirroredText page) {
        m_page = page;
        m_typed = std::move(page);
        m_set = 0;
    }

    imlui::testing::HeadlessFrame m_h{imlui::testing::HeadlessFrame::Options{
        .width = 400.0f,
        .height = 800.0f,
        .builtins = true,
        .rootWindow = false,
    }};
    platform::TextMirror m_mirror;
    MirroredText m_page;
    std::optional<MirroredText> m_typed;
    int m_set = 0; ///< how often the page's field was set
};

} // namespace

TEST(TextEditTest, IsTheSmallestChange) {
    EXPECT_EQ(textEdit("abc", "abc", 3), (TextEdit{3, 3, ""}));
    EXPECT_EQ(textEdit("", "a", 1), (TextEdit{0, 0, "a"}));
    EXPECT_EQ(textEdit("hello wrold", "hello world ", 12), (TextEdit{7, 11, "orld "}));
    EXPECT_EQ(textEdit("abc", "", 0), (TextEdit{0, 3, ""}));
}

TEST(TextEditTest, EndsAtTheCaret) {
    EXPECT_EQ(textEdit("aaaa", "aaa", 1), (TextEdit{1, 2, ""}));
    EXPECT_EQ(textEdit("aa", "aaa", 2), (TextEdit{1, 1, "a"}));
}

TEST(TextEditTest, KeepsCharactersWhole) {
    // Two letters that share their first byte, then two that share their last.
    EXPECT_EQ(textEdit("é", "è", 2), (TextEdit{0, 2, "è"}));
    EXPECT_EQ(textEdit("éx", "ĩx", 0), (TextEdit{0, 2, "ĩ"}));
    EXPECT_EQ(textEdit("a\U0001F600", "a", 1), (TextEdit{1, 5, ""}));
}

TEST(WebKeyboard, EachFieldPicksItsKeyboard) {
    using keyboard::InputType;
    EXPECT_EQ(platform::webKeyboard({}), (platform::WebKeyboard{"text", "done", "sentences", true}));
    EXPECT_EQ(platform::webKeyboard({.type = InputType::Email, .action = keyboard::ImeAction::Next}),
              (platform::WebKeyboard{"email", "next", "none", false}));
    EXPECT_EQ(platform::webKeyboard({.type = InputType::Decimal}).mode, "decimal");
    EXPECT_EQ(platform::webKeyboard({.password = true}), (platform::WebKeyboard{"text", "done", "none", false}));
    EXPECT_EQ(platform::webKeyboard({.multiline = true, .action = keyboard::ImeAction::Send}).enterKey, "enter");
}

TEST_F(WebKeyboardTest, ThePageGetsTheTextBeingEdited) {
    EXPECT_EQ(m_page, (MirroredText{"hello wrold", 11, 11}));
    tap("other");
    EXPECT_EQ(m_page, (MirroredText{"b", 1, 1}));
}

TEST_F(WebKeyboardTest, ACorrectedWordReplacesTheOldOne) {
    type({"hello world ", 12, 12});
    frames();
    EXPECT_EQ(text("field"), "hello world ");
    EXPECT_EQ(m_set, 0) << "nothing to tell the page: it would end the keyboard's composition";
}

TEST_F(WebKeyboardTest, DeletingAndEveryKeyOfAFastTypistArrive) {
    type({"hello wrol", 10, 10});
    frames(1);
    type({"hello wro", 9, 9});
    frames(1);
    type({"hello wroX", 10, 10});
    frames();
    EXPECT_EQ(text("field"), "hello wroX");
    type({"", 0, 0});
    frames();
    EXPECT_EQ(text("field"), "");
    EXPECT_EQ(m_set, 0);
}

TEST_F(WebKeyboardTest, TheCaretFollowsTheKeyboard) {
    type({"hello wrold", 5, 5});
    frames();
    run(R"(ui.native.injectText(","))");
    frames();
    EXPECT_EQ(text("field"), "hello, wrold");
    EXPECT_EQ(m_page, (MirroredText{"hello, wrold", 6, 6})) << "and the page what is typed past it";
}

TEST_F(WebKeyboardTest, NewLinesGoIntoATextAreaOnly) {
    type({"hello\nwrold", 6, 6});
    frames();
    EXPECT_EQ(text("field").find('\n'), std::string::npos);
    EXPECT_EQ(m_page.text, text("field")) << "the page's field has what the app took";
    tap("area");
    type({"one\ntwo", 7, 7});
    frames();
    EXPECT_EQ(text("area"), "one\ntwo");
}
