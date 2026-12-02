// Screenshots of drawing that ImGui's ImDrawList semantics decide (imlui.testing.rasterizer, compared with golden PNGs
// in tests/data/snapshots/drawing_snapshot_test/ through imlui.testing.snapshots, as t:snapshot does): the Fluent
// caption buttons' glyphs and fills, and the Fluent check mark, at DPI scales 1 and 2. They draw with AddLine, AddRect
// and AddPolyline directly, whose placement an ImGui update may change (1.93 made coordinates describe outlines), so
// an update that moves them by a pixel or blurs them fails here.
//
// To accept new images (look at them first): IMLUI_UPDATE_SNAPSHOTS=1 imlui_tests --gtest_filter=DrawingSnapshotTest.*
// A mismatch writes <name>.actual.png and <name>.diff.png under imlui_tests-snapshots/ in the working folder.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.testing.headless_frame;
import imlui.testing.rasterizer;
import imlui.testing.snapshots;
import imlui.theme.dpi;
import imlui.theme.theme;
import imlui.ui.window_controls;

using namespace imlui;

namespace {

bool updateSnapshots() {
    // getenv is deprecated by MSVC's CRT; the tests touch the environment from one thread only.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    const char* env = std::getenv("IMLUI_UPDATE_SNAPSHOTS");
#pragma clang diagnostic pop
    return env && std::string_view{env} == "1";
}

/// A scene rendered at a DPI scale under Fluent (light), its frames captured for the snapshots of one test.
class Scene {
public:
    Scene(std::string_view test, float scale, float widthDp, float heightDp) : m_scale{scale} {
        setContentScale(scale);
        m_snapshots = std::make_unique<imlui::testing::Snapshots>(imlui::testing::Snapshots::Settings{
            .goldenDir = std::filesystem::path{IMLUI_TEST_DATA_DIR} / "snapshots",
            .outputDir = std::filesystem::current_path() / "imlui_tests-snapshots",
            .update = updateSnapshots(),
            .testFile = "drawing_snapshot_test",
            .testName = std::string{test},
        });
        m_h = std::make_unique<imlui::testing::HeadlessFrame>(imlui::testing::HeadlessFrame::Options{
            .width = std::round(widthDp * scale),
            .height = std::round(heightDp * scale),
            .builtins = true,
            .rootWindow = false,
            .afterRender =
                [this] {
                    if (m_snapshots->wantsCapture())
                        m_snapshots->captured(imlui::testing::rasterize(*ImGui::GetDrawData(), m_h->textures()));
                },
        });
        run(R"(theme { design = "fluent", dark = false })");
    }
    ~Scene() {
        setTheme(Theme{});
        applyPendingTheme(); // in the harness's ImGui context
        m_h.reset();
        setContentScale(1.0f);
        setWindowState({});
    }
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;

    void run(std::string_view code) { ASSERT_EQ(m_h->run(code), "") << code; }
    /// Moves the pointer to (x, y) dp.
    void pointer(float x, float y) { run(std::format("ui.native.injectMouse({}, {})", x * m_scale, y * m_scale)); }
    /// Renders until the fades have ended, then compares the rect (x, y, w, h) in dp with snapshot `name`.
    void expectSnapshot(const std::string& name, float x, float y, float w, float h) {
        m_h->renderFrames("root", 30);
        m_snapshots->capture();
        m_h->renderFrame("root");
        const auto px = [this](float v) { return static_cast<double>(v * m_scale); };
        // No pixel may differ by more than 8/255: a glyph's end moved by half a pixel changes 4 pixels of thousands,
        // which a share of differing pixels would let through. The tolerance absorbs another CPU's float rounding.
        EXPECT_EQ(m_snapshots->check(name, px(x), px(y), px(w), px(h), 8.0, 0.0), "");
        for (const std::string& e : luaui::errors())
            ADD_FAILURE() << e;
    }

private:
    float m_scale;
    std::unique_ptr<imlui::testing::Snapshots> m_snapshots;
    std::unique_ptr<imlui::testing::HeadlessFrame> m_h;
};

constexpr std::array<float, 2> scales{1.0f, 2.0f};

} // namespace

// The three caption buttons (46 x 32dp each, at the bar's right end): at rest; the close button hovered (red, a white
// glyph); maximized (the restore glyph) with the middle one hovered (the subtle fill). The pointer is low in the bar,
// so the tooltip shows below it, out of the picture.
TEST(DrawingSnapshotTest, FluentCaptionButtons) {
    for (const float s : scales) {
        const std::string at = s == 1.0f ? "1x" : "2x";
        {
            Scene scene{"caption buttons", s, 150, 80};
            scene.run(R"(root = ApplicationWindow { titleBar = false, padding = 0, spacing = 0, scrollable = false,
                TitleBar { buttons = true } })");
            scene.expectSnapshot("rest-" + at, 12, 0, 138, 32);
            scene.pointer(150 - 23, 31);
            scene.expectSnapshot("close-hovered-" + at, 12, 0, 138, 32);
        }
        {
            setWindowState({.maximized = true, .focused = true, .titleBar = false});
            Scene scene{"caption buttons maximized", s, 150, 80};
            scene.run(R"(root = ApplicationWindow { titleBar = false, padding = 0, spacing = 0, scrollable = false,
                TitleBar { buttons = true } })");
            scene.pointer(150 - 69, 31);
            scene.expectSnapshot("restore-hovered-" + at, 12, 0, 138, 32);
        }
    }
}

// A checked Fluent checkbox: the brand-filled box and its check mark (an AddPolyline with anti-aliased ends).
TEST(DrawingSnapshotTest, FluentCheckMark) {
    for (const float s : scales) {
        Scene scene{"check mark", s, 40, 40};
        scene.run(R"(root = ApplicationWindow { titleBar = false, padding = 4, scrollable = false,
            Checkbox { checked = true } })");
        scene.expectSnapshot(s == 1.0f ? "checked-1x" : "checked-2x", 0, 0, 28, 28);
    }
}
