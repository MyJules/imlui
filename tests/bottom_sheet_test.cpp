// BottomSheet: the modal bottom sheet, under both designs, through the headless frame harness (800 x 600 at scale 1).
// It slides up as tall as its content and at most maxWidth wide (centered), and closes on a scrim click, Escape, Back,
// a finger dragging it down (native.injectTouch) or the mouse dragging its handle; a short drag puts it back. Its
// content keeps above the safe area's bottom and the on-screen keyboard, and scrolls when taller than the window
// allows. A function binding owns `open` as on a ModalNavigationDrawer. The keyboard focus is in its content while it
// is open, a modal drawer's likewise.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.diag.cache_registry;
import imlui.lua.errors;
import imlui.skin;
import imlui.theme.theme;
import imlui.input.pointer_input;
import imlui.runtime.touch_scroll;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

class BottomSheetTest : public ::testing::TestWithParam<const char*> {
protected:
    void SetUp() override {
        pointer::reset();
        touch::reset();
        luaui::clearErrors();
        run(std::format(R"(theme {{ design = "{}" }})", GetParam()));
        ASSERT_TRUE(applyPendingTheme());
        ASSERT_EQ(skin().name(), GetParam());
    }
    void TearDown() override {
        run("ui.native.injectSafeArea(nil); ui.native.injectKeyboard(nil)");
        pointer::reset();
        touch::reset();
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
        luaui::clearErrors();
        setTheme(Theme{});
        applyPendingTheme();
    }

    void run(const std::string& code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(const std::string& condition) {
        EXPECT_EQ(m_h.run("assert(" + condition + ", 'failed: ' .. [[" + condition + "]])"), "");
    }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    /// A number the Lua expression gives.
    [[nodiscard]] float number(const std::string& expr) {
        // The value comes back as the message of an error the chunk raises (the script's globals are its own).
        const std::string text = m_h.run("error(string.format('%.3f', " + expr + "), 0)");
        float v = std::numeric_limits<float>::quiet_NaN();
        const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), v);
        EXPECT_TRUE(ec == std::errc{} && end == text.data() + text.size()) << expr << ": " << text;
        return v;
    }
    void touchAt(std::string_view phase, float x, float y) {
        run(std::format("native.injectTouch(1, '{}', {}, {})", phase, x, y));
    }
    /// Finger 1 down at (x, y), moved by dy a frame for `steps` frames, lifted.
    void drag(float x, float y, float dy, int steps) {
        touchAt("down", x, y);
        frames(2);
        for (int i = 1; i <= steps; ++i) {
            touchAt("move", x, y + dy * static_cast<float>(i));
            frames();
        }
        touchAt("up", x, y + dy * static_cast<float>(steps));
        frames();
    }
    void key(std::string_view name) {
        run(std::format(R"(ui.native.injectKey("{0}", true); ui.native.injectKey("{0}", false))", name));
        frames(3);
    }
    /// A sheet bound to s.open with a 200dp Box in it; closed counts onOpenChanged.
    void scene(std::string_view props = "", std::string_view content = "Spacer { id = 'item', height = 200 }") {
        run(std::format(R"(
            s = state {{ open = false }}
            closed = 0
            root = Column {{
                Spacer {{ id = "page", height = 50 }},
                BottomSheet {{ id = "sheet", open = bind(s, "open"), onOpenChanged = function() closed = closed + 1 end,
                              {} {} }},
            }})",
                        props, content));
        frames(2);
    }
    void open() {
        run("s.open = true");
        frames(60);
    }

    /// Keys alone, in a sheet of `type`: what TheKeyboardReachesItsControls says.
    void reachedByTheKeyboard(const std::string& type) {
        run(std::format(R"(
            s, hits = state {{ open = false }}, ""
            local function hit(name) return Button {{ name, onClicked = function() hits = hits .. name end }} end
            root = Column {{
                hit "x",
                Button {{ "Open", onClicked = function() s.open = true end }},
                hit "y",
                {0} {{ id = "{0}1", open = bind(s, "open"), hit "a", hit "b", hit "c", Spacer {{ height = 60 }} }},
            }})",
                        type));
        frames(2);
        key("Tab");
        key("Tab");
        key("Enter");
        check("s.open == true");
        frames(60);
        const auto expectHit = [&](const std::string& name) {
            run("hits = ''");
            key("Enter");
            check("hits == '" + name + "'");
        };
        expectHit("a");
        key("Tab");
        expectHit("b");
        key("DownArrow");
        expectHit("c");
        key("Tab"); // round: not the scrim, the handle or the page
        expectHit("a");
        run(R"(native.injectKey("Tab", true, false, true); native.injectKey("Tab", false))");
        frames(3);
        expectHit("c");
        key("UpArrow");
        key("UpArrow");
        key("UpArrow"); // the first one is the end
        expectHit("a");
        // A click on nothing, then on the handle's strip (the drawer's has none).
        const std::string sheet = "ui.rectOf('" + type + "1')";
        m_h.click("root", number(sheet + ".x + 100"), number(sheet + ".y + " + sheet + ".height - 8"), 3);
        key("Tab");
        key("Space");
        check("s.open == true and #hits == 2");
        m_h.click("root", number(sheet + ".x + 100"), number(sheet + ".y") - (type == "BottomSheet" ? 20.0f : -4.0f),
                  3);
        key("Tab");
        key("Space");
        check("s.open == true and #hits == 3");
        // Back on the button that opened it, while it still slides out.
        key("Escape");
        check("s.open == false and " + sheet + " ~= nil");
        key("Enter");
        check("s.open == true and #hits == 3");
        frames(60);
        expectHit("a");
        key("Escape");
        frames(60);
        key("Enter");
        check("s.open == true");
        key("Escape");
        frames(60);
        key("Tab");
        expectHit("y");
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

// Closed, it shows nothing; open, it slides up from the bottom edge, as tall as its content (its 48dp handle strip, the
// 200dp box and 16dp of padding below it), 640dp wide and centered in the 800 px window.
TEST_P(BottomSheetTest, OpensAsTallAsItsContentAndCentered) {
    scene();
    check("ui.rectOf('sheet') == nil");
    run("s.open = true");
    frames(2);
    const float early = number("ui.rectOf('sheet').y");
    frames(60);
    const float top = number("ui.rectOf('sheet').y");
    EXPECT_GT(early, top); // it slid up
    // The content region: from 48 - 16 below the sheet's top, 200 + 2 * 16 tall, ending at the window's bottom.
    EXPECT_NEAR(number("ui.rectOf('sheet').y + ui.rectOf('sheet').height"), 600.0f, 1.0f);
    EXPECT_NEAR(number("ui.rectOf('sheet').height"), 232.0f, 1.0f);
    EXPECT_NEAR(number("ui.rectOf('sheet').x"), 80.0f, 1.0f);
    EXPECT_NEAR(number("ui.rectOf('sheet').width"), 640.0f, 1.0f);
    EXPECT_NEAR(number("ui.rectOf('item').y - ui.rectOf('sheet').y"), 16.0f, 1.0f);
    check("closed == 0 and s.open == true");
    // Closed by the script: it slides out, without onOpenChanged.
    run("s.open = false");
    frames(60);
    check("ui.rectOf('sheet') == nil and closed == 0");
}

// A window no wider than maxWidth has it edge to edge.
TEST_P(BottomSheetTest, NarrowWindowEdgeToEdge) {
    scene("maxWidth = 900,");
    open();
    EXPECT_NEAR(number("ui.rectOf('sheet').x"), 0.0f, 0.5f);
    EXPECT_NEAR(number("ui.rectOf('sheet').width"), 800.0f, 0.5f);
}

// A click on the scrim (above the sheet, or beside it) closes it.
TEST_P(BottomSheetTest, ScrimClickCloses) {
    scene();
    open();
    m_h.click("root", 400.0f, 100.0f, 3);
    check("s.open == false and closed == 1");
    frames(60);
    check("ui.rectOf('sheet') == nil");
    open();
    m_h.click("root", 40.0f, 500.0f, 3); // beside it
    check("s.open == false and closed == 2");
    // A click on the sheet doesn't.
    open();
    m_h.click("root", 400.0f, 500.0f, 3);
    check("s.open == true and closed == 2");
}

// Escape and Back close it.
TEST_P(BottomSheetTest, EscapeAndBackClose) {
    scene();
    open();
    key("Escape");
    check("s.open == false and closed == 1");
    open();
    key("AppBack");
    check("s.open == false and closed == 2");
}

// A finger dragging it down past half its height closes it; a short drag lets it go back up.
TEST_P(BottomSheetTest, TouchDragDownCloses) {
    scene();
    open();
    const float top = number("ui.rectOf('sheet').y");
    // On the content (at its top): 6 moves of 10 down, the first one taking the slop.
    drag(400.0f, 450.0f, 10.0f, 6);
    frames(2);
    check("s.open == true and closed == 0");
    frames(60);
    EXPECT_NEAR(number("ui.rectOf('sheet').y"), top, 0.5f);
    // Halfway down the sheet's height and more: it closes.
    drag(400.0f, 380.0f, 15.0f, 12);
    check("s.open == false and closed == 1");
    frames(60);
    check("ui.rectOf('sheet') == nil");
}

// While the finger holds it, the sheet follows it down.
TEST_P(BottomSheetTest, TouchDragFollowsTheFinger) {
    scene();
    open();
    const float top = number("ui.rectOf('sheet').y");
    touchAt("down", 400.0f, 400.0f);
    frames(2);
    for (int i = 1; i <= 6; ++i) {
        touchAt("move", 400.0f, 400.0f + 10.0f * static_cast<float>(i));
        frames();
    }
    EXPECT_NEAR(number("ui.rectOf('sheet').y"), top + 50.0f, 1.5f); // the first 10 took the slop
    touchAt("up", 400.0f, 460.0f);
    frames(60);
    EXPECT_NEAR(number("ui.rectOf('sheet').y"), top, 0.5f);
    check("s.open == true");
}

// The mouse drags it by the handle strip; a drag on the content doesn't move it.
TEST_P(BottomSheetTest, MouseDragsTheHandle) {
    scene();
    open();
    // The content region starts 48 - 16 below the sheet's top; the handle strip is the sheet's top 48dp (the content
    // region covers its lower 16).
    const float top = number("ui.rectOf('sheet').y");
    const float handleY = top - 32.0f + 20.0f;
    run(std::format("native.injectMouse(400, {})", handleY));
    frames();
    run(std::format("native.injectMouse(400, {}, true)", handleY));
    frames();
    for (int i = 1; i <= 15; ++i) {
        run(std::format("native.injectMouse(400, {})", handleY + 10.0f * static_cast<float>(i)));
        frames();
    }
    EXPECT_NEAR(number("ui.rectOf('sheet').y"), top + 150.0f, 1.5f);
    run(std::format("native.injectMouse(400, {}, false)", handleY + 150.0f));
    frames(3);
    check("s.open == false and closed == 1");
}

// Its content keeps above the safe area's bottom (the sheet reaches under it) and above the on-screen keyboard.
TEST_P(BottomSheetTest, KeepsAboveTheNavigationBarAndTheKeyboard) {
    scene();
    run("ui.native.injectSafeArea(24, 0, 40, 0)");
    open();
    EXPECT_NEAR(number("ui.rectOf('sheet').y + ui.rectOf('sheet').height"), 560.0f, 1.0f);
    EXPECT_NEAR(number("ui.rectOf('sheet').height"), 232.0f, 1.0f);
    run("ui.native.injectKeyboard(200)");
    frames(10);
    EXPECT_NEAR(number("ui.rectOf('sheet').y + ui.rectOf('sheet').height"), 400.0f, 1.0f);
    EXPECT_NEAR(number("ui.rectOf('sheet').height"), 232.0f, 1.0f);
    // A keyboard so high the sheet would pass its top limit (72dp below the safe area's top): the content shrinks.
    run("ui.native.injectKeyboard(300)");
    frames(10);
    EXPECT_NEAR(number("ui.rectOf('sheet').y + ui.rectOf('sheet').height"), 300.0f, 1.0f);
    EXPECT_NEAR(number("ui.rectOf('sheet').y"), 24.0f + 72.0f + 32.0f, 1.0f);
}

// Content taller than the window allows: the sheet stops 72dp below the safe area's top and its content scrolls (the
// wheel, and a finger dragging it up).
TEST_P(BottomSheetTest, TallContentScrolls) {
    scene("", "Spacer { id = 'item', height = 2000 }");
    open();
    // From 72 + 48 - 16 down to the bottom.
    EXPECT_NEAR(number("ui.rectOf('sheet').y"), 104.0f, 1.0f);
    const float item = number("ui.rectOf('item').y");
    touchAt("down", 400.0f, 500.0f);
    frames(2);
    for (int i = 1; i <= 10; ++i) {
        touchAt("move", 400.0f, 500.0f - 20.0f * static_cast<float>(i));
        frames();
    }
    touchAt("up", 400.0f, 300.0f);
    frames(3);
    EXPECT_LT(number("ui.rectOf('item').y"), item - 150.0f);
    check("s.open == true");
    // Scrolled down, a drag down scrolls back first, then pulls the sheet.
    drag(400.0f, 300.0f, 10.0f, 8);
    check("s.open == true");
}

// A function binding owns `open`: a close hides the sheet until it has returned false and then true again.
TEST_P(BottomSheetTest, FunctionBinding) {
    run(R"(
        s = state { open = true }
        closed = 0
        root = Column { BottomSheet { id = "sheet", open = function() return s.open end,
                                      onOpenChanged = function() closed = closed + 1 end,
                                      Spacer { height = 100 } } })");
    frames(60);
    check("ui.rectOf('sheet') ~= nil");
    key("Escape");
    frames(60);
    check("ui.rectOf('sheet') == nil and closed == 1 and s.open == true");
    run("s.open = false");
    frames(2);
    run("s.open = true");
    frames(60);
    check("ui.rectOf('sheet') ~= nil");
}

// Opened again while it slides out, the sheet (and a modal drawer alike) has the focus again: Escape closes it.
TEST_P(BottomSheetTest, OpenedAgainOnItsWayOutItTakesTheFocus) {
    for (const std::string type : {"BottomSheet", "ModalNavigationDrawer"}) {
        SCOPED_TRACE(type);
        const std::string shown = "ui.rectOf('" + type + "1') ~= nil";
        run(std::format(R"(
            s, other = state {{ open = true }}, state {{ open = false }}
            closed = 0
            root = Column {{
                {0} {{ id = "{0}1", open = bind(s, "open"), onOpenChanged = function() closed = closed + 1 end,
                      Spacer {{ height = 200 }} }},
                Window {{ title = "Other", open = bind(other, "open"), x = 600, y = 20, width = 150,
                          height = 100, Spacer {{ height = 20 }} }},
            }})",
                        type));
        frames(60);
        run("s.open = false");
        frames(2);
        run("other.open = true"); // takes the focus as it appears
        frames(2);
        check(shown); // still on its way out
        run("s.open = true");
        frames(60);
        key("Escape");
        check("s.open == false and closed == 1");
        frames(60);
    }
}

// Opened with a key, the sheet (and a modal drawer alike) has the focus on its first control: Tab, Shift+Tab and the
// arrows go through its controls alone, also after a click on an empty part of it. Closed, it gives the focus back to
// the control that opened it, at once.
TEST_P(BottomSheetTest, TheKeyboardReachesItsControls) { reachedByTheKeyboard("BottomSheet"); }
TEST_P(BottomSheetTest, TheKeyboardReachesAModalDrawersControls) { reachedByTheKeyboard("ModalNavigationDrawer"); }

// Opened from a Window, it gives the focus back to that one, which stays under it while it slides out.
TEST_P(BottomSheetTest, GivesTheFocusBackToAWindow) {
    run(R"(
        s = state { open = false }
        root = Column {
            Window { title = "Tools", x = 100, y = 100, width = 300, height = 200,
                     Button { "Open", id = "open", onClicked = function() s.open = true end } },
            BottomSheet { id = "sheet", open = bind(s, "open"), Spacer { height = 400 } },
        })");
    frames(3);
    m_h.click("root", number("ui.rectOf('open').x + 10"), number("ui.rectOf('open').y + 10"), 3);
    check("s.open == true");
    frames(60);
    const auto windows = [] {
        std::string order;
        for (const ImGuiWindow* w : ImGui::GetCurrentContext()->Windows) {
            const std::string_view name = w->Name;
            if (w->ParentWindow == nullptr && name.contains("Tools")) order += "window ";
            if (w->ParentWindow == nullptr && name.contains("bottomSheet")) order += "sheet ";
        }
        return order;
    };
    EXPECT_EQ(windows(), "window sheet ");
    key("Escape");
    check("s.open == false and ui.rectOf('sheet') ~= nil");
    EXPECT_EQ(windows(), "window sheet ");
    key("Tab"); // a click hid the focus: shown again
    key("Enter");
    check("s.open == true");
}

// Content without a control scrolls with the arrows.
TEST_P(BottomSheetTest, TheArrowsScrollContentWithoutControls) {
    scene("", "Spacer { id = 'item', height = 2000 }");
    open();
    const float item = number("ui.rectOf('item').y");
    run(R"(native.injectKey("DownArrow", true))");
    frames(60);
    run(R"(native.injectKey("DownArrow", false))");
    EXPECT_LT(number("ui.rectOf('item').y"), item - 20.0f);
}

// An error in its content leaves nothing behind, however many frames it raises it on.
TEST_P(BottomSheetTest, AnErrorInItsContentLeavesNoOpenSheet) {
    class Thrower final : public Element {
    public:
        static void declare(TypeBuilder<Thrower>&) {}
        void render(Frame&) override { throw std::runtime_error("sheet content exploded"); }
    };
    m_h.registerType<Thrower>("Thrower");
    scene("", "Thrower {}");
    run("s.open = true");
    frames(40);
    EXPECT_FALSE(luaui::errors().empty());
    luaui::clearErrors();
    const auto stores = diag::cacheSnapshot();
    const auto open = std::ranges::find(stores, "bottomSheet.open", &diag::CacheInfo::name);
    ASSERT_NE(open, stores.end());
    EXPECT_LE(open->size.entries, 1u); // the last frame's, dropped by the next sheet
}

INSTANTIATE_TEST_SUITE_P(Designs, BottomSheetTest, ::testing::Values("material", "fluent"),
                         [](const ::testing::TestParamInfo<const char*>& info) { return std::string{info.param}; });
