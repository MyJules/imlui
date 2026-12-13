// The UI tests' watch mode, the parts that need no window: its command-line options (imlui::testing::defaultConfig)
// and its hotkeys (imlui.testing.watch_input). The window itself: the `gl` tests ui_tests.watch and
// ui_tests.watch_failing (tests/ui_app/CMakeLists.txt). The terminal: tests/terminal/io_test.cpp.
#include <gtest/gtest.h>

import std;

import imlui.platform.window;
import imlui.runtime.frame_request;
import imlui.testing.ui_tests;
import imlui.testing.watch_overlay;
import imlui.testing.watch_input;

using imlui::testing::WatchHotkey;

namespace {

imlui::testing::UiTestsConfig parse(std::vector<std::string> args) {
    args.insert(args.begin(), "uitests");
    std::vector<char*> argv;
    for (std::string& a : args)
        argv.push_back(a.data());
    return imlui::testing::defaultConfig(static_cast<int>(argv.size()), argv.data(), {}, {});
}

TEST(UiTestsWatch, DefaultsAreHeadless) {
    const auto c = parse({});
    EXPECT_FALSE(c.watch);
    EXPECT_EQ(c.slowMs, 300);
    EXPECT_EQ(c.maxWaitMs, 2000);
    EXPECT_FALSE(c.step);
    EXPECT_TRUE(c.pauseOnFailure);
    EXPECT_EQ(c.usageError, "");
}

TEST(UiTestsWatch, Options) {
    auto c = parse({"--watch", "--slow", "0", "--no-pause", "--filter", "x"});
    EXPECT_EQ(c.usageError, "");
    EXPECT_TRUE(c.watch);
    EXPECT_EQ(c.slowMs, 0);
    EXPECT_FALSE(c.pauseOnFailure);
    EXPECT_EQ(c.filter, "x");
    c = parse({"--step", "--slow=1200", "--watch"});
    EXPECT_EQ(c.usageError, "");
    EXPECT_TRUE(c.step);
    EXPECT_EQ(c.slowMs, 1200);
    c = parse({"--watch", "--max-wait", "0"});
    EXPECT_EQ(c.usageError, "");
    EXPECT_EQ(c.maxWaitMs, 0);
    c = parse({"--watch", "--max-wait=600000"});
    EXPECT_EQ(c.usageError, "");
    EXPECT_EQ(c.maxWaitMs, 600000);
}

TEST(UiTestsWatch, UsageErrors) {
    EXPECT_EQ(parse({"--slow", "100"}).usageError, "--slow needs --watch");
    EXPECT_EQ(parse({"--step"}).usageError, "--step needs --watch");
    EXPECT_EQ(parse({"--no-pause"}).usageError, "--no-pause needs --watch");
    EXPECT_EQ(parse({"--max-wait", "0"}).usageError, "--max-wait needs --watch");
    EXPECT_EQ(parse({"--watch", "--max-wait", "-5"}).usageError, "--max-wait needs a number of milliseconds >= 0");
    EXPECT_EQ(parse({"--watch", "--max-wait"}).usageError, "--max-wait needs a number of milliseconds >= 0");
    EXPECT_EQ(parse({"--watch", "--slow", "-1"}).usageError, "--slow needs a number of milliseconds >= 0");
    EXPECT_EQ(parse({"--watch", "--slow", "fast"}).usageError, "--slow needs a number of milliseconds >= 0");
    EXPECT_EQ(parse({"--watch", "--slow"}).usageError, "--slow needs a number of milliseconds >= 0");
}

TEST(UiTestsWatch, Hotkeys) {
    using imlui::testing::watchHotkey;
    EXPECT_EQ(watchHotkey("Space", false), WatchHotkey::Next);
    EXPECT_EQ(watchHotkey("Return", false), WatchHotkey::Next);
    EXPECT_EQ(watchHotkey("Enter", false), WatchHotkey::Next); // ImGui's name of it
    EXPECT_EQ(watchHotkey("Keypad Enter", false), WatchHotkey::Next);
    EXPECT_EQ(watchHotkey("Escape", false), WatchHotkey::Stop);
    EXPECT_EQ(watchHotkey("Space", true), std::nullopt); // Ctrl+Space and the like are not the watch mode's
    EXPECT_EQ(watchHotkey("A", false), std::nullopt);
    EXPECT_EQ(watchHotkey("", false), std::nullopt);
}

/// What a terminal's window asks its watch.
class UiTestsWatchInTerminal : public testing::Test {
protected:
    using Input = imlui::platform::CharacterInput;
    using Mode = imlui::testing::WatchInputMode;

    UiTestsWatchInTerminal() { imlui::testing::installWatchInput(m_watch); }
    ~UiTestsWatchInTerminal() override {
        imlui::testing::uninstallWatchInput();
        imlui::clearFrameRequests();
    }
    bool reaches(const Input& input) { return m_watch.input(input); }
    /// The hotkey `input` is, which the app never gets.
    std::optional<WatchHotkey> hotkey(const Input& input) {
        EXPECT_FALSE(reaches(input)) << input.what;
        const std::optional<WatchHotkey> key = imlui::testing::takeWatchHotkey();
        EXPECT_EQ(imlui::testing::takeWatchHotkey(), std::nullopt);
        return key;
    }

    imlui::platform::CharacterWatch m_watch;
};

TEST_F(UiTestsWatchInTerminal, TheHotkeys) {
    using enum Input::Kind;
    for (const Mode mode : {Mode::Block, Mode::Pass}) {
        imlui::testing::setWatchInputMode(mode);
        EXPECT_EQ(hotkey({.kind = Key, .what = "Escape"}), WatchHotkey::Stop);
        EXPECT_EQ(hotkey({.kind = Key, .what = "C", .ctrl = true}), WatchHotkey::Stop);
        EXPECT_EQ(hotkey({.kind = Key, .what = "Enter"}), WatchHotkey::Next);
        EXPECT_EQ(hotkey({.kind = Text, .what = " "}), WatchHotkey::Next);
        EXPECT_EQ(hotkey({.kind = Text, .what = "   "}), WatchHotkey::Next); // typed in one burst
        // The rest of the keyboard is nobody's.
        EXPECT_EQ(hotkey({.kind = Text, .what = "a b"}), std::nullopt);
        EXPECT_EQ(hotkey({.kind = Text, .what = ""}), std::nullopt);
        EXPECT_EQ(hotkey({.kind = Text, .what = "C"}), std::nullopt);
        EXPECT_EQ(hotkey({.kind = Key, .what = "Space", .ctrl = true}), std::nullopt);
        EXPECT_EQ(hotkey({.kind = Key, .what = "Enter", .alt = true}), std::nullopt);
        EXPECT_EQ(hotkey({.kind = Key, .what = "F5"}), std::nullopt);
    }
}

TEST_F(UiTestsWatchInTerminal, TheMouseReachesTheAppWhileAFailureIsShown) {
    const Input moved{.kind = Input::Kind::Pointer};
    EXPECT_FALSE(reaches(moved));
    imlui::testing::setWatchInputMode(Mode::Pass);
    EXPECT_TRUE(reaches(moved));
    imlui::testing::uninstallWatchInput(); // the run is over: everything is the app's
    EXPECT_TRUE(reaches(moved));
    EXPECT_TRUE(reaches({.kind = Input::Kind::Key, .what = "Escape"}));
    EXPECT_EQ(imlui::testing::takeWatchHotkey(), std::nullopt);
}

TEST_F(UiTestsWatchInTerminal, AHotkeyAsksForAFrame) {
    imlui::clearFrameRequests();
    EXPECT_FALSE(reaches({.kind = Input::Kind::Text, .what = "x"}));
    EXPECT_FALSE(imlui::frameRequested());
    EXPECT_FALSE(reaches({.kind = Input::Kind::Key, .what = "Escape"}));
    EXPECT_TRUE(imlui::frameRequested());
}

} // namespace

// The caption strip's left side fits before the hotkeys (fitStrip): a long action, a query, was drawn under them.
// One pixel per byte here, the texts 2px apart.
TEST(UiTestsWatch, TheStripFitsBeforeTheHotkeys) {
    const auto measure = [](std::string_view s) { return static_cast<float>(s.size()); };
    using V = std::vector<std::string>;
    // Room for all: unchanged, the empty ones skipped.
    EXPECT_EQ(imlui::testing::fitStrip({"[1/2]", "", "a_test::name", "click"}, 100.0f, 2.0f, measure),
              (V{"[1/2]", "a_test::name", "click"}));
    // The action cut with dots: [1/2] (5) + 2 + a_test::name (12) + 2 leaves 7 of 28: 4 bytes and the dots.
    EXPECT_EQ(imlui::testing::fitStrip({"[1/2]", "a_test::name", "hover { text = \"Alpha\" }"}, 28.0f, 2.0f, measure),
              (V{"[1/2]", "a_test::name", "hove..."}));
    // The test id cut: nothing after it.
    EXPECT_EQ(imlui::testing::fitStrip({"[1/2]", "a_very_long_test::name", "click"}, 17.0f, 2.0f, measure),
              (V{"[1/2]", "a_very_..."}));
    // Not even the dots fit after the progress: the progress alone.
    EXPECT_EQ(imlui::testing::fitStrip({"[1/2]", "name", "click"}, 8.0f, 2.0f, measure), (V{"[1/2]"}));
    // Whole UTF-8 characters only: "\xC3\xA9" (an e with an acute accent, 2 bytes) isn't split. 7 bytes in 6: "ab"
    // and its first byte would fit with the dots; the character is left out whole instead.
    EXPECT_EQ(imlui::testing::fitStrip({"ab\xC3\xA9" "cde"}, 6.0f, 2.0f, measure), (V{"ab..."}));
}

