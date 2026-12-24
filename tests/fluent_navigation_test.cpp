// The Fluent navigation: drawer, rail and bar destinations, tabs and the modal drawer. Their sizes follow the tokens
// (density included), fixed widths resolve, clicks select like under Material (disabled ones don't), the tab bar's
// variants pick their tabs, the drawer opens, closes on Escape and on the smoke, and the chrome hooks give Fluent's
// container colors.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.draw.primitives;
import imlui.lua.errors;
import imlui.skin.fluent.colors;
import imlui.skin;
import imlui.skin.fluent;
import imlui.skin.fluent.common;
import imlui.skin.fluent.navigation;
import imlui.skin.fluent.tabs;
import imlui.theme.dpi;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.widgets.common;
import imlui.skin.material.tabs;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

/// Records where it renders, and how often: a 1px item.
class Spot final : public Element {
public:
    static void declare(TypeBuilder<Spot>&) {}
    std::optional<ImVec2> intrinsicSize(const Frame&, float) override { return ImVec2{1.0f, 1.0f}; }
    void render(Frame&) override {
        m_pos = ImGui::GetCursorScreenPos();
        ++m_renders;
        ImGui::Dummy({1.0f, 1.0f});
    }
    [[nodiscard]] ImVec2 pos() const { return m_pos; }
    [[nodiscard]] int renders() const { return m_renders; }

private:
    ImVec2 m_pos{};
    int m_renders = 0;
};

/// What InFrame runs when it renders: calls that need a current ImGui window (a size resolving a width).
std::function<void()> inFrameCall;

/// Runs inFrameCall while it renders.
class InFrame final : public Element {
public:
    static void declare(TypeBuilder<InFrame>&) {}
    void render(Frame&) override {
        if (inFrameCall) inFrameCall();
    }
};

class FluentNavigationTest : public ::testing::Test {
protected:
    FluentNavigationTest() {
        m_h.registerType<Spot>("Spot");
        m_h.registerType<InFrame>("InFrame");
    }
    ~FluentNavigationTest() override {
        setTheme(Theme{});
        applyPendingTheme();
    }

    void SetUp() override { applyTheme(R"(theme { design = "fluent" })"); }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    void check(std::string_view expr) { EXPECT_EQ(m_h.run("assert(" + std::string{expr} + ")"), "") << expr; }
    void applyTheme(std::string_view code) {
        run(code);
        ASSERT_TRUE(applyPendingTheme());
        ASSERT_EQ(skin().name(), "fluent");
    }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    void click(ImVec2 at) { m_h.click("root", at.x, at.y); }
    /// Runs `f` inside a frame (in the root window), where the layout functions have a window.
    void inFrame(std::function<void()> f) {
        inFrameCall = std::move(f);
        run("root = InFrame {}");
        frames(1);
        inFrameCall = {};
    }
    void pressEscape() {
        run(R"(ui.native.injectKey("Escape", true); ui.native.injectKey("Escape", false))");
        frames(3);
    }
    [[nodiscard]] const Spot& spot(std::string_view name) {
        const Spot* s = m_h.instance<Spot>(name);
        EXPECT_NE(s, nullptr) << name;
        return *s;
    }
    float across(std::string_view a, std::string_view b) { return spot(b).pos().x - spot(a).pos().x - 1.0f; }
    float down(std::string_view a, std::string_view b) { return spot(b).pos().y - spot(a).pos().y - 1.0f; }
    ImVec2 laidOut(std::string_view element) {
        run(std::format(R"(
            a, b, c, d = Spot {{}}, Spot {{}}, Spot {{}}, Spot {{}}
            root = Column {{ spacing = 0, Row {{ spacing = 0, a, {0}, b }}, c, {0}, d }})",
                        element));
        frames(2);
        return {across("a", "b"), down("c", "d")};
    }
    [[nodiscard]] static fluent::Look look() { return dynamic_cast<const FluentSkin&>(skin()).look(); }
    void expectNoErrors() { EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front(); }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

// Drawer item: v9's 40dp NavItem and the drawer body's 2dp row gap, 260dp natural width (NavDrawer's), scaled by the
// density; rail: controlHeight + 24dp; bar: the NavigationBar's 80dp.
TEST_F(FluentNavigationTest, DestinationSizesFollowTheTokens) {
    EXPECT_FLOAT_EQ(laidOut(R"(NavigationItem { icon = "home", "Home", width = 200 })").y, dp(42));
    EXPECT_FLOAT_EQ(laidOut(R"(NavigationItem { icon = "home", "Home", width = 200 })").x, 200.0f);
    inFrame([] { EXPECT_FLOAT_EQ(skin().navigationItemSize(0).x, dp(260)); });
    EXPECT_FLOAT_EQ(skin().navigationRailItemSize(80).y, dp(56));
    EXPECT_FLOAT_EQ(skin().navigationRailItemSize(80).x, 80.0f);
    EXPECT_FLOAT_EQ(skin().navigationBarItemSize(100).y, dp(80));
    EXPECT_FLOAT_EQ(skin().navigationBarItemSize(100).x, 100.0f);

    applyTheme(R"(theme { design = "fluent", tokens = { controlHeight = 40 } })");
    EXPECT_FLOAT_EQ(laidOut(R"(NavigationItem { icon = "home", "Home", width = 200 })").y, dp(42));
    EXPECT_FLOAT_EQ(skin().navigationRailItemSize(80).y, dp(64));
    applyTheme(R"(theme { design = "fluent", tokens = { controlHeight = 30, density = 2 } })");
    EXPECT_FLOAT_EQ(laidOut(R"(NavigationItem { icon = "home", "Home", width = 200 })").y, dp(84));
    EXPECT_FLOAT_EQ(skin().navigationRailItemSize(80).y, dp(60 + 48));
    EXPECT_FLOAT_EQ(skin().navigationBarItemSize(100).y, dp(80));
    expectNoErrors();
}

// A short label under an icon: broken at spaces into the lines asked for, a word too long for a line cut, the rest of a
// label too long for the last line cut with an ellipsis.
TEST_F(FluentNavigationTest, WrapLinesBreaksAtSpacesAndCutsTheLastLine) {
    inFrame([] {
        constexpr TextStyle style = TextStyle::LabelMedium;
        const float width = draw::measure(style, "Dates &").x + 1.0f;
        EXPECT_TRUE(draw::wrapLines(style, "", width, 2).empty());
        EXPECT_EQ(draw::wrapLines(style, "Dates", width, 2), (std::vector<std::string>{"Dates"}));
        EXPECT_EQ(draw::wrapLines(style, "Dates & colors", width, 2), (std::vector<std::string>{"Dates &", "colors"}));
        EXPECT_EQ(draw::wrapLines(style, "Dates & colors", width, 1),
                  (std::vector<std::string>{draw::fitText(style, "Dates & colors", width)}));
        const auto three = draw::wrapLines(style, "Dates & colors and more of them", width, 2);
        ASSERT_EQ(three.size(), 2u);
        EXPECT_EQ(three[0], "Dates &");
        EXPECT_TRUE(three[1].ends_with(draw::ellipsis(style))) << three[1];
        EXPECT_LE(draw::measure(style, three[1]).x, width);
        const auto word = draw::wrapLines(style, "Supercalifragilistic word", width, 2);
        ASSERT_EQ(word.size(), 2u);
        EXPECT_TRUE(word[0].ends_with(draw::ellipsis(style))) << word[0];
        EXPECT_EQ(word[1], "word");
    });
}

// LongWord::Break: a word too long for a line is broken where the line is full and goes on on the next one, whole while
// the lines hold it; the last line is still cut with an ellipsis. A line it fits on alone is never broken.
TEST_F(FluentNavigationTest, WrapLinesCanBreakALongWord) {
    inFrame([] {
        constexpr TextStyle style = TextStyle::LabelMedium;
        constexpr auto brk = draw::LongWord::Break;
        const float width = draw::measure(style, "Dates &").x + 1.0f;
        EXPECT_EQ(draw::wrapLines(style, "Dates & colors", width, 2, brk),
                  (std::vector<std::string>{"Dates &", "colors"}));
        const std::string word = "Supercalifragilistic";
        const auto lines = draw::wrapLines(style, word + " word", width, 8, brk);
        ASSERT_GE(lines.size(), 3u);
        std::string joined;
        for (const std::string& line : lines) {
            EXPECT_LE(draw::measure(style, line).x, width) << line;
            EXPECT_FALSE(line.ends_with(draw::ellipsis(style))) << line;
            joined += line;
        }
        std::erase(joined, ' '); // the rest of the word may share its line with "word"
        EXPECT_EQ(joined, word + "word");
        const auto cut = draw::wrapLines(style, word, width, 2, brk);
        ASSERT_EQ(cut.size(), 2u);
        EXPECT_FALSE(cut[0].ends_with(draw::ellipsis(style))) << cut[0];
        EXPECT_TRUE(cut[1].ends_with(draw::ellipsis(style))) << cut[1];   // too long for two lines
        EXPECT_EQ(draw::wrapLines(style, word, 0.5f, 2, brk).size(), 1u); // not a character fits: cut, nothing left
    });
}

// A Fluent rail label with a word a little too wide for the rail is one line at a smaller size, no smaller than
// caption2's 10dp and in whole pixels, in an item as high as any one-line one; at each scale.
TEST_F(FluentNavigationTest, ARailLabelALittleTooWideIsDrawnSmaller) {
    for (const float scale : {1.0f, 1.25f, 1.5f, 2.0f}) {
        SCOPED_TRACE(scale);
        setContentScale(scale);
        reapplyTheme();
        inFrame([] {
            constexpr TextStyle strong = TextStyle::LabelMedium;
            const float width = dp(80), room = width - 2.0f * dp(fluent::plateInsetX + 2.0f);
            const float one = skin().navigationRailItemSize(width).y;
            for (const std::string_view label :
                 {"Notifications", "Applications", "Organization", "Subscriptions", "Configuration"}) {
                SCOPED_TRACE(label);
                EXPECT_GT(draw::measure(strong, label).x, room);
                const fluent::NavItemLabel l = fluent::railLabel(label, width);
                EXPECT_EQ(l.whole, label);
                EXPECT_LE(l.wholeWidth, room);
                EXPECT_LT(l.size, fontSize(strong));
                EXPECT_GE(l.size, 10.0f - 0.001f);
                EXPECT_NEAR(fontPixels(l.size), std::round(fontPixels(l.size)), 0.01f);
                EXPECT_FLOAT_EQ(skin().navigationRailItemSize(width, label).y, one);
            }
            // With more words: small enough for the widest one, wrapped at the space.
            const fluent::NavItemLabel two = fluent::railLabel("My Notifications", width);
            EXPECT_EQ(two.wrapped, (std::vector<std::string>{"My", "Notifications"}));
            EXPECT_GT(two.size, 0.0f);
        });
    }
    setContentScale(1.0f);
    expectNoErrors();
}

// What fits, on one line or wrapped at spaces, keeps the label's size, a cut last line too; a word too wide even at the
// smallest size is broken across two lines at the label's size.
TEST_F(FluentNavigationTest, OtherRailLabelsKeepTheirSize) {
    inFrame([] {
        constexpr TextStyle strong = TextStyle::LabelMedium;
        const float width = dp(80), room = width - 2.0f * dp(fluent::plateInsetX + 2.0f);
        const fluent::NavItemLabel fits = fluent::railLabel("Preferences", width);
        EXPECT_EQ(fits.whole, "Preferences");
        EXPECT_FLOAT_EQ(fits.size, 0.0f);
        for (const std::string_view label : {"Dates & colors", "Dates & colors and many more things than that"}) {
            const fluent::NavItemLabel l = fluent::railLabel(label, width);
            EXPECT_EQ(l.wrapped, draw::wrapLines(strong, label, room, 2)) << label;
            EXPECT_FLOAT_EQ(l.size, 0.0f) << label;
        }
        const fluent::NavItemLabel broken = fluent::railLabel("Recommendations", width);
        ASSERT_EQ(broken.wrapped.size(), 2u);
        EXPECT_EQ(broken.wrapped[0] + broken.wrapped[1], "Recommendations");
        EXPECT_FLOAT_EQ(broken.size, 0.0f);
        EXPECT_FLOAT_EQ(skin().navigationRailItemSize(width, "Recommendations").y,
                        skin().navigationRailItemSize(width).y + draw::measure(strong, "Ag").y);
    });
    expectNoErrors();
}

// The glyphs drawn for a shrunk label, selected or not: the same size (the capital's height) and inside the room.
TEST_F(FluentNavigationTest, AShrunkRailLabelIsDrawnAtOneSizeSelectedOrNot) {
    setContentScale(2.0f); // whole pixels tell the sizes apart
    reapplyTheme();
    inFrame([] {
        const float width = dp(80), inset = dp(fluent::plateInsetX + 2.0f);
        const auto drawn = [&](const char* id, std::string_view label, bool selected) {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const int from = dl->VtxBuffer.Size;
            skin().navigationRailItem(id, "", label, selected, "", width);
            // The text's vertices: the shapes' have the white pixel's coordinates.
            const ImVec2 white = ImGui::GetFontTexUvWhitePixel();
            ImRect ink{{1e9f, 1e9f}, {-1e9f, -1e9f}};
            for (int i = from; i < dl->VtxBuffer.Size; ++i)
                if (const ImDrawVert& v = dl->VtxBuffer[i]; v.uv.x != white.x || v.uv.y != white.y) ink.Add(v.pos);
            EXPECT_GE(ink.Min.x, p.x + inset - 1.0f) << label;
            EXPECT_LE(ink.Max.x, p.x + width - inset + 1.0f) << label;
            return ink.GetHeight();
        };
        const float on = drawn("on", "Configuration", true), off = drawn("off", "Configuration", false);
        EXPECT_NEAR(on, off, 1.0f); // the two faces' hinting
        EXPECT_LT(on, drawn("full", "Config", true));
    });
    setContentScale(1.0f);
    expectNoErrors();
}

// Under both designs a rail destination's label too wide for it wraps to a second line, the destination a line taller,
// and no taller for a label longer still (its second line is cut); a short label keeps the one-line height.
TEST_F(FluentNavigationTest, ARailDestinationWrapsALongLabelUnderBothDesigns) {
    for (const std::string_view design : {"fluent", "material"}) {
        run(std::format(R"(theme {{ design = "{}" }})", design));
        ASSERT_TRUE(applyPendingTheme());
        ASSERT_EQ(skin().name(), design);
        inFrame([design] {
            const float width = dp(80);
            const float one = skin().navigationRailItemSize(width).y;
            EXPECT_FLOAT_EQ(skin().navigationRailItemSize(width, "Home").y, one) << design;
            EXPECT_FLOAT_EQ(skin().navigationRailItemSize(width, "").y, one) << design;
            const float two = skin().navigationRailItemSize(width, "Dates & colors and things").y;
            EXPECT_GT(two, one) << design;
            EXPECT_FLOAT_EQ(skin().navigationRailItemSize(width, "Dates & colors and many more things than that").y,
                            two)
                << design;
        });
    }
    expectNoErrors();
}

TEST_F(FluentNavigationTest, DrawerItemsClickAndDisable) {
    run(R"(
        clicks = 0
        a, b = Spot {}, Spot {}
        root = Column { spacing = 0,
            a, NavigationItem { icon = "home", "Home", badge = "3", selected = true,
                                onClicked = function() clicks = clicks + 1 end },
            b, NavigationItem { icon = "home", "Off", badge = ".", enabled = false,
                                onClicked = function() clicks = clicks + 10 end } })");
    frames(2);
    click({600.0f, spot("a").pos().y + 1.0f + dp(20)}); // fills the width
    check("clicks == 1");
    click({100.0f, spot("b").pos().y + 1.0f + dp(20)});
    check("clicks == 1");
    expectNoErrors();
}

TEST_F(FluentNavigationTest, BarAndRailDestinationsSelect) {
    run(R"(
        s = state { bar = 1, rail = 1 }
        local function item(key, i, name)
            return NavigationItem { icon = "home", text = name, badge = i == 2 and "5" or "",
                selected = function() return s[key] == i end, onClicked = function() s[key] = i end } end
        a, r = Spot {}, Spot {}
        root = Column { spacing = 0,
            a, NavigationBar { width = 400, item("bar", 1, "One"), item("bar", 2, "Two"), item("bar", 3, "Three"),
                               item("bar", 4, "Four") },
            r, NavigationRail { height = 400, spacing = 0, item("rail", 1, "A"), item("rail", 2, "B") } })");
    frames(2);
    const ImVec2 bar = spot("a").pos();
    click({bar.x + 1.0f + 250.0f, bar.y + 1.0f + dp(40)}); // the third 100px cell
    check("s.bar == 3");
    // The rail's destinations start 12dp below its top; the second one is a rail item's height lower.
    const ImVec2 rail = spot("r").pos();
    click({rail.x + 1.0f + dp(40), rail.y + 1.0f + dp(12) + dp(56) + dp(28)});
    check("s.rail == 2");
    check("s.bar == 3");
    expectNoErrors();
}

// Both variants (v9's TabList, medium): controlHeight + 12dp (44dp), the tabs share the width; a click picks a tab
// two-way.
TEST_F(FluentNavigationTest, TabsPickTheirTabInBothVariants) {
    const std::vector<TabInfo> items{{"One", ""}, {"Second", "home"}};
    inFrame([&] {
        const fluent::Look l = look();
        EXPECT_FLOAT_EQ(fluent::tabsSize(l, items, false, 300).y, dp(44));
        EXPECT_FLOAT_EQ(fluent::tabsSize(l, items, true, 300).x, 300.0f);
        // Natural: each tab as wide as the widest content (measured Semibold, the selected label's; the icon 6dp
        // before it) plus 12dp on both sides.
        const float widest = dp(20) + dp(6) + draw::measure(fluent::tabSelectedStyle, "Second").x;
        EXPECT_FLOAT_EQ(fluent::tabsSize(l, items, false, 0).x, 2.0f * (widest + 2.0f * dp(12)));
        // No tabs: nothing drawn and no size, as Material's.
        for (const float width : {0.0f, 300.0f}) {
            const ImVec2 none = fluent::tabsSize(l, {}, false, width);
            EXPECT_FLOAT_EQ(none.x, 0.0f) << width;
            EXPECT_FLOAT_EQ(none.y, 0.0f) << width;
        }
    });
    applyTheme(R"(theme { design = "fluent", tokens = { controlHeight = 20, density = 1.5 } })");
    inFrame([&] { EXPECT_FLOAT_EQ(fluent::tabsSize(look(), items, false, 300).y, dp(30 + 18)); });
    applyTheme(R"(theme { design = "fluent" })");

    for (const char* variant : {"primary", "secondary"}) {
        run(std::format(R"(
            s = state {{ tab = 1 }}
            changed = nil
            a = Spot {{}}
            root = Column {{ spacing = 0, a,
                TabBar {{ variant = "{}", width = 400, currentIndex = bind(s, "tab"),
                          onCurrentIndexChanged = function(self, i) changed = i end,
                          Tab {{ title = "One" }}, Tab {{ title = "Two", icon = "home" }} }} }})",
                        variant));
        frames(2);
        const ImVec2 at = spot("a").pos();
        click({at.x + 1.0f + 300.0f, at.y + 1.0f + dp(20)});
        check("s.tab == 2");
        check("changed == 2");
        click({at.x + 1.0f + 300.0f, at.y + 1.0f + dp(20)}); // the current tab again: no change
        check("changed == 2");
        run("changed = nil");
        click({at.x + 1.0f + 100.0f, at.y + 1.0f + dp(20)});
        check("s.tab == 1");
        check("changed == 1");
    }
    expectNoErrors();
}

// The selected tab's indicator is v9's: 3dp (strokeWidthThicker) of compoundBrandStroke along the tab's bottom edge,
// 12dp in from its sides (spacingHorizontalM). The selected label is Semibold, its icon compoundBrandForeground1; an
// unselected tab's content is neutralForeground2.
TEST_F(FluentNavigationTest, TheTabIndicatorIsV9s) {
    run(R"(
        a = Spot {}
        root = Column { spacing = 0, a,
            TabBar { width = 400, currentIndex = 2, Tab { title = "One", icon = "home" }, Tab { title = "Two" } } })");
    frames(40); // the indicator slides to its tab
    const fluent::Look l = look();
    const ImU32 brand = l.colors.compoundBrandStroke.u32();
    ImVec2 lo{1e9f, 1e9f}, hi{-1e9f, -1e9f};
    for (const ImDrawList* dl : ImGui::GetDrawData()->CmdLists)
        for (const ImDrawVert& v : dl->VtxBuffer)
            if (v.col == brand) {
                lo = {std::min(lo.x, v.pos.x), std::min(lo.y, v.pos.y)};
                hi = {std::max(hi.x, v.pos.x), std::max(hi.y, v.pos.y)};
            }
    const ImVec2 at{spot("a").pos().x, spot("a").pos().y + 1.0f};
    // The opaque part of an anti-aliased shape lies half a pixel inside its edge.
    EXPECT_NEAR(hi.y - lo.y, dp(fluent::tabIndicatorThickness) - 1.0f, 0.6f);
    EXPECT_NEAR(hi.y, at.y + dp(44) - 0.5f, 0.6f);
    EXPECT_NEAR(lo.x, at.x + 200.0f + dp(fluent::tabIndicatorInset) + 0.5f, 0.6f);
    EXPECT_NEAR(hi.x, at.x + 400.0f - dp(fluent::tabIndicatorInset) - 0.5f, 0.6f);

    EXPECT_EQ(fluent::tabColors(l, fluent::State::Rest, true).icon, l.colors.compoundBrandForeground1);
    EXPECT_EQ(fluent::tabColors(l, fluent::State::Rest, true).label, l.colors.neutralForeground1);
    EXPECT_EQ(fluent::tabColors(l, fluent::State::Rest, false).label, l.colors.neutralForeground2);
    EXPECT_EQ(fluent::tabColors(l, fluent::State::Hover, false).label, l.colors.neutralForeground2Hover);
    EXPECT_EQ(fluent::tabSelectedStyle, TextStyle::LabelLarge); // body1Strong
    expectNoErrors();
}

// A drawer item is v9's NavItem: no fill when selected (the indicator, the Semibold label and the brand icon mark
// it), the subtle fills on hover and press.
TEST_F(FluentNavigationTest, NavItemColorsAreV9s) {
    const fluent::Look l = look();
    const fluent::Colors& c = l.colors;
    EXPECT_EQ(fluent::navColors(l, fluent::State::Rest, true).fill.a, 0.0f);
    EXPECT_EQ(fluent::navColors(l, fluent::State::Rest, true).icon, c.neutralForeground2BrandSelected);
    EXPECT_EQ(fluent::navColors(l, fluent::State::Rest, true).text, c.neutralForeground2);
    EXPECT_EQ(fluent::navColors(l, fluent::State::Rest, false).icon, c.neutralForeground2);
    EXPECT_EQ(fluent::navColors(l, fluent::State::Hover, true).fill, c.subtleBackgroundHover);
    EXPECT_EQ(fluent::navColors(l, fluent::State::Pressed, false).fill, c.subtleBackgroundPressed);
    EXPECT_EQ(fluent::navColors(l, fluent::State::Disabled, true).text, c.neutralForegroundDisabled);
    EXPECT_FLOAT_EQ(fluent::navIndicatorThickness, 4.0f);
    EXPECT_FLOAT_EQ(fluent::navIndicatorLength, 20.0f);
}

TEST_F(FluentNavigationTest, ModalDrawerOpensAndClosesOnEscapeAndTheSmoke) {
    run(R"(
        s = state { open = false }
        closed = 0
        content = Spot {}
        root = Column {
            ModalNavigationDrawer { id = "drawer", open = bind(s, "open"), width = 300,
                                    onOpenChanged = function() closed = closed + 1 end,
                                    content, NavigationItem { icon = "home", "Home" } } })");
    frames(3);
    EXPECT_EQ(spot("content").renders(), 0);
    run("s.open = true");
    frames(30); // the pane slides in
    EXPECT_GT(spot("content").renders(), 0);
    // The content starts at the pane's edge: the navigation items carry NavDrawerBody's padding.
    EXPECT_NEAR(spot("content").pos().x, 0.0f, 1.0f);
    pressEscape();
    check("s.open == false");
    check("closed == 1");
    frames(30);
    const int renders = spot("content").renders();
    frames(3);
    EXPECT_EQ(spot("content").renders(), renders);

    run("s.open = true");
    frames(30);
    click({600.0f, 300.0f}); // the smoke right of the 300dp pane
    check("s.open == false");
    check("closed == 2");
    expectNoErrors();
}

TEST_F(FluentNavigationTest, ChromeGivesFluentContainerColors) {
    const fluent::Colors& c = look().colors;
    EXPECT_EQ(skin().navigationBarColor(), c.neutralBackground1);
    EXPECT_EQ(skin().navigationRailColor(), c.neutralBackground2);
    run(R"(root = Column { NavigationBar { NavigationItem { icon = "home", "A" } },
                           NavigationRail { height = 200, NavigationItem { icon = "home", "B" } } })");
    frames(2);
    expectNoErrors();
}
