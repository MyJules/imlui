// keyLabel()/keyParts(): key chords as the user presses them, in a terminal, in a window (with the keyboard layout's
// characters) and on a Mac.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.input.key_chord;
import imlui.input.key_label;
import imlui.lua.errors;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

KeyLabelOptions styled(KeyLabelStyle style, std::string_view super = "Super") {
    return {.style = style, .super = super, .character = {}};
}

std::string label(std::string_view keys, const KeyLabelOptions& options) {
    const auto input = tryParseShortcut(keys);
    if (!input) return "error: " + input.error();
    return keyLabel(*input, options);
}

std::vector<std::string> parts(std::string_view keys, const KeyLabelOptions& options) {
    const auto input = tryParseShortcut(keys);
    if (!input) return {"error: " + input.error()};
    return keyLabelParts(*input, options);
}

/// A German-like layout: Shift+7 types "/", the US Slash key's place types "-" and "_" with Shift, the US Semicolon's
/// "ö"; the rest it doesn't say, so the US layout's are used.
std::string germanCharacter(ImGuiKey key, bool shift) {
    switch (key) {
    case ImGuiKey_7: return shift ? "/" : "7";
    case ImGuiKey_1: return shift ? "!" : "1";
    case ImGuiKey_Slash: return shift ? "_" : "-";
    case ImGuiKey_Semicolon: return shift ? "Ö" : "ö";
    default: return "";
    }
}

} // namespace

TEST(KeyLabelTest, Terminal) {
    const KeyLabelOptions t = styled(KeyLabelStyle::Terminal);
    EXPECT_EQ(label("Shift+Slash", t), "?");
    EXPECT_EQ(label("Shift+1", t), "!");
    EXPECT_EQ(label("R", t), "r");
    EXPECT_EQ(label("Shift+R", t), "R");
    EXPECT_EQ(label("Ctrl+S", t), "Ctrl+S");
    EXPECT_EQ(label("Ctrl+Shift+S", t), "Ctrl+Shift+S");
    EXPECT_EQ(label("Alt+X", t), "Alt+X");
    EXPECT_EQ(label("Escape", t), "Esc");
    EXPECT_EQ(label("PageUp", t), "PgUp");
    EXPECT_EQ(label("PageDown", t), "PgDn");
    EXPECT_EQ(label("Delete", t), "Del");
    EXPECT_EQ(label("UpArrow", t), "↑");
    EXPECT_EQ(label("DownArrow", t), "↓");
    EXPECT_EQ(label("LeftArrow", t), "←");
    EXPECT_EQ(label("RightArrow", t), "→");
    EXPECT_EQ(label("Enter", t), "Enter");
    EXPECT_EQ(label("Tab", t), "Tab");
    EXPECT_EQ(label("Shift+Tab", t), "Shift+Tab");
    EXPECT_EQ(label("Space", t), "Space");
    EXPECT_EQ(label("F5", t), "F5");
    EXPECT_EQ(label("Backspace", t), "Backspace");
    EXPECT_EQ(label("Slash", t), "/");
    EXPECT_EQ(label("Ctrl+Equal", t), "Ctrl+=");
    EXPECT_EQ(label("Ctrl+WheelUp", t), "Ctrl+Wheel↑");
    EXPECT_EQ(parts("Ctrl+S", t), (std::vector<std::string>{"Ctrl", "S"}));
    EXPECT_EQ(parts("Shift+R", t), (std::vector<std::string>{"R"}));
    // A terminal's characters are the US layout's, as its input reads them: a layout given changes nothing.
    KeyLabelOptions withLayout = t;
    withLayout.character = germanCharacter;
    EXPECT_EQ(label("Shift+7", withLayout), "&");
}

TEST(KeyLabelTest, Window) {
    const KeyLabelOptions w = styled(KeyLabelStyle::Window, "Win");
    EXPECT_EQ(label("Shift+Slash", w), "?"); // no layout given: the US one
    EXPECT_EQ(label("R", w), "R");
    EXPECT_EQ(label("Shift+R", w), "Shift+R");
    EXPECT_EQ(label("Ctrl+S", w), "Ctrl+S");
    EXPECT_EQ(label("ctrl + shift + s", w), "Ctrl+Shift+S");
    EXPECT_EQ(label("Super+E", w), "Win+E");
    EXPECT_EQ(label("Super+E", styled(KeyLabelStyle::Window)), "Super+E");
    EXPECT_EQ(label("Ctrl+Alt+Shift+Super+K", w), "Ctrl+Shift+Alt+Win+K");
    EXPECT_EQ(label("Escape", w), "Esc");
    EXPECT_EQ(label("PageUp", w), "PgUp");
    EXPECT_EQ(label("PageDown", w), "PgDn");
    EXPECT_EQ(label("Delete", w), "Del");
    EXPECT_EQ(label("Insert", w), "Ins");
    EXPECT_EQ(label("UpArrow", w), "↑");
    EXPECT_EQ(label("Enter", w), "Enter");
    EXPECT_EQ(label("Tab", w), "Tab");
    EXPECT_EQ(label("Space", w), "Space");
    EXPECT_EQ(label("F5", w), "F5");
    EXPECT_EQ(label("Backspace", w), "Backspace");
    EXPECT_EQ(label("Home", w), "Home");
    EXPECT_EQ(label("Keypad7", w), "Num 7");
    EXPECT_EQ(label("KeypadAdd", w), "Num +");
    EXPECT_EQ(label("Ctrl+WheelDown", w), "Ctrl+Wheel↓");
    EXPECT_EQ(parts("Ctrl+Shift+S", w), (std::vector<std::string>{"Ctrl", "Shift", "S"}));
    EXPECT_EQ(parts("Shift+Slash", w), (std::vector<std::string>{"?"}));
}

TEST(KeyLabelTest, WindowUsesTheLayoutsCharacters) {
    KeyLabelOptions w = styled(KeyLabelStyle::Window);
    w.character = germanCharacter;
    EXPECT_EQ(label("Shift+7", w), "/");
    EXPECT_EQ(label("Ctrl+Shift+7", w), "Ctrl+/");
    EXPECT_EQ(label("7", w), "7");
    EXPECT_EQ(label("Slash", w), "-");      // the key ImGui calls Slash, where this layout types "-"
    EXPECT_EQ(label("Shift+Slash", w), "_");
    EXPECT_EQ(label("Semicolon", w), "ö");
    EXPECT_EQ(label("Shift+Equal", w), "+"); // the layout doesn't say: the US layout's
    EXPECT_EQ(label("Shift+R", w), "Shift+R");
}

TEST(KeyLabelTest, Mac) {
    const KeyLabelOptions m = styled(KeyLabelStyle::Mac, "Win"); // a Mac's Super is ⌘ whatever the name
    EXPECT_EQ(label("Shift+Slash", m), "?");
    EXPECT_EQ(label("R", m), "R");
    EXPECT_EQ(label("Shift+R", m), "⇧R");
    EXPECT_EQ(label("Ctrl+S", m), "⌃S");
    EXPECT_EQ(label("Cmd+S", m), "⌘S");
    EXPECT_EQ(label("Super+S", m), "⌘S");
    EXPECT_EQ(label("Super+Shift+Alt+Ctrl+Z", m), "⌃⌥⇧⌘Z");
    EXPECT_EQ(label("Escape", m), "Esc");
    EXPECT_EQ(label("PageUp", m), "PgUp");
    EXPECT_EQ(label("PageDown", m), "PgDn");
    EXPECT_EQ(label("Delete", m), "Del");
    EXPECT_EQ(label("LeftArrow", m), "←");
    EXPECT_EQ(label("Enter", m), "↩");
    EXPECT_EQ(label("Tab", m), "⇥");
    EXPECT_EQ(label("Shift+Tab", m), "⇧⇥");
    EXPECT_EQ(label("Space", m), "Space");
    EXPECT_EQ(label("F5", m), "F5");
    EXPECT_EQ(label("Backspace", m), "⌫");
    EXPECT_EQ(label("Ctrl+WheelUp", m), "⌃Wheel↑");
    EXPECT_EQ(parts("Cmd+Shift+S", m), (std::vector<std::string>{"⇧", "⌘", "S"}));
    KeyLabelOptions german = m;
    german.character = germanCharacter;
    EXPECT_EQ(label("Cmd+Shift+7", german), "⌘/");
}

TEST(KeyLabelTest, CurrentOptionsFollowTheBackend) {
    EXPECT_EQ(currentKeyLabelOptions(true).style, KeyLabelStyle::Terminal);
#if defined(__APPLE__)
    EXPECT_EQ(currentKeyLabelOptions(false).style, KeyLabelStyle::Mac);
#else
    EXPECT_EQ(currentKeyLabelOptions(false).style, KeyLabelStyle::Window);
#endif
#if defined(_WIN32)
    EXPECT_EQ(currentKeyLabelOptions(false).super, "Win");
#else
    EXPECT_EQ(currentKeyLabelOptions(false).super, "Super");
#endif
}

// ui.keyLabel and ui.keyParts in the test harness: its backend is a window ("gui") without SDL, so the US layout's.
TEST(KeyLabelTest, LuaFunctions) {
    luaui::clearErrors();
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
    const auto check = [&h](std::string_view condition) {
        EXPECT_EQ(h.run(std::format("assert({0}, [[failed: {0}]])", condition)), "");
    };
    check(R"(ui.keyLabel("ctrl+s") == "Ctrl+S")");
    check(R"(ui.keyLabel("Shift+Slash") == "?")");
    check(R"(keyLabel("PageDown") == "PgDn")");
    check(R"(table.concat(ui.keyParts("Ctrl+Shift+S"), " ") == "Ctrl Shift S")");
    check(R"(#ui.keyParts("Shift+Slash") == 1)");
    // A chord it can't read is an error at the caller's line.
    check(R"(select(2, pcall(ui.keyLabel, "Ctrl+Nope")):find("keyLabel: 'Ctrl+Nope': unknown key 'Nope'", 1, true))");
    check(R"(select(2, pcall(ui.keyParts, "Ctrl")):find("names no key, only modifiers", 1, true))");
    check(R"(select(2, pcall(ui.keyLabel, 5)):find("keys must be a string", 1, true))");
    check(R"(select(2, pcall(ui.native.keyLabel, "WheelUp")):find("the wheel needs Ctrl", 1, true))");
    EXPECT_EQ(h.run(R"(local ok, err = pcall(function()
        ui.keyLabel("Nope") -- line 2
    end)
    assert(not ok and err:find(":2: keyLabel:", 1, true), err))"),
              "");
    luaui::clearErrors();
}

// A test host shown in a terminal's characters (the UI test runner's --backend tui, the terminal harness): keyLabel(),
// keyParts() and ui.inTerminal follow its renderer, as KeyHints does.
TEST(KeyLabelTest, ATerminalTestHostLabelsForTheTerminal) {
    luaui::clearErrors();
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
    h.renderer().setCharacters(true);
    const auto check = [&h](std::string_view condition) {
        EXPECT_EQ(h.run(std::format("assert({0}, [[failed: {0}]])", condition)), "");
    };
    check("ui.inTerminal == true and ui.native.inTerminal() == true");
    check(R"(keyLabel("Shift+R") == "R" and keyLabel("V") == "v" and keyLabel("Escape") == "Esc")");
    check(R"(table.concat(keyParts("Shift+R"), " ") == "R")");
    luaui::clearErrors();
}

TEST(KeyLabelTest, AWindowTestHostIsNotInTheTerminal) {
    luaui::clearErrors();
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
    EXPECT_EQ(h.run(R"(assert(ui.inTerminal == false and keyLabel("V") == "V"))"), "");
    luaui::clearErrors();
}
