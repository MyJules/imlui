// How an app binds its zoom keys with Shortcut elements (docs/lua-api.md, "Scaling and zoom"), and key chords written
// as text (imlui.input.key_chord).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.input.key_chord;
import imlui.lua.errors;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

class ShortcutTest : public ::testing::Test {
protected:
    void SetUp() override { luaui::clearErrors(); }
    void TearDown() override { luaui::clearErrors(); }

    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format("assert({0}, [[failed: {0}]])", condition)), "");
    }
    /// A frame with `keys` going down on it, then one with them up.
    void press(std::initializer_list<ImGuiKey> keys) {
        ImGuiIO& io = ImGui::GetIO();
        for (const ImGuiKey k : keys)
            io.AddKeyEvent(k, true);
        m_h.renderFrame("root");
        for (const ImGuiKey k : keys)
            io.AddKeyEvent(k, false);
        m_h.renderFrame("root");
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

// How an app binds its zoom (docs/lua-api.md, "Scaling and zoom").
TEST_F(ShortcutTest, AnAppBindsItsZoom) {
    run(R"(
        root = Column {
            Shortcut { keys = { "Ctrl+Equal", "Ctrl+KeypadAdd", "Ctrl+WheelUp" },
                       onActivated = function() window:zoomBy(1) end },
            Shortcut { keys = { "Ctrl+Minus", "Ctrl+KeypadSubtract", "Ctrl+WheelDown" },
                       onActivated = function() window:zoomBy(-1) end },
            Shortcut { "Ctrl+0", onActivated = function() window.zoom = 1 end },
            Text { "app" },
        })");
    m_h.renderFrames("root", 2);
    press({ImGuiMod_Ctrl, ImGuiKey_Equal});
    press({ImGuiMod_Ctrl, ImGuiKey_Equal});
    check("window.zoom == 1.25");
    press({ImGuiMod_Ctrl, ImGuiKey_Minus});
    check("math.abs(window.zoom - 1.1) < 0.001");
    press({ImGuiMod_Ctrl, ImGuiKey_0});
    check("window.zoom == 1");
}

TEST(KeyChordTest, ParsesOrSaysWhyNot) {
    EXPECT_EQ(tryParseKeyChord("F11"), ImGuiKey_F11);
    EXPECT_EQ(tryParseKeyChord(" Ctrl + Shift + R "), ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_R);
    EXPECT_EQ(tryParseKeyChord("cmd+equal"), ImGuiMod_Super | ImGuiKey_Equal);
    EXPECT_EQ(tryParseKeyChord("Ctrl+Foo").error(), "unknown key 'Foo'");
    EXPECT_EQ(tryParseKeyChord("Alt").error(), "names no key, only modifiers");
    EXPECT_EQ(tryParseKeyChord("").error(), "no key");
    EXPECT_EQ(parseKeyChord("", "test"), 0); // the dev hotkeys: empty is none, not a warning
}

// A Shortcut's keys: a chord, or the wheel with Ctrl held.
TEST(KeyChordTest, ParsesTheWheelOrSaysWhyNot) {
    const auto up = tryParseShortcut("ctrl + wheelup");
    ASSERT_TRUE(up.has_value());
    EXPECT_EQ(up->chord, ImGuiMod_Ctrl);
    EXPECT_EQ(up->wheel, 1);
    const auto down = tryParseShortcut("Ctrl+Shift+WheelDown");
    ASSERT_TRUE(down.has_value());
    EXPECT_EQ(down->chord, ImGuiMod_Ctrl | ImGuiMod_Shift);
    EXPECT_EQ(down->wheel, -1);
    EXPECT_EQ(tryParseShortcut("F11")->chord, ImGuiKey_F11);
    EXPECT_EQ(tryParseShortcut("F11")->wheel, 0);
    EXPECT_NE(tryParseShortcut("Shift+WheelUp").error().find("the wheel needs Ctrl"), std::string::npos);
    EXPECT_NE(tryParseShortcut("WheelDown").error().find("the wheel needs Ctrl"), std::string::npos);
    EXPECT_EQ(tryParseShortcut("Foo+WheelUp").error(), "unknown key 'Foo'");
    EXPECT_EQ(tryParseShortcut("Ctrl+Shift").error(), "names no key, only modifiers");
}

} // namespace
