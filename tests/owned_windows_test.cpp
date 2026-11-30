// The child windows of dead elements are deleted (imlui.ui.owned_windows, imgui::discardChildWindows): views that build
// their elements again (a Repeater over a new model, a ListView whose rows are regrouped as the window is resized) no
// longer grow ImGui's window list without bound, while a live element keeps its window however long it is hidden.
#include <gtest/gtest.h>

import std;

import lua;
import imgui;
import imlui.lua.errors;
import imlui.ui.owned_windows;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

class OwnedWindowsTest : public ::testing::Test {
protected:
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    /// Renders `frames` frames, collecting Lua's garbage before each (the elements a rebuild dropped die).
    void renderCollecting(int frames) {
        for (int i = 0; i < frames; ++i) {
            run("collectgarbage(); collectgarbage()");
            m_h.renderFrame("root");
        }
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

/// Begins a frame in the harness's context by hand (for the ImGui-level tests).
void beginFrame() {
    ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame();
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize({400, 400});
    ImGui::Begin("##host", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
}
void endFrame() {
    ImGui::End();
    ImGui::Render();
}

} // namespace

TEST_F(OwnedWindowsTest, ARepeaterRebuildingItsCardsKeepsTheWindowCountBounded) {
    run(R"(
        s = state { gen = 0 }
        root = Column {
            Repeater {
                model = function() local t = {} for i = 1, 8 do t[i] = { s.gen, i } end return t end,
                delegate = function(item) return Card { width = 100, height = 40, Text { tostring(item[2]) } } end,
            },
        })");
    renderCollecting(4);
    const int steady = imgui::windowCount();
    EXPECT_GE(steady, 9); // the host and a window per card
    for (int i = 0; i < 50; ++i) {
        run("s.gen = s.gen + 1"); // new items: every card is built again, with new IDs
        renderCollecting(1);
    }
    renderCollecting(3); // the last cards dropped are no longer drawn: deleted
    EXPECT_LE(imgui::windowCount(), steady + 8) << "the dead cards' windows were kept";
    EXPECT_EQ(windows::pendingCount(), 0U);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(OwnedWindowsTest, AGridRegroupedByItsColumnCountKeepsTheWindowCountBounded) {
    // The imlui steam app's grid: a ListView of rows of cards, the rows regrouped (new row tables, new keys) whenever
    // the column count follows the window's width. Each regrouping builds every card again.
    run(R"(
        s = state { cols = 3 }
        local cache = {}
        local function rows()
            if cache.cols ~= s.cols then
                local list = {}
                for i = 1, 24, s.cols do
                    local row = {}
                    for j = i, math.min(i + s.cols - 1, 24) do row[#row + 1] = j end
                    list[#list + 1] = row
                end
                cache = { cols = s.cols, rows = list }
            end
            return cache.rows
        end
        root = ListView {
            height = 400,
            model = rows,
            key = function(row) return table.concat(row, ",") end,
            delegate = function(row)
                return Row { Repeater { model = row, delegate = function(n)
                    return Card { width = 60, height = 60, ScrollView { height = 20, Text { tostring(n) } } }
                end } }
            end,
        })");
    renderCollecting(4);
    const int steady = imgui::windowCount();
    int most = steady;
    for (int i = 0; i < 120; ++i) {
        run("s.cols = " + std::to_string(2 + (i % 5)));
        renderCollecting(1);
        most = std::max(most, imgui::windowCount());
    }
    renderCollecting(3);
    // Without the deletion: ~2 windows per card for every regrouping (thousands). With it, the windows of the cards in
    // view now and of the ones dropped in the last frames.
    EXPECT_LE(most, 4 * steady);
    EXPECT_LE(imgui::windowCount(), 2 * steady);
    EXPECT_EQ(windows::pendingCount(), 0U);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(OwnedWindowsTest, AHiddenLiveElementKeepsItsWindow) {
    run(R"(
        s = state { shown = true }
        root = Column {
            Column { visible = function() return s.shown end,
                     ScrollView { id = "sv", height = 50, Column { height = 400 } } },
        })");
    renderCollecting(3);
    const int shown = imgui::windowCount();
    run("s.shown = false");
    renderCollecting(20);
    EXPECT_EQ(imgui::windowCount(), shown) << "a live, hidden ScrollView lost its window";
    run("s.shown = true");
    renderCollecting(2);
    EXPECT_EQ(imgui::windowCount(), shown);
}

TEST_F(OwnedWindowsTest, ADeadElementsWindowGoesOnceItIsNoLongerDrawn) {
    run(R"(
        s = state { on = true }
        root = Column { If { condition = function() return s.on end, Card { width = 50, height = 50 } } })");
    renderCollecting(3);
    const int with = imgui::windowCount();
    run("s.on = false"); // If keeps its branch: drop the element itself
    run("root = Column {}");
    renderCollecting(3);
    EXPECT_EQ(imgui::windowCount(), with - 1);
}

// ------------------------------------------------------------------ imgui::discardChildWindows

TEST_F(OwnedWindowsTest, DiscardDeletesAChildWindowWithTheChildWindowsUnderIt) {
    m_h.start();
    ImGuiID outer = 0;
    ImGuiID inner = 0;
    for (int f = 0; f < 2; ++f) {
        beginFrame();
        ImGui::BeginChild("outer", {100, 100});
        outer = ImGui::GetCurrentWindow()->ID;
        ImGui::BeginChild("inner", {50, 50});
        inner = ImGui::GetCurrentWindow()->ID;
        ImGui::EndChild();
        ImGui::EndChild();
        endFrame();
    }
    ImGuiWindow* host = ImGui::FindWindowByName("##host");
    ASSERT_NE(host, nullptr);
    const int before = imgui::windowCount();

    ImGuiID ids[] = {outer};
    int count = 1;
    EXPECT_EQ(imgui::discardChildWindows(ids, &count), 0) << "drawn in the last frame: kept";
    EXPECT_EQ(count, 1);

    for (int f = 0; f < 2; ++f) {
        beginFrame(); // no longer submitted
        endFrame();
    }
    EXPECT_EQ(imgui::discardChildWindows(ids, &count), 2);
    EXPECT_EQ(count, 0);
    EXPECT_EQ(imgui::windowCount(), before - 2);
    EXPECT_EQ(ImGui::FindWindowByID(outer), nullptr);
    EXPECT_EQ(ImGui::FindWindowByID(inner), nullptr);
    for (ImGuiWindow* w : host->DC.ChildWindows)
        EXPECT_NE(w->ID, outer);

    // The host keeps working; the same label makes a new window.
    beginFrame();
    ImGui::BeginChild("outer", {100, 100});
    ImGui::EndChild();
    endFrame();
    EXPECT_NE(ImGui::FindWindowByID(outer), nullptr);
}

TEST_F(OwnedWindowsTest, DiscardKeepsAFocusedWindowUntilFocusMoves) {
    m_h.start();
    ImGuiID child = 0;
    for (int f = 0; f < 2; ++f) {
        beginFrame();
        ImGui::BeginChild("focused", {100, 100});
        child = ImGui::GetCurrentWindow()->ID;
        ImGui::EndChild();
        endFrame();
    }
    for (int f = 0; f < 3; ++f) {
        beginFrame();
        endFrame();
    }
    // Focused (what a click inside it leaves until focus moves on), though no longer drawn.
    ImGuiContext& g = *ImGui::GetCurrentContext();
    g.NavWindow = ImGui::FindWindowByID(child);
    ASSERT_NE(g.NavWindow, nullptr);
    ImGuiID ids[] = {child};
    int count = 1;
    EXPECT_EQ(imgui::discardChildWindows(ids, &count), 0);
    EXPECT_EQ(count, 1);

    g.NavWindow = ImGui::FindWindowByName("##host");
    EXPECT_EQ(imgui::discardChildWindows(ids, &count), 1);
    EXPECT_EQ(count, 0);
}

TEST_F(OwnedWindowsTest, DiscardDropsUnknownIdsAndLeavesTopLevelWindows) {
    m_h.start();
    beginFrame();
    endFrame();
    beginFrame();
    endFrame();
    beginFrame();
    endFrame();
    ImGuiWindow* host = ImGui::FindWindowByName("##host");
    ASSERT_NE(host, nullptr);
    ImGuiID ids[] = {host->ID, 12345};
    int count = 2;
    EXPECT_EQ(imgui::discardChildWindows(ids, &count), 0);
    EXPECT_EQ(count, 0);
    EXPECT_NE(ImGui::FindWindowByName("##host"), nullptr);
}
