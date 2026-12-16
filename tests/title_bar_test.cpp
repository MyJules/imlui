// A window without the system title bar (ApplicationWindow { titleBar = false }): the hit test as a pure function of
// what the last frame left (imlui.platform.window_hit), the drag areas the renderer notes for `windowDrag = true` and
// publishes with the pointer's probe (imlui.ui.window_drag), the TitleBar element (its layout, its caption buttons and
// the window actions they ask for, imlui.ui.window_controls) and the Lua window functions. Renders headless ImGui
// frames (tests/support/headless_frame.cppm); the window actions go to a handler the test sets, as the Engine's would.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.platform.window_hit;
import imlui.skin;
import imlui.theme.theme;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.registry;
import imlui.types.type_builder;
import imlui.types.type_info;
import imlui.ui.elements.builtin;
import imlui.ui.elements.title_bar;
import imlui.ui.window_controls;
import imlui.ui.window_drag;
import imlui.test.headless_frame;

using namespace imlui;
using platform::HitAreas;
using platform::HitRect;
using platform::WindowHit;
using platform::windowHitTest;

namespace {

/// A plain w x h element that takes no input (an ImGui::Dummy); records where it was placed.
class Pad final : public Element {
public:
    static void declare(TypeBuilder<Pad>& type) {
        type.property("w", &Pad::w, &Pad::setW).property("h", &Pad::h, &Pad::setH);
    }
    void render(Frame&) override {
        min = ImGui::GetCursorScreenPos();
        ImGui::Dummy({m_w, m_h});
    }
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame&, float) override { return ImVec2{m_w, m_h}; }
    [[nodiscard]] float w() const { return m_w; }
    void setW(float w) { m_w = w; }
    [[nodiscard]] float h() const { return m_h; }
    void setH(float h) { m_h = h; }

    ImVec2 min{};

private:
    float m_w = 100.0f;
    float m_h = 20.0f;
};

/// Areas with one drag rect and the probe at (px, py).
HitAreas areasAt(HitRect drag, float px, float py, bool blocked = false) {
    return {.drag = {drag}, .probed = true, .probeX = px, .probeY = py, .probeBlocked = blocked};
}

class TitleBarTest : public ::testing::Test {
protected:
    TitleBarTest() {
        m_h.registerType<Pad>("Pad");
        setWindowState({});
        setWindowActionHandler([this](WindowAction a) { m_actions.push_back(a); });
    }
    ~TitleBarTest() override {
        setWindowActionHandler({});
        setWindowState({});
        setTheme(Theme{});
        applyPendingTheme();
    }
    void TearDown() override { EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front(); }

    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format("assert({0}, [[failed: {0}]])", condition)), "");
    }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    void mouse(float x, float y) {
        run(std::format("native.injectMouse({}, {})", x, y));
        frames();
    }
    void click(float x, float y) { m_h.click("root", x, y, 2); }
    Pad& pad(std::string_view name) {
        Pad* p = m_h.instance<Pad>(name);
        EXPECT_NE(p, nullptr) << name;
        static Pad none;
        return p ? *p : none;
    }
    void useFluent() {
        run(R"(theme { design = "fluent" })");
        ASSERT_TRUE(applyPendingTheme());
        ASSERT_EQ(skin().name(), "fluent");
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
    std::vector<WindowAction> m_actions;
};

} // namespace

// ------------------------------------------------------------------ the hit test (pure)

// Not maximized, a band along each edge resizes: the sides, and the corners (twice the band along each side).
TEST(WindowHitTest, EdgesResizeUnlessMaximized) {
    const HitAreas none{};
    const auto at = [&](float x, float y, bool maximized = false) {
        return windowHitTest(x, y, 800, 600, maximized, 6, none);
    };
    EXPECT_EQ(at(400, 300), WindowHit::Normal);
    EXPECT_EQ(at(400, 2), WindowHit::ResizeTop);
    EXPECT_EQ(at(400, 597), WindowHit::ResizeBottom);
    EXPECT_EQ(at(1, 300), WindowHit::ResizeLeft);
    EXPECT_EQ(at(799, 300), WindowHit::ResizeRight);
    EXPECT_EQ(at(2, 2), WindowHit::ResizeTopLeft);
    EXPECT_EQ(at(10, 2), WindowHit::ResizeTopLeft); // within 2 x 6 of the corner, along the top
    EXPECT_EQ(at(2, 10), WindowHit::ResizeTopLeft);
    EXPECT_EQ(at(13, 2), WindowHit::ResizeTop);
    EXPECT_EQ(at(797, 3), WindowHit::ResizeTopRight);
    EXPECT_EQ(at(3, 597), WindowHit::ResizeBottomLeft);
    EXPECT_EQ(at(797, 597), WindowHit::ResizeBottomRight);
    EXPECT_EQ(at(5.9f, 300), WindowHit::ResizeLeft);
    EXPECT_EQ(at(6, 300), WindowHit::Normal);
    // Maximized (and with no band) the edges are the app's.
    EXPECT_EQ(at(400, 2, true), WindowHit::Normal);
    EXPECT_EQ(at(2, 2, true), WindowHit::Normal);
    EXPECT_EQ(windowHitTest(400, 2, 800, 600, false, 0, none), WindowHit::Normal);
}

// A drag area drags only at the probe (where the last frame knew the pointer), within a pixel, and only when nothing
// took the pointer there; anywhere else the point is the app's, so the move reaches it and the next frame probes it.
TEST(WindowHitTest, DragAreaDragsAtAnUnblockedProbe) {
    const HitRect bar{0, 0, 800, 32};
    EXPECT_EQ(windowHitTest(100, 16, 800, 600, false, 6, areasAt(bar, 100, 16)), WindowHit::Draggable);
    EXPECT_EQ(windowHitTest(100, 16, 800, 600, false, 6, areasAt(bar, 100.6f, 15.5f)), WindowHit::Draggable);
    EXPECT_EQ(windowHitTest(100, 16, 800, 600, true, 6, areasAt(bar, 100, 16)), WindowHit::Draggable);
    EXPECT_EQ(windowHitTest(103, 16, 800, 600, false, 6, areasAt(bar, 100, 16)), WindowHit::Normal); // not the probe
    EXPECT_EQ(windowHitTest(100, 16, 800, 600, false, 6, areasAt(bar, 100, 16, true)), WindowHit::Normal);
    EXPECT_EQ(windowHitTest(100, 40, 800, 600, false, 6, areasAt(bar, 100, 40)), WindowHit::Normal); // outside it
    HitAreas unprobed = areasAt(bar, 100, 16);
    unprobed.probed = false;
    EXPECT_EQ(windowHitTest(100, 16, 800, 600, false, 6, unprobed), WindowHit::Normal);
    // The resize band wins over the drag area at the window's edge (not maximized).
    EXPECT_EQ(windowHitTest(400, 2, 800, 600, false, 6, areasAt(bar, 400, 2)), WindowHit::ResizeTop);
    EXPECT_EQ(windowHitTest(400, 2, 800, 600, true, 6, areasAt(bar, 400, 2)), WindowHit::Draggable);
    EXPECT_EQ(platform::windowHitName(WindowHit::ResizeBottomLeft), "resizeBottomLeft");
}

// ------------------------------------------------------------------ drag areas (windowDrag)

// `windowDrag = true` notes the element's rect; the probe is unblocked over its plain content and blocked over a
// control inside it (a Button: an item hovered), so the hit test drags there and not over the button.
TEST_F(TitleBarTest, WindowDragNotesTheRectAndExcludesControlsInside) {
    run(R"(
        root = Column { spacing = 0,
            Row { id = "bar", windowDrag = true, spacing = 0, Pad { id = "title", w = 200, h = 32 },
                  Button { id = "button", text = "Go" } },
            Pad { id = "below", w = 300, h = 100 } })");
    frames(2);
    const HitAreas& a = window_drag::areas();
    ASSERT_EQ(a.drag.size(), 1u);
    const ImVec2 title = pad("title").min;
    EXPECT_FLOAT_EQ(a.drag[0].minX, title.x);
    EXPECT_LE(a.drag[0].minY, title.y);          // the row centers the pad against the taller button
    EXPECT_GT(a.drag[0].maxX, title.x + 200.0f); // the button's width too
    EXPECT_GE(a.drag[0].maxY, title.y + 32.0f);
    EXPECT_LE(a.drag[0].maxY, pad("below").min.y);

    // Over the plain content: the probe is free, the hit test drags there.
    mouse(title.x + 50.0f, title.y + 16.0f);
    EXPECT_TRUE(window_drag::areas().probed);
    EXPECT_FALSE(window_drag::areas().probeBlocked);
    EXPECT_EQ(windowHitTest(title.x + 50.0f, title.y + 16.0f, 800, 600, true, 0, window_drag::areas()),
              WindowHit::Draggable);
    // Over the button: an item takes the pointer.
    const float buttonX = title.x + 200.0f + 10.0f;
    mouse(buttonX, title.y + 16.0f);
    EXPECT_TRUE(window_drag::areas().probeBlocked);
    EXPECT_EQ(windowHitTest(buttonX, title.y + 16.0f, 800, 600, true, 0, window_drag::areas()), WindowHit::Normal);
    // Below the bar: not a drag area.
    mouse(title.x + 50.0f, pad("below").min.y + 10.0f);
    EXPECT_EQ(windowHitTest(title.x + 50.0f, pad("below").min.y + 10.0f, 800, 600, true, 0, window_drag::areas()),
              WindowHit::Normal);
}

// The areas last one frame: an element that stops rendering, or whose windowDrag turns false, is no drag area on the
// next. A frame that loses the pointer keeps the last probe (the OS asks where the pointer stopped).
TEST_F(TitleBarTest, DragAreasFollowTheFramesAndKeepTheLastProbe) {
    run(R"(
        s = state { drag = true, shown = true }
        root = Column { Pad { id = "p", w = 100, h = 30, windowDrag = function() return s.drag end,
                              visible = function() return s.shown end } })");
    frames(2);
    EXPECT_EQ(window_drag::areas().drag.size(), 1u);
    run("s.drag = false");
    frames();
    EXPECT_TRUE(window_drag::areas().drag.empty());
    run("s.drag = true");
    frames();
    EXPECT_EQ(window_drag::areas().drag.size(), 1u);
    run("s.shown = false");
    frames();
    EXPECT_TRUE(window_drag::areas().drag.empty());
    run("s.shown = true");
    frames();
    const ImVec2 at = pad("p").min;
    mouse(at.x + 10.0f, at.y + 10.0f);
    EXPECT_FLOAT_EQ(window_drag::areas().probeX, at.x + 10.0f);
    // No pointer (it left the window, or the OS took it into a drag): ImGui's invalid position, -FLT_MAX.
    ImGui::GetIO().AddMousePosEvent(-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max());
    frames();
    EXPECT_TRUE(window_drag::areas().probed);
    EXPECT_FLOAT_EQ(window_drag::areas().probeX, at.x + 10.0f);
    EXPECT_FALSE(window_drag::areas().probeBlocked);
}

// A pointer that moves onto the bar and presses within one frame: the hit test didn't know the point, so the app gets
// the press. It is handed on (once) when nothing in the bar took it, not over a control or outside the area.
TEST_F(TitleBarTest, APressTheHitTestMissedIsTakenOnce) {
    run(R"(
        root = Column { spacing = 0,
            Row { windowDrag = true, spacing = 0, Pad { id = "title", w = 200, h = 32 },
                  Button { id = "button", text = "Go" } },
            Pad { id = "below", w = 300, h = 100 } })");
    frames(2);
    const ImVec2 title = pad("title").min;
    const auto press = [&](float x, float y) { // the move and the press in one frame, then the release
        ImGui::GetIO().AddMousePosEvent(x, y);
        ImGui::GetIO().AddMouseButtonEvent(0, true);
        frames();
        const std::optional<ImVec2> taken = window_drag::takePress();
        ImGui::GetIO().AddMouseButtonEvent(0, false);
        frames(2);
        EXPECT_FALSE(window_drag::takePress()); // only the press, and only once
        return taken;
    };
    const std::optional<ImVec2> onBar = press(title.x + 50.0f, title.y + 16.0f);
    ASSERT_TRUE(onBar);
    EXPECT_FLOAT_EQ(onBar->x, title.x + 50.0f);
    EXPECT_FLOAT_EQ(onBar->y, title.y + 16.0f);
    EXPECT_FALSE(press(title.x + 210.0f, title.y + 16.0f));              // the button's
    EXPECT_FALSE(press(title.x + 50.0f, pad("below").min.y + 10.0f)); // not a drag area
}

// ------------------------------------------------------------------ TitleBar

// Material: the content after the 16dp padding, centered vertically in the bar; the three 48dp icon buttons at the
// right end, 4dp in; the whole bar a drag area.
TEST_F(TitleBarTest, MaterialLayoutPutsTheButtonsAtTheRightEnd) {
    run(R"(root = Column { spacing = 0, TitleBar { id = "bar", Pad { id = "a", w = 80, h = 20 },
                                                    Pad { id = "b", w = 40, h = 10 } } })");
    frames(2);
    const ImVec2 a = pad("a").min, b = pad("b").min;
    const ImVec2 origin{a.x - 16.0f, a.y - std::floor((48.0f - 20.0f) * 0.5f)};
    EXPECT_FLOAT_EQ(b.x, a.x + 80.0f + ImGui::GetStyle().ItemSpacing.x);
    EXPECT_FLOAT_EQ(b.y, a.y + 5.0f); // centered against the taller child, as in a Row
    const HitAreas& areas = window_drag::areas();
    ASSERT_EQ(areas.drag.size(), 1u);
    EXPECT_FLOAT_EQ(areas.drag[0].minX, origin.x);
    EXPECT_FLOAT_EQ(areas.drag[0].minY, origin.y);
    EXPECT_FLOAT_EQ(areas.drag[0].maxY - areas.drag[0].minY, 48.0f);
    const float right = areas.drag[0].maxX;

    // The buttons from the right: close, maximize, minimize, each 48dp, the last 4dp from the end.
    click(right - 4.0f - 24.0f, origin.y + 24.0f);
    click(right - 4.0f - 48.0f - 24.0f, origin.y + 24.0f);
    click(right - 4.0f - 96.0f - 24.0f, origin.y + 24.0f);
    EXPECT_EQ(m_actions, (std::vector{WindowAction::Close, WindowAction::Maximize, WindowAction::Minimize}));
    // Over a button the probe is blocked: the hit test leaves it to the button.
    mouse(right - 28.0f, origin.y + 24.0f);
    EXPECT_TRUE(window_drag::areas().probeBlocked);
    mouse(a.x + 200.0f, origin.y + 24.0f);
    EXPECT_FALSE(window_drag::areas().probeBlocked);
}

// Content wider than the bar (fixed widths at a high zoom, a narrow window) is clipped before the caption buttons: a
// click on a button is the button's, not the content's under it (it used to draw, and take the pointer, under them).
TEST_F(TitleBarTest, ContentTooWideIsClippedBeforeTheButtons) {
    run(R"(wideClicks = 0
           root = Column { spacing = 0, TitleBar { id = "bar",
               Pad { id = "a", w = 3000, h = 20, onClicked = function() wideClicks = wideClicks + 1 end } } })");
    frames(2);
    const HitAreas& areas = window_drag::areas();
    ASSERT_EQ(areas.drag.size(), 1u);
    const float right = areas.drag[0].maxX, top = areas.drag[0].minY;
    click(right - 4.0f - 24.0f, top + 24.0f); // Material's close button (see above)
    EXPECT_EQ(m_actions, (std::vector{WindowAction::Close}));
    EXPECT_EQ(m_h.run("assert(wideClicks == 0, 'the content under the button took the click')"), "");
}

// Fluent: a 32dp bar, 46dp buttons of the bar's height at the very right end; maximized, the middle one restores.
TEST_F(TitleBarTest, FluentButtonsFillTheBarAndRestoreWhenMaximized) {
    useFluent();
    run(R"(root = Column { spacing = 0, TitleBar { id = "bar", Pad { id = "a", w = 80, h = 16 } } })");
    frames(2);
    const HitAreas& areas = window_drag::areas();
    ASSERT_EQ(areas.drag.size(), 1u);
    const HitRect bar = areas.drag[0];
    EXPECT_FLOAT_EQ(bar.maxY - bar.minY, 32.0f);
    EXPECT_FLOAT_EQ(pad("a").min.x, bar.minX + 16.0f);
    EXPECT_FLOAT_EQ(pad("a").min.y, bar.minY + 8.0f);
    const float y = bar.minY + 2.0f; // the buttons are the bar's full height
    click(bar.maxX - 1.0f, y);
    click(bar.maxX - 46.0f - 23.0f, y);
    setWindowState({.maximized = true, .focused = false, .titleBar = false});
    frames();
    click(bar.maxX - 46.0f - 23.0f, y);
    click(bar.maxX - 138.0f + 1.0f, y);
    EXPECT_EQ(m_actions, (std::vector{WindowAction::Close, WindowAction::Maximize, WindowAction::Restore,
                                    WindowAction::Minimize}));
    click(bar.maxX - 138.0f - 2.0f, y); // left of the buttons: the bar's own, nothing happens
    EXPECT_EQ(m_actions.size(), 4u);
}

// Taller content makes the bar taller; `height` sets it; `buttons = false` leaves the buttons out and gives the
// content the room; `padding` moves it; `windowDrag = false` keeps the bar from being a drag area.
TEST_F(TitleBarTest, PropsSizeTheBar) {
    run(R"(root = Column { spacing = 0,
               TitleBar { id = "tall", Pad { id = "t", w = 40, h = 70 } },
               TitleBar { id = "high", height = 60, padding = 8, buttons = false, windowDrag = false,
                          Pad { id = "h", w = 40, h = 20 }, Spacer { width = "fill" },
                          Pad { id = "end", w = 30, h = 20 } } })");
    frames(3);
    const TitleBar* high = m_h.instance<TitleBar>("high");
    ASSERT_NE(high, nullptr);
    EXPECT_EQ(high->height(), 60.0);
    EXPECT_FALSE(high->buttons());
    const ImVec2 t = pad("t").min, h = pad("h").min, end = pad("end").min;
    EXPECT_FLOAT_EQ(h.y - t.y, 70.0f + 20.0f); // the first bar is 70dp high, the second centers 20 in 60
    EXPECT_FLOAT_EQ(h.x, t.x - 16.0f + 8.0f);
    // No buttons: the content ends `padding` before the bar's right end (800 wide, less the window's padding).
    const float barRight = window_drag::areas().drag.at(0).maxX;
    EXPECT_FLOAT_EQ(end.x + 30.0f, barRight - 8.0f);
    EXPECT_EQ(window_drag::areas().drag.size(), 1u); // only the first bar drags
    EXPECT_TRUE(m_actions.empty());
}

// ------------------------------------------------------------------ Lua and the prop

// The window functions ask the host for their actions; windowMaximized() and windowFocused() read the state the host
// set when the frame began.
TEST_F(TitleBarTest, LuaWindowFunctions) {
    run("minimizeWindow(); maximizeWindow(); restoreWindow(); toggleMaximizeWindow(); closeWindow()");
    EXPECT_EQ(m_actions, (std::vector{WindowAction::Minimize, WindowAction::Maximize, WindowAction::Restore,
                                    WindowAction::ToggleMaximize, WindowAction::Close}));
    check("windowMaximized() == false and windowFocused() == true");
    setWindowState({.maximized = true, .focused = false, .titleBar = false});
    check("ui.windowMaximized() == true and ui.windowFocused() == false");
    // A binding that reads it follows it frame by frame.
    run(R"(root = Column { Text { text = function() seen = windowMaximized() and "max" or "normal"; return seen end } })");
    frames();
    check("seen == 'max'");
    setWindowState({});
    frames();
    check("seen == 'normal'");
    EXPECT_EQ(windowActionName(WindowAction::ToggleMaximize), "toggleMaximize");
}

// Fullscreen: setFullscreen(on) and toggleFullscreen() ask the host; windowFullscreen() reads the frame's state.
TEST_F(TitleBarTest, LuaFullscreenFunctions) {
    run("setFullscreen(true); setFullscreen(false); toggleFullscreen(); ui.toggleFullscreen()");
    EXPECT_EQ(m_actions, (std::vector{WindowAction::EnterFullscreen, WindowAction::ExitFullscreen,
                                    WindowAction::ToggleFullscreen, WindowAction::ToggleFullscreen}));
    check("windowFullscreen() == false");
    setWindowState({.fullscreen = true});
    check("ui.windowFullscreen() == true");
    setWindowState({});
    EXPECT_EQ(windowActionName(WindowAction::ToggleFullscreen), "toggleFullscreen");
}

// ApplicationWindow declares `titleBar` (raw, read by the engine before the window opens) and TitleBar its props.
TEST(TitleBarDeclaration, ApplicationWindowTakesTitleBar) {
    TypeRegistry registry;
    registerBuiltinTypes(registry);
    const TypeInfo* app = registry.find("ApplicationWindow");
    ASSERT_NE(app, nullptr);
    EXPECT_TRUE(
        std::ranges::any_of(app->rawProperties(), [](const TypeInfo::RawProperty& p) { return p.name == "titleBar"; }));
    const TypeInfo* bar = registry.find("TitleBar");
    ASSERT_NE(bar, nullptr);
    for (const char* prop : {"height", "buttons", "color", "padding", "spacing", "align", "justify"})
        EXPECT_TRUE(std::ranges::any_of(bar->properties(), [&](const TypeInfo::Property& p) { return p.name == prop; }))
            << prop;
}
