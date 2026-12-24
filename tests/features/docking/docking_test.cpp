// The docking feature through the headless frame harness: DockSpace builds its `layout` into dock nodes of the right
// sizes, Window { dock } docks into an area or the central one (and fills it), docks again after resetLayout(), floats
// while its area isn't rendered, and the errors (docking off, a bad layout, a name used twice). Saved layouts: saveLayout,
// loadLayout (a round trip, tab order and selection, missing and new windows, floating ones, malformed input), a
// layout's `windows`, onLayoutChanged, and Window { layoutName } (a stable identity, duplicates reported, taken over by
// the window built again for its row). Layouts that contain themselves, or are too large, end with one error.
// Areas squeezed to nothing take windows, and the splitter beside them stays.
// DockSpace { persist }: saved on a change, restored on the next run, a reset that holds, a bad saved file that falls
// back to `layout` without an error, a loaded layout saved, persist without an app reported.
// Windows the script adds, drops, closes or docks elsewhere are neither told nor saved, a change of the user's beside
// them is.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.runtime.context_key;
import imlui.runtime.frame_request;
import imlui.features.docking.dock_chrome;
import imlui.features.docking.dock_space;
import imlui.features.docking.docking;
import imlui.features.docking.look;
import imlui.features.docking.neutral;
import imlui.ui.elements.window;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.test.headless_frame;
import imlui.test.temp_dir;
import imlui.theme.dpi;
import imlui.theme.theme;

using namespace imlui;

namespace {

/// A visual element that fills the width it is given (an unset width) and records it.
class FillProbe final : public Element {
public:
    static void declare(TypeBuilder<FillProbe>& type) { type.fillsWidth(); }

    void render(Frame& frame) override {
        m_width = frame.resolvedWidth();
        ImGui::Dummy({m_width, 10.0f});
    }

    [[nodiscard]] float width() const { return m_width; }

private:
    float m_width = 0.0f;
};

bool hasError(std::string_view part) {
    return std::ranges::any_of(luaui::errors(), [&](const std::string& e) { return e.find(part) != std::string::npos; });
}

class DockingTest : public ::testing::Test {
protected:
    void SetUp() override {
        m_h.registerType<FillProbe>("FillProbe");
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    DockSpace* space(const char* name) { return m_h.instance<DockSpace>(name); }
    Window* window(const char* name) { return m_h.instance<Window>(name); }
    /// The dock node of the area `area` of DockSpace `name`.
    ImGuiDockNode* areaNode(const char* name, std::string_view area) {
        for (const auto& [n, id] : space(name)->areas())
            if (n == area) return ImGui::DockBuilderGetNode(id);
        return nullptr;
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

constexpr std::string_view editor = R"(
    root = ApplicationWindow {
        padding = 0, scrollable = false,
        DockSpace {
            id = "ds", name = "editor",
            layout = { split = "left", ratio = 0.25, "scene", { split = "down", ratio = 0.5, "console", "view" } },
        },
        Window { id = "scene", title = "Scene", dock = "scene", FillProbe { id = "sceneFill" } },
        Window { id = "console", title = "Console", dock = "console" },
        Window { id = "view", title = "View", dock = "editor" },
    })";

} // namespace

TEST_F(DockingTest, LayoutBuildsTheAreasAtTheirRatios) {
    run(editor);
    m_h.renderFrames("root", 3);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    ASSERT_EQ(space("ds")->areas().size(), 3u);
    const ImGuiDockNode* scene = areaNode("ds", "scene");
    const ImGuiDockNode* console = areaNode("ds", "console");
    const ImGuiDockNode* view = areaNode("ds", "view");
    ASSERT_NE(scene, nullptr);
    ASSERT_NE(console, nullptr);
    ASSERT_NE(view, nullptr);
    // A quarter of the 800px wide space at the left; the rest split in half, the console below.
    EXPECT_NEAR(scene->Size.x, 200.0f, 2.0f);
    EXPECT_NEAR(console->Size.x, 600.0f, 2.0f);
    EXPECT_GT(console->Pos.y, view->Pos.y);
    EXPECT_NEAR(console->Size.y, view->Size.y, 2.0f);
}

TEST_F(DockingTest, WindowsDockIntoTheirAreasAndFillThem) {
    run(editor);
    m_h.renderFrames("root", 3);
    EXPECT_TRUE(window("scene")->docked());
    EXPECT_TRUE(window("console")->docked());
    EXPECT_TRUE(window("view")->docked()); // `dock` = the DockSpace's name: its central area
    // Not an auto-resized window's 240dp fill: the dock area's width, less the padding.
    const float fill = m_h.instance<FillProbe>("sceneFill")->width();
    EXPECT_GT(fill, 150.0f);
    EXPECT_LT(fill, 200.0f);
}

TEST_F(DockingTest, ResetLayoutBuildsTheLayoutAgainAndDocksTheWindows) {
    run(editor);
    m_h.renderFrames("root", 2);
    EXPECT_LT(areaNode("ds", "scene")->Pos.x, 10.0f);
    // A layout changed meanwhile applies at the reset: the scene on the right now.
    run(R"(ds.layout = { split = "right", ratio = 0.25, "scene", { split = "down", "console", "view" } }
           ds:resetLayout())");
    m_h.renderFrames("root", 2);
    const ImGuiDockNode* scene = areaNode("ds", "scene");
    ASSERT_NE(scene, nullptr);
    EXPECT_NEAR(scene->Pos.x, 600.0f, 2.0f);
    EXPECT_EQ(scene->Windows.Size, 1);
    EXPECT_TRUE(window("scene")->docked());
    EXPECT_TRUE(window("console")->docked());
    EXPECT_TRUE(window("view")->docked());
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// A window docked elsewhere empties its area, which ImGui merges into its sibling and deletes in the middle of the
// frame (inside the window's Begin); docking the window then mustn't read the deleted node as the root's central one.
// Found by the randomized leak suite (churn seed 36: a crash).
TEST_F(DockingTest, AWindowMovedOutOfTheAreaItEmptiesDocksElsewhere) {
    run(R"(
        s = state { dock = "console" }
        root = ApplicationWindow {
            padding = 0, scrollable = false,
            DockSpace { id = "ds", name = "editor",
                        layout = { split = "left", ratio = 0.3, "side",
                                   { split = "down", ratio = 0.5, "console", "view" } } },
            Window { id = "moved", title = "Moved", dock = function() return s.dock end },
            Window { id = "other", title = "Other", dock = "view" },
        })");
    m_h.renderFrames("root", 3);
    ASSERT_TRUE(window("moved")->docked());
    run("s.dock = 'side'");
    m_h.renderFrames("root", 3);
    EXPECT_TRUE(window("moved")->docked());
    ASSERT_NE(areaNode("ds", "side"), nullptr);
    EXPECT_EQ(areaNode("ds", "side")->Windows.Size, 1);
    EXPECT_TRUE(window("other")->docked());
    run("s.dock = 'view'"); // and into the area the emptied one merged into
    m_h.renderFrames("root", 3);
    EXPECT_TRUE(window("moved")->docked());
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// An area squeezed to nothing (by a space smaller than its separators, or a tiny ratio in a large one): a window that
// shows in it docks (ImGui asserts that the split around it has a size).
TEST_F(DockingTest, AWindowShowsInASpaceTooSmallForItsAreas) {
    struct Case {
        std::string_view size, layout;
        float zoom = 1.0f;
    };
    constexpr std::string_view wide =
        R"({ split = "left", ratio = 0.3, "side", { split = "down", ratio = 0.5, "late", "rest" } })";
    constexpr std::string_view tall =
        R"({ split = "up", ratio = 0.3, "side", { split = "left", ratio = 0.5, "late", "rest" } })";
    constexpr std::string_view narrow = R"({ split = "left", ratio = 0.01,
        { split = "left", ratio = 0.5, "side", { split = "down", ratio = 0.5, "late", "rest" } }, {} })";
    constexpr std::string_view low = R"({ split = "up", ratio = 0.01,
        { split = "up", ratio = 0.5, "side", { split = "left", ratio = 0.5, "late", "rest" } }, {} })";
    int i = 0; // ids of their own: the case before is still alive
    for (const Case& c :
         {Case{"width = 1", wide}, Case{"width = 9", wide}, Case{"width = 9", wide, 2.0f}, Case{"height = 1", tall},
          Case{"width = 600", narrow}, Case{"height = 600", low}, Case{"height = 600", low, 2.0f}}) {
        SCOPED_TRACE(std::format("{} at zoom {}: {}", c.size, c.zoom, c.layout));
        setZoom(c.zoom);
        reapplyTheme();
        const std::string late = std::format("late{}", ++i);
        run(std::format(R"(
            s = state {{ late = false }}
            root = ApplicationWindow {{
                padding = 0, scrollable = false,
                DockSpace {{ name = "main", {}, layout = {} }},
                Window {{ title = "Side", dock = "side" }},
                Window {{ title = "Rest", dock = "rest" }},
                Window {{ title = "Main", dock = "main" }},
                Window {{ id = "{}", title = "Late", dock = "late", visible = function() return s.late end }},
            }})",
                        c.size, c.layout, late));
        m_h.renderFrames("root", 3);
        for (int shown = 0; shown < 2; ++shown) { // docked the first time, then back in the area it kept
            run("s.late = true");
            m_h.renderFrames("root", 3);
            EXPECT_TRUE(window(late.c_str())->docked());
            run("s.late = false");
            m_h.renderFrames("root", 3);
        }
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    }
    setZoom(1.0f);
    reapplyTheme();
}

// The splitter beside a split whose areas are squeezed to nothing stays where it is (ImGui asserts that the areas it
// keeps the size of have one), and moves once they have room.
TEST_F(DockingTest, ASplitterBesideSqueezedAreasStays) {
    reapplyTheme();
    run(R"(
        root = ApplicationWindow {
            padding = 0, scrollable = false,
            DockSpace { id = "ds", name = "editor", layout = { split = "left", ratio = 0.01,
                        { split = "left", ratio = 0.5, "a", "b" }, "rest" } },
            Window { title = "A", dock = "a" },
            Window { title = "B", dock = "b" },
            Window { title = "Rest", dock = "rest" },
        })");
    m_h.renderFrames("root", 4);
    // Held directly: the squeezed areas' windows, wider than their areas, may cover it.
    const auto drag = [&](float by) {
        const ImGuiDockNode* split = areaNode("ds", "rest")->ParentNode;
        const ImVec2 at = dock_chrome::splitterRect(*split).GetCenter();
        ImGuiIO& io = ImGui::GetIO();
        io.AddMousePosEvent(at.x, at.y);
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        m_h.renderFrames("root", 2);
        ImGuiContext& g = *ImGui::GetCurrentContext();
        ImGui::SetActiveID(dock_chrome::splitterId(*split), split->HostWindow);
        g.ActiveIdMouseButton = ImGuiMouseButton_Left;
        g.ActiveIdClickOffset = {0.0f, 0.0f};
        io.AddMousePosEvent(at.x + by, at.y);
        m_h.renderFrames("root", 2);
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        m_h.renderFrames("root", 3);
    };
    ASSERT_EQ(areaNode("ds", "a")->Size.x, 0.0f);
    const float before = areaNode("ds", "rest")->Pos.x;
    drag(200.0f);
    EXPECT_FLOAT_EQ(areaNode("ds", "rest")->Pos.x, before);
    run(R"(assert(ds:loadLayout({ split = "left", ratio = 0.3, { split = "left", ratio = 0.5, "a", "b" }, "rest" })))");
    m_h.renderFrames("root", 4);
    const float roomy = areaNode("ds", "rest")->Pos.x;
    drag(100.0f);
    EXPECT_GT(areaNode("ds", "rest")->Pos.x, roomy + 50.0f);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

TEST_F(DockingTest, AWindowFloatsWhileItsAreaIsNotRendered) {
    run(R"(
        s = state { shown = false }
        root = ApplicationWindow {
            DockSpace { id = "ds", visible = function() return s.shown end, layout = { split = "right", "later", nil } },
            Window { id = "w", title = "W", dock = "later", width = 100, height = 80 },
        })");
    m_h.renderFrames("root", 3);
    EXPECT_FALSE(window("w")->docked());
    run("s.shown = true");
    m_h.renderFrame("root");
    EXPECT_TRUE(window("w")->docked());
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

TEST_F(DockingTest, AWindowBeforeItsDockSpaceIsReported) {
    // ImGui undocks a window submitted before its dock space: reported rather than left floating.
    run(R"(root = ApplicationWindow { Window { id = "w", title = "W", dock = "ds" }, DockSpace { name = "ds" } })");
    m_h.renderFrames("root", 3);
    EXPECT_FALSE(window("w")->docked());
    EXPECT_TRUE(hasError("Window \"W\": its DockSpace (\"ds\") must render before it"));
}

// A window made undockable leaves its area inside its Begin, which ImGui merges away and deletes; a window that docks
// later on the same frame then finds its area through the dock root, which mustn't still point at the deleted node
// (a use after free AddressSanitizer found under the randomized leak suite, churn seed 4 and the `churn` fuzz target).
TEST_F(DockingTest, AWindowDockingAfterAnotherLeftItsAreaOnTheSameFrame) {
    run(R"(
        s = state { second = false }
        root = ApplicationWindow {
            padding = 0, scrollable = false,
            DockSpace { id = "ds", name = "editor",
                        layout = { split = "left", ratio = 0.3, "side",
                                   { split = "down", ratio = 0.5, "console", "view" } } },
            Window { id = "leaving", title = "Leaving", dock = "console" },
            If { condition = function() return s.second end, Window { id = "late", title = "Late", dock = "view" } },
        })");
    m_h.renderFrames("root", 3);
    ASSERT_TRUE(window("leaving")->docked());
    run("leaving.dockable = false; s.second = true");
    m_h.renderFrames("root", 3);
    EXPECT_FALSE(window("leaving")->docked());
    EXPECT_TRUE(window("late")->docked());
    const ImGuiDockNode* central = ImGui::DockBuilderGetCentralNode(docking::spaceId("editor"));
    ASSERT_NE(central, nullptr);
    EXPECT_EQ(central->Windows.Size, 1);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// A DockSpace rendered on the last frame but not on this one (hidden, culled at the edge of the view) isn't one that
// renders after the window: a window that docks into it meanwhile floats, without an error, and docks once it's back.
// Found by the randomized leak suite (churn seeds 25 then 26 in one harness: a DockSpace culled for a frame).
TEST_F(DockingTest, ADockSpaceNotRenderedOnAFrameIsNotReportedAsLater) {
    run(R"(
        s = state { shown = true, second = false }
        root = ApplicationWindow {
            padding = 0, scrollable = false,
            DockSpace { id = "ds", name = "editor", visible = function() return s.shown end,
                        layout = { split = "left", ratio = 0.3, "side", "main" } },
            Window { id = "w1", title = "W1", dock = "side" },
            If { condition = function() return s.second end, Window { id = "w2", title = "W2", dock = "side" } },
        })");
    m_h.renderFrames("root", 3);
    ASSERT_TRUE(window("w1")->docked());
    run("s.shown = false; s.second = true");
    m_h.renderFrames("root", 3);
    EXPECT_FALSE(window("w2")->docked());
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    run("s.shown = true");
    m_h.renderFrames("root", 3);
    EXPECT_TRUE(window("w2")->docked());
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

TEST_F(DockingTest, ADockSpaceNeedsDockingOn) {
    ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_DockingEnable;
    run("root = ApplicationWindow { DockSpace { } }");
    m_h.renderFrame("root");
    EXPECT_TRUE(hasError("docking is off"));
}

TEST_F(DockingTest, ABadLayoutIsReported) {
    run(R"(root = ApplicationWindow { DockSpace { layout = { split = "sideways", "a", "b" } } })");
    m_h.renderFrame("root");
    EXPECT_TRUE(hasError("layout.split must be"));
    run(R"(root = ApplicationWindow { DockSpace { layout = { split = "left", ratio = 2, "a", { split = "up", 1 } } } })");
    m_h.renderFrame("root");
    EXPECT_TRUE(hasError("layout.ratio must be between 0 and 1"));
    EXPECT_TRUE(hasError("layout[2][1] must be an area name"));
}

// A layout that contains itself is a tree without an end: its depth was bounded, not the splits in it, so one with both
// parts itself was read 2^32 times. One error, naming where, and the layout is left out.
TEST_F(DockingTest, ALayoutThatContainsItselfIsReportedOnce) {
    for (const char* parts : {"t[1] = t; t[2] = t", "t[1] = 'a'; t[2] = t", "t[1] = t; t[2] = 'a'"}) {
        SCOPED_TRACE(parts);
        luaui::clearErrors();
        run(std::string{"t = { split = 'left' }; "} + parts + "; ds = DockSpace { layout = t }; "
                                                             "root = ApplicationWindow { ds }");
        m_h.renderFrame("root");
        ASSERT_EQ(luaui::errors().size(), 1u);
        EXPECT_TRUE(hasError("nests deeper than 32 splits")) << luaui::errors().front();
        EXPECT_TRUE(space("ds")->areas().empty());
        run(R"(local ok, why = ds:loadLayout(t)
               assert(ok == false and why:find("nests deeper than 32 splits", 1, true) and not why:find(";", 1, true), why))");
        m_h.renderFrame("root");
    }
}

// Tables shared between parts (no cycle) make a tree as large as 2 to the depth: the parts are counted too.
TEST_F(DockingTest, ALayoutOfTooManyPartsIsReportedOnce) {
    run(R"(
        local t = "a"
        for _ = 1, 30 do t = { split = "left", t, t } end
        root = ApplicationWindow { DockSpace { id = "ds" } }
        huge = t)");
    m_h.renderFrame("root");
    run(R"(local ok, why = ds:loadLayout(huge)
           assert(ok == false and why == "loadLayout has more than 1024 parts", why))");
    // The text form, which can only be large by being long.
    run(R"(local function text(n) return n == 0 and "'a'" or "{ split = 'left', " .. text(n - 1) .. ", " .. text(n - 1) .. " }" end
           local ok, why = ds:loadLayout(text(11))
           assert(ok == false and why == "loadLayout has more than 1024 parts", why)
           ok, why = ds:loadLayout(("{"):rep(100000))
           assert(ok == false and why:find("nested too deep", 1, true), why))");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// A layout nested as deep as allowed, each level with a value on the Lua stack while its parts are read.
TEST_F(DockingTest, ADeepLayoutIsRead) {
    run(R"(
        layout = { area = "deepest", windows = { "W" }, selected = "W" }
        for _ = 1, 31 do layout = { split = "left", ratio = 0.5, "side" .. _, layout } end
        root = ApplicationWindow { DockSpace { id = "ds" } })");
    m_h.renderFrame("root");
    run("local ok, why = ds:loadLayout(layout); assert(ok, why)");
    // From a coroutine, whose stack starts small.
    run("local ok, why = coroutine.wrap(function() return ds:loadLayout(layout) end)(); assert(ok, why)");
    m_h.renderFrames("root", 2);
    EXPECT_NE(areaNode("ds", "deepest"), nullptr);
}

TEST_F(DockingTest, ANameUsedTwiceIsReported) {
    run(R"(root = ApplicationWindow {
        DockSpace { name = "a", height = 100, layout = { split = "left", "x", "y" } },
        DockSpace { name = "b", height = 100, layout = "x" },
    })");
    m_h.renderFrame("root");
    EXPECT_TRUE(hasError("the name \"x\" is used twice"));
}

// Two DockSpaces with one `name` are one ImGui dock space: the second is reported and left out (ImGui asserts on a
// dock space submitted twice in a frame). Found by the audit of December 2026.
TEST_F(DockingTest, ADockSpaceNameUsedTwiceIsReportedAndTheSecondLeftOut) {
    run(R"(root = ApplicationWindow {
        DockSpace { height = 100 },
        DockSpace { height = 100 },
    })");
    m_h.renderFrames("root", 3);
    EXPECT_TRUE(hasError("the name \"dockspace\" is used twice"));
}

// An area name twice in one layout, or the DockSpace's own: reported (the first stays).
TEST_F(DockingTest, AnAreaNameTwiceInOneLayoutIsReported) {
    run(R"(root = ApplicationWindow { DockSpace { name = "a", layout = { split = "left", "x", "x" } } })");
    m_h.renderFrames("root", 2);
    EXPECT_TRUE(hasError("the name \"x\" is used twice"));
    luaui::clearErrors();
    run(R"(root = ApplicationWindow { DockSpace { name = "b", layout = { split = "left", "b", "y" } } })");
    m_h.renderFrames("root", 2);
    EXPECT_TRUE(hasError("the name \"b\" is used twice"));
}

// A `by` that isn't a number (0/0) or is infinite moves nothing, and the areas keep real sizes.
TEST_F(DockingTest, ResizeAreaByNotANumberMovesNothing) {
    run(editor);
    m_h.renderFrames("root", 5);
    run("ds:focusArea('left') ds:focusArea('left')");
    m_h.renderFrames("root", 3);
    const float width = areaNode("ds", "scene")->Size.x;
    run("assert(not ds:resizeArea('right', 0/0))");
    run("assert(not ds:resizeArea('right', -1/0))");
    m_h.renderFrames("root", 3);
    EXPECT_FLOAT_EQ(areaNode("ds", "scene")->Size.x, width);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

TEST_F(DockingTest, DefaultsAndProps) {
    run(R"(root = ApplicationWindow { DockSpace { id = "ds" }, Window { id = "w" } })");
    m_h.renderFrame("root");
    EXPECT_EQ(space("ds")->name(), "dockspace");
    EXPECT_TRUE(space("ds")->resizable());
    EXPECT_TRUE(space("ds")->splittable());
    EXPECT_FALSE(space("ds")->autoHideTabBar());
    EXPECT_EQ(window("w")->dock(), "");
    EXPECT_TRUE(window("w")->dockable());
    EXPECT_FALSE(window("w")->docked());
}

// ---------------------------------------------------------------------------------------------------------------
// Saved layouts: saveLayout / saveLayoutText / loadLayout, the `windows` of a layout's areas, onLayoutChanged.

namespace {

/// The ImGui window of the Window element named `title` (its layoutName, else its title).
ImGuiWindow* imguiWindow(std::string_view title) {
    for (const docking::NamedWindow& w : docking::namedWindows())
        if (w.key == title && w.context == contextKey()) return ImGui::FindWindowByID(w.window);
    return nullptr;
}

/// Moves the Window titled `title` into dock node `node` (0: undocks it), as the user dragging it would.
void moveWindow(std::string_view title, ImGuiID node) {
    ImGuiWindow* w = imguiWindow(title);
    ASSERT_NE(w, nullptr) << title;
    ImGui::DockBuilderDockWindow(w->Name, node);
}

/// Drops the floating Window titled `title` on dock node `node`, on its `side` (none: as a tab), as the user's drag
/// does at its end: on the next frame.
void dropWindow(std::string_view title, ImGuiID node, ImGuiDir side) {
    ImGuiWindow* w = imguiWindow(title);
    ASSERT_NE(w, nullptr) << title;
    ASSERT_EQ(w->DockNode, nullptr) << title;
    ImGuiDockNode* target = ImGui::DockBuilderGetNode(node);
    ASSERT_NE(target, nullptr);
    ImGui::DockContextQueueDock(ImGui::GetCurrentContext(), nullptr, target, w, side, 0.5f, false);
}

/// The names (layoutName, else title) of the tabs of dock node `node`, in order.
std::vector<std::string> tabTitles(const ImGuiDockNode* node) {
    std::vector<std::string> out;
    if (!node || !node->TabBar) return out;
    for (const ImGuiTabItem& tab : node->TabBar->Tabs)
        for (const docking::NamedWindow& w : docking::namedWindows())
            if (tab.Window && w.window == tab.Window->ID) out.push_back(w.key);
    return out;
}

/// The title of the selected tab of dock node `node`.
std::string selectedTitle(const ImGuiDockNode* node) {
    if (!node || !node->TabBar) return {};
    for (const ImGuiTabItem& tab : node->TabBar->Tabs)
        if (tab.ID == node->TabBar->SelectedTabId)
            for (const docking::NamedWindow& w : docking::namedWindows())
                if (tab.Window && w.window == tab.Window->ID) return w.key;
    return {};
}

} // namespace

// `dock` taken away and set again docks the window anew, as any change of it does.
TEST_F(DockingTest, ADockSetAgainAfterNoneDocksTheWindowAnew) {
    run(R"(
        s = state { pinned = true }
        root = ApplicationWindow {
            padding = 0, scrollable = false,
            DockSpace { id = "ds", name = "editor", layout = { split = "left", ratio = 0.3, "side", "main" } },
            Window { id = "tool", title = "Tool", dock = function() return s.pinned and "side" or nil end },
        })");
    m_h.renderFrames("root", 3);
    ASSERT_TRUE(window("tool")->docked());
    run("s.pinned = false");
    m_h.renderFrames("root", 2);
    moveWindow("Tool", 0);
    m_h.renderFrames("root", 2);
    ASSERT_FALSE(window("tool")->docked());
    run("s.pinned = true");
    m_h.renderFrames("root", 3);
    EXPECT_TRUE(window("tool")->docked());
}

// A hidden DockSpace keeps its windows docked: they come back with it, where they were, and nothing is told.
TEST_F(DockingTest, AHiddenDockSpaceKeepsItsWindowsDocked) {
    run(R"(
        s = state { shown = true }
        changes = 0
        root = ApplicationWindow {
            padding = 0, scrollable = false,
            DockSpace { id = "ds", name = "editor", visible = function() return s.shown end,
                        layout = { split = "left", ratio = 0.3, "side", "main" },
                        onLayoutChanged = function() changes = changes + 1 end },
            Window { id = "w1", title = "W1", dock = "side" },
        })");
    m_h.renderFrames("root", 5);
    ASSERT_TRUE(window("w1")->docked());
    const std::string before = space("ds")->saveLayoutText().value_or("");
    run("s.shown = false");
    m_h.renderFrames("root", 3);
    EXPECT_TRUE(window("w1")->docked());
    ASSERT_NE(imguiWindow("W1"), nullptr);
    EXPECT_TRUE(imguiWindow("W1")->Hidden); // hidden with its DockSpace
    run("s.shown = true");
    m_h.renderFrames("root", 5);
    EXPECT_TRUE(window("w1")->docked());
    EXPECT_FALSE(imguiWindow("W1")->Hidden);
    EXPECT_EQ(space("ds")->saveLayoutText().value_or(""), before);
    run("assert(changes == 0, changes)");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

TEST_F(DockingTest, SaveLayoutDescribesTheArrangement) {
    run(editor);
    run("assert(ds:saveLayout() == nil, 'nothing before the first frame')");
    m_h.renderFrames("root", 3);
    run(R"(
        local l = ds:saveLayout()
        assert(l.split == "left" and math.abs(l.ratio - 0.25) < 0.01, ds:saveLayoutText())
        assert(l[1].area == "scene" and l[1].windows[1] == "Scene" and l[1].selected == "Scene", ds:saveLayoutText())
        local rest = l[2]
        assert(rest.split == "down" and math.abs(rest.ratio - 0.5) < 0.01, ds:saveLayoutText())
        assert(rest[1].area == "console" and rest[1].windows[1] == "Console", ds:saveLayoutText())
        -- the central area: the View window docked at `dock = "editor"`
        assert(rest[2].area == "view" and rest[2].windows[1] == "View", ds:saveLayoutText())
        assert(l.floating == nil)
        assert(type(ds:saveLayoutText()) == "string")
    )");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

TEST_F(DockingTest, ASavedLayoutRoundTripsAfterTheUserRearrangedIt) {
    run(editor);
    m_h.renderFrames("root", 3);
    // The user drags Console onto the scene area: a tab after Scene. ImGui merges the emptied console area away
    // (into its parent, with the central view area).
    moveWindow("Console", areaNode("ds", "scene")->ID);
    m_h.renderFrames("root", 3);
    ASSERT_EQ(tabTitles(areaNode("ds", "scene")), (std::vector<std::string>{"Scene", "Console"}));
    run(R"(saved = ds:saveLayoutText()
           local l = ds:saveLayout()
           assert(l[1].windows[2] == "Console" and l[2].windows[1] == "View" and not l[2].split, saved))");

    // The declared layout again, then the saved one loaded.
    run("ds:resetLayout()");
    m_h.renderFrames("root", 3);
    EXPECT_TRUE(window("console")->docked());
    EXPECT_EQ(imguiWindow("Console")->DockId, areaNode("ds", "console")->ID);
    run("assert(ds:loadLayout(saved) == true)");
    m_h.renderFrames("root", 3);
    EXPECT_EQ(imguiWindow("Console")->DockId, areaNode("ds", "scene")->ID);
    EXPECT_EQ(tabTitles(areaNode("ds", "scene")), (std::vector<std::string>{"Scene", "Console"}));
    run("again = ds:saveLayoutText()");
    run("assert(again == saved, again .. ' ~= ' .. saved)");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

TEST_F(DockingTest, ALoadedLayoutSetsTheRatiosTheTabOrderAndTheSelectedTab) {
    run(editor);
    m_h.renderFrames("root", 3);
    run(R"(assert(ds:loadLayout {
        split = "right", ratio = 0.4,
        { area = "scene", windows = { "Console", "Scene" }, selected = "Scene" },
        { area = "view", windows = { "View" } },
    }))");
    m_h.renderFrames("root", 4);
    const ImGuiDockNode* scene = areaNode("ds", "scene");
    ASSERT_NE(scene, nullptr);
    // 40 % of the width less the gap, on the right.
    const float sep = ImGui::GetStyle().DockingSeparatorSize;
    EXPECT_NEAR(scene->Size.x, (800.0f - sep) * 0.4f, 2.0f);
    EXPECT_GT(scene->Pos.x, 400.0f);
    EXPECT_EQ(tabTitles(scene), (std::vector<std::string>{"Console", "Scene"}));
    EXPECT_EQ(selectedTitle(scene), "Scene");
    run(R"(local l = ds:saveLayout()
           assert(l.split == "right" and math.abs(l.ratio - 0.4) < 0.01, ds:saveLayoutText())
           assert(l[1].windows[1] == "Console" and l[1].windows[2] == "Scene" and l[1].selected == "Scene",
                  ds:saveLayoutText()))");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

TEST_F(DockingTest, ALayoutPropPutsWindowsIntoItsAreas) {
    run(R"(
        root = ApplicationWindow {
            padding = 0, scrollable = false,
            DockSpace { id = "ds", layout = { split = "up", ratio = 0.3,
                                              { area = "top", windows = { "A", "B" }, selected = "A" }, nil } },
            Window { id = "a", title = "A" },
            Window { id = "b", title = "B", dock = "elsewhere" },
        })");
    m_h.renderFrames("root", 4);
    EXPECT_TRUE(window("a")->docked());
    EXPECT_TRUE(window("b")->docked()); // the layout's place wins over `dock`
    EXPECT_EQ(tabTitles(areaNode("ds", "top")), (std::vector<std::string>{"A", "B"}));
    EXPECT_EQ(selectedTitle(areaNode("ds", "top")), "A");
}

TEST_F(DockingTest, ALoadedLayoutIgnoresMissingWindowsAndNewOnesDockAtTheirArea) {
    run(editor);
    m_h.renderFrames("root", 3);
    // Saved by an older version of the app: no console area (merged away), a window the app no longer has, and
    // neither Console nor View in it.
    run(R"(assert(ds:loadLayout('{ split = "left", ratio = 0.3, { area = "scene", windows = { "Scene", "Ghost" } }, {} }')))");
    m_h.renderFrames("root", 3);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    EXPECT_EQ(tabTitles(areaNode("ds", "scene")), (std::vector<std::string>{"Scene"}));
    // Console names the area "console" the loaded layout lacks: the central area. View docks at the central one.
    const ImGuiDockNode* central = ImGui::DockBuilderGetCentralNode(docking::spaceId("editor"));
    ASSERT_NE(central, nullptr);
    EXPECT_TRUE(window("console")->docked());
    EXPECT_TRUE(window("view")->docked());
    EXPECT_EQ(imguiWindow("Console")->DockId, central->ID);
    EXPECT_EQ(imguiWindow("View")->DockId, central->ID);
}

TEST_F(DockingTest, AFloatingWindowIsSavedAndStaysFloating) {
    run(editor);
    m_h.renderFrames("root", 3);
    moveWindow("Console", 0); // the user drags it out
    m_h.renderFrames("root", 3);
    EXPECT_FALSE(window("console")->docked());
    run(R"(saved = ds:saveLayoutText()
           local l = ds:saveLayout()
           assert(l.floating and l.floating[1] == "Console", saved))");
    run("ds:resetLayout()");
    m_h.renderFrames("root", 3);
    EXPECT_TRUE(window("console")->docked());
    run("ds:loadLayout(saved)");
    m_h.renderFrames("root", 3);
    EXPECT_FALSE(window("console")->docked());
    EXPECT_TRUE(window("scene")->docked());
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// loadLayout of a malformed layout changes nothing and returns false and why, without reporting it (a stored layout
// gone stale is the app's to handle; under IMLUI_EXIT_AFTER_FRAMES a report would fail the run). A good one returns
// true alone.
TEST_F(DockingTest, AMalformedLayoutChangesNothingAndSaysWhyQuietly) {
    run(editor);
    m_h.renderFrames("root", 3);
    run("before = ds:saveLayoutText()");
    const auto rejects = [&](std::string_view layout, std::string_view why) {
        run(std::format(R"(local ok, why = ds:loadLayout({})
                           assert(ok == false and type(why) == "string", tostring(why))
                           assert(why:find("{}", 1, true), why))",
                        layout, why));
    };
    rejects(R"('{ split = "left", ratio = ')", "loadLayout: malformed layout text");
    rejects("'scene'", "loadLayout"); // an area name alone isn't the text form
    rejects(R"('{ split = "left" } trailing')", "loadLayout");
    rejects("'{ split = os.exit() }'", "loadLayout"); // only literals: nothing runs
    rejects(R"({ split = "diagonal", "a", "b" })", "loadLayout.split must be");
    rejects(R"({ area = "a", windows = "Scene" })", "loadLayout.windows must be a list of window names");
    // Two errors at once: both, joined.
    rejects(R"({ split = "left", ratio = 7, "a", { split = "up", 1 } })", "between 0 and 1 (got 7); loadLayout[2][1]");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    run(R"(local n = select("#", ds:loadLayout(before)); assert(n == 2, n))"); // true, nil
    run(R"(local ok, why = ds:loadLayout(before); assert(ok == true and why == nil))");
    m_h.renderFrames("root", 2);
    run("assert(ds:saveLayoutText() == before, ds:saveLayoutText())");
    EXPECT_TRUE(window("console")->docked());
    EXPECT_EQ(imguiWindow("Console")->DockId, areaNode("ds", "console")->ID);
}

TEST_F(DockingTest, TheLayoutTextReadsLuaLiterals) {
    run(editor);
    m_h.renderFrames("root", 3);
    // Comments, single quotes, escapes, ["key"] fields, semicolons and trailing separators.
    run(R"(assert(ds:loadLayout([==[
        -- saved by hand
        { ["split"] = 'up'; ratio = 0.5e0, { area = "sc\101ne", windows = { "Scene", }, }, nil, }
    ]==])))");
    m_h.renderFrames("root", 3);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    EXPECT_EQ(tabTitles(areaNode("ds", "scene")), (std::vector<std::string>{"Scene"}));
}

TEST_F(DockingTest, OnLayoutChangedTellsTheUsersChangesAtTheEndOfADrag) {
    run(editor);
    run(R"(changes = 0
           ds.onLayoutChanged = function(self, layout) changes = changes + 1; last = layout end)");
    m_h.renderFrames("root", 5);
    run("assert(changes == 0, 'not for the first build')");
    // Mid-drag: not yet.
    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    moveWindow("Console", areaNode("ds", "scene")->ID);
    m_h.renderFrames("root", 3);
    run("assert(changes == 0, 'not while the mouse button is down')");
    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    m_h.renderFrames("root", 3);
    run(R"(assert(changes == 1, changes)
           assert(last[1].windows[2] == "Console", ds:saveLayoutText()))");
    // Not for a build, nor for a resize.
    run("ds:resetLayout()");
    m_h.renderFrames("root", 4);
    m_h.setSize(1000.0f, 700.0f);
    m_h.renderFrames("root", 4);
    run("assert(changes == 1, changes)");
    // Another move is another change.
    moveWindow("View", areaNode("ds", "console")->ID);
    m_h.renderFrames("root", 3);
    run("assert(changes == 2, changes)");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// The keyboard's methods. The scene is on the left (200 px), the view and under it the console on the right.
TEST_F(DockingTest, TheKeyboardGoesFromAreaToArea) {
    run(editor);
    m_h.renderFrames("root", 5);
    const auto focused = [] {
        const ImGuiWindow* window = ImGui::GetCurrentContext()->NavWindow;
        return window ? std::string_view{window->RootWindow->Name} : std::string_view{};
    };
    const auto go = [&](std::string_view to, bool moved) {
        run(std::format("assert(ds:focusArea(\"{}\") == {}, \"{}\")", to, moved, to));
        m_h.renderFrames("root", 3);
    };
    // Outside the areas: back to one of them, whichever side is asked for.
    ImGui::FocusWindow(nullptr);
    go("right", true);
    EXPECT_FALSE(focused().empty());
    run("ds:focusArea('left')");
    m_h.renderFrames("root", 2);
    EXPECT_TRUE(focused().starts_with("Scene")) << focused();
    go("left", false); // the edge
    go("right", true);
    EXPECT_TRUE(focused().starts_with("View")) << focused(); // the same overlap as the console's: the first
    go("down", true);
    EXPECT_TRUE(focused().starts_with("Console")) << focused();
    go("down", false);
    go("left", true);
    EXPECT_TRUE(focused().starts_with("Scene")) << focused();
    go("previous", true); // round the end
    go("next", true);
    EXPECT_TRUE(focused().starts_with("Scene")) << focused();
    EXPECT_NE(m_h.run("ds:focusArea('sideways')"), "");
}

TEST_F(DockingTest, TheKeyboardMovesWindowsAndSelectsTabs) {
    run(editor);
    run(R"(changes = 0
           ds.onLayoutChanged = function() changes = changes + 1 end)");
    m_h.renderFrames("root", 5);
    run("ds:focusArea('left') ds:focusArea('left')");
    m_h.renderFrames("root", 3);
    run("assert(not ds:selectTab('next'), 'one tab')");
    run("assert(not ds:moveWindow('left'), 'the edge')");
    // Alone in its area: a tab of the one beside it, and the focus goes with it.
    run("assert(ds:moveWindow('right'))");
    m_h.renderFrames("root", 4);
    const ImGuiWindow* scene = ImGui::GetCurrentContext()->NavWindow;
    ASSERT_NE(scene, nullptr);
    EXPECT_TRUE(std::string_view{scene->RootWindow->Name}.starts_with("Scene"));
    ASSERT_NE(scene->RootWindow->DockNode, nullptr);
    EXPECT_EQ(scene->RootWindow->DockNode->Windows.Size, 2);
    run("assert(changes == 1, changes)");
    run("assert(ds:selectTab('next'))");
    m_h.renderFrames("root", 3);
    EXPECT_TRUE(std::string_view{ImGui::GetCurrentContext()->NavWindow->RootWindow->Name}.starts_with("View"));
    // Out of the area they share: one of its own on that side, never floating on the way.
    run("assert(ds:moveWindow('right'))");
    for (int i = 0; i < 4; ++i) {
        m_h.renderFrames("root", 1);
        EXPECT_TRUE(window("view")->docked()) << i;
    }
    const ImGuiWindow* view = ImGui::GetCurrentContext()->NavWindow->RootWindow;
    ASSERT_NE(view->DockNode, nullptr);
    EXPECT_EQ(view->DockNode->Windows.Size, 1);
    EXPECT_GT(view->DockNode->Pos.x, 300.0f);
    // Not where areas may not be split: there is none on that side.
    run("ds.splittable = false");
    run("assert(not ds:moveWindow('right'))");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

TEST_F(DockingTest, TheKeyboardMovesTheBorders) {
    run(editor);
    m_h.renderFrames("root", 5);
    run("ds:focusArea('left') ds:focusArea('left')");
    m_h.renderFrames("root", 3);
    const float width = areaNode("ds", "scene")->Size.x, height = areaNode("ds", "view")->Size.y;
    run("assert(ds:resizeArea('right'))");
    m_h.renderFrames("root", 2);
    EXPECT_FLOAT_EQ(areaNode("ds", "scene")->Size.x, width + dp(16.0f));
    run("assert(ds:resizeArea('left', 40))"); // no border there: the other one, the same way
    m_h.renderFrames("root", 2);
    EXPECT_FLOAT_EQ(areaNode("ds", "scene")->Size.x, width - dp(24.0f));
    run("assert(not ds:resizeArea('up'), 'the whole height')");
    // As far as the area goes, then nothing.
    run("assert(ds:resizeArea('left', 5000))");
    m_h.renderFrames("root", 2);
    EXPECT_FLOAT_EQ(areaNode("ds", "scene")->Size.x, ImGui::GetStyle().WindowMinSize.x);
    run("assert(not ds:resizeArea('left'))");
    EXPECT_FLOAT_EQ(areaNode("ds", "view")->Size.y, height); // the others keep theirs
    run("ds.resizable = false");
    run("assert(not ds:resizeArea('right'))");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

TEST_F(DockingTest, ALayoutLoadedBeforeTheFirstFrameIsBuiltInsteadOfTheProp) {
    // As an app starts: the saved layout read and loaded while the script builds the tree.
    run(R"(
        local ds = DockSpace { name = "editor", layout = { split = "left", "scene", "rest" } }
        assert(ds:loadLayout('{ split = "right", ratio = 0.3, { area = "scene", windows = { "Scene", "View" } }, {} }'))
        root = ApplicationWindow {
            padding = 0, scrollable = false, ds,
            Window { id = "scene", title = "Scene", dock = "scene" },
            Window { id = "view", title = "View", dock = "rest" },
        })");
    m_h.renderFrames("root", 3);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    EXPECT_TRUE(window("scene")->docked());
    EXPECT_TRUE(window("view")->docked());
    const ImGuiWindow* scene = imguiWindow("Scene");
    ASSERT_NE(scene, nullptr);
    ASSERT_NE(scene->DockNode, nullptr);
    EXPECT_GT(scene->DockNode->Pos.x, 400.0f); // on the right, not the prop's left
    EXPECT_EQ(tabTitles(scene->DockNode), (std::vector<std::string>{"Scene", "View"}));
}

TEST_F(DockingTest, ALayoutNameIsTheWindowsIdentityInASavedLayout) {
    run(R"(
        s = state { title = "main.lua" }
        root = ApplicationWindow {
            padding = 0, scrollable = false,
            DockSpace { id = "ds", name = "editor", layout = { split = "left", ratio = 0.3, "side", "main" } },
            Window { id = "doc", title = function() return s.title end, layoutName = "document", dock = "main" },
            Window { id = "out1", title = "Output", layoutName = "build", dock = "side" },
            Window { id = "out2", title = "Output", layoutName = "tests", dock = "side" },
        })");
    m_h.renderFrames("root", 3);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    // Saved by layoutName: the two "Output" windows are told apart.
    run(R"(local l = ds:saveLayout()
           assert(l[1].windows[1] == "build" and l[1].windows[2] == "tests", ds:saveLayoutText())
           assert(l[2].windows[1] == "document", ds:saveLayoutText()))");
    // Rearranged: "tests" moves to the main area. The title changes, the place stays.
    moveWindow("tests", areaNode("ds", "main")->ID);
    m_h.renderFrames("root", 3);
    run(R"(saved = ds:saveLayoutText()
           s.title = "main.lua*")");
    m_h.renderFrames("root", 2);
    run("ds:resetLayout()");
    m_h.renderFrames("root", 3);
    EXPECT_EQ(tabTitles(areaNode("ds", "side")), (std::vector<std::string>{"build", "tests"}));
    run("assert(ds:loadLayout(saved))");
    m_h.renderFrames("root", 3);
    EXPECT_EQ(tabTitles(areaNode("ds", "side")), (std::vector<std::string>{"build"}));
    EXPECT_EQ(tabTitles(areaNode("ds", "main")), (std::vector<std::string>{"document", "tests"}));
    EXPECT_TRUE(window("doc")->docked());
    EXPECT_EQ(imguiWindow("document")->DockId, areaNode("ds", "main")->ID);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

TEST_F(DockingTest, ALayoutNameUsedTwiceIsReported) {
    run(R"(
        root = ApplicationWindow {
            DockSpace { id = "ds", layout = { split = "left", "a", "b" } },
            Window { id = "w1", title = "One", layoutName = "same", dock = "a" },
            Window { id = "w2", title = "Two", layoutName = "same", dock = "b" },
            Window { id = "w3", title = "Three", dock = "b" },
            Window { id = "w4", title = "Three", dock = "b" }, -- the same title without layoutName: not an error
        })");
    m_h.renderFrames("root", 3);
    EXPECT_TRUE(hasError("Window \"Two\": the layoutName \"same\" is used twice"));
    EXPECT_FALSE(hasError("Window \"One\""));
    EXPECT_FALSE(hasError("\"Three\""));
    // The first keeps the name: it is the one saved.
    run(R"(local l = ds:saveLayout()
           assert(l[1].windows[1] == "same" and #l[1].windows == 1, ds:saveLayoutText()))");
}

// A window built again for the same row (a Repeater's delegate after its item changed) takes over the layoutName of the
// one before, which lives on until the collector gets to it: that was reported as a name used twice, and the new window
// was left out of saved layouts.
TEST_F(DockingTest, ARebuiltWindowTakesItsLayoutNameOver) {
    run(R"(
        s = state { items = { "one" } }
        root = ApplicationWindow {
            DockSpace { id = "ds", name = "space", layout = { split = "left", "a", "b" } },
            Repeater { model = function() return s.items end,
                delegate = function(item) return Window { title = item, layoutName = "doc", dock = "a" } end },
            Window { title = "Other", layoutName = "other", dock = "b" },
        }
        collectgarbage("stop"))");
    m_h.renderFrames("root", 3);
    const ImGuiWindow* before = imguiWindow("doc");
    run("s.items = { 'two' }");
    m_h.renderFrames("root", 3);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    EXPECT_EQ(std::ranges::count(docking::namedWindows(), "doc", &docking::NamedWindow::key), 1);
    const ImGuiWindow* after = imguiWindow("doc");
    ASSERT_NE(after, nullptr);
    EXPECT_NE(after, before);
    EXPECT_TRUE(std::string_view{after->Name}.starts_with("two"));
    run(R"(local l = ds:saveLayout()
           assert(#l[1].windows == 1 and l[1].windows[1] == "doc", ds:saveLayoutText())
           collectgarbage("restart"); collectgarbage(); collectgarbage())");
    // The old one, destroyed, doesn't take the name with it.
    EXPECT_EQ(imguiWindow("doc"), after);
    m_h.renderFrames("root", 2);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// A closed window doesn't render, so it doesn't name itself: it keeps its place in saved layouts all the same, until an
// open one with its layoutName takes it. Both open, they are reported.
TEST_F(DockingTest, AClosedWindowKeepsItsLayoutNameUntilAnotherShowsWithIt) {
    run(R"(
        s = state { one = true, two = false }
        root = ApplicationWindow {
            DockSpace { id = "ds", name = "space", layout = { split = "left", "a", "b" } },
            Window { title = "One", layoutName = "same", dock = "a", open = bind(s, "one") },
            Window { title = "Two", layoutName = "same", dock = "b", open = bind(s, "two") },
        })");
    m_h.renderFrames("root", 3);
    run("s.one = false");
    m_h.renderFrames("root", 5);
    run(R"(local l = ds:saveLayout()
           assert(l[1].windows[1] == "same", ds:saveLayoutText()))");
    run("s.two = true");
    m_h.renderFrames("root", 5);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    run(R"(local l = ds:saveLayout()
           assert(type(l[1]) == "string" and l[2].windows[1] == "same", ds:saveLayoutText()))");
    run("s.one = true");
    m_h.renderFrames("root", 2);
    EXPECT_TRUE(hasError("Window \"Two\": the layoutName \"same\" is used twice"));
}

// ---------------------------------------------------------------------------------------------------------------
// DockSpace { persist }: the arrangement kept in ui.storage between runs (each run a harness of its own over one
// storage folder).

namespace {

constexpr std::string_view persisted = R"(
    root = ApplicationWindow {
        app = "DockPersistTest", padding = 0, scrollable = false,
        DockSpace {
            id = "ds", name = "editor", persist = "layout.lua",
            layout = { split = "left", ratio = 0.25, "scene", { split = "down", ratio = 0.5, "console", "view" } },
        },
        Window { id = "scene", title = "Scene", dock = "scene" },
        Window { id = "console", title = "Console", dock = "console" },
        Window { id = "view", title = "View", dock = "editor" },
    })";

class DockPersistTest : public ::testing::Test {
protected:
    /// A new run of the app: a new harness (the last one gone first: one at a time), the same storage folder.
    void start(std::string_view code = persisted) {
        m_h.reset();
        m_h.emplace(test::HeadlessFrame::Options{.builtins = true, .storageDir = m_dir.path()});
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        ASSERT_EQ(m_h->run(code), "");
        m_h->renderFrames("root", 3);
    }
    void run(std::string_view code) { ASSERT_EQ(m_h->run(code), ""); }
    ImGuiDockNode* areaNode(std::string_view area) {
        for (const auto& [n, id] : m_h->instance<DockSpace>("ds")->areas())
            if (n == area) return ImGui::DockBuilderGetNode(id);
        return nullptr;
    }
    [[nodiscard]] std::filesystem::path saved() const { return m_dir.path() / "layout.lua"; }
    [[nodiscard]] std::string savedText() const {
        std::ifstream in{saved(), std::ios::binary};
        return {std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
    }
    /// The user drags Console onto the scene area (a tab after Scene) and lets go.
    void rearrange() {
        moveWindow("Console", areaNode("scene")->ID);
        m_h->renderFrames("root", 3);
    }

    test::TempDir m_dir;
    std::optional<test::HeadlessFrame> m_h;
};

} // namespace

TEST_F(DockPersistTest, TheUsersChangeIsSavedAndRestoredOnTheNextRun) {
    start();
    EXPECT_FALSE(std::filesystem::exists(saved())) << "a build isn't the user's change";
    rearrange();
    ASSERT_TRUE(std::filesystem::exists(saved()));
    run("text = ds:saveLayoutText()");
    run("assert(ui.storage.read('layout.lua') == text, ui.storage.read('layout.lua'))");

    start(); // the next run
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    EXPECT_EQ(imguiWindow("Console")->DockId, areaNode("scene")->ID);
    EXPECT_EQ(tabTitles(areaNode("scene")), (std::vector<std::string>{"Scene", "Console"}));
}

TEST_F(DockPersistTest, AResetHoldsAtTheNextRun) {
    start();
    rearrange();
    ASSERT_TRUE(std::filesystem::exists(saved()));
    run("ds:resetLayout()");
    m_h->renderFrames("root", 3);
    EXPECT_FALSE(std::filesystem::exists(saved()));
    EXPECT_EQ(imguiWindow("Console")->DockId, areaNode("console")->ID);

    start();
    EXPECT_EQ(imguiWindow("Console")->DockId, areaNode("console")->ID);
    // Changed again after the reset: saved again.
    rearrange();
    EXPECT_TRUE(std::filesystem::exists(saved()));
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

TEST_F(DockPersistTest, ABadSavedLayoutFallsBackToTheLayoutQuietly) {
    // Cut short by a crash, not a layout at all, a split that doesn't exist, edited into code.
    for (const std::string_view bad :
         {std::string_view{"{ split = \"left\", ratio = "}, std::string_view{"\"scene\""},
          std::string_view{"{ split = \"sideways\", \"a\", \"b\" }"}, std::string_view{"os.exit(1)"},
          std::string_view{"\x00\xff garbage", 10}, std::string_view{}}) {
        m_dir.write("layout.lua", bad);
        start();
        EXPECT_TRUE(luaui::errors().empty()) << bad << ": " << luaui::errors().front();
        EXPECT_EQ(imguiWindow("Console")->DockId, areaNode("console")->ID) << bad;
        EXPECT_NEAR(areaNode("scene")->Size.x, 200.0f, 2.0f) << bad;
    }
}

TEST_F(DockPersistTest, ALoadedLayoutIsSavedOnceBuilt) {
    start();
    run(R"(assert(ds:loadLayout { split = "right", ratio = 0.4, { area = "scene", windows = { "Scene", "Console" } },
                                  { area = "view", windows = { "View" } } }))");
    m_h->renderFrames("root", 5);
    ASSERT_TRUE(std::filesystem::exists(saved()));
    run("assert(ui.storage.read('layout.lua') == ds:saveLayoutText(), ui.storage.read('layout.lua'))");
    EXPECT_NE(savedText().find("\"right\""), std::string::npos) << savedText();
}

TEST_F(DockPersistTest, PersistWithoutAnAppIsReported) {
    std::string code{persisted};
    code.replace(code.find("app = \"DockPersistTest\","), std::string_view{"app = \"DockPersistTest\","}.size(), "");
    start(code);
    EXPECT_TRUE(hasError("DockSpace: persist = \"layout.lua\": the app has no storage folder"));
    rearrange(); // saving is skipped, reported once
    EXPECT_EQ(std::ranges::count_if(luaui::errors(),
                                    [](const std::string& e) { return e.find("persist") != std::string::npos; }),
              1);
    EXPECT_FALSE(std::filesystem::exists(saved()));
}

// The app goes to the background (a phone's OS may kill it there without a quit): what waited for a later frame is
// saved at once (DockSpace's SaveHook), and nothing else.
TEST_F(DockPersistTest, TheBackgroundSavesWhatWaitedForALaterFrame) {
    const auto background = [&] {
        run("native.injectLifecycle('background')");
        m_h->advanceTime(0.0); // the loop iteration it comes in
    };
    start();
    background();
    EXPECT_FALSE(std::filesystem::exists(saved())) << "the built `layout` isn't the user's change: still not saved";

    // A loaded layout, built but not settled: saved now rather than a few frames later.
    run(R"(assert(ds:loadLayout { split = "right", ratio = 0.4, { area = "scene", windows = { "Scene", "Console" } },
                                  { area = "view", windows = { "View" } } }))");
    m_h->renderFrame("root");
    ASSERT_FALSE(std::filesystem::exists(saved())) << "the test needs the save still pending";
    background();
    ASSERT_TRUE(std::filesystem::exists(saved()));
    EXPECT_NE(savedText().find("\"right\""), std::string::npos) << savedText();

    // A reset deletes the saved arrangement on the next frame: now instead.
    run("ds:resetLayout()");
    ASSERT_TRUE(std::filesystem::exists(saved()));
    background();
    EXPECT_FALSE(std::filesystem::exists(saved()));
    m_h->renderFrames("root", 3);
    EXPECT_FALSE(std::filesystem::exists(saved()));
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// Each kind of change the user makes is saved (DockSpace writes its text again only when what the text says changed,
// so this checks nothing the text depends on is missed): a tab moved to another area, a border moved, another tab
// selected. Frames that change nothing write nothing.
TEST_F(DockPersistTest, EveryKindOfChangeIsSavedAndNoChangeIsNotWritten) {
    start();
    const auto savedAgain = [&] {
        m_h->renderFrames("root", 3);
        if (!std::filesystem::exists(saved())) return false;
        run("assert(ui.storage.read('layout.lua') == ds:saveLayoutText(), ui.storage.read('layout.lua'))");
        std::filesystem::remove(saved());
        return true;
    };
    rearrange(); // Console: a tab after Scene, in the scene area
    EXPECT_TRUE(savedAgain()) << "a tab moved to another area";
    m_h->renderFrames("root", 10);
    EXPECT_FALSE(std::filesystem::exists(saved())) << "nothing changed";
    run("ds:focusArea('left') ds:focusArea('left')");
    m_h->renderFrames("root", 3);
    std::filesystem::remove(saved()); // whatever the focus did
    run("assert(ds:resizeArea('right'))");
    EXPECT_TRUE(savedAgain()) << "a border moved";
    run("assert(ds:selectTab('next'))");
    EXPECT_TRUE(savedAgain()) << "another tab selected";
    m_h->renderFrames("root", 10);
    EXPECT_FALSE(std::filesystem::exists(saved())) << "nothing changed";
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// Only the user's changes are told and saved: not the ones the script makes to the set of Windows, which the next
// change of the user's saves with it.
class DockScriptChangeTest : public DockPersistTest {
protected:
    void SetUp() override {
        start(R"(
            s = state { docs = { "A", "B" }, tool = true, toolDock = "side", title = "Info", can = true }
            changes = 0
            root = ApplicationWindow {
                app = "DockPersistTest", padding = 0, scrollable = false,
                DockSpace {
                    id = "ds", name = "editor", persist = "layout.lua",
                    layout = { split = "left", ratio = 0.25, "side", { split = "down", ratio = 0.5, "low", "main" } },
                    onLayoutChanged = function() changes = changes + 1 end,
                },
                Window { title = "Scene", dock = "side" },
                Window { title = "Console", dock = "low" },
                Window { title = function() return s.title end, dock = "low", dockable = function() return s.can end },
                Window { title = "Tool", dock = function() return s.toolDock end, open = bind(s, "tool") },
                Repeater {
                    model = function() return s.docs end,
                    delegate = function(name)
                        return Window { title = name, dock = "main", open = true, onOpenChanged = function()
                            local left = {}
                            for _, d in ipairs(s.docs) do if d ~= name then left[#left + 1] = d end end
                            s.docs = left
                        end }
                    end,
                },
            })");
        m_h->renderFrames("root", 5);
        expectTold(0, "the start");
        reapplyTheme(); // the sizes of ImGui's style, for the mouse; the areas' gap changes their ratios
        m_h->renderFrames("root", 5);
        run("changes = 0");
        std::filesystem::remove(saved());
        // The harness's own window, as large as the app's, would take the mouse.
        ImGui::BringWindowToDisplayBehind(ImGui::FindWindowByName("##headless"),
                                          ImGui::FindWindowByName("##ApplicationWindow"));
    }
    /// The user's changes told since the last call, each saved; what was saved holds the whole arrangement.
    void expectTold(int count, std::string_view what) {
        const std::string told = std::format("assert(changes == {}, changes) changes = 0", count);
        EXPECT_EQ(m_h->run(told), "") << what;
        run("changes = 0");
        EXPECT_EQ(std::filesystem::exists(saved()), count > 0) << what << ": " << savedText();
        if (count > 0) EXPECT_EQ(savedText(), m_h->instance<DockSpace>("ds")->saveLayoutText()) << what;
        std::filesystem::remove(saved());
    }
    /// At least one change of the user's was told and saved (the script's, beside it, may have settled after it).
    void expectToldAndSaved(std::string_view what) {
        EXPECT_EQ(m_h->run("assert(changes > 0) changes = 0"), "") << what;
        EXPECT_TRUE(std::filesystem::exists(saved())) << what;
        std::filesystem::remove(saved());
    }
    /// Runs `code`, renders until its effects are over and collects what it dropped.
    void script(std::string_view code) {
        run(code);
        m_h->renderFrames("root", 6);
        run("collectgarbage() collectgarbage()");
        m_h->renderFrames("root", 6);
    }
    void mouse(ImVec2 at, bool down) {
        ImGui::GetIO().AddMousePosEvent(at.x, at.y);
        ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, down);
    }
    /// The middle of the close button of the tab of the Window `title`, or of the tab's label.
    static ImVec2 tabPoint(std::string_view title, bool close) {
        const ImGuiWindow* w = imguiWindow(title);
        const dock_chrome::AreaLook look = dock_chrome::areaLook(*w->DockNode, docking::dockLook().chrome());
        for (const docking::DockTab& tab : look.tabs)
            if (tab.id == w->TabId)
                return close ? ImVec2{(tab.closeMin.x + tab.closeMax.x) / 2, (tab.closeMin.y + tab.closeMax.y) / 2}
                             : ImVec2{tab.min.x + 4.0f, (tab.min.y + tab.max.y) / 2};
        ADD_FAILURE() << "no tab " << title;
        return {};
    }
};

TEST_F(DockScriptChangeTest, WindowsTheScriptChangesAreNotTold) {
    const std::string start = m_h->instance<DockSpace>("ds")->saveLayoutText().value_or("");
    for (const std::string_view code :
         {"s.docs = { 'A', 'B', 'C' }", "s.docs = { 'C', 'D' }", "s.docs = {}", "s.docs = { 'E' }", "s.tool = false",
          "s.tool = true", "s.toolDock = 'main'", "s.tool = false", "s.docs = {}", "s.tool = true",
          "s.toolDock = 'low'", "s.title = 'Details'", "s.can = false", "s.can = true", "s.toolDock = 'side'",
          "s.docs = { 'F', 'G' }"}) {
        script(code);
        expectTold(0, code);
    }
    EXPECT_NE(m_h->instance<DockSpace>("ds")->saveLayoutText(), start);
    // The user's next change saves the arrangement as it is, the script's changes in it.
    moveWindow("Console", imguiWindow("Scene")->DockId);
    m_h->renderFrames("root", 6);
    EXPECT_NE(savedText().find("\"F\", \"G\""), std::string::npos) << savedText();
    EXPECT_EQ(savedText().find("\"A\""), std::string::npos) << savedText();
    expectTold(1, "the user's");
}

// An area the script empties takes its closed windows along, and the areas beside it other shares.
TEST_F(DockScriptChangeTest, AnAreaTheScriptEmptiesIsNotTold) {
    script("s.tool = false");
    moveWindow("Scene", 0);
    m_h->renderFrames("root", 6);
    expectTold(1, "Scene undocked");
    script("s.tool = true");
    script("s.toolDock = 'main'");
    expectTold(0, "the side area is gone");
}

// Nor when the app goes to the background before the next frame.
TEST_F(DockScriptChangeTest, TheBackgroundDoesntSaveTheScriptsChanges) {
    run("s.docs = { 'A', 'B', 'C' }");
    for (int i = 0; i < 6; ++i) {
        m_h->renderFrame("root");
        run("native.injectLifecycle('background')");
        m_h->advanceTime(0.0);
        EXPECT_FALSE(std::filesystem::exists(saved())) << i << ": " << savedText();
    }
    expectTold(0, "a window added");
}

// The user's change on the frame of the script's, or on the ones its effects take, isn't lost.
TEST_F(DockScriptChangeTest, TheUsersChangeBesideTheScriptsIsTold) {
    const std::array<std::string_view, 4> codes{"s.docs = { 'A', 'B', 'C' }", "s.docs = { 'A', 'B' }", "s.tool = false",
                                                "s.tool = true"};
    for (int late = 0; late < 5; ++late) {
        for (const std::string_view code : codes) {
            const std::string what = std::format("{}, {} frames later", code, late);
            run(code);
            m_h->renderFrames("root", late);
            const ImGuiWindow* scene = imguiWindow("Scene");
            const bool together = imguiWindow("Console")->DockId == scene->DockId;
            moveWindow("Console", together ? imguiWindow("Info")->DockId : scene->DockId);
            m_h->renderFrames("root", 6);
            expectToldAndSaved(what + ": a window moved");
        }
        run(codes[static_cast<std::size_t>(late % 2)]);
        m_h->renderFrames("root", late);
        ImGui::FocusWindow(imguiWindow("Scene"));
        run("assert(ds:resizeArea('right', 10))");
        m_h->renderFrames("root", 6);
        expectToldAndSaved("a border moved by the keyboard");
        ImGui::FocusWindow(imguiWindow("Scene"));
        script("");
        run("changes = 0");
        std::filesystem::remove(saved());
        run(codes[static_cast<std::size_t>(late % 2)]);
        m_h->renderFrames("root", late);
        const std::string selected = selectedTitle(imguiWindow("Scene")->DockNode);
        run("assert(ds:selectTab('next'))");
        m_h->renderFrames("root", 6);
        EXPECT_NE(selectedTitle(imguiWindow("Scene")->DockNode), selected);
        expectToldAndSaved("a tab selected by the keyboard");
    }
}

TEST_F(DockScriptChangeTest, ASplitterDraggedWhileTheScriptAddsAWindowIsTold) {
    for (int at = 0; at < 4; ++at) {
        const ImGuiDockNode* root = imguiWindow("Scene")->DockNode;
        while (root->ParentNode)
            root = root->ParentNode;
        ImVec2 p = dock_chrome::splitterRect(*root).GetCenter();
        mouse(p, false);
        m_h->renderFrames("root", 6);
        const auto step = [&](int i) {
            if (i == at) run(std::format("s.docs = {{ 'A', 'B', 'New{}' }}", at));
            m_h->renderFrame("root");
        };
        mouse(p, true);
        step(0);
        p.x += 30.0f;
        mouse(p, true);
        step(1);
        step(2);
        run("assert(changes == 0, 'told while dragging')");
        mouse(p, false);
        step(3);
        m_h->renderFrames("root", 6);
        run("assert(changes == 1, changes)");
        std::filesystem::remove(saved());
        run("changes = 0");
        script("");
        expectTold(0, "after the drag");
    }
}

TEST_F(DockScriptChangeTest, ATabTheUserSelectsWhileTheScriptAddsAWindowIsTold) {
    script("s.toolDock = 'low'");
    ImGui::FocusWindow(imguiWindow("Console"));
    m_h->renderFrames("root", 6);
    std::filesystem::remove(saved());
    run("changes = 0");
    const ImVec2 at = tabPoint("Info", false);
    mouse(at, false);
    m_h->renderFrames("root", 2);
    mouse(at, true);
    run("s.docs = { 'A', 'B', 'C' }");
    m_h->renderFrame("root");
    mouse(at, false);
    m_h->renderFrames("root", 6);
    ASSERT_NE(savedText().find("selected = \"Info\""), std::string::npos) << savedText();
}

// Closed with its button: the user's, also when the script drops the window's element then, or adds another.
TEST_F(DockScriptChangeTest, AWindowTheUserClosesIsTold) {
    script("s.docs = { 'A', 'B', 'C' }");
    for (const std::string_view add : {"", "s.toolDock = 'main'"}) {
        const std::string closed = selectedTitle(imguiWindow("A")->DockNode);
        ASSERT_FALSE(closed.empty());
        const ImVec2 at = tabPoint(closed, true);
        mouse(at, false);
        m_h->renderFrames("root", 2);
        mouse(at, true);
        m_h->renderFrame("root");
        mouse(at, false);
        m_h->renderFrame("root");
        run(add);
        m_h->renderFrames("root", 6);
        run(std::format("for _, d in ipairs(s.docs) do assert(d ~= '{}', d) end", closed));
        EXPECT_NE(m_h->run("assert(changes == 0)"), "") << add;
        EXPECT_TRUE(std::filesystem::exists(saved())) << add;
        run("changes = 0");
        std::filesystem::remove(saved());
        script(""); // the element collected
        expectTold(0, "collected");
    }
}

// A closed window hides its area, and ImGui gives the area beside it the whole size: the saved ratio stays the one both
// get when the window opens again (it was saved as 0.99, or from the size the hidden area had before a resize).
TEST_F(DockingTest, AHiddenAreaKeepsItsShareInASavedLayout) {
    run(R"(
        s = state { files = true, outline = true }
        root = ApplicationWindow {
            padding = 0, scrollable = false,
            DockSpace { id = "ds", name = "main",
                        layout = { split = "left", ratio = 0.25, { split = "up", ratio = 0.4, "files", "outline" }, "editor" } },
            Window { title = "Files", dock = "files", open = bind(s, "files") },
            Window { title = "Outline", dock = "outline", open = bind(s, "outline") },
            Window { title = "Editor", dock = "editor" },
        }
        function near(value, expected) assert(math.abs(value - expected) < 0.01, value .. ": " .. ds:saveLayoutText()) end)");
    m_h.renderFrames("root", 5);
    run("near(ds:saveLayout()[1].ratio, 0.4) s.outline = false");
    m_h.renderFrames("root", 3);
    run("near(ds:saveLayout()[1].ratio, 0.4) s.outline = true s.files = false");
    m_h.renderFrames("root", 3);
    m_h.setSize(800.0f, 300.0f);
    m_h.renderFrames("root", 3);
    run("near(ds:saveLayout()[1].ratio, 0.4) s.outline = false");
    m_h.renderFrames("root", 3);
    m_h.setSize(500.0f, 300.0f);
    m_h.renderFrames("root", 3);
    // Both closed: the split beside the central area, which keeps its size in pixels, not its share.
    run("closed = ds:saveLayout() near(closed[1].ratio, 0.4) s.files = true s.outline = true");
    m_h.renderFrames("root", 3);
    run("near(closed.ratio, ds:saveLayout().ratio) near(closed.ratio, 0.4)");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// A Window closed since the start hasn't shown, but the saved layout says where it goes: it is saved there again (it
// was dropped, and docked at its `dock` in the run after).
TEST_F(DockPersistTest, AWindowClosedSinceTheStartKeepsItsSavedPlace) {
    const auto code = [](std::string_view open) {
        return std::format(R"(
            s = state {{ open = {} }}
            root = ApplicationWindow {{
                app = "DockPersistTest", padding = 0, scrollable = false,
                DockSpace {{
                    id = "ds", name = "editor", persist = "layout.lua",
                    layout = {{ split = "left", ratio = 0.25, "scene", {{ split = "down", ratio = 0.5, "console", "view" }} }},
                }},
                Window {{ title = "Scene", dock = "scene" }},
                Window {{ title = "Console", dock = "console" }},
                Window {{ title = "Inspector", dock = "view", open = bind(s, "open") }},
                Window {{ title = "Notes", dock = "view", open = bind(s, "open") }},
            }})",
                           open);
    };
    start(code("true"));
    moveWindow("Inspector", areaNode("scene")->ID);
    moveWindow("Notes", 0);
    m_h->renderFrames("root", 3);
    run("s.open = false");
    m_h->renderFrames("root", 3);
    ASSERT_NE(savedText().find("\"Inspector\""), std::string::npos) << savedText();

    start(code("false"));
    const std::string before = savedText();
    rearrange();
    ASSERT_NE(savedText(), before);
    run(R"(l = ds:saveLayout()
           assert(l[1].windows[3] == "Inspector" and l.floating[1] == "Notes", ds:saveLayoutText())
           assert(ui.storage.read('layout.lua') == ds:saveLayoutText(), ui.storage.read('layout.lua'))
           s.open = true)");
    m_h->renderFrame("root"); // listed once from the frame it opens on, in the same place
    run("assert(#ds:saveLayout()[1].windows == 3 and #ds:saveLayout().floating == 1, ds:saveLayoutText())");

    start(code("true"));
    EXPECT_EQ(imguiWindow("Inspector")->DockId, areaNode("scene")->ID);
    EXPECT_EQ(imguiWindow("Notes")->DockId, 0u);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// One that showed and is gone for good (a document's) isn't kept: its element is no more.
TEST_F(DockingTest, AWindowGoneSinceItShowedLeavesTheSavedLayout) {
    run(R"(
        s = state { items = { "doc" } }
        root = ApplicationWindow {
            padding = 0, scrollable = false,
            DockSpace { id = "ds", name = "editor", layout = { split = "left", "side", { area = "main", windows = { "doc" } } } },
            Repeater { model = function() return s.items end, delegate = function(item) return Window { title = item } end },
        })");
    m_h.renderFrames("root", 3);
    run("assert(ds:saveLayoutText():find('doc'), ds:saveLayoutText()) s.items = {}");
    m_h.renderFrames("root", 3);
    run("collectgarbage() collectgarbage()");
    m_h.renderFrames("root", 3);
    run("assert(not ds:saveLayoutText():find('doc'), ds:saveLayoutText())");
}

// A closed window is undocked by a build as the others are. ImGui kept the node it was docked in, whose number the new
// tree gives another area: the window was saved there, and docked there when it opened.
TEST_F(DockingTest, ABuildUndocksClosedWindowsToo) {
    run(R"(
        s = state { open = true }
        root = ApplicationWindow {
            padding = 0, scrollable = false,
            DockSpace { id = "ds", name = "editor",
                        layout = { split = "left", ratio = 0.25, "scene", { split = "down", ratio = 0.5, "console", "view" } } },
            Window { title = "Scene", dock = "scene" },
            Window { title = "Console", dock = "console" },
            Window { title = "View", dock = "view" },
            Window { id = "tool", title = "Tool", open = bind(s, "open") },
            Window { id = "logWindow", title = "Log", dock = "scene", open = bind(s, "open") },
        })");
    m_h.renderFrames("root", 3);
    const auto dockThenClose = [&] {
        moveWindow("Tool", areaNode("ds", "console")->ID);
        moveWindow("Log", areaNode("ds", "console")->ID);
        m_h.renderFrames("root", 3);
        run("s.open = false");
        m_h.renderFrames("root", 3);
        run("assert(#ds:saveLayout()[2][1].windows == 3, ds:saveLayoutText())");
    };
    dockThenClose();
    run("ds:resetLayout()");
    m_h.renderFrames("root", 5);
    // The one the user docked is in no area, the other in the one it names, where it will dock.
    run(R"(local text = ds:saveLayoutText()
           assert(not text:find("Tool") and not text:find("floating"), text)
           assert(ds:saveLayout()[1].windows[2] == "Log" and #ds:saveLayout()[2][1].windows == 1, text)
           s.open = true)");
    m_h.renderFrames("root", 3);
    EXPECT_FALSE(window("tool")->docked());
    EXPECT_EQ(imguiWindow("Log")->DockId, areaNode("ds", "scene")->ID);

    dockThenClose();
    run(R"(assert(ds:loadLayout { split = "left", ratio = 0.3, "scene", { split = "down", "console",
                                  { area = "view", windows = { "View", "Tool" } }, }, floating = { "Log" } }))");
    m_h.renderFrames("root", 5);
    run(R"(local l, text = ds:saveLayout(), ds:saveLayoutText()
           assert(l[2][2].windows[2] == "Tool" and l.floating[1] == "Log" and #l[2][1].windows == 1, text)
           s.open = true)");
    m_h.renderFrames("root", 3);
    EXPECT_EQ(imguiWindow("Tool")->DockId, areaNode("ds", "view")->ID);
    EXPECT_FALSE(window("logWindow")->docked());
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// On demand, as the Engine renders, with nothing else asking for frames (a script's timer calls it while the app
// idles): what takes a few frames asks for them, and for no more.
TEST_F(DockPersistTest, WhatTakesAFewFramesAsksForThem) {
    start();
    const auto whileRequested = [&] {
        int n = 0;
        for (; n < 100 && secondsUntilFrame() == 0.0; ++n)
            m_h->renderFrame("root");
        return n;
    };
    whileRequested();
    run(R"(assert(ds:loadLayout { split = "right", ratio = 0.4,
                                  { area = "scene", windows = { "Console", "Scene" }, selected = "Console" }, "view" }))");
    EXPECT_LT(whileRequested(), 100) << "the app kept asking for frames";
    EXPECT_EQ(tabTitles(areaNode("scene")), (std::vector<std::string>{"Console", "Scene"}));
    EXPECT_EQ(selectedTitle(areaNode("scene")), "Console");
    ASSERT_TRUE(std::filesystem::exists(saved())) << "a loaded layout is saved once it settled";

    run("ds:resetLayout()");
    EXPECT_LT(whileRequested(), 100);
    EXPECT_FALSE(std::filesystem::exists(saved()));
    ASSERT_NE(areaNode("console"), nullptr);
    EXPECT_EQ(tabTitles(areaNode("console")), (std::vector<std::string>{"Console"}));

    ImGui::FocusWindow(imguiWindow("Scene"));
    whileRequested();
    const float width = areaNode("scene")->Size.x;
    run("assert(ds:resizeArea('right'))");
    EXPECT_LT(whileRequested(), 100);
    EXPECT_GT(areaNode("scene")->Size.x, width);

    run("assert(ds:moveWindow('right'))");
    EXPECT_LT(whileRequested(), 100);
    ASSERT_NE(imguiWindow("Scene")->DockNode, nullptr);
    EXPECT_EQ(imguiWindow("Scene")->DockNode->Windows.Size, 2);
    EXPECT_NE(savedText().find("\"Scene\""), std::string::npos) << savedText();
    EXPECT_TRUE(std::isinf(secondsUntilFrame()));
}

// ImGui gives a new area the number of one that is gone: the area of one DockSpace that had the focus last may be
// another's by now, which this one's methods moved the borders of.
TEST_F(DockingTest, TheAreaFocusedLastIsTheDockSpacesOwn) {
    run(R"(
        root = ApplicationWindow {
            padding = 0, scrollable = false,
            DockSpace { id = "l", name = "l", height = 280, layout = { split = "left", "la", "lb" } },
            DockSpace { id = "r", name = "r", height = 280 },
            Window { title = "LA", dock = "la" }, Window { title = "LB", dock = "lb" },
            Window { title = "R1", dock = "r" }, Window { title = "R2", dock = "r" },
        })");
    m_h.renderFrames("root", 4);
    const ImGuiID last = areaNode("l", "la")->ID;
    ImGui::FocusWindow(imguiWindow("LA"));
    m_h.renderFrames("root", 3);
    moveWindow("LA", 0);
    moveWindow("R2", 0);
    m_h.renderFrames("root", 3);
    ASSERT_EQ(ImGui::DockBuilderGetNode(last), nullptr);
    dropWindow("R2", docking::spaceId("r"), ImGuiDir_Right);
    m_h.renderFrames("root", 3);
    ImGui::FocusWindow(nullptr);
    const ImGuiDockNode* recycled = ImGui::DockBuilderGetNode(last);
    ASSERT_NE(recycled, nullptr);
    ASSERT_NE(recycled->ParentNode, nullptr);
    ASSERT_EQ(recycled->ParentNode->ID, docking::spaceId("r"));
    const float width = recycled->Size.x;
    run("assert(not l:resizeArea('left', 40), 'l has one area, no border')");
    m_h.renderFrames("root", 2);
    EXPECT_FLOAT_EQ(recycled->Size.x, width);
}

// An area whose windows are gone for good (documents docked beside the last one, then closed) isn't saved: each made
// the saved layout a split deeper, until it was too deep to be read again.
TEST_F(DockingTest, AreasLeftEmptyForGoodAreNotSaved) {
    run(R"(
        s = state { docs = {} }
        root = ApplicationWindow {
            padding = 0, scrollable = false,
            DockSpace { id = "ds", name = "editor", layout = { split = "left", ratio = 0.25, "side", "main" } },
            Window { title = "Side", dock = "side" },
            Window { title = "Main", dock = "main" },
            Repeater { model = function() return s.docs end, delegate = function(doc) return Window { title = doc } end },
        })");
    m_h.renderFrames("root", 3);
    for (int i = 1; i <= 34; ++i) {
        const std::string doc = std::format("doc {}", i);
        run(std::format("s.docs = {{ '{}' }}", doc));
        m_h.renderFrames("root", 2);
        dropWindow(doc, ImGui::DockBuilderGetCentralNode(docking::spaceId("editor"))->ID, ImGuiDir_Right);
        m_h.renderFrames("root", 3);
        ASSERT_NE(imguiWindow(doc)->DockNode, nullptr);
        if (i == 1) run("assert(ds:saveLayoutText():find('doc 1'), ds:saveLayoutText())");
        run("s.docs = {}");
        m_h.renderFrames("root", 3);
        run("collectgarbage() collectgarbage()");
    }
    m_h.renderFrames("root", 3);
    run(R"(local l = assert(ds:saveLayout(), "too deep")
           assert(l.split == "left" and l[1].area == "side" and not l[2].split and l[2].windows[1] == "Main",
                  ds:saveLayoutText())
           assert(ds:loadLayout(ds:saveLayoutText())))");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// Nor do windows that a loaded layout places and that never show (closed ones, or no more) make it that deep.
TEST_F(DockingTest, AreasOfWindowsThatNeverShowDontMakeTheSavedLayoutTooDeep) {
    run(R"(
        layout = { area = "main", windows = { "Main" } }
        for i = 1, 30 do layout = { split = "left", { windows = { "gone " .. i } }, layout } end
        root = ApplicationWindow {
            padding = 0, scrollable = false,
            DockSpace { id = "ds", name = "editor", layout = layout },
            Window { title = "Main" },
            Repeater { model = { "1", "2", "3", "4" }, delegate = function(doc) return Window { title = doc } end },
        })");
    m_h.renderFrames("root", 3);
    run("assert(ds:saveLayoutText():find('gone 1'))");
    for (const char* doc : {"1", "2", "3", "4"}) {
        dropWindow(doc, ImGui::DockBuilderGetCentralNode(docking::spaceId("editor"))->ID, ImGuiDir_Right);
        m_h.renderFrames("root", 3);
    }
    run(R"(assert(ds:saveLayout(), "too deep")
           local text = ds:saveLayoutText()
           assert(text:find('windows = { "4" }', 1, true) and text:find('"gone 30"', 1, true), text)
           assert(ds:loadLayout(text)))");
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// Area names follow what the user does to the areas (ImGui's numbers for them don't: a split area keeps its number for
// both halves, a merge deletes both areas' numbers, and a new area takes the first free one).
TEST_F(DockingTest, AnEmptiedAreasNameGoesToNoOtherArea) {
    run(R"(
        s = state { late = false }
        root = ApplicationWindow {
            padding = 0, scrollable = false,
            DockSpace { id = "ds", name = "editor", layout = { split = "left", ratio = 0.3, "tools", "main" } },
            Window { title = "Tools", dock = "tools" },
            Window { title = "Main", dock = "main" },
            Window { title = "Late", dock = "main", open = bind(s, "late") },
        })");
    m_h.renderFrames("root", 3);
    moveWindow("Tools", 0); // dragged out: its area goes
    m_h.renderFrames("root", 2);
    dropWindow("Tools", docking::spaceId("editor"), ImGuiDir_Down);
    m_h.renderFrames("root", 3);
    ASSERT_NE(imguiWindow("Tools")->DockNode, nullptr);
    EXPECT_EQ(areaNode("ds", "main"), imguiWindow("Main")->DockNode);
    EXPECT_EQ(areaNode("ds", "tools"), nullptr);
    run(R"(local l = ds:saveLayout()
           assert(l.split == "down" and not l[1].area and l[1].windows[1] == "Tools" and l[2].area == "main",
                  ds:saveLayoutText())
           s.late = true)");
    m_h.renderFrames("root", 3);
    EXPECT_EQ(imguiWindow("Late")->DockNode, imguiWindow("Main")->DockNode);
}

TEST_F(DockingTest, AnAreasNameStaysWithItsWindowsWhenTheOneBesideItGoes) {
    for (const bool changeDock : {false, true}) { // dragged out, or docked into the area beside it by its `dock`
        SCOPED_TRACE(changeDock);
        const std::string suffix = changeDock ? "2" : "1";
        run(std::format(R"(
            s = state {{ late = false, kept = true, dock = "a" }}
            root = ApplicationWindow {{
                padding = 0, scrollable = false,
                DockSpace {{ id = "ds{0}", name = "editor{0}", layout = {{ split = "left", ratio = 0.3,
                    {{ split = "up", "a", {{ area = "b", windows = {{ "B{0}", "Kept{0}", "Placed{0}" }} }} }}, "center" }} }},
                Window {{ title = "A{0}", dock = function() return s.dock end }},
                Window {{ title = "B{0}" }},
                Window {{ title = "Kept{0}", open = bind(s, "kept") }},
                Window {{ title = "Placed{0}", open = bind(s, "late") }},
                Window {{ title = "Late{0}", dock = "b", open = bind(s, "late") }},
            }})",
                        suffix));
        m_h.renderFrames("root", 3);
        run("s.kept = false");
        m_h.renderFrames("root", 2);
        if (changeDock)
            run("s.dock = 'b'");
        else
            moveWindow("A" + suffix, 0);
        m_h.renderFrames("root", 3);
        const ImGuiDockNode* b = imguiWindow("B" + suffix)->DockNode;
        ASSERT_NE(b, nullptr);
        EXPECT_EQ(areaNode(("ds" + suffix).c_str(), "b"), b);
        EXPECT_EQ(areaNode(("ds" + suffix).c_str(), "a"), nullptr);
        run(std::format(R"(local l = ds{0}:saveLayout()
                           local there = table.concat(l[1].windows, " ")
                           assert(l[1].area == "b" and there:find("Kept{0}") and there:find("Placed{0}"), there)
                           s.late = true s.kept = true)",
                        suffix));
        m_h.renderFrames("root", 3);
        for (const char* title : {"Late", "Kept", "Placed"})
            EXPECT_EQ(imguiWindow(title + suffix)->DockNode, b) << title;
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    }
}

// A window whose `dock` changes to the area beside the one it empties, which ImGui merges with it into their parent
// before the window docks: it goes where that area is now, not into the central one. So does a window docking there
// after it on the same frame.
TEST_F(DockingTest, AWindowDocksIntoTheAreaBesideTheOneItEmpties) {
    run(R"(
        s = state { dock = "a", other = "c" }
        root = ApplicationWindow {
            padding = 0, scrollable = false,
            DockSpace { id = "ds", name = "editor",
                        layout = { split = "left", { split = "up", "a", "b" }, { split = "down", "c", "main" } } },
            Window { title = "Mover", dock = function() return s.dock end },
            Window { title = "Follower", dock = function() return s.other end },
            Window { title = "Beside", dock = "b" },
            Window { title = "Main", dock = "main" },
        })");
    m_h.renderFrames("root", 3);
    run("s.dock = 'b' s.other = 'b'");
    m_h.renderFrames("root", 3);
    const ImGuiDockNode* b = imguiWindow("Beside")->DockNode;
    ASSERT_NE(b, nullptr);
    EXPECT_NE(b, imguiWindow("Main")->DockNode);
    EXPECT_EQ(imguiWindow("Mover")->DockNode, b);
    EXPECT_EQ(imguiWindow("Follower")->DockNode, b);
    EXPECT_EQ(areaNode("ds", "b"), b);
    EXPECT_EQ(areaNode("ds", "a"), nullptr);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// The same with no window in that area: it keeps its name, and the one the window left has none.
TEST_F(DockingTest, AWindowDocksIntoTheEmptyAreaBesideTheOneItEmpties) {
    run(R"(
        s = state { dock = "a", late = false }
        root = ApplicationWindow {
            padding = 0, scrollable = false,
            DockSpace { id = "ds", name = "editor", layout = { split = "left", { split = "up", "a", "b" }, "main" } },
            Window { title = "Mover", dock = function() return s.dock end },
            Window { title = "Main", dock = "main" },
            Window { title = "Late", dock = "b", open = bind(s, "late") },
        })");
    m_h.renderFrames("root", 3);
    run("s.dock = 'b'");
    m_h.renderFrames("root", 3);
    const ImGuiDockNode* b = imguiWindow("Mover")->DockNode;
    ASSERT_NE(b, nullptr);
    EXPECT_NE(b, imguiWindow("Main")->DockNode);
    EXPECT_EQ(areaNode("ds", "b"), b);
    EXPECT_EQ(areaNode("ds", "a"), nullptr);
    run("s.late = true");
    m_h.renderFrames("root", 3);
    EXPECT_EQ(imguiWindow("Late")->DockNode, b);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

TEST_F(DockingTest, ASplitAreasNameStaysWithTheWindowsThatWereThere) {
    run(R"(
        s = state { late = false }
        root = ApplicationWindow {
            padding = 0, scrollable = false,
            DockSpace { id = "ds", name = "editor", layout = { split = "left", ratio = 0.4, "scene", "main" } },
            Window { title = "Scene", dock = "scene" },
            Window { title = "Main", dock = "main" },
            Window { title = "Other" },
            Window { title = "Late", dock = "scene", open = bind(s, "late") },
        })");
    m_h.renderFrames("root", 3);
    dropWindow("Other", areaNode("ds", "scene")->ID, ImGuiDir_Up);
    m_h.renderFrames("root", 3);
    EXPECT_EQ(areaNode("ds", "scene"), imguiWindow("Scene")->DockNode);
    // And beside the central area.
    moveWindow("Other", 0);
    m_h.renderFrames("root", 3);
    EXPECT_EQ(areaNode("ds", "scene"), imguiWindow("Scene")->DockNode);
    dropWindow("Other", areaNode("ds", "main")->ID, ImGuiDir_Left);
    m_h.renderFrames("root", 3);
    EXPECT_EQ(areaNode("ds", "main"), imguiWindow("Main")->DockNode);
    run("s.late = true");
    m_h.renderFrames("root", 3);
    EXPECT_EQ(imguiWindow("Late")->DockNode, imguiWindow("Scene")->DockNode);
    // The keyboard moves one of two tabs out: the name stays with the other.
    ImGui::FocusWindow(imguiWindow("Late"));
    m_h.renderFrames("root", 2);
    run("assert(ds:moveWindow('up'))");
    m_h.renderFrames("root", 3);
    ASSERT_NE(imguiWindow("Late")->DockNode, imguiWindow("Scene")->DockNode);
    EXPECT_EQ(areaNode("ds", "scene"), imguiWindow("Scene")->DockNode);
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

// Whatever is dragged where, in two DockSpaces that share ImGui's numbers: an area's name is where its own window is.
TEST_F(DockingTest, AreaNamesFollowTheirWindowsThroughRandomDrags) {
    run(R"(
        root = ApplicationWindow {
            padding = 0, scrollable = false,
            DockSpace { id = "ds1", name = "one", height = 290,
                        layout = { split = "left", "a", { split = "up", "b", "c" } } },
            DockSpace { id = "ds2", name = "two", height = 290, layout = { split = "down", "d", "e" } },
            Repeater { model = { "a", "b", "c", "d", "e" }, delegate = function(n) return Window { title = n, dock = n } end },
            Repeater { model = { "1", "2", "3", "4", "5" }, delegate = function(n) return Window { title = n } end },
        })");
    m_h.renderFrames("root", 3);
    std::minstd_rand random{7};
    const auto pick = [&](int count) { return static_cast<int>(random() % static_cast<unsigned>(count)); };
    constexpr std::array names{"a", "b", "c", "d", "e"};
    constexpr std::array sides{ImGuiDir_None, ImGuiDir_Left, ImGuiDir_Right, ImGuiDir_Up, ImGuiDir_Down};
    for (int step = 0; step < 300; ++step) {
        const std::string dragged = std::to_string(1 + pick(5));
        if (imguiWindow(dragged)->DockNode) {
            moveWindow(dragged, 0);
        } else {
            const std::string onto = pick(2) ? names[static_cast<std::size_t>(pick(5))] : std::to_string(1 + pick(5));
            const ImGuiDockNode* target = imguiWindow(onto)->DockNode;
            if (onto == dragged || !target) continue;
            dropWindow(dragged, target->ID, sides[static_cast<std::size_t>(pick(5))]);
        }
        m_h.renderFrames("root", 1 + pick(3));
        for (const char* name : names)
            ASSERT_EQ(areaNode(*name < 'd' ? "ds1" : "ds2", name), imguiWindow(name)->DockNode) << name << " " << step;
    }
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}
