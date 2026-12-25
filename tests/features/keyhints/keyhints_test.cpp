// The keyhints feature, alone (imlui_add_feature_tests: the core and this feature, under Material and Fluent): the
// KeyHints element registered with its Lua name; the looks found per skin (Material's and Fluent's own, a skin built on
// one inheriting it, a skin with neither the neutral look); and what a KeyHints shows and does: the Shortcuts' hints by
// priority, neighbours with one text merged, those that fit (in a line and in rows), the top layer or its own under an
// open Dialog, a `model`, and clicks that run a Shortcut, call a model's `run` or press a hint-only key. That each
// skin's look draws its kit line balanced is the skin test kit's (imlui_feature_keyhints_tests_skins); the terminal's
// line is tests/terminal/skin_test.cpp's.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.color;
import imlui.features.keyhints.key_hints;
import imlui.features.keyhints.look;
import imlui.features.keyhints.looks.fluent;
import imlui.features.keyhints.looks.material;
import imlui.features.keyhints.neutral;
import imlui.features.linked;
import imlui.features.looks;
import imlui.lua.errors;
import imlui.skin;
import imlui.test.headless_frame;
import imlui.theme.theme;

using namespace imlui;

namespace {

class KeyHintsTest : public ::testing::Test {
protected:
    void SetUp() override { luaui::clearErrors(); }
    void TearDown() override {
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
        luaui::clearErrors();
        setTheme(Theme{});
        applyPendingTheme();
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format("assert({0}, [[failed: {0}]])", condition)), "");
    }
    void frames(int n) { m_h.renderFrames("root", n); }
    /// What the KeyHints `id` showed on the last frame: "keys text" each, in order.
    [[nodiscard]] std::vector<std::string> shown(const char* id) {
        const KeyHints* k = m_h.instance<KeyHints>(id);
        if (k == nullptr) {
            ADD_FAILURE() << "no KeyHints " << id;
            return {};
        }
        std::vector<std::string> out;
        for (const KeyHints::Shown& s : k->shown())
            out.push_back(s.keys + " " + s.text);
        return out;
    }
    /// The hint of `id` whose text is `text`, as last shown.
    [[nodiscard]] KeyHints::Shown hint(const char* id, std::string_view text) {
        const KeyHints* k = m_h.instance<KeyHints>(id);
        if (k != nullptr)
            for (const KeyHints::Shown& s : k->shown())
                if (s.text == text) return s;
        ADD_FAILURE() << "no hint '" << text << "' in " << id;
        return {};
    }
    void click(const char* id, std::string_view text, int framesAfter = 2) {
        const KeyHints::Shown s = hint(id, text);
        m_h.click("root", s.min.x + s.size.x * 0.5f, s.min.y + s.size.y * 0.5f, framesAfter);
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

using Lines = std::vector<std::string>;

} // namespace

TEST_F(KeyHintsTest, IsLinkedWithItsElementAndLuaName) {
    const LinkedFeature* feature = linkedFeature("keyhints");
    ASSERT_NE(feature, nullptr);
    EXPECT_NE(feature->registerTypes, nullptr);
    ASSERT_NE(feature->controls, nullptr);
    EXPECT_FALSE(feature->controls().empty());
    EXPECT_TRUE(feature->sampleElements.contains("KeyHints { id = \"k_KeyHints\""));
    EXPECT_TRUE(std::ranges::contains(m_h.types().typeNames(), std::string{"KeyHints"}));
    run(R"(
        assert(ui.KeyHints ~= nil and KeyHints ~= nil)
        local found = false
        for _, f in ipairs(features()) do found = found or f == "keyhints" end
        assert(found, "features() lacks keyhints")
        root = Column { KeyHints { id = "k" } })");
    frames(2);
    EXPECT_NE(m_h.instance<KeyHints>("k"), nullptr);
}

TEST_F(KeyHintsTest, MaterialAndFluentHaveTheirOwnLooksAndOthersFallBack) {
    for (const std::string_view skin : {"material", "fluent"}) {
        const LookResolution r = resolveLook("keyhints", skin);
        EXPECT_EQ(r.source, LookSource::Own) << skin;
    }
    run(R"(theme { design = "fluent" })");
    ASSERT_TRUE(applyPendingTheme());
    EXPECT_NE(dynamic_cast<const keyhints::FluentKeyHintsLook*>(&keyhints::keyHintsLook()), nullptr);
    run(R"(theme { design = "material" })");
    ASSERT_TRUE(applyPendingTheme());
    EXPECT_NE(dynamic_cast<const keyhints::MaterialKeyHintsLook*>(&keyhints::keyHintsLook()), nullptr);
    registerSkinBase("keyhints_test_child", "fluent");
    EXPECT_EQ(resolveLook("keyhints", "keyhints_test_child").source, LookSource::Inherited);
    EXPECT_EQ(resolveLook("keyhints", "keyhints_test_unrelated").source, LookSource::Neutral);
    EXPECT_EQ(&keyhints::keyHintsLookOf("keyhints_test_unrelated"), &keyhints::neutralKeyHintsLook());
}

// The neutral look's hovered and pressed hint are the shared `hoverFill` and `pressedFill` tokens, which a theme's
// `tokens` restyle; under Fluent's tokens (opaque subtle fills) a pressed hint is another color than a hovered one.
TEST_F(KeyHintsTest, TheNeutralLookTakesTheHoverAndPressedTokens) {
    run(R"(theme { design = "fluent", tokens = { hoverFill = "#123456", pressedFill = "#654321" } })");
    ASSERT_TRUE(applyPendingTheme());
    auto k = keyhints::neutralKeyHintsLook().style();
    EXPECT_EQ(k.hover, *parseHex("#123456"));
    EXPECT_EQ(k.pressed, *parseHex("#654321"));
    run(R"(theme { design = "fluent" })");
    ASSERT_TRUE(applyPendingTheme());
    k = keyhints::neutralKeyHintsLook().style();
    EXPECT_EQ(k.hover.a, 1.0f);
    EXPECT_NE(k.pressed, k.hover);
}

// Higher priority first, ties in tree order; neighbours with the same hint join their keys; a Shortcut without a hint,
// a disabled one and a later chord of a list don't show; `keyLabel` replaces the chord's name.
TEST_F(KeyHintsTest, OrdersByPriorityAndMergesNeighbours) {
    run(R"(
        root = Column {
            Shortcut { "F1", hint = "help", onActivated = function() end },
            Shortcut { "UpArrow", hint = "move", onActivated = function() end },
            Shortcut { "DownArrow", hint = "move", onActivated = function() end },
            Shortcut { keys = { "Ctrl+Q", "Alt+F4" }, hint = "quit", priority = 10, onActivated = function() end },
            Shortcut { "F2", onActivated = function() end },
            Shortcut { "F3", hint = "off", enabled = false, onActivated = function() end },
            Shortcut { "Ctrl+S", hint = "save", keyLabel = "Save key", priority = -1 },
            KeyHints { id = "kh", width = 2000 },
        })");
    frames(3);
    EXPECT_EQ(shown("kh"), (Lines{"Ctrl+Q quit", "F1 help", "↑↓ move", "Save key save"}));
}

// In a line: the hints in order, each that still fits; one too wide is skipped and a later smaller one shows.
TEST_F(KeyHintsTest, ALineShowsThoseThatFitSkippingOneTooWide) {
    run(R"(
        s = state { width = 2000 }
        root = Column {
            Shortcut { "F1", hint = "one", onActivated = function() end },
            Shortcut { "F2", hint = "a much, much longer second hint", onActivated = function() end },
            Shortcut { "F3", hint = "three", onActivated = function() end },
            KeyHints { id = "kh", width = function() return s.width end },
        })");
    frames(3);
    ASSERT_EQ(shown("kh").size(), 3u);
    const float one = hint("kh", "one").size.x, three = hint("kh", "three").size.x;
    EXPECT_LT(three, hint("kh", "a much, much longer second hint").size.x);
    EXPECT_FLOAT_EQ(hint("kh", "one").size.y, keyhints::keyHintsLook().metrics().rowHeight);
    run(std::format("s.width = {}", one + three + 1.0f));
    frames(2);
    EXPECT_EQ(shown("kh"), (Lines{"F1 one", "F3 three"}));
    EXPECT_FLOAT_EQ(hint("kh", "three").min.x, hint("kh", "one").min.x + one); // side by side
    run(std::format("s.width = {}", one - 1.0f));
    frames(2);
    EXPECT_EQ(shown("kh"), Lines{});
}

// Vertical: one per row, as many rows as the height has; the keys in one column.
TEST_F(KeyHintsTest, AVerticalListShowsARowPerHintAsTheHeightAllows) {
    run(R"(
        s = state { rows = 10 }
        root = Column {
            Shortcut { "F1", hint = "one", description = "The first", onActivated = function() end },
            Shortcut { "Ctrl+Shift+F2", hint = "two", onActivated = function() end },
            Shortcut { "F3", hint = "three", onActivated = function() end },
            KeyHints { id = "kh", orientation = "vertical", width = 400 },
            KeyHints { id = "short", orientation = "vertical", width = 400,
                       height = function() return s.rows * row end },
        })");
    const float row = keyhints::keyHintsLook().metrics().rowHeight;
    run(std::format("row = {}", row));
    frames(3);
    EXPECT_EQ(shown("kh"), (Lines{"F1 one", "Ctrl+Shift+F2 two", "F3 three"}));
    EXPECT_FLOAT_EQ(hint("kh", "two").min.y - hint("kh", "one").min.y, row);
    EXPECT_FLOAT_EQ(hint("kh", "two").min.x, hint("kh", "one").min.x);
    run("s.rows = 2");
    frames(2);
    EXPECT_EQ(shown("short"), (Lines{"F1 one", "Ctrl+Shift+F2 two"}));
}

// "top" shows what works now: an open Dialog's keys, wherever the KeyHints is; "own" its own layer's.
TEST_F(KeyHintsTest, TopShowsTheDialogsKeysAndOwnItsOwnLayers) {
    run(R"(
        s = state { open = true }
        root = Column {
            Shortcut { "F5", hint = "reload", onActivated = function() end },
            Shortcut { "F11", hint = "full screen", scope = "app", onActivated = function() end },
            KeyHints { id = "top", width = 2000 },
            KeyHints { id = "own", layer = "own", width = 2000 },
            Dialog { title = "Rename", open = bind(s, "open"),
                Shortcut { "Enter", hint = "rename", onActivated = function() end },
                Shortcut { "Escape", hint = "cancel" },
                KeyHints { id = "inner", layer = "own", width = 300 },
            },
        })");
    frames(5);
    EXPECT_EQ(shown("top"), (Lines{"F11 full screen", "Enter rename", "Esc cancel"}));
    EXPECT_EQ(shown("own"), (Lines{"F5 reload", "F11 full screen"}));
    EXPECT_EQ(shown("inner"), (Lines{"Enter rename", "Esc cancel"}));
    run("s.open = false");
    frames(4);
    EXPECT_EQ(shown("top"), (Lines{"F5 reload", "F11 full screen"}));
}

// A model replaces the Shortcuts: a chord is labelled, anything else shown as written; a click calls `run`.
TEST_F(KeyHintsTest, AModelIsShownAndItsRunCalled) {
    run(R"(
        saves = 0
        root = Column {
            Shortcut { "F5", hint = "reload", onActivated = function() end },
            KeyHints { id = "kh", width = 2000, model = function()
                return { { key = "↑↓", hint = "move" }, { key = "Ctrl+S", hint = "save", onActivated = function() saves = saves + 1 end },
                         { key = "F9", hint = "" } }
            end },
        })");
    frames(3);
    EXPECT_EQ(shown("kh"), (Lines{"↑↓ move", "Ctrl+S save"}));
    click("kh", "save");
    check("saves == 1");
    click("kh", "move"); // neither a run nor a chord: nothing
    check("saves == 1");
}

TEST_F(KeyHintsTest, AClickRunsTheShortcut) {
    run(R"(
        n = 0
        root = Column {
            Shortcut { "F5", hint = "reload", onActivated = function() n = n + 1 end },
            KeyHints { id = "kh" },
        })");
    frames(3);
    click("kh", "reload");
    check("n == 1");
}

// A hint-only Shortcut's hint presses its key: Escape closes the Dialog, as the key itself does.
TEST_F(KeyHintsTest, AClickOnAHintOnlyEscapeClosesTheDialog) {
    run(R"(
        s = state { open = true }
        root = Column {
            Text { "under" },
            Dialog { title = "Rename", open = bind(s, "open"),
                Shortcut { "Escape", hint = "cancel" },
                Text { "inside" },
                KeyHints { id = "kh", layer = "own", width = 300 },
            },
        })");
    frames(5);
    ASSERT_EQ(shown("kh"), (Lines{"Esc cancel"}));
    click("kh", "cancel", 6);
    check("s.open == false");
}

// The hints follow the Shortcuts' `enabled` and `hint` (bindings): the frame after a change shows it.
TEST_F(KeyHintsTest, HintsFollowEnabledAndHint) {
    run(R"(
        s = state { on = true, label = "save" }
        root = Column {
            Shortcut { "Ctrl+S", hint = function() return s.label end, enabled = function() return s.on end,
                       onActivated = function() end },
            Shortcut { "F1", hint = "help", onActivated = function() end },
            KeyHints { id = "kh", width = 2000 },
        })");
    frames(3);
    EXPECT_EQ(shown("kh"), (Lines{"Ctrl+S save", "F1 help"}));
    run("s.label = 'save all'");
    frames(3);
    EXPECT_EQ(shown("kh"), (Lines{"Ctrl+S save all", "F1 help"}));
    run("s.on = false");
    frames(3);
    EXPECT_EQ(shown("kh"), (Lines{"F1 help"}));
}

// A hint whose key the focused control keeps goes while it does; one with another key shows that.
TEST_F(KeyHintsTest, HintsOfKeysTheFocusedControlKeepsGo) {
    run(R"(
        root = Column {
            Shortcut { "Space", hint = "play", onActivated = function() end },
            Shortcut { keys = { "Enter", "O" }, hint = "open", onActivated = function() end },
            Shortcut { "F1", hint = "help", onActivated = function() end },
            Button { "Go", id = "go" },
            KeyHints { id = "kh", width = 2000 },
        })");
    frames(3);
    EXPECT_EQ(shown("kh"), (Lines{"Space play", "Enter open", "F1 help"}));
    run("go:focus()");
    frames(4);
    EXPECT_EQ(shown("kh"), (Lines{"O open", "F1 help"}));
    ImGui::SetNavCursorVisible(false); // as after a click
    frames(2);
    EXPECT_EQ(shown("kh"), (Lines{"Space play", "Enter open", "F1 help"}));
}

// The hints follow every prop of a Shortcut (bindings) from the frame after a change: none is kept from before.
TEST_F(KeyHintsTest, HintsFollowKeysPriorityLabelAndScope) {
    run(R"(
        s = state { keys = "F5", priority = 0, label = "", scope = "layer", open = false, description = "" }
        root = Column {
            Shortcut { keys = function() return s.keys end, hint = "reload", priority = function() return s.priority end,
                       keyLabel = function() return s.label end, scope = function() return s.scope end,
                       description = function() return s.description end, onActivated = function() end },
            Shortcut { "F1", hint = "help", priority = 1, onActivated = function() end },
            KeyHints { id = "kh", width = 2000 },
            KeyHints { id = "list", orientation = "vertical" },
            Dialog { title = "D", open = bind(s, "open"), Text { "inside" } },
        })");
    frames(3);
    EXPECT_EQ(shown("kh"), (Lines{"F1 help", "F5 reload"}));
    run(R"(s.keys = "F6")");
    frames(2);
    EXPECT_EQ(shown("kh"), (Lines{"F1 help", "F6 reload"}));
    run("s.priority = 2");
    frames(2);
    EXPECT_EQ(shown("kh"), (Lines{"F6 reload", "F1 help"}));
    run(R"(s.label = "R")");
    frames(2);
    EXPECT_EQ(shown("kh"), (Lines{"R reload", "F1 help"}));
    // A vertical list shows the description: as wide as it, once there is one.
    const float narrow = hint("list", "reload").size.x;
    run(R"(s.description = "Loads the whole page again")");
    frames(3);
    EXPECT_EQ(shown("list"), (Lines{"R reload", "F1 help"}));
    EXPECT_GT(hint("list", "reload").size.x, narrow);
    // Under a Dialog the window's layer isn't on top: the hint shows once it is app-wide.
    run("s.open = true");
    frames(4);
    EXPECT_EQ(shown("kh"), Lines{});
    run(R"(s.scope = "app")");
    frames(2);
    EXPECT_EQ(shown("kh"), (Lines{"R reload"}));
}

// A Shortcut that is gone (collected) leaves the hints.
TEST_F(KeyHintsTest, ADestroyedShortcutLeavesTheHints) {
    run(R"(
        weak = setmetatable({}, { __mode = "v" })
        kh = KeyHints { id = "kh", width = 2000 }
        root = Column { Shortcut { "F5", id = "reloader", hint = "reload", onActivated = function() end },
                        Shortcut { "F1", hint = "help", onActivated = function() end }, kh }
        weak[1] = reloader)");
    frames(3);
    EXPECT_EQ(shown("kh"), (Lines{"F5 reload", "F1 help"}));
    run(R"(root = Column { Shortcut { "F1", hint = "help", onActivated = function() end }, kh }
           reloader = nil; collectgarbage(); collectgarbage())");
    frames(2);
    run("collectgarbage(); collectgarbage()");
    frames(2);
    check("weak[1] == nil");
    EXPECT_EQ(shown("kh"), (Lines{"F1 help"}));
}

// A hint pressed, then the list changed under the mouse before the release (another hint now where it was): the
// release runs the hint pressed or nothing, never the one now under the mouse.
TEST_F(KeyHintsTest, AReleaseAfterTheListChangedRunsNoOtherHint) {
    run(R"(
        s = state { first = false }
        ran = {}
        local function on(name) return function() ran[#ran + 1] = name end end
        root = Column {
            Shortcut { "F1", hint = "zero", priority = 5, enabled = function() return s.first end, onActivated = on("zero") },
            Shortcut { "F2", hint = "one", onActivated = on("one") },
            Shortcut { "F3", hint = "two", onActivated = on("two") },
            KeyHints { id = "kh", width = 2000 },
        })");
    frames(3);
    ASSERT_EQ(shown("kh"), (Lines{"F2 one", "F3 two"}));
    const KeyHints::Shown one = hint("kh", "one");
    const std::string at = std::format("{}, {}", one.min.x + 4.0f, one.min.y + one.size.y * 0.5f);
    run("ui.native.injectMouse(" + at + ")");
    frames(1);
    run("ui.native.injectMouse(" + at + ", true)");
    frames(1);
    run("s.first = true");
    frames(3);
    ASSERT_EQ(shown("kh"), (Lines{"F1 zero", "F2 one", "F3 two"}));
    ASSERT_LT(hint("kh", "zero").min.x, one.min.x + 4.0f); // now under the mouse
    run("ui.native.injectMouse(" + at + ", false)");
    frames(2);
    check("#ran == 0 or (#ran == 1 and ran[1] == 'one')");
}

// Inside `enabled = false` the hints show, and a click does nothing.
TEST_F(KeyHintsTest, ADisabledKeyHintsTakesNoClick) {
    run(R"(
        n = 0
        root = Column {
            Shortcut { "F5", hint = "reload", onActivated = function() n = n + 1 end },
            KeyHints { id = "kh", enabled = false },
        })");
    frames(3);
    ASSERT_EQ(shown("kh"), (Lines{"F5 reload"}));
    click("kh", "reload");
    check("n == 0");
}
