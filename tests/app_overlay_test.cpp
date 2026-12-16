// What imlui's own dialogs over the app are made of (the file picker in a terminal, filedialogs' Lua part): a Dialog
// among ui.__overlays with `__overApp` shows over whatever popup the app has open (imlui.ui.elements.dialog), an
// element with
// `__onKey` takes the keys itself (imlui.ui.key_pane), and the Dialog is a layer of keys of its own, so the app's
// Shortcuts are quiet meanwhile (imlui.ui.shortcuts).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.input.key_chord;
import imlui.lua.errors;
import imlui.theme.theme;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

class AppOverlayTest : public ::testing::TestWithParam<const char*> {
protected:
    ~AppOverlayTest() override {
        setTheme(Theme{});
        applyPendingTheme();
    }

    void SetUp() override {
        run(std::format(R"(theme {{ design = "{}" }})", GetParam()));
        ASSERT_TRUE(applyPendingTheme());
        // `over` as the picker does it. `keys`: what its list was given, `log`: what the app was told.
        run(R"(
            keys, log = "", ""
            o = state { open = false, inner = false }
            local pane = Column { id = "pane", width = 200, onClicked = function() end,
                                  __onKey = function(_, key) keys = keys .. key .. " " end,
                                  ListItem { "One", selected = true }, ListItem { "Two" } }
            over = Dialog { __overApp = true, title = "Over", open = bind(o, "open"), pane,
                            Shortcut { "F8", onActivated = function() keys = keys .. "F8 " end },
                            Button { "Inner", id = "openInner", onClicked = function() o.inner = true end },
                            Dialog { title = "Inner", open = bind(o, "inner"), Text { id = "innerText", "Really?" } } }
            table.insert(ui.__overlays, over)
            function showOver() o.open = true; pane:focus() end
            function shown(id) return ui.rectOf(id) ~= nil end)");
    }
    void TearDown() override { EXPECT_TRUE(luaui::errors().empty()); }

    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format("assert({}, 'keys: ' .. keys .. ' log: ' .. log)", condition)), "");
    }
    void frames(int n = 4) { m_h.renderFrames("root", n); }
    void press(std::string_view key) {
        run(std::format(R"(ui.native.injectKey("{0}", true); ui.native.injectKey("{0}", false))", key));
        frames();
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true, .overlays = true}};
};

} // namespace

TEST_P(AppOverlayTest, ShowsOverTheAppsDialogAndGivesTheFocusBack) {
    run(R"(
        s = state { a = true, b = false }
        root = Column {
            Dialog { title = "App", open = bind(s, "a"), onOpenChanged = function() log = log .. "closed " end,
                     Button { "First" },
                     Button { "Pick", id = "pick", onClicked = function() log = log .. "pick "; showOver() end } },
            Dialog { title = "Sibling", open = bind(s, "b"), Text { id = "sibling", "Later" } } })");
    frames(30);
    run("pick:focus()");
    frames();
    press("Enter");
    frames(30);
    check("log == 'pick ' and shown('pick') and shown('pane')"); // both: the app's stays where it was
    press("Down");
    check("keys == 'Down '");

    // The app opens another of its own meanwhile: it waits, as siblings do.
    run("s.b = true");
    frames();
    check("shown('pane') and not shown('sibling')");
    run("s.b = false");

    // A dialog and Escape inside it: the top one each time.
    run("openInner:focus()");
    frames();
    press("Enter");
    frames(30);
    check("shown('innerText')");
    press("Escape");
    frames(30);
    check("not shown('innerText') and shown('pane') and o.open");
    press("Escape");
    frames(30);
    check("not o.open and s.a and not shown('pane') and shown('pick') and log == 'pick '");

    // The focus is back on the button.
    press("Enter");
    frames(30);
    check("log == 'pick pick ' and shown('pane')");

    // Closed from Lua.
    run("o.open = false");
    frames(30);
    check("s.a and not shown('pane') and shown('pick')");
    press("Enter");
    check("log == 'pick pick pick '");
}

TEST_P(AppOverlayTest, StaysWhenTheAppsDialogGoes) {
    run(R"(
        s = state { a = true }
        root = Column { Button { "Under", id = "under" },
                        Dialog { title = "App", open = bind(s, "a"), Text { id = "mine", "App" } } })");
    frames(30);
    run("showOver()");
    frames(30);
    check("shown('mine') and shown('pane')");
    run("s.a = false");
    frames(30);
    check("not shown('mine') and shown('pane') and o.open");
    press("Up"); // it still has the focus
    check("keys == 'Up '");
    press("Escape");
    frames(30);
    check("not o.open and not shown('pane')");
}

TEST_P(AppOverlayTest, ShowsOverASheetAndADrawer) {
    for (const std::string_view surface : {"BottomSheet", "ModalNavigationDrawer"}) {
        run(std::format(R"(
            root = nil; collectgarbage(); keys, s = "", state {{ a = true }}
            root = Column {{ {} {{ open = bind(s, "a"), Button {{ "App", id = "mine" }} }} }})",
                        surface));
        frames(60);
        run("showOver()");
        frames(30);
        press("Down");
        check("keys == 'Down '");
        press("Escape");
        frames(30);
        check("not o.open and s.a");
    }
}

TEST_P(AppOverlayTest, AKeyPaneIsOneTabStopThatTakesItsKeys) {
    run(R"(
        clicks = 0
        root = Column {
            Button { "Before", id = "before" },
            Column { id = "list", width = 200, onClicked = function() clicks = clicks + 1 end,
                     __onKey = function(_, key) keys = keys .. key .. " " end,
                     ListItem { "One", onClicked = function() log = log .. "one " end },
                     ListItem { "Two", id = "two", selected = true, onClicked = function() log = log .. "two " end } },
            Button { "After", onClicked = function() log = log .. "after " end } })");
    frames();
    run("before:focus()");
    frames();
    press("Tab");
    for (const std::string_view key : {"Down", "PageDown", "End", "Home", "Enter", "Space", "Backspace", "Left"})
        press(key);
    run("ui.native.injectText('a b\u{436}')"); // a space is the key
    frames();
    check("keys == 'Down PageDown End Home Enter Space Backspace Left a b \u{436} ' and clicks == 0 and log == ''");
    press("Tab"); // past its rows
    press("Enter");
    check("log == 'after ' and clicks == 0");
    // Its rows take the mouse as ever.
    run("r = ui.rectOf('two'); ui.native.injectMouse(r.x + 5, r.y + 5)");
    frames(2);
    run("ui.native.injectMouse(r.x + 5, r.y + 5, true)");
    frames(2);
    run("ui.native.injectMouse(r.x + 5, r.y + 5, false)");
    frames(2);
    check("log == 'after two '");
    // A key that comes with the focus is its own too, and doesn't move the focus on.
    run("before:focus()");
    frames();
    run("keys = ''; list:focus()");
    frames(1);
    press("End");
    press("Home");
    check("keys == 'End Home '");
}

// Its Dialog is the top layer of keys: the app's Shortcuts are quiet under it, those of scope "app" aside, and its own
// F8 wins over the app's.
TEST_P(AppOverlayTest, TheAppsShortcutsAreQuietUnderIt) {
    run(R"(
        local function heard(key) return function() log = log .. key .. " " end end
        local children = { Text { "App" } }
        for _, key in ipairs { "Q", "Escape", "Enter", "F5", "AppBack" } do
            children[#children + 1] = Shortcut { key, onActivated = heard(key) }
        end
        children[#children + 1] = Shortcut { "Ctrl+Q", scope = "app", onActivated = heard("Ctrl+Q") }
        children[#children + 1] = Shortcut { "F8", scope = "app", onActivated = heard("F8") }
        root = Column(children))");
    frames();
    const auto all = [&] {
        for (const std::string_view key : {"Q", "Enter", "F5", "F8"})
            press(key);
        run("ui.native.injectKey('Q', true, true); ui.native.injectKey('Q', false, true)");
        frames(2);
        run("ui.native.injectKey('A', true); ui.native.injectKey('A', false)"); // lets go of Ctrl
        frames(2);
    };
    all();
    press("Escape");
    press("AppBack");
    check("log == 'Q Enter F5 F8 Ctrl+Q Escape AppBack '");
    run("log = ''; showOver()");
    frames(30);
    all();
    check("log == 'Ctrl+Q ' and keys:find('F8') ~= nil");
    press("AppBack"); // closes it, as Escape would
    frames(30);
    check("log == 'Ctrl+Q ' and not o.open");
}

INSTANTIATE_TEST_SUITE_P(Designs, AppOverlayTest, ::testing::Values("material", "fluent"),
                         [](const auto& test) { return std::string{test.param}; });

TEST(KeyChordTest, TypesCharacter) {
    EXPECT_TRUE(typesCharacter(ImGuiKey_A));
    EXPECT_TRUE(typesCharacter(ImGuiMod_Shift | ImGuiKey_A));
    EXPECT_TRUE(typesCharacter(ImGuiMod_Shift | ImGuiKey_Slash));
    EXPECT_TRUE(typesCharacter(ImGuiKey_Space));
    EXPECT_TRUE(typesCharacter(ImGuiKey_0));
    EXPECT_TRUE(typesCharacter(ImGuiKey_Keypad7));
    EXPECT_TRUE(typesCharacter(ImGuiKey_KeypadAdd));
    EXPECT_FALSE(typesCharacter(ImGuiMod_Ctrl | ImGuiKey_A));
    EXPECT_FALSE(typesCharacter(ImGuiMod_Alt | ImGuiKey_A));
    EXPECT_FALSE(typesCharacter(ImGuiKey_PageDown));
    EXPECT_FALSE(typesCharacter(ImGuiMod_Shift | ImGuiKey_DownArrow));
    EXPECT_FALSE(typesCharacter(ImGuiKey_Escape));
    EXPECT_FALSE(typesCharacter(ImGuiKey_KeypadEnter));
    EXPECT_FALSE(typesCharacter(ImGuiKey_F1));
    EXPECT_FALSE(typesCharacter(ImGuiKey_AppBack));
}
