// What one test leaves must not reach the next: the ImGui context's key (imlui.runtime.context_key), which tells a new
// context from a destroyed one allocated at the same address, and what the headless harness resets between tests (the
// theme, the touch and pointer input) and the scroll links a top-level bar opens. Nor what one does the test beside it:
// each has a temporary folder of its own.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.input.pointer_input;
import imlui.runtime.context_key;
import imlui.runtime.touch_scroll;
import imlui.theme.theme;
import imlui.ui.scroll_link;
import imlui.test.headless_frame;
import imlui.test.temp_dir;

using namespace imlui;

namespace {

/// A context with no window and no backend, made current, that can run a frame.
ImGuiContext* newContext() {
    ImGuiContext* context = ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {200.0f, 100.0f};
    io.DeltaTime = 1.0f / 60.0f;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    return context;
}

void runFrame() {
    ImGui::NewFrame();
    ImGui::Render();
}

} // namespace

// CTest runs each test in a process of its own: two that start at the same tick of the clock mustn't share a folder.
TEST(TempDirTest, TwoOfTheSameTimeAreTwoFolders) {
    const test::TempDir first{1}, second{1};
    EXPECT_NE(first.path(), second.path());
    first.write("a.txt", "x");
    EXPECT_TRUE(std::filesystem::is_empty(second.path()));
}

TEST(ContextKeyTest, OneKeyPerContextAndNoneWithout) {
    ASSERT_EQ(ImGui::GetCurrentContext(), nullptr);
    EXPECT_EQ(contextKey(), 0u);
    ImGuiContext* context = newContext();
    const std::uint64_t key = contextKey();
    EXPECT_NE(key, 0u);
    EXPECT_EQ(contextKey(), key);
    forgetContext(context);
    ImGui::DestroyContext(context);
    EXPECT_EQ(contextKey(), 0u);
}

// A context that ran a frame forgets its key in its shutdown; one that didn't is forgotten by forgetContext(). Either
// way the contexts made after it, at its address or not, get keys never given before.
TEST(ContextKeyTest, AContextMadeAfterAnotherIsDestroyedGetsANewKey) {
    std::set<std::uint64_t> keys;
    std::set<const ImGuiContext*> addresses;
    for (int i = 0; i < 8; ++i) {
        ImGuiContext* context = newContext();
        addresses.insert(context);
        const std::uint64_t key = contextKey();
        EXPECT_TRUE(keys.insert(key).second) << "key " << key << " given twice";
        if (i % 2 == 0) {
            runFrame(); // its shutdown hook forgets it
        } else {
            forgetContext(context);
        }
        ImGui::DestroyContext(context);
        EXPECT_EQ(contextKey(), 0u);
    }
    // (The allocator usually puts them all at one address: what the key is for.)
    RecordProperty("addresses", static_cast<int>(addresses.size()));
}

// A theme a test applied is gone when its harness goes: the next test starts from the default.
TEST(HarnessIsolationTest, TheThemeAppliedInOneHarnessDoesNotReachTheNext) {
    const std::string design = theme().design;
    const bool dark = theme().dark;
    {
        test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
        ASSERT_EQ(h.run(R"(theme { design = "fluent", dark = true })"), "");
        applyPendingTheme();
        h.renderFrame("root");
        ASSERT_EQ(theme().design, "fluent");
    }
    EXPECT_EQ(theme().design, design);
    EXPECT_EQ(theme().dark, dark);
    // One only set (pending) is dropped too.
    {
        test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
        ASSERT_EQ(h.run(R"(theme { design = "fluent" })"), "");
    }
    EXPECT_EQ(theme().design, design);
}

// A finger left down by one test is not down in the next.
TEST(HarnessIsolationTest, AFingerLeftDownDoesNotReachTheNextHarness) {
    {
        test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
        ASSERT_EQ(h.run(R"(
            local rows = {}
            for i = 1, 40 do rows[i] = Spacer { height = 40 } end
            root = ScrollView { height = 200, Column { table.unpack(rows) } }
            native.injectTouch(1, "down", 50, 100))"),
                  "");
        h.renderFrames("root", 2);
        for (int i = 1; i <= 5; ++i) {
            ASSERT_EQ(h.run(std::format("native.injectTouch(1, 'move', 50, {})", 100 - 10 * i)), "");
            h.renderFrame("root");
        }
        ASSERT_TRUE(touch::scrolling());
        ASSERT_FALSE(pointer::fingers().empty());
    }
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
    EXPECT_FALSE(touch::scrolling());
    EXPECT_TRUE(pointer::fingers().empty());
}

// A TopAppBar rendered as the root has no parent to close its link: it closes with the bar's own render, so no link
// (pointing at the bar's flag) outlives the frame, the bar or the test.
TEST(HarnessIsolationTest, ATopAppBarAtTheRootLeavesNoLinkOpen) {
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
    ASSERT_EQ(h.run(R"(root = TopAppBar { title = "Alone" })"), "");
    h.renderFrames("root", 3);
    EXPECT_EQ(scroll_link::openLinks(), 0u);
    // A bar at the root of a column still links to the view after it.
    ASSERT_EQ(h.run(R"(
        local rows = {}
        for i = 1, 40 do rows[i] = Spacer { height = 40 } end
        root = Column { TopAppBar { title = "Bar" }, ScrollView { height = 200, contentY = 100, Column { table.unpack(rows) } } })"),
              "");
    h.renderFrames("root", 3);
    EXPECT_EQ(scroll_link::openLinks(), 0u);
}
