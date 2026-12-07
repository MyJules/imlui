// The clipboard (imlui.platform.clipboard) in the headless harness: the Lua functions, the text fields sharing it, and
// that a test has one of its own. The user's is never read or written here.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.platform.clipboard;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

class ClipboardTest : public ::testing::Test {
protected:
    void TearDown() override { EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front(); }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format("assert({0}, [[failed: {0}]])", condition)), "") << condition;
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

TEST_F(ClipboardTest, TextIsSetAndRead) {
    check("clipboardText() == '' and not hasClipboardText()"); // the test's own, empty
    check("setClipboardText('Über\\n日本') == true");
    check("hasClipboardText() and clipboardText() == 'Über\\n日本'");
    check("setClipboardText('') and not hasClipboardText()");
}

TEST_F(ClipboardTest, BadArgumentsRaise) {
    EXPECT_NE(m_h.run("\nsetClipboardText(nil)").find("test:2: setClipboardText: a string expected, got nil"),
              std::string::npos);
    EXPECT_NE(m_h.run("setClipboardText(3)").find("a string expected, got number"), std::string::npos);
    EXPECT_NE(m_h.run("setClipboardText('a\\0b')").find("zero byte"), std::string::npos);
}

TEST_F(ClipboardTest, TextFieldsShareIt) {
    run("setClipboardText('from a script')");
    const ImGuiPlatformIO& io = ImGui::GetPlatformIO(); // what ImGui's text input calls
    EXPECT_STREQ(io.Platform_GetClipboardTextFn(ImGui::GetCurrentContext()), "from a script");
    io.Platform_SetClipboardTextFn(ImGui::GetCurrentContext(), "from a field");
    check("clipboardText() == 'from a field'");
}

TEST_F(ClipboardTest, InjectingStartsEmpty) {
    run("setClipboardText('x'); native.injectClipboard(true)");
    check("not hasClipboardText()");
}
