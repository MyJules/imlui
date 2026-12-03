// The Engine's reload controls (imlui.app.reload_controls), drawn after the tree as the Engine draws them: the
// fresh-reload hotkey (Ctrl+Shift+R in a dev build, none by default) and the error overlay's Dismiss, Reload and
// Reload fresh buttons. They only say what was asked for; the Engine reloads between frames.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.app.config;
import imlui.app.reload_controls;
import imlui.input.key_chord;
import imlui.lua.errors;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

class ReloadControlsTest : public ::testing::Test {
protected:
    void SetUp() override {
        luaui::clearErrors();
        ASSERT_EQ(m_h.run("root = Column { Text { 'app' } }"), "");
        m_h.renderFrames("root", 2);
    }
    void TearDown() override { luaui::clearErrors(); }

    /// A frame with `keys` held (pressed on it); returns what the controls asked for on it.
    ReloadRequest frame(std::initializer_list<ImGuiKeyChord> keys = {}) {
        ImGuiIO& io = ImGui::GetIO();
        for (const ImGuiKeyChord k : keys)
            io.AddKeyEvent(static_cast<ImGuiKey>(k), true);
        m_h.renderFrame("root");
        for (const ImGuiKeyChord k : keys)
            io.AddKeyEvent(static_cast<ImGuiKey>(k), false);
        return m_asked;
    }
    ReloadRequest press() { return frame({ImGuiMod_Ctrl, ImGuiMod_Shift, ImGuiKey_R}); }
    /// Clicks the overlay's `button` (where it was last frame); returns the requests seen meanwhile, the first that
    /// isn't None.
    ReloadRequest click(ReloadControls::Button button) {
        const ImRect r = m_controls->buttonRect(button);
        EXPECT_GT(r.GetWidth(), 0.0f);
        ReloadRequest seen = ReloadRequest::None;
        m_onFrame = [&] {
            if (seen == ReloadRequest::None) seen = m_asked;
        };
        m_h.click("root", r.GetCenter().x, r.GetCenter().y);
        m_onFrame = {};
        return seen;
    }

    std::optional<ReloadControls> m_controls{std::in_place, "Ctrl+Shift+R"};
    ReloadRequest m_asked = ReloadRequest::None;
    std::function<void()> m_onFrame;
    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true, .afterTree = [this] {
                                                             m_asked = m_controls->frame();
                                                             if (m_onFrame) m_onFrame();
                                                         }}};
};

} // namespace

TEST(ReloadControlsConfigTest, NoHotkeyByDefault) {
    // Only defaultConfig() in a dev build of the library's files sets one: a shipped app's users can't reset its state.
    EXPECT_EQ(EngineConfig{}.freshReloadHotkey, "");
    EXPECT_EQ(parseKeyChord("Ctrl+Shift+R", "test"), ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_R);
}

TEST_F(ReloadControlsTest, HotkeyAsksForAFreshReload) {
    EXPECT_EQ(m_controls->freshHotkey(), ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_R);
    EXPECT_EQ(frame(), ReloadRequest::None);
    EXPECT_EQ(press(), ReloadRequest::Fresh);
    EXPECT_EQ(frame(), ReloadRequest::None); // once per press
    // Without Shift it's not the chord (Ctrl+R is an app's to take).
    EXPECT_EQ(frame({ImGuiMod_Ctrl, ImGuiKey_R}), ReloadRequest::None);
}

TEST_F(ReloadControlsTest, NoHotkeyNoReload) {
    m_controls.emplace("");
    EXPECT_EQ(m_controls->freshHotkey(), 0);
    frame();
    EXPECT_EQ(press(), ReloadRequest::None);
}

TEST_F(ReloadControlsTest, OverlayButtons) {
    // No errors: no overlay.
    EXPECT_EQ(frame(), ReloadRequest::None);
    EXPECT_EQ(ImGui::FindWindowByName("##imlui_errors"), nullptr);

    luaui::reportError("boom");
    frame();
    frame(); // the auto-resized window has its size
    EXPECT_EQ(click(ReloadControls::Button::Reload), ReloadRequest::Reload);
    EXPECT_FALSE(luaui::errors().empty()); // a reload clears them itself (Engine::reloadNow)
    EXPECT_EQ(click(ReloadControls::Button::ReloadFresh), ReloadRequest::Fresh);
    EXPECT_EQ(click(ReloadControls::Button::Dismiss), ReloadRequest::None);
    EXPECT_TRUE(luaui::errors().empty());
}
