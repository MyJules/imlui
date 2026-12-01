// The UI tests' watch mode, the parts that need no window: its command-line options (imlui::testing::defaultConfig)
// and its hotkeys (imlui.testing.watch_input). The window itself: the `gl` tests ui_tests.watch and
// ui_tests.watch_failing (tests/ui_app/CMakeLists.txt).
#include <gtest/gtest.h>

import std;

import imlui.testing.ui_tests;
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
}

TEST(UiTestsWatch, UsageErrors) {
    EXPECT_EQ(parse({"--slow", "100"}).usageError, "--slow needs --watch");
    EXPECT_EQ(parse({"--step"}).usageError, "--step needs --watch");
    EXPECT_EQ(parse({"--no-pause"}).usageError, "--no-pause needs --watch");
    EXPECT_EQ(parse({"--watch", "--slow", "-1"}).usageError, "--slow needs a number of milliseconds >= 0");
    EXPECT_EQ(parse({"--watch", "--slow", "fast"}).usageError, "--slow needs a number of milliseconds >= 0");
    EXPECT_EQ(parse({"--watch", "--slow"}).usageError, "--slow needs a number of milliseconds >= 0");
}

TEST(UiTestsWatch, Hotkeys) {
    using imlui::testing::watchHotkey;
    EXPECT_EQ(watchHotkey("Space", false), WatchHotkey::Next);
    EXPECT_EQ(watchHotkey("Return", false), WatchHotkey::Next);
    EXPECT_EQ(watchHotkey("Keypad Enter", false), WatchHotkey::Next);
    EXPECT_EQ(watchHotkey("Escape", false), WatchHotkey::Stop);
    EXPECT_EQ(watchHotkey("Space", true), std::nullopt); // Ctrl+Space and the like are not the watch mode's
    EXPECT_EQ(watchHotkey("A", false), std::nullopt);
    EXPECT_EQ(watchHotkey("", false), std::nullopt);
}

} // namespace
