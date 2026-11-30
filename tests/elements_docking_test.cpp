// Docking through the headless frame harness: DockSpace builds its `layout` into dock nodes of the right sizes,
// Window { dock } docks into an area or the central one (and fills it), docks again after resetLayout(), floats while
// its area isn't rendered, and the errors (docking off, a bad layout, a name used twice).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.ui.elements.dock_space;
import imlui.ui.elements.window;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.test.headless_frame;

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

TEST_F(DockingTest, ANameUsedTwiceIsReported) {
    run(R"(root = ApplicationWindow {
        DockSpace { name = "a", height = 100, layout = { split = "left", "x", "y" } },
        DockSpace { name = "b", height = 100, layout = "x" },
    })");
    m_h.renderFrame("root");
    EXPECT_TRUE(hasError("the name \"x\" is used twice"));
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

