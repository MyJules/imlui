// Back (the key AppBack: Android's Back button or gesture, a keyboard's Browser Back key): one press does the first
// thing that applies (imlui.runtime.back_press): a shortcut on AppBack; else the top-most Dialog or
// ModalNavigationDrawer closes; else an active text field stops, or the top menu or popup closes; else the app's
// onBack handlers, the newest first, until one returns true; else the platform's default (Android: minimize).
// Renders headless frames; the window actions go to a handler the test sets, as the Engine's would.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.ui.window_controls;
import imlui.test.headless_frame;
import imlui.test.last_item_probe;
import imlui.test.render_counter;

using namespace imlui;

namespace {

class BackTest : public ::testing::Test {
protected:
    BackTest() {
        m_h.registerType<test::RenderCounter>("Probe");
        m_h.registerType<test::LastItemProbe>("Last");
        setWindowActionHandler([this](WindowAction a) { m_actions.push_back(a); });
    }
    ~BackTest() override { setWindowActionHandler({}); }
    void SetUp() override { luaui::clearErrors(); }
    void TearDown() override {
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
        luaui::clearErrors();
    }

    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format("assert({0}, [[failed: {0}]])", condition)), "");
    }
    void frames(int n) { m_h.renderFrames("root", n); }
    /// Back pressed and released (seen on two frames), then a frame to settle.
    void back() {
        run(R"(ui.native.injectKey("AppBack", true); ui.native.injectKey("AppBack", false))");
        frames(3);
    }
    void clickLast(const char* probe) {
        const test::LastItemProbe* last = m_h.instance<test::LastItemProbe>(probe);
        ASSERT_NE(last, nullptr) << probe;
        m_h.click("root", last->center().x, last->center().y, 2);
    }
    [[nodiscard]] int renders(const char* name) { return m_h.instance<test::RenderCounter>(name)->renders(); }
    [[nodiscard]] int minimizes() const {
        return static_cast<int>(std::ranges::count(m_actions, WindowAction::Minimize));
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
    std::vector<WindowAction> m_actions;
};

} // namespace

TEST_F(BackTest, ClosesADialogAndNothingElse) {
    run(R"(
        s = state { open = true }
        closed, backs = 0, 0
        onBack(function() backs = backs + 1; return true end)
        root = Column {
            Dialog { title = "Confirm", open = bind(s, "open"), onOpenChanged = function() closed = closed + 1 end,
                     Text { "Really?" } },
        })");
    frames(3);
    back();
    check("s.open == false and closed == 1");
    check("backs == 0"); // the dialog took the press
    back();
    check("backs == 1");
}

TEST_F(BackTest, ClosesTheTopDialogFirst) {
    run(R"(
        s = state { outer = true, inner = false }
        root = Column { Dialog { title = "Outer", open = bind(s, "outer"),
                                 Dialog { title = "Inner", open = bind(s, "inner") } } })");
    frames(3);
    run("s.inner = true");
    frames(3);
    back();
    check("s.inner == false and s.outer == true");
    back();
    check("s.outer == false");
}

TEST_F(BackTest, ClosesAModalNavigationDrawer) {
    for (const char* design : {"material", "fluent"}) {
        run(std::format(R"(
            theme {{ design = "{}" }}
            root = nil; collectgarbage()
            s = state {{ open = true }}
            closed = 0
            root = Column {{ ModalNavigationDrawer {{ open = bind(s, "open"),
                                                    onOpenChanged = function() closed = closed + 1 end,
                                                    Text {{ "Destinations" }} }} }})",
                        design));
        frames(30); // the sheet slides in
        check("s.open == true");
        back();
        EXPECT_EQ(m_h.run("assert(s.open == false and closed == 1)"), "") << design;
    }
}

// A menu over a dialog or a drawer closes first, as with Escape: one press, one surface.
TEST_F(BackTest, ClosesAMenuButNotTheDialogOrDrawerUnderIt) {
    for (const std::string container : {"Dialog { title = 'D', ", "ModalNavigationDrawer { "}) {
        run("root = nil; collectgarbage(); s = state { open = true }; root = Column { " + container +
            R"(open = bind(s, "open"),
                Last { id = "last", Button { "More", menu = Menu { MenuItem { "One" }, Probe { id = "m" } } } } } })");
        frames(30);
        clickLast("last");
        frames(4);
        ASSERT_GE(renders("m"), 2) << container; // the menu is open

        back();
        EXPECT_EQ(m_h.run("assert(s.open == true, 'closed too')"), "") << container;
        const int afterBack = renders("m");
        frames(2);
        EXPECT_EQ(renders("m"), afterBack) << container; // the menu is closed

        back();
        EXPECT_EQ(m_h.run("assert(s.open == false, 'still open')"), "") << container;
    }
}

TEST_F(BackTest, ClosesAMenuOverTheWindow) {
    run(R"(
        backs = 0
        onBack(function() backs = backs + 1; return true end)
        root = Column { Last { id = "last",
                               Button { "More", menu = Menu { MenuItem { "One" }, Probe { id = "m" } } } } })");
    frames(3);
    clickLast("last");
    frames(4);
    ASSERT_GE(renders("m"), 2);
    back();
    const int afterBack = renders("m");
    frames(2);
    EXPECT_EQ(renders("m"), afterBack); // closed
    check("backs == 0");
    back();
    check("backs == 1");
}

// A text field being typed in stops first (its text kept), then the dialog it is in closes.
TEST_F(BackTest, StopsATextFieldBeforeItsDialog) {
    run(R"(
        s = state { open = true, name = "" }
        root = Column { Dialog { title = "Name", open = bind(s, "open"),
                                 Last { id = "last", TextField { text = bind(s, "name") } } } })");
    frames(3);
    clickLast("last");
    frames(2);
    run(R"(ui.native.injectText("Ann"))");
    frames(2);
    ASSERT_TRUE(ImGui::GetIO().WantTextInput);
    back();
    EXPECT_FALSE(ImGui::GetIO().WantTextInput);
    check("s.open == true and s.name == 'Ann'");
    back();
    check("s.open == false");
}

// Nothing open: the onBack handlers, the newest first, until one returns true (anything else passes it on).
TEST_F(BackTest, OnBackHandlersRunNewestFirstUntilOneHandlesIt) {
    run(R"(
        seen = {}
        first = onBack(function() seen[#seen + 1] = "first"; return true end)
        onBack(function() seen[#seen + 1] = "second" end)
        root = Column { Text { "app" } })");
    frames(2);
    back();
    check("table.concat(seen, ',') == 'second,first'");
    run("first(); seen = {}");
    back();
    check("table.concat(seen, ',') == 'second'");
    EXPECT_EQ(minimizes(), 0); // a desktop: nothing by default
}

// Unhandled on Android: the app goes to the background (window:minimize()), as Android's root activity does. A handler
// that returns true keeps it; one that raises is reported and passes it on.
TEST_F(BackTest, UnhandledOnAndroidMinimizes) {
    run(R"(
        ui.platform = "android"
        s = state { page = 2 }
        onBack(function()
            if s.page == 1 then return false end
            s.page = 1
            return true
        end)
        root = Column { Text { "app" } })");
    frames(2);
    back();
    check("s.page == 1");
    EXPECT_EQ(minimizes(), 0);
    back();
    EXPECT_EQ(minimizes(), 1);

    run(R"(onBack(function() error("boom") end))");
    back();
    EXPECT_EQ(minimizes(), 2);
    ASSERT_FALSE(luaui::errors().empty());
    EXPECT_NE(luaui::errors().front().find("boom"), std::string::npos) << luaui::errors().front();
    luaui::clearErrors();
}

// The press is taken on the frame its key goes down: held down, it doesn't repeat.
TEST_F(BackTest, OncePerPress) {
    run(R"(
        backs = 0
        onBack(function() backs = backs + 1; return true end)
        root = Column {})");
    frames(2);
    run(R"(ui.native.injectKey("AppBack", true))");
    frames(30);
    run(R"(ui.native.injectKey("AppBack", false))");
    frames(2);
    check("backs == 1");
}

// A Shortcut of the app's on AppBack (scope "app": the dialog is the top layer) takes the press before anything else:
// the dialog stays, no onBack handler runs, no default.
TEST_F(BackTest, AShortcutOnAppBackTakesItFirst) {
    run(R"(
        ui.platform = "android"
        s = state { open = true, bound = true }
        shortcuts, backs = 0, 0
        onBack(function() backs = backs + 1 end)
        root = Column { Shortcut { "AppBack", scope = "app", enabled = function() return s.bound end,
                                   onActivated = function() shortcuts = shortcuts + 1 end },
                        Dialog { title = "D", open = bind(s, "open") } })");
    frames(3);
    back();
    check("shortcuts == 1 and backs == 0 and s.open == true");
    EXPECT_EQ(minimizes(), 0);
    run("s.bound = false");
    frames(2);
    back();
    check("shortcuts == 1 and s.open == false");
}

// Escape is unchanged: it closes the dialog, and never reaches onBack.
TEST_F(BackTest, EscapeIsNotBack) {
    run(R"(
        backs = 0
        onBack(function() backs = backs + 1; return true end)
        s = state { open = true }
        root = Column { Dialog { title = "D", open = bind(s, "open") } })");
    frames(3);
    run(R"(ui.native.injectKey("Escape", true); ui.native.injectKey("Escape", false))");
    frames(3);
    check("s.open == false");
    run(R"(ui.native.injectKey("Escape", true); ui.native.injectKey("Escape", false))");
    frames(3);
    check("backs == 0");
}

TEST_F(BackTest, OnBackChecksItsArgument) {
    EXPECT_NE(m_h.run("onBack(42)").find("onBack: a function expected, got number"), std::string::npos);
}
