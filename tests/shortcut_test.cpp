// shortcut(keys, fn): an app-level keyboard shortcut, run at the start of each rendered frame (it is an onFrame
// callback) when its chord is pressed, routed as an ImGui global shortcut.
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

TEST_F(ShortcutTest, FiresOncePerPressOfItsChord) {
    run(R"(
        n, saves = 0, 0
        shortcut("F11", function() n = n + 1 end)
        ui.shortcut("ctrl + s", function() saves = saves + 1 end)
        root = Column { Text { "app" } })");
    m_h.renderFrames("root", 2);
    press({ImGuiKey_F11});
    check("n == 1");
    press({ImGuiKey_F11});
    check("n == 2");
    // Held down over several frames: one press, no repeats.
    ImGui::GetIO().AddKeyEvent(ImGuiKey_F11, true);
    m_h.renderFrames("root", 30);
    ImGui::GetIO().AddKeyEvent(ImGuiKey_F11, false);
    m_h.renderFrame("root");
    check("n == 3");
    // The modifiers must match: S alone, or with Shift too, is another chord.
    press({ImGuiKey_S});
    press({ImGuiMod_Ctrl, ImGuiMod_Shift, ImGuiKey_S});
    check("saves == 0");
    press({ImGuiMod_Ctrl, ImGuiKey_S});
    check("saves == 1");
}

// Two shortcuts on one chord (two modules that each want F11) both fire, in the order they were added.
TEST_F(ShortcutTest, TwoOnTheSameChordBothFire) {
    run(R"(
        seen = {}
        shortcut("F11", function() seen[#seen + 1] = "a" end)
        shortcut("f11", function() seen[#seen + 1] = "b" end)
        root = Column {})");
    m_h.renderFrames("root", 2);
    press({ImGuiKey_F11});
    check("table.concat(seen, ',') == 'a,b'");
}

TEST_F(ShortcutTest, StopRemovesIt) {
    run(R"(
        n = 0
        stop = shortcut("F11", function() n = n + 1 end)
        root = Column {})");
    m_h.renderFrames("root", 2);
    press({ImGuiKey_F11});
    run("stop(); stop()"); // a second stop does nothing
    press({ImGuiKey_F11});
    check("n == 1");
}

// The wheel runs the function once per whole notch, a frame later: first the tree may take the wheel (a zoomable view).
TEST_F(ShortcutTest, TheWheelFiresOncePerNotch) {
    run(R"(
        up, down, shifted = 0, 0, 0
        shortcut("Ctrl+WheelUp", function() up = up + 1 end)
        shortcut("ctrl + wheeldown", function() down = down + 1 end)
        shortcut("Ctrl+Shift+WheelUp", function() shifted = shifted + 1 end)
        root = Column { Text { "app" } })");
    m_h.renderFrames("root", 2);
    ImGuiIO& io = ImGui::GetIO();
    const auto wheel = [&](float notches) {
        io.AddMouseWheelEvent(0.0f, notches);
        m_h.renderFrames("root", 3);
    };
    wheel(1.0f);
    check("up == 0"); // without Ctrl it scrolls
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    wheel(1.0f);
    check("up == 1 and down == 0");
    wheel(-2.0f);
    check("up == 1 and down == 2");
    wheel(0.5f);
    check("up == 1"); // a touchpad's fractions add up
    wheel(0.5f);
    check("up == 2");
    wheel(0.5f); // half a notch is dropped when the modifiers change
    io.AddKeyEvent(ImGuiMod_Shift, true);
    wheel(0.5f);
    check("up == 2 and shifted == 0");
    wheel(0.5f);
    check("up == 2 and shifted == 1 and down == 2");
    io.AddKeyEvent(ImGuiMod_Shift, false);
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    m_h.renderFrame("root");
}

// How an app binds its zoom (docs/lua-api.md, "Scaling and zoom").
TEST_F(ShortcutTest, AnAppBindsItsZoom) {
    run(R"(
        shortcut("Ctrl+Equal", function() zoomBy(1) end)
        shortcut("Ctrl+Minus", function() zoomBy(-1) end)
        shortcut("Ctrl+0", function() setZoom(1) end)
        root = Column { Text { "app" } })");
    m_h.renderFrames("root", 2);
    press({ImGuiMod_Ctrl, ImGuiKey_Equal});
    press({ImGuiMod_Ctrl, ImGuiKey_Equal});
    check("zoom() == 1.25");
    press({ImGuiMod_Ctrl, ImGuiKey_Minus});
    check("math.abs(zoom() - 1.1) < 0.001");
    press({ImGuiMod_Ctrl, ImGuiKey_0});
    check("zoom() == 1");
}

TEST_F(ShortcutTest, BadArgumentsRaiseAtTheCall) {
    EXPECT_NE(m_h.run("shortcut('Shift+WheelUp', function() end)").find("the wheel needs Ctrl"), std::string::npos);
    EXPECT_NE(m_h.run("shortcut('WheelDown', function() end)").find("the wheel needs Ctrl"), std::string::npos);
    EXPECT_NE(m_h.run("shortcut('Foo+WheelUp', function() end)").find("unknown key 'Foo'"), std::string::npos);
    EXPECT_NE(m_h.run("shortcut('Ctrl+Nope', function() end)").find("shortcut: 'Ctrl+Nope': unknown key 'Nope'"),
              std::string::npos);
    EXPECT_NE(m_h.run("shortcut('Ctrl+Shift', function() end)").find("names no key"), std::string::npos);
    EXPECT_NE(m_h.run("shortcut(11, function() end)").find("keys must be a string"), std::string::npos);
    EXPECT_NE(m_h.run("shortcut('F11')").find("shortcut: a function expected, got nil"), std::string::npos);
}

// native.shortcutPressed takes the integer keyChord() made; anything else is a Lua error, not ImGui's assert (an abort).
TEST_F(ShortcutTest, ShortcutPressedRejectsWhatIsNoChord) {
    for (const std::string_view arg : {"nil", "5", "0", "-1", "1.5", "'F11'", "0x10000", "0x3000", "2^40"}) {
        const std::string error = m_h.run(std::format("require('imlui.native').shortcutPressed({})", arg));
        EXPECT_NE(error.find("shortcutPressed: a key chord from keyChord() expected"), std::string::npos) << arg;
    }
}

TEST(KeyChordTest, IsKeyChord) {
    EXPECT_TRUE(isKeyChord(ImGuiKey_F11));
    EXPECT_TRUE(isKeyChord(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_R));
    EXPECT_TRUE(isKeyChord(ImGuiMod_Alt)); // a modifier alone
    EXPECT_FALSE(isKeyChord(0));
    EXPECT_FALSE(isKeyChord(5));                             // below the named keys
    EXPECT_FALSE(isKeyChord(ImGuiMod_Ctrl | ImGuiMod_Shift)); // two modifiers, no key
    EXPECT_FALSE(isKeyChord(ImGuiMod_Ctrl | ImGuiKey_NamedKey_END));
    EXPECT_FALSE(isKeyChord(std::int64_t{1} << 40));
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

} // namespace
