// The `window` object (imlui.lua.window_object), through the headless frame harness (tests/support/headless_frame.cppm),
// whose window is its display: each property read and written, the read-only and unknown names, what a write reads
// back before the host applied it, writes combined into one change, the on<Name>Changed handlers and listeners once
// per change (whoever made it), watch, function props and a two-way bind, a hot reload, and an app's own `window`.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.runtime.frame_request;
import imlui.theme.dpi;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.script_object;
import imlui.types.type_builder;
import imlui.test.headless_frame;
import imlui.ui.window_controls;

using namespace imlui;

namespace {

/// An element whose `value` C++ changes (turn), as a widget's edit: notify writes it back through a two-way bind.
class Knob final : public Element {
public:
    static void declare(TypeBuilder<Knob>& type) {
        type.property("value", &Knob::value, &Knob::setValue).method("turn", &Knob::turn, {"value"});
    }
    void render(Frame&) override {}
    [[nodiscard]] float value() const { return m_value; }
    void setValue(float value) { m_value = value; }
    void turn(float value) {
        m_value = value;
        notify("value");
    }

private:
    float m_value = 0.0f;
};

/// The app's own object named `window`.
class AppWindow final : public ScriptObject {
public:
    static void declare(TypeBuilder<AppWindow>& type) { type.property("kind", &AppWindow::kind); }
    [[nodiscard]] std::string kind() const { return "the app's"; }
};

class WindowObjectTest : public ::testing::Test {
protected:
    WindowObjectTest() {
        luaui::clearErrors();
        setWindowState({});
        m_h.registerType<Knob>("Knob");
    }
    ~WindowObjectTest() override {
        setWindowActionHandler({});
        setWindowState({});
        setZoom(1.0f);
        luaui::clearErrors();
    }
    void TearDown() override { EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front(); }

    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format("assert({0}, [[failed: {0}]])", condition)), "");
    }
    /// The error `code` raises ("" when it raises none).
    std::string error(std::string_view code) { return m_h.run(code); }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    /// Records the actions asked of the window, as a host: the requests are noted only while there is one.
    void host() {
        setWindowActionHandler([this](WindowAction a) { m_actions.push_back(a); });
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
    std::vector<WindowAction> m_actions;
};

} // namespace

// The size is the display's in dp, what the layout measures; zooming in makes it smaller. The other properties read
// the state the host set (none here: not maximized, not fullscreen, focused), the normal size the size at 100 %.
TEST_F(WindowObjectTest, ReadsTheWindow) {
    run("root = Column {}");
    frames();
    check("window == ui.window and tostring(window) == 'singleton window'");
    check("window.width == 800 and window.height == 600");
    check("window.zoom == 1 and window.maximized == false and window.fullscreen == false and window.focused == true");
    check("window.normalWidth == 800 and window.normalHeight == 600 and math.type(window.normalWidth) == 'integer'");
    check("sizeClass() == 'medium'");
    run("window.zoom = 2");
    frames();
    check("window.width == 400 and window.height == 300 and window.zoom == 2");
    check("window.normalWidth == 800"); // at 100 %
    setWindowState({.maximized = true, .fullscreen = true, .normalWidth = 1000, .normalHeight = 700, .focused = false});
    check("window.maximized and window.fullscreen and not window.focused");
    check("window.normalWidth == 1000 and window.normalHeight == 700");
}

// A script that writes one of them as it loads, before the window opens: the other stays as the window has it.
TEST_F(WindowObjectTest, OneSideWrittenBeforeTheFirstFrame) {
    run("root = Column {}; window.width = 400");
    check("window.width == 400");
    frames();
    check("window.width == 400 and window.height == 600");
}

// What you write is what you then read, in the same units: the layout's dp at the zoom the window has. The display
// takes the size from the next frame on; a width and a height written one after the other are one resize.
TEST_F(WindowObjectTest, WritingTheSizeResizesTheDisplay) {
    run("root = Column {}");
    frames();
    run("window.width = 400; window.height = 300");
    check("window.width == 400 and window.height == 300"); // what was written, before the frame
    frames();
    check("window.width == 400 and window.height == 300");
    check("sizeClass() == 'compact'");
    EXPECT_FLOAT_EQ(ImGui::GetIO().DisplaySize.x, 400.0f);
    EXPECT_FLOAT_EQ(ImGui::GetIO().DisplaySize.y, 300.0f);
    run("window.zoom = 2; window.width = 300");
    frames();
    check("window.width == 300 and window.height == 150"); // the height in pixels kept, at the new zoom
    EXPECT_FLOAT_EQ(ImGui::GetIO().DisplaySize.x, 600.0f);
    // Not a size: ignored. Too large: clamped.
    run("window.width = 0/0; window.height = -1; window.width = nil");
    check("window.width == 300 and window.height == 150");
    run("window.zoom = 1; window.width = 1e12");
    check("window.width == 100000");
}

TEST_F(WindowObjectTest, ZoomIsClampedAndStepsByPresets) {
    run("window.zoom = 10");
    check("window.zoom == 3");
    run("window:zoomBy(-1)");
    check("window.zoom == 2.5");
    run("window:zoomBy(-100)");
    check("window.zoom == 0.5");
    run("window.zoom = 1.5; window.zoom = nil"); // nil: its default, 100 %
    check("window.zoom == 1");
    EXPECT_NE(error("window:zoomBy('in')"), "");
}

// Writing a read-only property, or reading or writing a name the object doesn't have, raises; so does a method called
// without the object, as a handler would call it.
TEST_F(WindowObjectTest, MistakesRaise) {
    EXPECT_NE(error("window.focused = false").find("window.focused is read-only"), std::string::npos);
    EXPECT_NE(error("window.normalWidth = 5").find("window.normalWidth is read-only"), std::string::npos);
    EXPECT_NE(error("local x = window.size").find("window has no property or method 'size'"), std::string::npos);
    EXPECT_NE(error("window.size = 5").find("window has no property 'size'"), std::string::npos);
    EXPECT_NE(error("window.zoom = 'big'").find("window.zoom"), std::string::npos);
    EXPECT_NE(error("window.close()").find("use obj:method()"), std::string::npos);
    check("window.onZoomChanged == nil"); // a handler's slot
}

// Without a host (the harness has no window) maximize, fullscreen, minimize, restore and close do nothing, and the
// state reads as it was.
TEST_F(WindowObjectTest, WithoutAHostTheStateStays) {
    run("window.maximized = true; window.fullscreen = true; window:minimize(); window:restore(); window:close()");
    check("window.maximized == false and window.fullscreen == false");
}

// With a host: each write asks for its action, and reads what was asked until the host takes the requests (after the
// frame). `x = not x` twice leaves it as it was: the host gets nothing to change.
TEST_F(WindowObjectTest, AWriteReadsBackUntilTheHostTakesIt) {
    host();
    run("window.maximized = not window.maximized");
    check("window.maximized == true");
    run("window.maximized = not window.maximized");
    check("window.maximized == false");
    run("window.fullscreen = not window.fullscreen; window.fullscreen = not window.fullscreen");
    check("window.fullscreen == false");
    EXPECT_EQ(m_actions, (std::vector{WindowAction::Maximize, WindowAction::Restore, WindowAction::EnterFullscreen,
                                    WindowAction::ExitFullscreen}));
    const WindowRequests r = takeWindowRequests();
    EXPECT_EQ(r.maximized, std::optional{false});
    EXPECT_EQ(r.fullscreen, std::optional{false});
    // Writing what it reads asks nothing.
    m_actions.clear();
    run("window.maximized = false; window.fullscreen = false");
    EXPECT_TRUE(m_actions.empty());
    // A restore after a maximize, a maximize after a restore: the last one counts.
    run("window.maximized = true; window:restore()");
    check("window.maximized == false");
    EXPECT_TRUE(takeWindowRequests().restore);
    run("window:restore(); window.maximized = true");
    const WindowRequests last = takeWindowRequests();
    EXPECT_FALSE(last.restore);
    EXPECT_EQ(last.maximized, std::optional{true});
    // Taken: as the frame began again.
    check("window.maximized == false");
    run("window:minimize(); window:close()");
    EXPECT_TRUE(takeWindowRequests().minimize);
    EXPECT_EQ(m_actions.back(), WindowAction::Close);
}

// on<Name>Changed (the handler, then the listeners) once per change, at the start of the frame after it, whoever made
// it: a write, the host (the OS, the user), the display. A frame with nothing changed calls nothing.
TEST_F(WindowObjectTest, ChangesAreSignalledOncePerChange) {
    run(R"(
        seen = {}
        local function note(what) return function(v) seen[#seen + 1] = what .. "=" .. tostring(v) end end
        window.onWidthChanged = note("width")
        window.onZoomChanged = note("zoom")
        connect(window, "onMaximizedChanged", note("maximized"))
        connect(window, "onFocusedChanged", note("focused"))
        connect(window, "onFullscreenChanged", note("fullscreen"))
        connect(window, "onNormalWidthChanged", note("normalWidth"))
        local stop = connect(window, "onHeightChanged", note("height"))
        stop()
        root = Column {})");
    frames(2);
    check("#seen == 0");
    run("window.width = 400");
    check("#seen == 0"); // not before the frame that has it
    frames();
    check("table.concat(seen, ' ') == 'width=400 normalWidth=400'");
    frames(3);
    check("#seen == 2");
    run("seen = {}");
    run("window.zoom = 2");
    frames();
    check("table.concat(seen, ' ') == 'width=200 zoom=2'");
    run("seen = {}");
    setWindowState({.maximized = true, .focused = false});
    frames(2);
    check("table.concat(seen, ' ') == 'maximized=true focused=false'");
    run("seen = {}");
    m_h.setSize(500.0f, 400.0f); // the display resized by the host
    frames();
    check("table.concat(seen, ' ') == 'width=250 normalWidth=500'");
    EXPECT_NE(error("connect(window, 'onSizeChanged', print)").find("onSizeChanged"), std::string::npos);
}

// The frame that begins after a change shows it: the change asks for no other one.
TEST_F(WindowObjectTest, AChangeAsksForNoFrame) {
    run("seen = 0; connect(window, 'onWidthChanged', function() seen = seen + 1 end); root = Column {}");
    frames(60); // what the first frames asked for is over
    ASSERT_GT(secondsUntilFrame(), 0.0);
    m_h.setSize(500.0f, 400.0f);
    frames();
    check("seen == 1");
    EXPECT_GT(secondsUntilFrame(), 0.0);
}

// watch(window, key, fn) gets fn(new, old, key) on each change; "*" and unknown names raise.
TEST_F(WindowObjectTest, Watch) {
    run(R"(
        seen = {}
        stop = watch(window, "zoom", function(new, old, key) seen[#seen + 1] = ("%s %g->%g"):format(key, old, new) end)
        root = Column {})");
    frames();
    run("window.zoom = 1.5");
    frames();
    run("window:zoomBy(1)");
    frames();
    check("table.concat(seen, ', ') == 'zoom 1->1.5, zoom 1.5->1.75'");
    run("stop(); window.zoom = 1");
    frames();
    check("#seen == 2");
    EXPECT_NE(error("watch(window, '*', print)").find("watch: \"*\" needs a ui.state table"), std::string::npos);
    EXPECT_NE(error("watch(window, 'size', print)").find("watch:"), std::string::npos);
    EXPECT_NE(error("watch(window, 'zoom', 5)").find("watch: a function expected"), std::string::npos);
}

// A function prop reads it every frame; a two-way bind reads it, and an edit writes it, which it then reads back.
TEST_F(WindowObjectTest, BindingsAndTwoWayBinds) {
    run(R"(root = Column {
        Text { id = "size", text = function() return ("%dx%d"):format(window.width, window.height) end },
        Knob { id = "knob", value = bind(window, "zoom") },
    })");
    frames();
    Knob* knob = m_h.instance<Knob>("knob");
    ASSERT_NE(knob, nullptr);
    EXPECT_FLOAT_EQ(knob->value(), 1.0f);
    run("knob:turn(2)"); // as a widget's edit: written back through the bind
    check("window.zoom == 2");
    frames();
    EXPECT_FLOAT_EQ(knob->value(), 2.0f);
    run("window.zoom = 1.25");
    frames();
    EXPECT_FLOAT_EQ(knob->value(), 1.25f);
    run("seen = nil; root2 = Column { Text { text = function() seen = window.width; return '' end } }");
    m_h.renderFrame("root2");
    check("seen == 640");
}

// A hot reload: the object goes on in the new state, the old state's handlers and connections with the old state.
TEST_F(WindowObjectTest, HotReload) {
    run("seen = 0; connect(window, 'onZoomChanged', function() seen = seen + 1 end); root = Column {}");
    frames();
    ASSERT_EQ(m_h.reload("seen = 0; window.onZoomChanged = function(z) seen = z end; root = Column {}"), "");
    run("window.zoom = 2");
    frames();
    check("seen == 2");
    // A failed reload keeps the running script, which still gets the changes.
    EXPECT_NE(m_h.reload("window.zoom = 1; error('boom')"), "");
    frames();
    check("seen == 1");
}

// An app's own `window` (a singleton it registered) is what the bare name means; ui.window stays imlui's.
TEST(WindowObjectNames, AnAppsWindowHidesImluisForTheBareName) {
    luaui::clearErrors();
    AppWindow own;
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
    h.types().registerSingleton("window", own);
    EXPECT_EQ(h.run("assert(window.kind == \"the app's\"); assert(ui.window.zoom == 1)"), "");
    EXPECT_EQ(h.run("local window = 5; assert(window == 5 and ui.window.zoom == 1)"), "");
    EXPECT_TRUE(luaui::errors().empty());
}
