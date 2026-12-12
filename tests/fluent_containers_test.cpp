// The Fluent containers, messages, tables, charts and chrome (group C2 of the Fluent controls): a Card keeps
// Material's sizes and card stack with Fluent's colors, also when an error cuts its content short; a Dialog opens,
// closes on Escape and leaves its stacks balanced; the snackbar's action and close button work; the tooltip, divider,
// table, chart and the chrome hooks give Fluent's values; nothing reports a Lua error.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.color;
import imlui.lua.errors;
import imlui.skin.fluent.colors;
import imlui.skin;
import imlui.skin.fluent;
import imlui.skin.fluent.card;
import imlui.skin.fluent.common;
import imlui.skin.fluent.dialog;
import imlui.skin.fluent.snackbar;
import imlui.skin.fluent.tooltip;
import imlui.theme.dpi;
import imlui.theme.icons;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.widgets.card;
import imlui.features.charts.look;
import imlui.features.charts.looks.fluent;
import imlui.widgets.common;
import imlui.widgets.snackbar;
import imlui.widgets.surface;
import imlui.text.text;
import imlui.widgets.theme_access;
import imlui.test.headless_frame;
import imlui.controls;
import imlui.skin.material;

using namespace imlui;

namespace {

/// Records where it renders: a 1px item.
class Spot final : public Element {
public:
    static void declare(TypeBuilder<Spot>&) {}
    std::optional<ImVec2> intrinsicSize(const Frame&, float) override { return ImVec2{1.0f, 1.0f}; }
    void render(Frame&) override {
        m_pos = ImGui::GetCursorScreenPos();
        ImGui::Dummy({1.0f, 1.0f});
    }
    [[nodiscard]] ImVec2 pos() const { return m_pos; }

private:
    ImVec2 m_pos{};
};

/// A 40px high block; records the surface it renders on and how many cards are open around it; with `boom` set it
/// throws instead, cutting the render pass short.
class Block final : public Element {
public:
    static void declare(TypeBuilder<Block>& type) { type.property("boom", &Block::boom, &Block::setBoom); }
    std::optional<ImVec2> intrinsicSize(const Frame&, float) override { return ImVec2{10.0f, 40.0f}; }
    void render(Frame&) override {
        if (m_boom) throw std::runtime_error("block exploded");
        m_surface = widgets::surfaceColor();
        m_cards = widgets::cardDepth();
        ++m_renders;
        ImGui::Dummy({10.0f, 40.0f});
    }
    [[nodiscard]] bool boom() const { return m_boom; }
    void setBoom(bool on) { m_boom = on; }
    [[nodiscard]] Color surface() const { return m_surface; }
    [[nodiscard]] std::size_t cards() const { return m_cards; }
    [[nodiscard]] int renders() const { return m_renders; }

private:
    bool m_boom = false;
    Color m_surface{};
    std::size_t m_cards = 99;
    int m_renders = 0;
};

/// Runs `body` while it renders: what needs an ImGui frame and window (measuring text, resolving widths).
class Call final : public Element {
public:
    static void declare(TypeBuilder<Call>&) {}
    void render(Frame&) override {
        if (m_body) m_body();
        ImGui::Dummy({1.0f, 1.0f});
    }
    static inline std::function<void()> m_body;
};

bool hasError(std::string_view part) {
    return std::ranges::any_of(luaui::errors(),
                               [&](const std::string& e) { return e.find(part) != std::string::npos; });
}

class FluentContainersTest : public ::testing::Test {
protected:
    FluentContainersTest() {
        m_h.registerType<Spot>("Spot");
        m_h.registerType<Block>("Block");
        m_h.registerType<Call>("Call");
    }
    ~FluentContainersTest() override {
        Call::m_body = nullptr;
        setTheme(Theme{});
        applyPendingTheme();
    }

    void SetUp() override { applyTheme(R"(theme { design = "fluent" })"); }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    void applyTheme(std::string_view code) {
        run(code);
        ASSERT_TRUE(applyPendingTheme());
    }
    Spot* spot(std::string_view name) { return m_h.instance<Spot>(name); }
    Block* block(std::string_view name) { return m_h.instance<Block>(name); }
    /// `element`'s laid-out size between Spots in a Row and in a Column.
    ImVec2 laidOut(std::string_view element) {
        run(std::format(R"(
            a, b, c, d = Spot {{}}, Spot {{}}, Spot {{}}, Spot {{}}
            root = Column {{ spacing = 0, Row {{ spacing = 0, a, {0}, b }}, c, {0}, d }})",
                        element));
        m_h.renderFrames("root", 3);
        return {spot("b")->pos().x - spot("a")->pos().x - 1.0f, spot("d")->pos().y - spot("c")->pos().y - 1.0f};
    }
    /// Runs `body` inside a rendered frame.
    void inFrame(std::function<void()> body) {
        Call::m_body = std::move(body);
        run("call = Call {}");
        m_h.renderFrame("call");
        Call::m_body = nullptr;
    }
    [[nodiscard]] static const FluentSkin& fluentSkin() {
        const auto* f = dynamic_cast<const FluentSkin*>(&skin());
        EXPECT_NE(f, nullptr);
        return *f;
    }
    /// The active window whose name starts with `prefix`, or nullptr.
    static const ImGuiWindow* activeWindow(std::string_view prefix) {
        for (const ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
            if (std::string_view{w->Name}.starts_with(prefix) && (w->Active || w->WasActive)) return w;
        return nullptr;
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

// ------------------------------------------------------------------ Card

// The card's size is widgets::cardSize's: the content plus the padding on both sides; the tokens change its look (the
// corner radius), not its size.
TEST_F(FluentContainersTest, CardSizeFollowsThePadding) {
    const ImVec2 card = laidOut("Card { width = 200, Block {} }");
    EXPECT_FLOAT_EQ(card.x, 200.0f);
    EXPECT_FLOAT_EQ(card.y, 40.0f + 2.0f * dp(16));
    EXPECT_FLOAT_EQ(laidOut("Card { width = 200, padding = 4, Block {} }").y, 40.0f + 2.0f * dp(4));
    EXPECT_FLOAT_EQ(laidOut("Card { width = 200, height = 90, Block {} }").y, 90.0f);
    for (const char* variant : {"filled", "outlined"})
        EXPECT_FLOAT_EQ(laidOut(std::format(R"(Card {{ width = 200, variant = "{}", Block {{}} }})", variant)).y,
                        card.y)
            << variant;
    ImVec2 sized{};
    inFrame([&] { sized = fluentSkin().cardSize(200.0f, 16.0f, 0.0f, 40.0f); });
    EXPECT_FLOAT_EQ(sized.x, card.x);
    EXPECT_FLOAT_EQ(sized.y, card.y);

    applyTheme(R"(theme { design = "fluent", tokens = { density = 2, controlHeight = 50, overlayRadius = 2 } })");
    EXPECT_FLOAT_EQ(laidOut("Card { width = 200, Block {} }").y, card.y);
    // An unset width fills, as under Material.
    EXPECT_GT(laidOut("Card { Block {} }").x, 500.0f);
    EXPECT_TRUE(luaui::errors().empty());
}

// elevated: v9's filled card (neutralBackground1, shadow4, no stroke); filled: filled-alternative (neutralBackground2,
// shadow4); outlined: the surface and a neutralStroke1 stroke, no shadow. A translucent fill is pushed as the surface
// painted over what it is on, and a `color` replaces it.
TEST_F(FluentContainersTest, CardVariantsMapToFluentFills) {
    const fluent::Look look = fluentSkin().look();
    const fluent::Colors& c = look.colors;
    EXPECT_EQ(fluent::cardColors(look, CardVariant::Elevated).stroke.a, 0.0f);
    EXPECT_TRUE(fluent::cardColors(look, CardVariant::Elevated).shadow);
    EXPECT_EQ(fluent::cardColors(look, CardVariant::Filled).stroke.a, 0.0f);
    EXPECT_TRUE(fluent::cardColors(look, CardVariant::Filled).shadow);
    EXPECT_EQ(fluent::cardColors(look, CardVariant::Outlined).stroke, c.neutralStroke1);
    EXPECT_FALSE(fluent::cardColors(look, CardVariant::Outlined).shadow);
    for (const CardVariant v : {CardVariant::Elevated, CardVariant::Filled, CardVariant::Outlined})
        EXPECT_FLOAT_EQ(fluent::cardColors(look, v).fill.a, 1.0f);

    run(R"(
        e, f, o, x = Block {}, Block {}, Block {}, Block {}
        root = Column { Card { e }, Card { variant = "filled", f }, Card { variant = "outlined", o },
                        Card { color = "#ff0000", x } })");
    m_h.renderFrames("root", 2);
    const Color bg = Color::from(ImGui::GetStyle().Colors[ImGuiCol_WindowBg]);
    EXPECT_EQ(block("e")->surface(), overlay(bg, c.neutralBackground1.withAlpha(1.0f), c.neutralBackground1.a));
    EXPECT_EQ(block("f")->surface(), c.neutralBackground2);
    EXPECT_EQ(block("o")->surface(), bg);
    EXPECT_EQ(block("x")->surface(), (Color{1, 0, 0, 1}));
    EXPECT_EQ(block("e")->cards(), 1u);
    EXPECT_TRUE(luaui::errors().empty());
}

// An error inside a Fluent card cuts the render past endCard(): the card stack is md's, so the renderer's recovery
// drops the card and its surface like under Material.
TEST_F(FluentContainersTest, AnErrorInsideACardLeavesNoCardOrSurfaceBehind) {
    run(R"(
        boom = Block { boom = true } inside = Block {} outside = Block {}
        root = Column { Card { color = "#ff0000", inside, Card { boom } }, outside })");
    m_h.renderFrame("root");
    EXPECT_TRUE(hasError("block exploded"));
    EXPECT_EQ(widgets::surfaceDepth(), 0u);
    EXPECT_EQ(widgets::cardDepth(), 0u);
    luaui::clearErrors();
    run("boom.boom = false");
    m_h.renderFrames("root", 2);
    EXPECT_TRUE(luaui::errors().empty());
    EXPECT_EQ(block("inside")->surface(), (Color{1, 0, 0, 1}));
    EXPECT_EQ(block("inside")->cards(), 1u);
    EXPECT_EQ(block("boom")->cards(), 2u);
    EXPECT_EQ(block("outside")->cards(), 0u);
    EXPECT_EQ(block("outside")->surface(), Color::from(ImGui::GetStyle().Colors[ImGuiCol_WindowBg]));
}

// ------------------------------------------------------------------ Dialog

TEST_F(FluentContainersTest, DialogOpensClosesAndKeepsItsStacksBalanced) {
    run(R"(
        s = state { open = false }
        closed = 0
        inner = Block {}
        root = Column { Dialog { title = "Delete?", icon = "delete", open = bind(s, "open"),
                                 onClosed = function() closed = closed + 1 end, inner } })");
    m_h.renderFrames("root", 2);
    EXPECT_EQ(block("inner")->renders(), 0);
    run("s.open = true");
    m_h.renderFrames("root", 3);
    EXPECT_GE(block("inner")->renders(), 2);
    const fluent::Colors& c = fluentSkin().colors();
    EXPECT_EQ(block("inner")->surface(), c.neutralBackground1);
    EXPECT_EQ(widgets::surfaceDepth(), 0u); // popped by endDialog
    const ImGuiWindow* dlg = activeWindow("Delete?");
    ASSERT_NE(dlg, nullptr);
    EXPECT_FLOAT_EQ(dlg->WindowRounding, fluent::overlayRadius(fluentSkin().look()));
    EXPECT_GE(dlg->Size.x, dp(fluent::dialogMinWidth));
    EXPECT_LE(dlg->Size.x, dp(fluent::dialogMaxWidth));

    // Escape closes it: open = false is written back, onClosed runs; it renders while it exits (250ms), then not.
    run(R"(ui.native.injectKey("Escape", true); ui.native.injectKey("Escape", false))");
    m_h.renderFrames("root", 3);
    run("assert(s.open == false and closed == 1, 'closed ' .. closed)");
    const int exiting = block("inner")->renders();
    m_h.renderFrames("root", 2);
    EXPECT_GT(block("inner")->renders(), exiting);
    EXPECT_EQ(widgets::surfaceDepth(), 0u);
    m_h.renderFrames("root", 20); // past 250ms
    const int shown = block("inner")->renders();
    m_h.renderFrames("root", 2);
    EXPECT_EQ(block("inner")->renders(), shown);
    run("assert(closed == 1, 'closed ' .. closed)");

    // An error inside the open dialog: the stacks are unwound, the dialog still works afterwards.
    run("inner.boom = true; s.open = true");
    m_h.renderFrames("root", 2);
    EXPECT_TRUE(hasError("block exploded"));
    EXPECT_EQ(widgets::surfaceDepth(), 0u);
    EXPECT_EQ(widgets::cardDepth(), 0u);
    luaui::clearErrors();
    run("inner.boom = false");
    m_h.renderFrames("root", 3);
    EXPECT_EQ(block("inner")->surface(), c.neutralBackground1);
    EXPECT_TRUE(luaui::errors().empty());
}

// v9's DialogSurface: 24dp padding, borderRadiusXLarge (overlayRadius), no visible border (a shadow64), at most 600dp
// wide; the title (subtitle1: titleLarge) 8dp (DIALOG_GAP) above the content.
TEST_F(FluentContainersTest, DialogFollowsV9sMetrics) {
    run(R"(
        top = Spot {}
        long = string.rep("A long line of text that wraps. ", 40)
        root = Column { Dialog { title = "Title", open = true, top, Text { long } } })");
    m_h.renderFrames("root", 4);
    const ImGuiWindow* dlg = activeWindow("Title");
    ASSERT_NE(dlg, nullptr);
    EXPECT_FLOAT_EQ(dlg->WindowPadding.x, dp(24));
    EXPECT_FLOAT_EQ(dlg->WindowPadding.y, dp(24));
    EXPECT_FLOAT_EQ(dlg->WindowRounding, dp(8));
    EXPECT_FLOAT_EQ(dlg->WindowBorderSize, 0.0f);
    EXPECT_FLOAT_EQ(dlg->Size.x, dp(600));
    // The padding, the title's 28dp line, DIALOG_GAP.
    EXPECT_NEAR(spot("top")->pos().y - dlg->Pos.y, dp(24) + dp(28) + dp(8), 1.0f);
    EXPECT_EQ(fluent::dialogTitleStyle, TextStyle::TitleLarge);
    EXPECT_TRUE(luaui::errors().empty());
}

// v9's DialogActions: DIALOG_GAP (8dp) below the content, the actions 8dp apart (DialogActions' gap), end-aligned at
// the content's edge (the surface's padding, 24dp, inside the dialog's), or at its start (`position = "start"`).
TEST_F(FluentContainersTest, DialogActionsFollowV9sDialogActions) {
    run(R"(
        top = Spot {}
        a, b = Spot {}, Spot {}
        root = Column { Dialog { id = "dlg", title = "Title", open = true, top, actions = { a, b } } })");
    m_h.renderFrames("root", 4);
    const ImGuiWindow* dlg = activeWindow("Title");
    ASSERT_NE(dlg, nullptr);
    EXPECT_FLOAT_EQ(dlg->Size.x, dp(fluent::dialogMinWidth));
    const float right = dlg->Pos.x + dlg->Size.x - dp(24);
    EXPECT_FLOAT_EQ(spot("b")->pos().x + 1.0f, right);
    EXPECT_FLOAT_EQ(spot("b")->pos().x - spot("a")->pos().x, 1.0f + dp(8));
    EXPECT_FLOAT_EQ(spot("a")->pos().y, spot("top")->pos().y + 1.0f + dp(8));
    EXPECT_FLOAT_EQ(dlg->Pos.y + dlg->Size.y, spot("a")->pos().y + 1.0f + dp(24));
    const Skin::DialogActionsChrome chrome = skin().dialogActionsChrome();
    EXPECT_FLOAT_EQ(chrome.gap, dp(fluent::dialogGap));
    EXPECT_FLOAT_EQ(chrome.spacing, dp(8));

    run(R"(dlg.actionsPosition = "start")");
    m_h.renderFrames("root", 2);
    EXPECT_FLOAT_EQ(spot("a")->pos().x, spot("top")->pos().x);
    EXPECT_TRUE(luaui::errors().empty());
}

// ------------------------------------------------------------------ Snackbar

TEST_F(FluentContainersTest, SnackbarActionAndCloseWork) {
    // The action and the close button move shownAt back by the duration, to start the fade: the clock must be past
    // it (a negative shownAt hides the bar at once).
    m_h.advanceTime(1000.0);
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    fluent::SnackbarLayout l;
    inFrame([&] {
        l = fluent::snackbarLayout(fluentSkin().look(), {.message = "Saved", .action = "Undo", .closeIcon = true},
                                   display.x);
    });
    EXPECT_FLOAT_EQ(l.height, dp(46)); // a Toast: a 20dp line inside 12dp of padding and a 1dp border
    EXPECT_GE(l.width, dp(344));
    EXPECT_FLOAT_EQ(l.actionSize.y, dp(20)); // a link, on the first line
    EXPECT_FLOAT_EQ(l.closeSize.x, dp(32));
    EXPECT_GT(l.closePos.x, l.actionPos.x + l.actionSize.x);
    const ImVec2 bar{(display.x - l.width) * 0.5f, display.y - dp(16) - l.height};

    // Each bar is a new instance, so a new window, on top (the harness's window takes the front back when a focused
    // bar hides).
    for (const bool close : {true, false}) {
        run(R"(
            acted = 0
            snack = Snackbar { text = "Saved", actionText = "Undo", closable = true, duration = 60000,
                               onAction = function() acted = acted + 1 end }
            snack.shownAt = ui.time()
            before = snack.shownAt)");
        m_h.renderFrames("snack", 20); // past the slide-in
        const ImVec2 at = close ? ImVec2{bar.x + l.closePos.x + l.closeSize.x * 0.5f, bar.y + l.closePos.y + 16.0f}
                                : ImVec2{bar.x + l.actionPos.x + l.actionSize.x * 0.5f, bar.y + l.actionPos.y + 16.0f};
        m_h.click("snack", at.x, at.y, 2);
        // Either starts the fade (shownAt moves back); only the action fires onAction.
        run(std::format("assert(acted == {} and snack.shownAt < before, 'acted ' .. acted .. ', shownAt ' .. "
                        "snack.shownAt)",
                        close ? 0 : 1));
    }
    EXPECT_EQ(widgets::surfaceDepth(), 0u);
    EXPECT_TRUE(luaui::errors().empty());
}

// An onAction handler that shows the bar again (as ui.snackbar() does, setting shownAt) keeps it shown: the fade the
// action starts is written to shownAt before the handler runs, not over what it set.
TEST_F(FluentContainersTest, ASnackbarShownAgainByItsActionStaysShown) {
    m_h.advanceTime(1000.0);
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    fluent::SnackbarLayout l;
    inFrame(
        [&] { l = fluent::snackbarLayout(fluentSkin().look(), {.message = "Saved", .action = "Undo"}, display.x); });
    const ImVec2 bar{(display.x - l.width) * 0.5f, display.y - dp(16) - l.height};
    run(R"(
        snack = Snackbar { text = "Saved", actionText = "Undo", duration = 60000,
                           onAction = function(self) self.shownAt = ui.time(); again = self.shownAt end }
        snack.shownAt = ui.time())");
    m_h.renderFrames("snack", 20); // past the slide-in
    m_h.click("snack", bar.x + l.actionPos.x + l.actionSize.x * 0.5f, bar.y + l.actionPos.y + 16.0f, 2);
    run("assert(again and snack.shownAt == again, 'shownAt ' .. snack.shownAt .. ', again ' .. tostring(again))");
    m_h.renderFrames("snack", 2);
    run("assert(snack.shownAt == again, 'shownAt ' .. snack.shownAt)");
    EXPECT_TRUE(luaui::errors().empty());
}

// A long message wraps like md::snackbar's (in the message's Semibold): the toast grows by 20dp a line.
TEST_F(FluentContainersTest, ALongSnackbarMessageWraps) {
    const std::string words = [] {
        std::string s;
        for (int i = 0; i < 60; ++i)
            s += "word ";
        return s;
    }();
    fluent::SnackbarLayout l;
    inFrame([&] { l = fluent::snackbarLayout(fluentSkin().look(), {.message = words, .action = "Undo"}, 800.0f); });
    ASSERT_GT(l.lines.size(), 1u);
    EXPECT_FLOAT_EQ(l.width, widgets::snackbarWidth(dp(10000), 800.0f));
    EXPECT_FLOAT_EQ(l.height, static_cast<float>(l.lines.size()) * dp(20) + 2.0f * dp(13));
}

// v9's ToastTitle intents: the icon (the Regular icon nearest v9's Filled one in the bundled subset) and its color.
TEST_F(FluentContainersTest, ToastIntentsTakeV9sIconsAndColors) {
    const fluent::Colors& c = fluentSkin().colors();
    EXPECT_EQ(fluent::toastIntentIcon(ToastIntent::Info), "info");
    EXPECT_EQ(fluent::toastIntentIcon(ToastIntent::Success), "checkmark_circle");
    EXPECT_EQ(fluent::toastIntentIcon(ToastIntent::Warning), "warning");
    EXPECT_EQ(fluent::toastIntentIcon(ToastIntent::Error), "dismiss_circle");
    EXPECT_EQ(fluent::toastIntentColor(c, ToastIntent::Info), c.neutralForeground2);
    EXPECT_EQ(fluent::toastIntentColor(c, ToastIntent::Success), c.statusSuccess.foreground1);
    EXPECT_EQ(fluent::toastIntentColor(c, ToastIntent::Warning), c.statusWarning.foreground1);
    EXPECT_EQ(fluent::toastIntentColor(c, ToastIntent::Error), c.statusDanger.foreground1);
}

// v9's ToastBody: below the title, 6dp down, in the title's column; the wider of the two sizes the toast, and a long
// body wraps there like the title.
TEST_F(FluentContainersTest, AToastBodyLiesBelowTheTitle) {
    fluent::SnackbarLayout l, plain, wide;
    const std::string words = [] {
        std::string s;
        for (int i = 0; i < 60; ++i)
            s += "word ";
        return s;
    }();
    inFrame([&] {
        const fluent::Look& look = fluentSkin().look();
        plain = fluent::snackbarLayout(look, {.message = "Saved", .action = "Undo"}, 800.0f);
        l = fluent::snackbarLayout(look, {.message = "Saved", .body = "3 files", .action = "Undo"}, 800.0f);
        wide = fluent::snackbarLayout(look, {.message = "Saved", .body = words}, 800.0f);
    });
    ASSERT_EQ(l.bodyLines.size(), 1u);
    EXPECT_TRUE(plain.bodyLines.empty());
    EXPECT_EQ(l.bodyLines[0], "3 files");
    EXPECT_FLOAT_EQ(l.bodyFirstLineCenter, l.firstLineCenter + dp(20) + dp(6));
    EXPECT_FLOAT_EQ(l.height, plain.height + dp(6) + dp(20));
    EXPECT_FLOAT_EQ(l.width, plain.width);
    EXPECT_FLOAT_EQ(l.actionPos.y, plain.actionPos.y); // the action stays on the title's line
    ASSERT_GT(wide.bodyLines.size(), 1u);
    EXPECT_EQ(wide.lines.size(), 1u);
    EXPECT_FLOAT_EQ(wide.width, widgets::snackbarWidth(dp(10000), 800.0f));
    EXPECT_FLOAT_EQ(wide.height, 2.0f * dp(13) + dp(20) + dp(6) + static_cast<float>(wide.bodyLines.size()) * dp(20));
}

// `intent` and `body` reach the drawing: the error icon in statusDanger.foreground1, the body under the title. An
// unknown intent is reported; ui.snackbar passes both options on.
TEST_F(FluentContainersTest, ASnackbarDrawsItsIntentAndBody) {
    m_h.advanceTime(1000.0);
    run(R"(snack = Snackbar { text = "Saved", body = "3 files", intent = "error", duration = 60000 }
           snack.shownAt = ui.time())");
    m_h.renderFrames("snack", 60); // past the fade-in
    const ImGuiWindow* bar = nullptr;
    for (const ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
        if (std::string_view{w->Name}.find("snackbar") != std::string_view::npos && w->WasActive) bar = w;
    ASSERT_NE(bar, nullptr);
    const fluent::Colors& c = fluentSkin().colors();
    const auto has = [&](Color color) {
        const ImU32 col = widgets::col(color);
        return std::ranges::any_of(bar->DrawList->VtxBuffer, [&](const ImDrawVert& v) { return v.col == col; });
    };
    EXPECT_TRUE(has(c.statusDanger.foreground1));
    EXPECT_FALSE(has(c.neutralForeground2)); // not the info icon's
    run(R"(assert(snack.intent == "error" and snack.body == "3 files"))");
    EXPECT_TRUE(luaui::errors().empty());

    run(R"(snack.intent = "bogus")");
    m_h.renderFrame("snack");
    EXPECT_TRUE(hasError("bogus"));
    luaui::clearErrors();

    run(R"(ui.snackbar("Hi", { body = "More", intent = "warning" })
           local s = ui.__overlays[1]
           assert(s.body == "More" and s.intent == "warning", s.body .. " " .. s.intent)
           ui.snackbar("Again")
           assert(s.body == "" and s.intent == "info", s.body .. " " .. s.intent))");
    EXPECT_TRUE(luaui::errors().empty());
}

// ------------------------------------------------------------------ Tooltip, divider, table, chart, chrome

TEST_F(FluentContainersTest, TooltipIsAFlyout) {
    run(R"(a = Spot {}; root = Column { spacing = 0, a, Button { "Hover", width = 100, tooltip = "A tip" } })");
    m_h.renderFrames("root", 2);
    const ImVec2 at = spot("a")->pos();
    run(std::format("ui.native.injectMouse({}, {})", at.x + 50.0f, at.y + 1.0f + dp(16)));
    for (int i = 0; i < 90 && !activeWindow("##Tooltip"); ++i)
        m_h.renderFrame("root");
    const ImGuiWindow* tip = activeWindow("##Tooltip");
    ASSERT_NE(tip, nullptr);
    EXPECT_FLOAT_EQ(tip->WindowRounding, fluent::controlRadius(fluentSkin().look()));
    EXPECT_FLOAT_EQ(tip->WindowBorderSize, 0.0f); // Fluent's border is transparent: a shadow8 instead
    EXPECT_TRUE(luaui::errors().empty());
}

// v9's Tooltip appearance="inverted": neutralBackgroundStatic with neutralForegroundStaticInverted text, dark in both
// themes; "normal" (and unset) neutralBackground1. Another value is reported and draws "normal".
TEST_F(FluentContainersTest, AnInvertedTooltipIsDarkInBothThemes) {
    for (const bool dark : {false, true}) {
        applyTheme(std::format(R"(theme {{ design = "fluent", dark = {} }})", dark));
        const fluent::Colors& c = fluentSkin().colors();
        EXPECT_EQ(fluent::tooltipColors(c, TooltipAppearance::Inverted).fill, fluent::grey(dark ? 24 : 20));
        EXPECT_EQ(fluent::tooltipColors(c, TooltipAppearance::Inverted).text, fluent::grey(100));
        EXPECT_EQ(fluent::tooltipColors(c, TooltipAppearance::Normal).fill, c.neutralBackground1);
        for (const std::string_view appearance : {"inverted", "normal", "bogus"}) {
            run(std::format(R"(a = Spot {{}}; root = Column {{ spacing = 0, a,
                    Button {{ "Hover", width = 100, tooltip = "A tip", tooltipAppearance = "{}" }} }})",
                            appearance));
            m_h.renderFrames("root", 2);
            const ImVec2 at = spot("a")->pos();
            run(std::format("ui.native.injectMouse({}, {})", at.x + 50.0f, at.y + 1.0f + dp(16)));
            for (int i = 0; i < 90 && !activeWindow("##Tooltip"); ++i)
                m_h.renderFrame("root");
            const ImGuiWindow* tip = activeWindow("##Tooltip");
            ASSERT_NE(tip, nullptr);
            const Color fill = appearance == "inverted" ? c.neutralBackgroundStatic : c.neutralBackground1;
            const ImU32 col = widgets::col(fill);
            EXPECT_TRUE(
                std::ranges::any_of(tip->DrawList->VtxBuffer, [&](const ImDrawVert& v) { return v.col == col; }))
                << appearance << (dark ? " dark" : " light");
            EXPECT_EQ(hasError("bogus"), appearance == "bogus");
            run("ui.native.injectMouse(-100, -100)");
            m_h.renderFrames("root", 2);
        }
        luaui::clearErrors();
    }
}

TEST_F(FluentContainersTest, DividerTableAndChartKeepTheirSizes) {
    EXPECT_FLOAT_EQ(laidOut("Divider { width = 120 }").y, dp(1));
    inFrame([&] {
        EXPECT_FLOAT_EQ(fluentSkin().dividerSize(120.0f).y, md::dividerSize(120.0f).y);
        charts::ChartOptions o;
        o.width = 0.0f;
        EXPECT_FLOAT_EQ(charts::FluentChartLook{}.chartSize(o).x, dp(320));
        EXPECT_FLOAT_EQ(charts::FluentChartLook{}.chartSize(o).y, dp(160));
    });
    // Everything renders under Fluent, hovered too (the chart's readout).
    run(R"(
        root = Column {
            Divider { inset = 8 }, Separator { text = "Section" }, Link { text = "Docs", url = "" },
            TopAppBar { title = "Title", variant = "large" },
            Plot { values = { 1, 4, 2, 0/0, 3 }, title = "Lines", width = 300 },
            Plot { values = { 1, 4, 2 }, kind = "bars", width = 300 },
            Table { columns = { "A", "B" }, rows = { { 1, 2 }, { 3, 4 } }, currentRow = 1 },
            Table { columns = { "A" }, rows = { { "x" } }, outlined = false } })");
    m_h.renderFrames("root", 3);
    for (float y = 0.0f; y < 600.0f; y += 40.0f) {
        run(std::format("ui.native.injectMouse(150, {})", y));
        m_h.renderFrame("root");
    }
    EXPECT_EQ(widgets::surfaceDepth(), 0u);
    EXPECT_EQ(widgets::cardDepth(), 0u);
    EXPECT_TRUE(luaui::errors().empty());
}

// The navigation icon is centered in the 48dp row by Fluent's icon button height, as the title and the actions (it
// sat at the row's top, placed as Material's 48dp button): its lower edge takes the click.
TEST_F(FluentContainersTest, TopAppBarCentersTheNavigationIcon) {
    run(R"(
        navigations = 0
        a = Spot {}
        root = Column { spacing = 0, a, TopAppBar { title = "T", navigationIcon = "menu", width = 300,
                                                    onNavigation = function() navigations = navigations + 1 end } })");
    m_h.renderFrames("root", 2);
    ImVec2 size;
    inFrame([&] { size = fluentSkin().iconButtonSize(); });
    ASSERT_LT(size.y, dp(48) - 4.0f);
    const ImVec2 bar{spot("a")->pos().x, spot("a")->pos().y + 1.0f};
    m_h.click("root", bar.x + dp(4) + size.x * 0.5f, bar.y + (dp(48) + size.y) * 0.5f - 2.0f, 2);
    run("assert(navigations == 1, 'navigations ' .. navigations)");
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(FluentContainersTest, ChromeHooksGiveFluentValues) {
    const FluentSkin& f = fluentSkin();
    const fluent::Look look = f.look();
    const fluent::Colors& c = look.colors;
    const Skin::TableChrome table = f.tableChrome();
    EXPECT_EQ(table.border, c.neutralStroke2);
    EXPECT_EQ(table.header, c.subtleBackgroundSelected);
    EXPECT_EQ(table.selectedText, c.neutralForeground1);
    EXPECT_FLOAT_EQ(table.cellPaddingX, dp(8));  // v9's spacingHorizontalS
    EXPECT_FLOAT_EQ(table.headerHeight, dp(32)); // a header cell's minHeight
    EXPECT_FLOAT_EQ(table.rowHeight, dp(44));    // TableCell's medium height
    for (const auto& [name, variant, height] :
         {std::tuple{"small", TopAppBarVariant::Small, 48.0f}, std::tuple{"center", TopAppBarVariant::Center, 48.0f},
          std::tuple{"medium", TopAppBarVariant::Medium, 104.0f},
          std::tuple{"large", TopAppBarVariant::Large, 128.0f}}) {
        const Skin::TopAppBarChrome bar = f.topAppBarChrome(variant);
        EXPECT_FLOAT_EQ(bar.rowHeight, dp(48)) << name;
        EXPECT_FLOAT_EQ(bar.height, dp(height)) << name;
        EXPECT_EQ(bar.title, c.neutralForeground1);
    }
    EXPECT_EQ(f.separatorTextColor(), c.neutralForeground2);
    EXPECT_EQ(f.linkColor(), std::optional<Color>{c.brandForeground1});
    EXPECT_FLOAT_EQ(laidOut(R"(TopAppBar { title = "T", width = 300 })").y, dp(48));

    // A Table without its own rowHeight takes the skin's.
    run(R"(
        a, b, c, d = Spot {}, Spot {}, Spot {}, Spot {}
        root = Column { spacing = 0, a, Table { columns = { "A" }, rows = { { 1 }, { 2 } }, outlined = false }, b,
                        c, Table { columns = { "A" }, rows = { { 1 }, { 2 } }, outlined = false, rowHeight = 30 }, d })");
    m_h.renderFrames("root", 3);
    const auto height = [&](const char* from, const char* to) {
        return spot(to)->pos().y - spot(from)->pos().y - 1.0f;
    };
    EXPECT_NEAR(height("a", "b"), dp(32) + 2.0f * dp(44), 2.0f);
    EXPECT_NEAR(height("c", "d"), dp(32) + 2.0f * dp(30), 2.0f);

    // The tokens reach the table: the header and row heights.
    applyTheme(R"(theme { design = "fluent", tokens = { controlHeight = 40, paddingX = 20, density = 1.5 } })");
    EXPECT_FLOAT_EQ(fluentSkin().tableChrome().cellPaddingX, dp(8));
    EXPECT_FLOAT_EQ(fluentSkin().tableChrome().headerHeight, dp(60));
    EXPECT_FLOAT_EQ(fluentSkin().tableChrome().rowHeight, dp(60 + 18));
    EXPECT_TRUE(luaui::errors().empty());
}
