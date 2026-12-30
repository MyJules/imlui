// onQuit(fn): callbacks the engine runs once its frame loop ended (runQuitHooks: ui.__quit), and window.normalWidth/normalHeight,
// what an app saves there. The engine's call is covered by the smoke tests (smoke_run.cmake checks the smoke app's onQuit line).
#include <gtest/gtest.h>

import std;

import imlui.app.lifecycle;
import imlui.lua.errors;
import imlui.test.headless_frame;
import imlui.ui.window_controls;

using namespace imlui;

namespace {

class OnQuitTest : public ::testing::Test {
protected:
    void SetUp() override { luaui::clearErrors(); }
    void TearDown() override {
        luaui::clearErrors();
        setWindowState({});
    }

    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format("assert({0}, [[failed: {0}]])", condition)), "");
    }
    [[nodiscard]] bool hasError(std::string_view text) const {
        return std::ranges::any_of(luaui::errors(), [&](const std::string& e) { return e.contains(text); });
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

TEST_F(OnQuitTest, RunsEachCallbackOnceInOrderAndAFailureDoesntStopTheOthers) {
    run(R"(
        seen = {}
        onQuit(function() seen[#seen + 1] = "a" end)
        ui.onQuit(function() error("quit exploded") end)
        local stop = onQuit(function() seen[#seen + 1] = "removed" end)
        onQuit(function() seen[#seen + 1] = "b" end)
        stop(); stop() -- a second stop does nothing
        root = Column {})");
    m_h.renderFrames("root", 2);
    check("#seen == 0"); // frames don't run them
    runQuitHooks(m_h.state());
    check("table.concat(seen, ',') == 'a,b'");
    EXPECT_TRUE(hasError("quit exploded"));
}

TEST_F(OnQuitTest, NoStateNothingToRun) {
    runQuitHooks(nullptr); // an app whose script never loaded
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(OnQuitTest, RejectsAnythingButAFunction) {
    EXPECT_NE(m_h.run("onQuit(42)").find("onQuit: a function expected, got number"), std::string::npos);
}

// The size a restore returns to: what the host set when the frame began, else (no host) the current size in dp at
// 100 % zoom.
TEST_F(OnQuitTest, WindowNormalSize) {
    run("root = Column {}");
    m_h.renderFrames("root", 1);
    run("w, h = window.normalWidth, window.normalHeight; cw, ch = window.width, window.height");
    check("math.type(w) == 'integer' and w == math.floor(cw * window.zoom + 0.5) and "
          "h == math.floor(ch * window.zoom + 0.5)");
    setWindowState({.maximized = true, .normalWidth = 1000, .normalHeight = 700});
    check("ui.window.normalWidth == 1000 and ui.window.normalHeight == 700");
}

} // namespace
