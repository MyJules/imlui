// Tests for imlui.app.host_settings: what a script sets on its host through imlui.native, and the reload transaction
// over it (Engine::reloadNow runs every load through HostSettings::reload).
#include <gtest/gtest.h>

import std;
import lua;
import imlui.app.host_settings;
import imlui.calendar.locale;
import imlui.lua.design_table;
import imlui.lua.errors;
import imlui.skin.registry;
import imlui.lua.native;
import imlui.test.headless_frame;
import imlui.theme.dpi;
import imlui.theme.theme;
import imlui.ui.culling;

using namespace imlui;

namespace {

class HostSettingsTest : public ::testing::Test {
protected:
    HostSettingsTest() {
        m_settings.install(m_hooks);
        luaui::clearErrors();
    }

    ~HostSettingsTest() override {
        // Leave the globals as the other tests expect them: the default theme in effect, culling on.
        luaui::clearLuaDesigns();
        setTheme(Theme{});
        applyPendingTheme();
        cull::setEnabled(true);
        calendar::setAppLocale({});
        luaui::clearErrors();
    }

    /// A reload like the Engine's: a new Lua state with imlui.native on the hooks runs `code` (`native` is the
    /// library) and is closed again. True when the script ran without an error.
    bool load(std::string_view code) {
        return m_settings.reload([&] {
            lua::State* state = lua::newstate();
            lua::openlibs(state);
            luaui::registerNative(state, &m_hooks);
            const std::string chunk = "local native = require('imlui.native')\n" + std::string{code};
            const bool ok = lua::loadbuffer(state, chunk, "=main") == lua::ok && luaui::safeCall(state, 0, 0);
            lua::close(state);
            return ok;
        });
    }

    test::HeadlessFrame m_frame; ///< the ImGui context and fonts a theme is applied with; its renderer holds the title
    luaui::NativeHooks m_hooks;
    HostSettings m_settings{m_frame.renderer()};
};

// What the Engine sets where a character has one size (a terminal): neither the shortcuts nor the script zoom.
TEST_F(HostSettingsTest, AFixedZoomStaysWhateverIsAsked) {
    m_settings.fixZoom();
    EXPECT_FALSE(m_settings.zoomShortcuts());
    const float before = m_settings.zoom();
    m_settings.setZoom(2.0f);
    EXPECT_FLOAT_EQ(m_settings.zoom(), before);
    EXPECT_EQ(m_settings.takePendingZoom(), std::nullopt);
}

TEST_F(HostSettingsTest, TopLevelZoomShortcutsOffSurvivesTheLoad) {
    EXPECT_TRUE(m_settings.zoomShortcuts());
    ASSERT_TRUE(load("native.setZoomShortcuts(false)"));
    EXPECT_FALSE(m_settings.zoomShortcuts());
    // Reloading the same script: it turns them off again.
    ASSERT_TRUE(load("native.setZoomShortcuts(false)"));
    EXPECT_FALSE(m_settings.zoomShortcuts());
    // A script that doesn't turn them off gets them back.
    ASSERT_TRUE(load("local x = 1"));
    EXPECT_TRUE(m_settings.zoomShortcuts());
}

TEST_F(HostSettingsTest, FailedLoadLeavesTheSettingsAsTheyWere) {
    // What the running script set: shortcuts off, a title, culling off, a pending zoom and window size.
    ASSERT_TRUE(load("native.setZoomShortcuts(false); native.setTitle('Old'); native.setCulling(false)\n"
                     "native.setZoom(1.5); native.setWindowSize(400, 300)"));
    Theme light;
    light.dark = false;
    setTheme(light);
    applyPendingTheme();

    EXPECT_FALSE(load("native.setZoomShortcuts(true); native.setTitle('New'); native.setCulling(true)\n"
                      "native.setZoom(2); native.setWindowSize(800, 600)\n"
                      "native.setTheme({ dark = true })\n"
                      "error('boom')"));
    EXPECT_FALSE(luaui::errors().empty());
    EXPECT_FALSE(m_settings.zoomShortcuts());
    EXPECT_EQ(m_frame.renderer().windowTitle(), "Old");
    EXPECT_FALSE(cull::enabled());
    EXPECT_FLOAT_EQ(m_settings.zoom(), 1.5f);
    EXPECT_EQ(m_settings.takePendingZoom(), std::optional{1.5f});
    EXPECT_EQ(m_settings.takePendingWindowSize(), (std::optional{std::pair{400, 300}}));
    applyPendingTheme();
    EXPECT_FALSE(theme().dark);
}

TEST_F(HostSettingsTest, FailedLoadLeavesNothingPendingWhenNothingWas) {
    const std::string title = m_frame.renderer().windowTitle(); // the default
    EXPECT_FALSE(load("native.setZoom(2); native.setWindowSize(800, 600); native.setTitle('New')\n"
                      "native.setZoomShortcuts(false)\n"
                      "error('boom')"));
    EXPECT_TRUE(m_settings.zoomShortcuts());
    EXPECT_EQ(m_frame.renderer().windowTitle(), title);
    EXPECT_EQ(m_settings.takePendingZoom(), std::nullopt);
    EXPECT_EQ(m_settings.takePendingWindowSize(), std::nullopt);
    EXPECT_FLOAT_EQ(m_settings.zoom(), zoom());
}

TEST_F(HostSettingsTest, SuccessfulLoadKeepsWhatTheScriptSet) {
    ASSERT_TRUE(load("native.setZoom(2); native.setWindowSize(800, 600); native.setTitle('New')"));
    EXPECT_EQ(m_frame.renderer().windowTitle(), "New");
    EXPECT_FLOAT_EQ(m_settings.zoom(), 2.0f);
    EXPECT_EQ(m_settings.takePendingZoom(), std::optional{2.0f});
    EXPECT_EQ(m_settings.takePendingZoom(), std::nullopt); // taken once
    EXPECT_EQ(m_settings.takePendingWindowSize(), (std::optional{std::pair{800, 600}}));
    EXPECT_EQ(m_settings.takePendingWindowSize(), std::nullopt);
}

// A script that no longer sets a title doesn't keep the last script's: the load starts without one (the Engine then
// shows its configured title).
TEST_F(HostSettingsTest, LoadStartsWithoutATitle) {
    ASSERT_TRUE(load("native.setTitle('Old')"));
    EXPECT_EQ(m_frame.renderer().windowTitle(), "Old");
    ASSERT_TRUE(load("local x = 1"));
    EXPECT_EQ(m_frame.renderer().windowTitle(), "");
}

TEST_F(HostSettingsTest, ZoomIsClamped) {
    m_settings.setZoom(100.0f);
    EXPECT_FLOAT_EQ(m_settings.zoom(), maxZoom);
    m_settings.setZoom(std::numeric_limits<float>::quiet_NaN());
    EXPECT_FLOAT_EQ(m_settings.zoom(), 1.0f);
}

// The Lua designs are the script's: a load starts without them (the script registers its own again), and a failed load
// puts them back, with the theme that named one.
TEST_F(HostSettingsTest, LuaDesignsGoWithTheScript) {
    ASSERT_TRUE(load("native.registerDesign('ocean', { base = 'material', seed = '#006874' })\n"
                     "native.setTheme({ design = 'ocean' })"));
    applyPendingTheme();
    EXPECT_TRUE(hasDesign("ocean"));
    EXPECT_EQ(theme().design, "ocean");

    // A load that fails: the old designs and theme again, not the new script's.
    EXPECT_FALSE(load("assert(native.registerDesign('reef', { base = 'material' }))\n"
                      "assert(native.registerDesign('ocean', { base = 'material', seed = '#FF0000' }))\n"
                      "error('boom')"));
    EXPECT_TRUE(hasDesign("ocean"));
    EXPECT_FALSE(hasDesign("reef"));
    EXPECT_FALSE(skinOf("reef"));
    EXPECT_EQ(designFor("ocean").both.seed, "#006874");
    EXPECT_EQ(luaui::luaDesignNames(), std::vector<std::string>{"ocean"});
    applyPendingTheme();
    EXPECT_EQ(theme().design, "ocean");

    // A load that succeeds without registering it: gone, and the theme back to the default design.
    ASSERT_TRUE(load("local x = 1"));
    EXPECT_FALSE(hasDesign("ocean"));
    EXPECT_FALSE(skinOf("ocean"));
    EXPECT_TRUE(luaui::luaDesignNames().empty());
    applyPendingTheme();
    EXPECT_EQ(theme().design, defaultDesign());
    EXPECT_TRUE(hasDesign("material")); // C++ designs stay
}

// The date locale too: registerNative clears it for the new state, and a load that fails puts the old one back.
TEST_F(HostSettingsTest, FailedLoadKeepsTheDateLocale) {
    ASSERT_TRUE(load("native.dateLocale({ ok = 'Fine', hour24 = true })"));
    EXPECT_EQ(calendar::appLocale().ok, "Fine");
    EXPECT_FALSE(load("native.dateLocale({ ok = 'New' })\nerror('boom')"));
    EXPECT_EQ(calendar::appLocale().ok, "Fine");
    EXPECT_TRUE(calendar::appLocale().hour24);
    // A script that sets none: the default again.
    ASSERT_TRUE(load("local x = 1"));
    EXPECT_NE(calendar::appLocale().ok, "Fine");
}

TEST_F(HostSettingsTest, LoadStartsFromTheDefaultTheme) {
    Theme light;
    light.dark = false;
    setTheme(light);
    applyPendingTheme();
    ASSERT_TRUE(load("local x = 1"));
    applyPendingTheme();
    EXPECT_TRUE(theme().dark);
}

} // namespace
