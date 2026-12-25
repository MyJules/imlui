// The Shortcut element (imlui.ui.elements.shortcut, imlui.ui.shortcuts): active only while it renders, in the layer of
// keys it renders in (the window's content, a Dialog, a ModalNavigationDrawer, a menu over them); only the top layer's
// fire, plus those with scope = "app"; one press runs one Shortcut (the top layer's first, then the one nearer the
// focus, then the first in tree order); a hint-only one takes no key. And ui.shortcuts(), which reads the last frame.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.runtime.frame_request;
import imlui.test.headless_frame;
import imlui.test.last_item_probe;
import imlui.test.render_counter;

using namespace imlui;

namespace {

class ShortcutElementTest : public ::testing::Test {
protected:
    ShortcutElementTest() {
        m_h.registerType<test::RenderCounter>("Probe");
        m_h.registerType<test::LastItemProbe>("Last");
    }
    void SetUp() override { luaui::clearErrors(); }
    void TearDown() override {
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
        luaui::clearErrors();
    }

    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(std::string_view condition) {
        // On a failure, what fired (`seen`, when the test keeps it).
        EXPECT_EQ(m_h.run(std::format("assert({0}, [[failed: {0}]] .. (type(seen) == 'table' and ', seen: ' .. "
                                      "table.concat(seen, ',') or ''))",
                                      condition)),
                  "");
    }
    void frames(int n) { m_h.renderFrames("root", n); }
    /// A frame with `keys` going down on it, then one with them up, then one to settle.
    void press(std::initializer_list<ImGuiKey> keys) {
        ImGuiIO& io = ImGui::GetIO();
        for (const ImGuiKey k : keys)
            io.AddKeyEvent(k, true);
        frames(1);
        for (const ImGuiKey k : keys)
            io.AddKeyEvent(k, false);
        frames(2);
    }
    void clickLast(const char* probe) {
        const test::LastItemProbe* last = m_h.instance<test::LastItemProbe>(probe);
        ASSERT_NE(last, nullptr) << probe;
        m_h.click("root", last->center().x, last->center().y, 2);
    }
    [[nodiscard]] int renders(const char* name) { return m_h.instance<test::RenderCounter>(name)->renders(); }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

TEST_F(ShortcutElementTest, FiresOncePerPressWithItself) {
    run(R"(
        n, saves, who = 0, 0, nil
        root = Column {
            Shortcut { "F5", id = "reloader", onActivated = function(self) n = n + 1; who = self end },
            Shortcut { keys = { "Ctrl+S", "Ctrl+Shift+S" }, onActivated = function() saves = saves + 1 end },
            Text { "app" },
        })");
    frames(2);
    press({ImGuiKey_F5});
    check("n == 1 and who == reloader");
    // Held down: one press, no repeats.
    ImGui::GetIO().AddKeyEvent(ImGuiKey_F5, true);
    frames(30);
    ImGui::GetIO().AddKeyEvent(ImGuiKey_F5, false);
    frames(1);
    check("n == 2");
    // Every chord of the list; the modifiers must match exactly.
    press({ImGuiMod_Ctrl, ImGuiKey_S});
    press({ImGuiMod_Ctrl, ImGuiMod_Shift, ImGuiKey_S});
    press({ImGuiKey_S});
    press({ImGuiMod_Ctrl, ImGuiMod_Alt, ImGuiKey_S});
    check("saves == 2");
}

TEST_F(ShortcutElementTest, AChordItCantReadIsReportedByName) {
    run(R"(root = Column { Shortcut { keys = { "Ctrl+Nope", "F6" }, onActivated = function() hit = true end } })");
    frames(2);
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors().front().find("Shortcut.keys: 'Ctrl+Nope': unknown key 'Nope'"), std::string::npos)
        << luaui::errors().front();
    luaui::clearErrors();
    press({ImGuiKey_F6}); // the others still work
    check("hit == true");
}

// Nested dialogs: only the top one's Shortcuts fire; closing it gives the keys back to the one below.
TEST_F(ShortcutElementTest, OnlyTheTopLayerFires) {
    run(R"(
        s = state { outer = true, inner = true }
        seen = {}
        local function on(name) return function() seen[#seen + 1] = name end end
        root = Column {
            Shortcut { "F5", onActivated = on("window") },
            Dialog { title = "Outer", open = bind(s, "outer"),
                Shortcut { "F5", onActivated = on("outer") },
                Dialog { title = "Inner", open = bind(s, "inner"), Shortcut { "F5", onActivated = on("inner") } },
            },
        })");
    frames(4);
    press({ImGuiKey_F5});
    check("table.concat(seen, ',') == 'inner'");
    run("s.inner = false");
    frames(3);
    press({ImGuiKey_F5});
    check("table.concat(seen, ',') == 'inner,outer'");
    run("s.outer = false");
    frames(3);
    press({ImGuiKey_F5});
    check("table.concat(seen, ',') == 'inner,outer,window'");
}

// A ModalNavigationDrawer and a BottomSheet are layers too (top-level windows, not ImGui popups), in both designs.
TEST_F(ShortcutElementTest, ASheetOrDrawerIsALayer) {
    for (const char* surface : {"ModalNavigationDrawer", "BottomSheet"}) {
        for (const char* design : {"material", "fluent"}) {
            run(std::format(R"(
                theme {{ design = "{}" }}
                root = nil; collectgarbage()
                s = state {{ open = true }}
                seen = {{}}
                root = Column {{
                    Shortcut {{ "F5", onActivated = function() seen[#seen + 1] = "window" end }},
                    {} {{ open = bind(s, "open"),
                         Shortcut {{ "F5", onActivated = function() seen[#seen + 1] = "surface" end }},
                         Text {{ "inside" }} }},
                }})",
                            design, surface));
            frames(30); // it slides in
            press({ImGuiKey_F5});
            EXPECT_EQ(m_h.run("assert(table.concat(seen, ',') == 'surface', table.concat(seen, ','))"), "")
                << surface << " " << design;
            run("s.open = false");
            frames(30);
            press({ImGuiKey_F5});
            EXPECT_EQ(m_h.run("assert(table.concat(seen, ',') == 'surface,window', table.concat(seen, ','))"), "")
                << surface << " " << design;
        }
    }
    run(R"(theme { design = "material" })");
    frames(1);
}

// What doesn't render isn't active: a closed dialog, a hidden part, a component an If took out, a culled row.
TEST_F(ShortcutElementTest, OnlyWhileItRenders) {
    run(R"(
        s = state { open = false, shown = false, panel = false }
        seen = {}
        local function on(name) return function() seen[#seen + 1] = name end end
        Panel = component(function() return Column { Shortcut { "F8", onActivated = on("panel") } } end)
        root = Column {
            Dialog { title = "D", open = bind(s, "open"), Shortcut { "F6", onActivated = on("dialog") } },
            Column { visible = function() return s.shown end, Shortcut { "F7", onActivated = on("hidden") } },
            If { condition = function() return s.panel end, Panel {} },
            ScrollView { height = 100, Column {
                Rectangle { height = 3000 },
                Column { Shortcut { "F9", onActivated = on("culled") }, Text { "far below" } },
            } },
        })");
    frames(10);
    press({ImGuiKey_F6});
    press({ImGuiKey_F7});
    press({ImGuiKey_F8});
    press({ImGuiKey_F9});
    check("#seen == 0");
    run("s.shown = true; s.panel = true");
    frames(3);
    press({ImGuiKey_F7});
    press({ImGuiKey_F8});
    check("table.concat(seen, ',') == 'hidden,panel'");
    run("s.panel = false");
    frames(3);
    press({ImGuiKey_F8});
    check("table.concat(seen, ',') == 'hidden,panel'");
}

TEST_F(ShortcutElementTest, ARowOutOfViewIsActiveWithoutCulling) {
    run(R"(
        n = 0
        root = Column { ScrollView { height = 100, Column { cull = false,
            Rectangle { height = 3000 },
            Column { Shortcut { "F9", onActivated = function() n = n + 1 end }, Text { "far below" } },
        } } })");
    frames(10);
    press({ImGuiKey_F9});
    check("n == 1");
}

// A disabled Shortcut doesn't take its key: another on the same chord does.
TEST_F(ShortcutElementTest, ADisabledOneLeavesItsKey) {
    run(R"(
        s = state { first = false, panel = true }
        seen = {}
        root = Column {
            Shortcut { "F5", enabled = function() return s.first end,
                       onActivated = function() seen[#seen + 1] = "first" end },
            Column { enabled = function() return s.panel end,
                     Shortcut { "F5", onActivated = function() seen[#seen + 1] = "second" end } },
        })");
    frames(2);
    press({ImGuiKey_F5});
    check("table.concat(seen, ',') == 'second'");
    run("s.first = true");
    frames(2);
    press({ImGuiKey_F5});
    check("table.concat(seen, ',') == 'second,first'"); // one press, one Shortcut: the first in tree order
    run("s.first = false; s.panel = false"); // its container's enabled counts too
    frames(2);
    press({ImGuiKey_F5});
    check("table.concat(seen, ',') == 'second,first'");
}

// Two on one chord in the top layer: the one inside the container that holds the focus wins, else the first.
TEST_F(ShortcutElementTest, TheOneNearerTheFocusWins) {
    run(R"(
        seen = {}
        root = Column {
            Column { Shortcut { "F5", onActivated = function() seen[#seen + 1] = "a" end }, Button { "A", id = "a" } },
            Column { Shortcut { "F5", onActivated = function() seen[#seen + 1] = "b" end }, Button { "B", id = "b" } },
        })");
    frames(2);
    press({ImGuiKey_F5});
    check("table.concat(seen, ',') == 'a'"); // no focus: tree order
    run("b:focus()");
    frames(3);
    press({ImGuiKey_F5});
    check("table.concat(seen, ',') == 'a,b'");
    run("a:focus()");
    frames(3);
    press({ImGuiKey_F5});
    check("table.concat(seen, ',') == 'a,b,a'");
}

// scope = "app" fires under a dialog; the dialog's own on the same chord comes first.
TEST_F(ShortcutElementTest, AppScopeFiresUnderADialog) {
    run(R"(
        s = state { open = true, own = false }
        seen = {}
        local function on(name) return function() seen[#seen + 1] = name end end
        root = Column {
            Shortcut { "F5", onActivated = on("window") },
            Shortcut { "F11", scope = "app", onActivated = on("app") },
            Dialog { title = "D", open = bind(s, "open"),
                     Shortcut { "F11", enabled = function() return s.own end, onActivated = on("dialog") } },
        })");
    frames(4);
    press({ImGuiKey_F5});
    press({ImGuiKey_F11});
    check("table.concat(seen, ',') == 'app'");
    run("s.own = true");
    frames(2);
    press({ImGuiKey_F11});
    check("table.concat(seen, ',') == 'app,dialog'");
}

// An open menu is a layer: the window's keys are quiet; a Shortcut in the menu works.
TEST_F(ShortcutElementTest, AnOpenMenuQuietsTheWindow) {
    run(R"(
        seen = {}
        local function on(name) return function() seen[#seen + 1] = name end end
        root = Column {
            Shortcut { "F5", onActivated = on("window") },
            Last { id = "last", Button { "More", menu = Menu {
                Shortcut { "F6", onActivated = on("menu") }, MenuItem { "One" }, Probe { id = "m" } } } },
        })");
    frames(3);
    clickLast("last");
    frames(4);
    ASSERT_GE(renders("m"), 2); // open
    press({ImGuiKey_F5});
    press({ImGuiKey_F6});
    check("table.concat(seen, ',') == 'menu'");
}

// Escape closes the menu, and only that: the window's own Escape doesn't fire on the same press.
TEST_F(ShortcutElementTest, EscapeClosesTheMenuOnly) {
    run(R"(
        seen = {}
        root = Column {
            Shortcut { "Escape", onActivated = function() seen[#seen + 1] = "window" end },
            Last { id = "last", Button { "More", menu = Menu { MenuItem { "One" }, Probe { id = "m" } } } },
        })");
    frames(3);
    clickLast("last");
    frames(4);
    ASSERT_GE(renders("m"), 2);
    // Escape until the menu is closed (the first may stop the press on its button: ImGui's nav).
    bool closed = false;
    for (int i = 0; i < 3 && !closed; ++i) {
        press({ImGuiKey_Escape});
        const int before = renders("m");
        frames(2);
        closed = renders("m") == before;
    }
    ASSERT_TRUE(closed);
    check("#seen == 0");
    press({ImGuiKey_Escape});
    check("table.concat(seen, ',') == 'window'");
}

// A hint-only Shortcut (no onActivated) describes a key and takes none: the Dialog still closes on Escape, and an
// app-wide Shortcut on the same chord still fires.
TEST_F(ShortcutElementTest, AHintOnlyOneTakesNoKey) {
    run(R"(
        s = state { open = true }
        n = 0
        root = Column {
            Shortcut { "F5", scope = "app", onActivated = function() n = n + 1 end },
            Dialog { title = "D", open = bind(s, "open"),
                     Shortcut { "Escape", hint = "close" }, Shortcut { "F5", hint = "describes F5" } },
        })");
    frames(4);
    press({ImGuiKey_F5});
    check("n == 1");
    run(R"(
        local list = shortcuts()
        assert(#list == 3, #list)
        assert(list[1].keys[1] == "F5" and not list[1].hintOnly and type(list[1].run) == "function")
        assert(list[2].keys[1] == "Escape" and list[2].hintOnly and list[2].hint == "close" and list[2].run == nil)
    )");
    press({ImGuiKey_Escape});
    check("s.open == false");
}

// While a text field is typed in, a plain key types (no Shortcut fires); with Ctrl, or an F-key, it fires. Escape ends
// the typing first.
TEST_F(ShortcutElementTest, TypingKeepsThePlainKeys) {
    run(R"(
        s = state { name = "" }
        seen = {}
        local function on(name) return function() seen[#seen + 1] = name end end
        root = Column {
            Shortcut { "J", onActivated = on("j") },
            Shortcut { "Ctrl+S", onActivated = on("save") },
            Shortcut { "F5", onActivated = on("f5") },
            Shortcut { "Escape", onActivated = on("escape") },
            Shortcut { "PageDown", onActivated = on("pagedown") },
            Shortcut { "Home", onActivated = on("home") },
            Last { id = "last", TextField { text = bind(s, "name") } },
        })");
    frames(2);
    clickLast("last");
    frames(2);
    ASSERT_TRUE(ImGui::GetIO().WantTextInput);
    press({ImGuiKey_J});
    press({ImGuiMod_Ctrl, ImGuiKey_S});
    press({ImGuiKey_F5});
    press({ImGuiKey_PageDown}); // types nothing: fires
    press({ImGuiKey_Home});     // the field's own
    check("table.concat(seen, ',') == 'save,f5,pagedown'");
    press({ImGuiKey_Escape}); // ends the typing
    check("table.concat(seen, ',') == 'save,f5,pagedown'");
    ASSERT_FALSE(ImGui::GetIO().WantTextInput);
    press({ImGuiKey_Escape});
    press({ImGuiKey_J});
    check("table.concat(seen, ',') == 'save,f5,pagedown,escape,j'");
}

// The wheel with Ctrl: once per notch.
TEST_F(ShortcutElementTest, TheWheelFiresOncePerNotch) {
    run(R"(
        up, down = 0, 0
        root = Column {
            Shortcut { "Ctrl+WheelUp", onActivated = function() up = up + 1 end },
            Shortcut { "Ctrl+WheelDown", onActivated = function() down = down + 1 end },
            Text { "app" },
        })");
    frames(2);
    ImGuiIO& io = ImGui::GetIO();
    io.AddMouseWheelEvent(0.0f, 1.0f);
    frames(3);
    check("up == 0"); // without Ctrl it scrolls
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    io.AddMouseWheelEvent(0.0f, 1.0f);
    frames(3);
    check("up == 1 and down == 0");
    io.AddMouseWheelEvent(0.0f, -2.0f);
    frames(3);
    check("up == 1 and down == 2");
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    frames(1);
}

// A Shortcut on AppBack in the top layer takes Back before imlui's own handling: the dialog it is in stays. One under
// the dialog doesn't fire: the dialog closes.
TEST_F(ShortcutElementTest, AppBackInTheTopLayerTakesBack) {
    run(R"(
        s = state { open = true, own = true }
        seen, backs = {}, 0
        onBack(function() backs = backs + 1; return true end)
        root = Column {
            Shortcut { "AppBack", onActivated = function() seen[#seen + 1] = "window" end },
            Dialog { title = "D", open = bind(s, "open"),
                     Shortcut { "AppBack", enabled = function() return s.own end,
                                onActivated = function() seen[#seen + 1] = "dialog" end } },
        })");
    frames(4);
    const auto back = [&] {
        run(R"(ui.native.injectKey("AppBack", true); ui.native.injectKey("AppBack", false))");
        frames(3);
    };
    back();
    check("table.concat(seen, ',') == 'dialog' and s.open == true and backs == 0");
    run("s.own = false");
    frames(2);
    back();
    check("table.concat(seen, ',') == 'dialog' and s.open == false and backs == 0");
    frames(2);
    back();
    check("table.concat(seen, ',') == 'dialog,window' and backs == 0");
}

// ui.shortcuts(): the ones that would fire now, from the last frame, in tree order; ui.shortcuts(element): the
// enabled ones of the layer the element renders in.
TEST_F(ShortcutElementTest, ShortcutsListsTheActiveOnes) {
    run(R"(
        s = state { open = false, hint = "Save" }
        n = 0
        root = Column {
            Shortcut { keys = { "Ctrl+S", "F2" }, hint = function() return s.hint end, priority = 3,
                       keyLabel = "^S", description = "Saves the file", id = "save",
                       onActivated = function() n = n + 1 end },
            Shortcut { "F11", scope = "app", hint = false, onActivated = function() end },
            Shortcut { "F3", enabled = false, onActivated = function() end },
            Text { "app", id = "label" },
            Dialog { title = "D", open = bind(s, "open"), Text { "in the dialog", id = "inside" },
                     Shortcut { "Escape", hint = "Close" } },
        })");
    frames(3);
    run(R"(
        local list = shortcuts()
        assert(#list == 2, #list)
        local a = list[1]
        assert(a.element == save and a.keys[1] == "Ctrl+S" and a.keys[2] == "F2" and #a.keys == 2)
        assert(a.hint == "Save" and a.priority == 3 and a.keyLabel == "^S" and a.description == "Saves the file")
        assert(a.scope == "layer" and a.hintOnly == false)
        a.run()
        assert(n == 1)
        local b = list[2]
        assert(b.keys[1] == "F11" and b.hint == nil and b.scope == "app" and b.keyLabel == nil)
    )");
    run(R"(s.hint = "Store")");
    frames(2);
    check("shortcuts()[1].hint == 'Store'");
    run("s.open = true");
    frames(4);
    run(R"(
        local list = shortcuts()
        assert(#list == 2, #list) -- the dialog's Escape, and the app-wide F11
        assert(list[1].keys[1] == "F11" and list[2].keys[1] == "Escape" and list[2].hintOnly)
        -- The layer of an element: known once it rendered after the first ask.
        assert(#shortcuts(label) == 0)
    )");
    frames(2);
    run(R"(
        local window = shortcuts(label)
        assert(#window == 2 and window[1].element == save, #window)
        local dialog = shortcuts(inside)
        assert(#dialog == 0)
    )");
    frames(2);
    check("#shortcuts(inside) == 1 and shortcuts(inside)[1].keys[1] == 'Escape'");
}

// A Shortcut whose key the focused control keeps isn't listed, as a disabled one isn't: it wouldn't fire. One with
// other keys is listed with those. Hint-only ones stay (they say what the control does with the key).
TEST_F(ShortcutElementTest, ShortcutsLeavesOutTheKeysAControlKeeps) {
    run(R"(
        s = state { text = "", open = false }
        local function f() end
        root = Column {
            Shortcut { "Space", onActivated = f },
            Shortcut { keys = { "Enter", "K" }, onActivated = f },
            Shortcut { "RightArrow", onActivated = f },
            Shortcut { "Escape", scope = "app", onActivated = f },
            Shortcut { "Space", hint = "press" },
            Last { id = "button", Button { "Go", id = "go" } },
            Slider { id = "slider", width = 200 },
            Last { id = "input", TextField { id = "field", text = bind(s, "text"), width = 200 } },
            Menu { "More", id = "more", MenuItem { "One" } },
        }
        function listed(element)
            local out = {}
            for _, e in ipairs(shortcuts(element)) do
                out[#out + 1] = table.concat(e.keys, "/") .. (e.hintOnly and "?" or "")
            end
            return table.concat(out, " ")
        end
        listed(go))");
    frames(3);
    const auto expect = [&](std::string_view list) {
        EXPECT_EQ(m_h.run(std::format("assert(listed() == '{0}', listed()); assert(listed(go) == '{0}', listed(go))",
                                      list)),
                  "");
    };
    expect("Space Enter/K RightArrow Escape Space?");
    run("go:focus()");
    frames(4);
    expect("K RightArrow Escape Space?");
    clickLast("button"); // no ring: they come first
    frames(2);
    expect("Space Enter/K RightArrow Escape Space?");
    run("slider:focus()");
    frames(4);
    expect("Space Enter/K Escape Space?");
    clickLast("input"); // typed in: Enter and Escape are the field's too, and the caret's arrows
    frames(4);
    expect("Space?");
}

// While a mouse button is held the list stays: a click on what shows it (a KeyHints) hides the focus ring, and the hint
// pressed must not move away from under the mouse.
TEST_F(ShortcutElementTest, ShortcutsStayTheSameWhileTheMouseIsDown) {
    run(R"(
        root = Column {
            Shortcut { "Space", onActivated = function() end },
            Shortcut { "F1", onActivated = function() end },
            Button { "Go", id = "go" },
            Last { id = "last", Text { "elsewhere" } },
        }
        go:focus())");
    frames(4);
    check("#shortcuts() == 1");
    const ImVec2 at = m_h.instance<test::LastItemProbe>("last")->center();
    ImGuiIO& io = ImGui::GetIO();
    io.AddMousePosEvent(at.x, at.y);
    frames(1);
    io.AddMouseButtonEvent(0, true);
    frames(3);
    EXPECT_FALSE(ImGui::GetCurrentContext()->NavCursorVisible);
    check("#shortcuts() == 1");
    io.AddMouseButtonEvent(0, false);
    frames(2);
    check("#shortcuts() == 2");
}

// The list changing (a dialog opened, a hint changed) asks for one more frame, so what shows it is current.
TEST_F(ShortcutElementTest, AChangedListAsksForAFrame) {
    run(R"(
        hintText = "a"
        root = Column { Shortcut { "F5", hint = function() return hintText end, onActivated = function() end } })");
    for (int i = 0; i < 30; ++i) {
        frames(1);
        if (!frameRequested()) break;
    }
    ASSERT_FALSE(frameRequested());
    run(R"(hintText = "b")"); // no state written: nothing else asks for a frame
    frames(1);
    EXPECT_TRUE(frameRequested());
    check("shortcuts()[1].hint == 'b'");
    frames(1);
    EXPECT_FALSE(frameRequested());
}

// The list is a context's: the next one's first frame, with no Shortcut, asks for no frame because the one before had
// some (a test's harness after another's, an idle app that saves its state on a timer).
TEST(ShortcutContextTest, AnotherContextStartsWithNoList) {
    {
        test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
        ASSERT_EQ(h.run(R"(root = Column { Shortcut { "F5", onActivated = function() end } })"), "");
        h.renderFrames("root", 3);
    }
    test::HeadlessFrame next{test::HeadlessFrame::Options{.builtins = true}};
    ASSERT_EQ(next.run("root = Column {}"), "");
    next.renderFrame("root");
    EXPECT_FALSE(frameRequested());
}

// ui.shortcuts() from a coroutine (an async body, a UI test's): its element tables go onto the coroutine's stack.
TEST_F(ShortcutElementTest, ShortcutsWorksFromACoroutine) {
    run(R"(
        n = 0
        root = Column { Shortcut { "F5", id = "reloader", hint = "Reload", onActivated = function() n = n + 1 end },
                        Text { "app", id = "label" } })");
    frames(3);
    run(R"(
        local count, first = coroutine.wrap(function()
            local list = shortcuts()
            return #list, list[1]
        end)()
        assert(count == 1 and first.element == reloader and first.hint == "Reload")
        first.run()
        assert(n == 1)
        -- Suspended in between, as a UI test's body is between its frames.
        local co = coroutine.create(function()
            coroutine.yield(#shortcuts(label))
            local list = shortcuts(label)
            list[1].run()
            return list[1].element == reloader
        end)
        local ok, asked = coroutine.resume(co)
        assert(ok and asked == 0, tostring(asked))
        _G.co = co
    )");
    frames(2);
    run(R"(
        local ok, same = coroutine.resume(co)
        assert(ok and same == true and n == 2, tostring(same))
        for _ = 1, 20 do assert(#shortcuts() == 1) end
    )");
}

// The keys given positionally: one chord or a list, as `keys` takes them; `keys` wins when both are given; a value that
// is neither a string nor a list is reported, as a chord it can't read is.
TEST_F(ShortcutElementTest, PositionalKeysTakeAListToo) {
    run(R"(
        positional, named = { "F6" }, { "F10" }
        seen = {}
        local function on(name) return function() seen[#seen + 1] = name end end
        root = Column {
            Shortcut { { "UpArrow", "K" }, onActivated = on("up") },
            Shortcut { { "F7" }, keys = "F8", onActivated = on("named") },
            Shortcut { positional, onActivated = on("positional") },
            Shortcut { keys = named, onActivated = on("keys") },
            Text { "app" },
        })");
    frames(2);
    press({ImGuiKey_UpArrow});
    press({ImGuiKey_K});
    press({ImGuiKey_F7});
    press({ImGuiKey_F8});
    check("table.concat(seen, ',') == 'up,up,named'");
    run(R"(
        local list = shortcuts()
        assert(list[1].keys[1] == "UpArrow" and list[1].keys[2] == "K" and #list[1].keys == 2)
        assert(#list[2].keys == 1 and list[2].keys[1] == "F8")
    )");
    // The list is read again, as `keys = list` is: one changed in place counts.
    run(R"(positional[1] = "F9"; named[1] = "F11")");
    frames(2);
    press({ImGuiKey_F6});
    press({ImGuiKey_F10});
    press({ImGuiKey_F9});
    press({ImGuiKey_F11});
    check("table.concat(seen, ',') == 'up,up,named,positional,keys'");
}

TEST_F(ShortcutElementTest, PositionalKeysOfAnotherKindAreReported) {
    run(R"(root = Column { Shortcut { true, onActivated = function() end }, Text { "app" } })");
    frames(2);
    ASSERT_FALSE(luaui::errors().empty());
    EXPECT_NE(luaui::errors().front().find("Shortcut.keys"), std::string::npos) << luaui::errors().front();
    luaui::clearErrors();
    // A plain table where a text is expected is reported too, not taken as a child.
    run(R"(root = Column { Text { { "a" } } })");
    frames(2);
    ASSERT_FALSE(luaui::errors().empty());
    EXPECT_NE(luaui::errors().front().find("Text.text"), std::string::npos) << luaui::errors().front();
    luaui::clearErrors();
}

// A key's action runs at the start of the next frame, before the tree renders, as an onFrame callback would: a field
// it shows and focuses takes the focus on the frame after (focus()), and what is typed from then on. (Matched after
// the frame rendered, the action ran a frame later, and that frame's typing was lost.)
TEST_F(ShortcutElementTest, AFieldAnActionFocusesGetsWhatIsTypedNext) {
    for (const char* visible : {"true", "function() return s.searching end"}) {
        run(std::format(R"(
            root = nil; collectgarbage()
            s = state {{ searching = false, text = "" }}
            root = Column {{
                Shortcut {{ "Slash", onActivated = function() s.searching = true; search:focus() end }},
                TextField {{ id = "search", text = bind(s, "text"), visible = {} }},
            }})",
                        visible));
        frames(3);
        ImGuiIO& io = ImGui::GetIO();
        io.AddKeyEvent(ImGuiKey_Slash, true);
        frames(1); // the press: the action runs on the next frame, before it renders
        io.AddKeyEvent(ImGuiKey_Slash, false);
        frames(1); // the field takes the focus
        ASSERT_NE(ImGui::GetActiveID(), 0u) << visible;
        for (const char c : std::string_view{"abc"}) {
            io.AddInputCharacter(static_cast<unsigned>(c));
            frames(1);
        }
        frames(2);
        EXPECT_EQ(m_h.run("assert(s.text == 'abc', s.text)"), "") << visible;
    }
}

// The frames after Escape closed a menu: the window's Escape doesn't fire on that press, held or not.
TEST_F(ShortcutElementTest, TheFrameAfterEscapeClosedAMenuIsQuiet) {
    run(R"(
        seen = {}
        root = Column {
            Shortcut { "Escape", onActivated = function() seen[#seen + 1] = "window" end },
            Last { id = "last", Button { "More", menu = Menu { MenuItem { "One" }, Probe { id = "m" } } } },
        })");
    frames(3);
    clickLast("last");
    frames(4);
    ASSERT_GE(renders("m"), 2);
    // ImGui's nav may need a first Escape to leave the menu's item: press until it is closed, one frame at a time.
    ImGuiIO& io = ImGui::GetIO();
    bool closed = false;
    for (int i = 0; i < 3 && !closed; ++i) {
        const int before = renders("m");
        io.AddKeyEvent(ImGuiKey_Escape, true);
        frames(1);
        closed = renders("m") == before;
        check("#seen == 0");
        frames(1); // the frame after, the key still down
        check("#seen == 0");
        io.AddKeyEvent(ImGuiKey_Escape, false);
        frames(1);
        check("#seen == 0");
    }
    ASSERT_TRUE(closed);
    press({ImGuiKey_Escape});
    check("table.concat(seen, ',') == 'window'");
}

// An app-scope Shortcut on Escape leaves Escape to an open menu or ComboBox list: the press closes it, and only the
// next one fires the Shortcut. Also when Escape comes on the frame right after the menu opened.
TEST_F(ShortcutElementTest, AnAppScopeEscapeLetsAMenuCloseFirst) {
    run(R"(
        s = state { choice = "One" }
        seen = {}
        root = Column {
            Shortcut { "Escape", scope = "app", onActivated = function() seen[#seen + 1] = "app" end },
            Last { id = "last", Button { "More", menu = Menu { MenuItem { "One" }, Probe { id = "m" } } } },
            Last { id = "combo", ComboBox { options = { "One", "Two" }, value = bind(s, "choice") } },
        })");
    frames(3);
    const auto closesOnEscape = [&](const char* opener, bool rightAway) {
        const int shown = renders("m");
        clickLast(opener);
        if (!rightAway) frames(4);
        const bool menu = std::string_view{opener} == "last";
        if (menu) ASSERT_GT(renders("m"), shown) << "the menu didn't open";
        ASSERT_TRUE(ImGui::IsPopupOpen(0u, ImGuiPopupFlags_AnyPopupId)) << opener;
        // Escape until it is closed (the first may only stop the press on its button: ImGui's nav); never the app's.
        bool closed = false;
        for (int i = 0; i < 3 && !closed; ++i) {
            press({ImGuiKey_Escape});
            check("#seen == 0");
            closed = !ImGui::IsPopupOpen(0u, ImGuiPopupFlags_AnyPopupId);
        }
        EXPECT_TRUE(closed) << opener;
        press({ImGuiKey_Escape});
        check("table.concat(seen, ',') == 'app'");
        run("seen = {}");
    };
    closesOnEscape("last", false);
    closesOnEscape("combo", false);
    closesOnEscape("last", true);
}

// Its props changed (bindings) count from the next frame on, for the keys it takes and for ui.shortcuts(): what a
// frame's list keeps of it is made again when one changes, never a stale copy.
TEST_F(ShortcutElementTest, ChangedPropsCountFromTheNextFrame) {
    run(R"(
        s = state { keys = "F5", on = true, scope = "layer", hint = "a", priority = 1, label = "", open = false }
        n = 0
        root = Column {
            Shortcut { keys = function() return s.keys end, enabled = function() return s.on end,
                       scope = function() return s.scope end, hint = function() return s.hint end,
                       priority = function() return s.priority end, keyLabel = function() return s.label end,
                       onActivated = function() n = n + 1 end },
            Text { "app" },
            Dialog { title = "D", open = bind(s, "open"), Text { "inside" } },
        })");
    frames(2);
    press({ImGuiKey_F5});
    check("n == 1");
    run(R"(s.keys = "F6")");
    frames(1);
    press({ImGuiKey_F5});
    check("n == 1");
    press({ImGuiKey_F6});
    check("n == 2 and shortcuts()[1].keys[1] == 'F6' and #shortcuts()[1].keys == 1");
    run("s.on = false");
    frames(1);
    press({ImGuiKey_F6});
    check("n == 2 and #shortcuts() == 0");
    run("s.on = true");
    frames(1);
    press({ImGuiKey_F6});
    check("n == 3");
    // Its layer under a Dialog: quiet, until it is app-wide.
    run("s.open = true");
    frames(3);
    press({ImGuiKey_F6});
    check("n == 3 and #shortcuts() == 0");
    run(R"(s.scope = "app")");
    frames(1);
    press({ImGuiKey_F6});
    check("n == 4 and shortcuts()[1].scope == 'app'");
    run(R"(s.hint = "b"; s.priority = 7; s.label = "six")");
    frames(1);
    check("shortcuts()[1].hint == 'b' and shortcuts()[1].priority == 7 and shortcuts()[1].keyLabel == 'six'");
}

// A Shortcut that is gone (collected) leaves the list and takes no key, though it was on the frame before's.
TEST_F(ShortcutElementTest, ADestroyedOneLeavesTheList) {
    run(R"(
        n = 0
        weak = setmetatable({}, { __mode = "v" })
        root = Column { Shortcut { "F5", id = "reloader", hint = "Reload", onActivated = function() n = n + 1 end },
                        Text { "app" } }
        weak[1] = reloader)");
    frames(2);
    check("#shortcuts() == 1");
    ImGuiIO& io = ImGui::GetIO();
    io.AddKeyEvent(ImGuiKey_F5, true); // down before it goes: matched against the list it was on
    run(R"(root = Column { Text { "app" } }; reloader = nil; collectgarbage(); collectgarbage())");
    frames(1);
    io.AddKeyEvent(ImGuiKey_F5, false);
    frames(2);
    run("collectgarbage(); collectgarbage()");
    frames(1);
    check("weak[1] == nil and #shortcuts() == 0");
    press({ImGuiKey_F5});
    check("n == 0 or n == 1"); // the press while it was still there may have run it, never one after
    run("before = n");
    press({ImGuiKey_F5});
    check("n == before");
}

// One element in two places on one frame is on the list once, where it rendered first (here the window, under the
// Dialog that renders after it).
TEST_F(ShortcutElementTest, AnElementInTwoPlacesIsOnTheListOnce) {
    run(R"(
        s = state { open = false }
        n = 0
        inTwo = Shortcut { "F5", hint = "twice", onActivated = function() n = n + 1 end }
        root = Column { inTwo, Text { "app", id = "label" }, inTwo,
                        Dialog { title = "D", open = bind(s, "open"), Text { "inside" }, inTwo } })");
    frames(3);
    check("#shortcuts() == 1 and shortcuts()[1].hint == 'twice'");
    press({ImGuiKey_F5});
    check("n == 1");
    run("s.open = true");
    frames(4);
    check("#shortcuts() == 0"); // the window's layer, under the Dialog
    press({ImGuiKey_F5});
    check("n == 1");
}

// A key goes to what was on screen when it was pressed: a Dialog a script opened takes keys once it has shown.
TEST_F(ShortcutElementTest, ADialogTakesKeysOnceItShowed) {
    run(R"(
        s = state { open = false }
        seen = {}
        local function on(name) return function() seen[#seen + 1] = name end end
        root = Column {
            Shortcut { "F5", onActivated = on("window") },
            Dialog { title = "D", open = bind(s, "open"), Shortcut { "F5", onActivated = on("dialog") } },
        })");
    frames(2);
    ImGuiIO& io = ImGui::GetIO();
    // Opened between frames, the key down on the next one: the Dialog wasn't on screen yet.
    run("s.open = true");
    io.AddKeyEvent(ImGuiKey_F5, true);
    frames(1);
    io.AddKeyEvent(ImGuiKey_F5, false);
    frames(1);
    check("table.concat(seen, ',') == 'window'");
    // On the frame after it first showed, it has the keys.
    run("s.open = false");
    frames(3);
    run("s.open = true");
    frames(1);
    io.AddKeyEvent(ImGuiKey_F5, true);
    frames(1);
    io.AddKeyEvent(ImGuiKey_F5, false);
    frames(1);
    check("table.concat(seen, ',') == 'window,dialog'");
}

// The keys a focused control uses itself are its own while its focus ring shows (reached with Tab, focus()): Space and
// Enter press it, and no Shortcut on them fires. After a click there is no ring: they are the Shortcuts' again.
TEST_F(ShortcutElementTest, AFocusedControlKeepsSpaceAndEnter) {
    for (const char* control :
         {"Button { 'Go', id = 'c', onClicked = press }", "IconButton { 'home', id = 'c', onClicked = press }",
          "Checkbox { 'On', id = 'c', onCheckedChanged = press }",
          "Switch { 'On', id = 'c', onCheckedChanged = press }", "RadioButton { 'One', id = 'c', onClicked = press }",
          "Chip { 'Tag', id = 'c', onClicked = press }", "ListItem { 'Row', id = 'c', onClicked = press }",
          "Card { id = 'c', width = 100, height = 60, onClicked = press }"}) {
        run(std::format(R"(
            root = nil; collectgarbage()
            fired, pressed, ctrl = 0, 0, 0
            function press() pressed = pressed + 1 end
            root = Column {{
                Shortcut {{ {{ "Space", "Enter", "KeypadEnter" }}, scope = "app",
                            onActivated = function() fired = fired + 1 end }},
                Shortcut {{ "Ctrl+Enter", onActivated = function() ctrl = ctrl + 1 end }},
                Last {{ id = "last", {} }},
            }})",
                        control));
        frames(3);
        press({ImGuiKey_Space});
        EXPECT_EQ(m_h.run("assert(fired == 1 and pressed == 0, fired .. ' ' .. pressed)"), "") << control;
        run("c:focus()");
        frames(3);
        press({ImGuiKey_Space});
        press({ImGuiKey_Enter});
        press({ImGuiKey_KeypadEnter});
        EXPECT_EQ(m_h.run("assert(fired == 1 and pressed == 3, fired .. ' ' .. pressed)"), "") << control;
        press({ImGuiMod_Ctrl, ImGuiKey_Enter}); // not a key of the control's
        EXPECT_EQ(m_h.run("assert(ctrl == 1 and pressed == 3, ctrl .. ' ' .. pressed)"), "") << control;
        clickLast("last");
        run("fired, pressed = 0, 0");
        press({ImGuiKey_Space});
        press({ImGuiKey_Enter});
        EXPECT_EQ(m_h.run("assert(fired == 2 and pressed == 0, fired .. ' ' .. pressed)"), "") << control;
    }
}

// On the very frames the ring comes and goes, a press goes to one of the two, never to both or to none.
TEST_F(ShortcutElementTest, APressAsTheFocusComesGoesToOne) {
    for (int wait = 0; wait < 4; ++wait) {
        run(R"(
            root = nil; collectgarbage()
            fired, pressed = 0, 0
            root = Column {
                Shortcut { "Space", onActivated = function() fired = fired + 1 end },
                Button { "Go", id = "c", onClicked = function() pressed = pressed + 1 end },
            })");
        frames(3);
        run("c:focus()");
        frames(wait);
        press({ImGuiKey_Space});
        EXPECT_EQ(m_h.run("assert(fired + pressed == 1, fired .. ' ' .. pressed)"), "") << wait;
        ImGui::SetNavCursorVisible(false);
        frames(2);
    }
}

// A disabled control with the focus, and one that is gone, keep nothing.
TEST_F(ShortcutElementTest, ADisabledControlKeepsNoKey) {
    run(R"(
        s = state { on = true, shown = true }
        n = 0
        root = Column {
            Shortcut { "Space", onActivated = function() n = n + 1 end },
            Button { "Go", id = "c", enabled = function() return s.on end, visible = function() return s.shown end },
        })");
    frames(2);
    run("c:focus()");
    frames(3);
    press({ImGuiKey_Space});
    check("n == 0");
    run("s.on = false");
    frames(2);
    press({ImGuiKey_Space});
    check("n == 1");
    run("s.on = true; s.shown = false");
    frames(2);
    press({ImGuiKey_Space});
    check("n == 2");
}

// A Slider uses the keys that step it, not Space and Enter. After a click it leaves the ones a Shortcut has to it.
TEST_F(ShortcutElementTest, ASliderKeepsItsKeysWhileItsRingShows) {
    for (const char* design : {"material", "fluent"}) {
        run(std::format(R"(
            theme {{ design = "{}" }}
            root = nil; collectgarbage()
            s = state {{ v = 5 }}
            seen = {{}}
            local function on(name) return function() seen[#seen + 1] = name end end
            root = Column {{
                Shortcut {{ "LeftArrow", onActivated = on("left") }},
                Shortcut {{ "RightArrow", onActivated = on("right") }},
                Shortcut {{ "Space", onActivated = on("space") }},
                Last {{ id = "last", Slider {{ id = "slider", value = bind(s, "v"), max = 10, stepSize = 1, width = 300 }} }},
            }})",
                        design));
        frames(3);
        clickLast("last");
        run("s.v = 5");
        frames(2);
        press({ImGuiKey_RightArrow});
        press({ImGuiKey_LeftArrow});
        press({ImGuiKey_Space});
        check("table.concat(seen, ',') == 'right,left,space' and s.v == 5");
        press({ImGuiKey_End}); // no Shortcut has it: the slider's, and its ring shows
        check("s.v == 10 and #seen == 3");
        press({ImGuiKey_LeftArrow});
        check("s.v == 9 and #seen == 3");
        clickLast("last");
        run("s.v = 5; slider:focus()");
        frames(3);
        press({ImGuiKey_RightArrow});
        check("s.v == 6 and #seen == 3");
        press({ImGuiKey_Space}); // it does nothing with Space
        check("s.v == 6 and table.concat(seen, ',') == 'right,left,space,space'");
        clickLast("last"); // the ring is gone again
    }
    run(R"(theme { design = "material" })");
    frames(1);
}

// Delete on a dismissible Chip: the same rule, and never both.
TEST_F(ShortcutElementTest, AChipKeepsDeleteWhileItsRingShows) {
    run(R"(
        fired, dismissed = 0, 0
        root = Column {
            Shortcut { "Delete", onActivated = function() fired = fired + 1 end },
            Chip { "Tag", id = "c", dismissible = true, onDismissed = function() dismissed = dismissed + 1 end },
        })");
    frames(2);
    run("c:focus()");
    frames(3);
    press({ImGuiKey_Delete});
    check("fired == 0 and dismissed == 1");
    ImGui::SetNavCursorVisible(false); // as after a click
    frames(2);
    press({ImGuiKey_Delete});
    check("fired == 1 and dismissed == 1");
    press({ImGuiKey_Backspace}); // no Shortcut has it
    check("fired == 1 and dismissed == 2");
}

// `repeats`: again while the key is held, for the Shortcut that took the press only.
TEST_F(ShortcutElementTest, ARepeatingOneFiresWhileHeld) {
    run(R"(
        s = state { on = true }
        once, again, other = 0, 0, 0
        root = Column {
            Shortcut { "F5", onActivated = function() once = once + 1 end },
            Shortcut { "F6", repeats = true, enabled = function() return s.on end,
                       onActivated = function() again = again + 1 end },
            Shortcut { "F6", repeats = true, onActivated = function() other = other + 1 end },
            Text { "app" },
        })");
    frames(2);
    ImGuiIO& io = ImGui::GetIO();
    io.AddKeyEvent(ImGuiKey_F5, true);
    io.AddKeyEvent(ImGuiKey_F6, true);
    frames(2);
    check("once == 1 and again == 1"); // not before the delay
    frames(60);
    check("once == 1 and again > 3 and other == 0");
    // The one that took the press goes: the other doesn't take over in the middle of it.
    run("s.on = false");
    frames(2);
    run("before = again");
    frames(60);
    check("again == before and other == 0");
    io.AddKeyEvent(ImGuiKey_F5, false);
    io.AddKeyEvent(ImGuiKey_F6, false);
    frames(2);
    press({ImGuiKey_F6});
    check("again == before and other == 1");
}

// A modifier let go or added ends the repeats.
TEST_F(ShortcutElementTest, RepeatsEndWithTheModifiers) {
    run(R"(
        n = 0
        root = Column { Shortcut { "Ctrl+J", repeats = true, onActivated = function() n = n + 1 end }, Text { "app" } })");
    frames(2);
    ImGuiIO& io = ImGui::GetIO();
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    io.AddKeyEvent(ImGuiKey_J, true);
    frames(60);
    check("n > 3");
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    frames(2);
    run("before = n");
    frames(60);
    check("n == before");
    io.AddKeyEvent(ImGuiKey_J, false);
    frames(1);
}
