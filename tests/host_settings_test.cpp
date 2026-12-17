// Tests for imlui.app.host_settings: what a script sets on its host through imlui.native's hooks (the `window` object's
// zoom and size) and the window title, and the reload transaction over them (Engine::reloadNow runs every load through
// HostSettings::reload).
#include <gtest/gtest.h>

import std;
import lua;
import imlui.app.host_settings;
import imlui.calendar.locale;
import imlui.lua.design_table;
import imlui.lua.errors;
import imlui.skin.registry;
import imlui.lua.native;
import imlui.lua.window_object;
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

    /// A reload like the Engine's: `host` runs (what the script sets through the `window` object and its root's
    /// title), then a new Lua state with imlui.native on the hooks runs `code` (`native` is the library) and is closed
    /// again. True when the script ran without an error.
    bool load(std::string_view code, const std::function<void()>& host = {}) {
        return m_settings.reload([&] {
            if (host) host();
            lua::State* state = lua::newstate();
            lua::openlibs(state);
            luaui::registerNative(state, &m_hooks);
            const std::string chunk = "local native = require('imlui.native')\n" + std::string{code};
            const bool ok = lua::loadbuffer(state, chunk, "=main") == lua::ok && luaui::safeCall(state, 0, 0);
            lua::close(state);
            return ok;
        });
    }

    /// What the script writes: the zoom and the window size (dp), and the title its root's `title` prop sets.
    void set(float zoom, float width, float height, std::string title) {
        m_window.setZoom(zoom);
        m_window.setWidth(width);
        m_window.setHeight(height);
        m_frame.renderer().setWindowTitle(std::move(title));
    }

    test::HeadlessFrame m_frame; ///< the ImGui context and fonts a theme is applied with; its renderer holds the title
    luaui::NativeHooks m_hooks;
    luaui::WindowObject m_window{m_hooks};
    HostSettings m_settings{m_frame.renderer()};
};

// What the Engine sets where a character has one size (a terminal): the script's setZoom does nothing.
TEST_F(HostSettingsTest, AFixedZoomStaysWhateverIsAsked) {
    m_settings.fixZoom();
    const float before = m_settings.zoom();
    m_settings.setZoom(2.0f);
    EXPECT_FLOAT_EQ(m_settings.zoom(), before);
    EXPECT_EQ(m_settings.takePendingZoom(), std::nullopt);
}

TEST_F(HostSettingsTest, ZoomByStepsFromThePendingZoom) {
    m_window.setZoom(1.5f);
    m_window.zoomBy(1);
    m_window.zoomBy(1);
    EXPECT_FLOAT_EQ(m_settings.zoom(), 2.0f);
    EXPECT_FLOAT_EQ(m_window.zoom(), 2.0f);
    m_window.zoomBy(-1000000);
    EXPECT_FLOAT_EQ(m_settings.zoom(), minZoom);
}

// A width or a height written alone keeps the other one (written before, else the current one): one resize.
TEST_F(HostSettingsTest, WindowSizeWritesCombine) {
    m_window.setWidth(800.0f);
    m_window.setHeight(600.0f);
    EXPECT_FLOAT_EQ(m_window.width(), 800.0f); // what was written, until the host takes it
    EXPECT_EQ(m_settings.takePendingWindowSize(), (std::optional{std::pair{800.0f, 600.0f}}));
    EXPECT_EQ(m_settings.takePendingWindowSize(), std::nullopt);
    m_window.setWidth(1e9f);                                     // clamped
    m_window.setHeight(std::numeric_limits<float>::quiet_NaN()); // ignored
    m_window.setHeight(-5.0f);                                   // ignored
    const std::optional<std::pair<float, float>> size = m_settings.takePendingWindowSize();
    ASSERT_TRUE(size);
    EXPECT_FLOAT_EQ(size->first, 100000.0f);
    EXPECT_EQ(size->second, 0.0f); // not written: the host keeps it
}

TEST_F(HostSettingsTest, FailedLoadLeavesTheSettingsAsTheyWere) {
    // What the running script set: a title, culling off, a pending zoom and window size.
    ASSERT_TRUE(load("native.setCulling(false)", [&] { set(1.5f, 400.0f, 300.0f, "Old"); }));
    Theme light;
    light.dark = false;
    setTheme(light);
    applyPendingTheme();

    EXPECT_FALSE(load("native.setCulling(true)\n"
                      "native.setTheme({ dark = true })\n"
                      "error('boom')",
                      [&] { set(2.0f, 800.0f, 600.0f, "New"); }));
    EXPECT_FALSE(luaui::errors().empty());
    EXPECT_EQ(m_frame.renderer().windowTitle(), "Old");
    EXPECT_FALSE(cull::enabled());
    EXPECT_FLOAT_EQ(m_settings.zoom(), 1.5f);
    EXPECT_EQ(m_settings.takePendingZoom(), std::optional{1.5f});
    EXPECT_EQ(m_settings.takePendingWindowSize(), (std::optional{std::pair{400.0f, 300.0f}}));
    applyPendingTheme();
    EXPECT_FALSE(theme().dark);
}

TEST_F(HostSettingsTest, FailedLoadLeavesNothingPendingWhenNothingWas) {
    const std::string title = m_frame.renderer().windowTitle(); // the default
    EXPECT_FALSE(load("error('boom')", [&] { set(2.0f, 800.0f, 600.0f, "New"); }));
    EXPECT_EQ(m_frame.renderer().windowTitle(), title);
    EXPECT_EQ(m_settings.takePendingZoom(), std::nullopt);
    EXPECT_EQ(m_settings.takePendingWindowSize(), std::nullopt);
    EXPECT_FLOAT_EQ(m_settings.zoom(), zoom());
}

TEST_F(HostSettingsTest, SuccessfulLoadKeepsWhatTheScriptSet) {
    ASSERT_TRUE(load("", [&] { set(2.0f, 800.0f, 600.0f, "New"); }));
    EXPECT_EQ(m_frame.renderer().windowTitle(), "New");
    EXPECT_FLOAT_EQ(m_settings.zoom(), 2.0f);
    EXPECT_EQ(m_settings.takePendingZoom(), std::optional{2.0f});
    EXPECT_EQ(m_settings.takePendingZoom(), std::nullopt); // taken once
    EXPECT_EQ(m_settings.takePendingWindowSize(), (std::optional{std::pair{800.0f, 600.0f}}));
    EXPECT_EQ(m_settings.takePendingWindowSize(), std::nullopt);
}

// A script that no longer sets a title doesn't keep the last script's: the load starts without one (the Engine then
// shows its configured title).
TEST_F(HostSettingsTest, LoadStartsWithoutATitle) {
    ASSERT_TRUE(load("", [&] { m_frame.renderer().setWindowTitle("Old"); }));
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
