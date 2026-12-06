// Screenshots of drawing that ImGui's ImDrawList semantics decide (imlui.testing.rasterizer, compared with golden PNGs
// in tests/data/snapshots/drawing_snapshot_test/ through imlui.testing.snapshots, as t:snapshot does): the Fluent
// caption buttons' glyphs and fills, the Fluent check mark, and a Canvas scene of the painter's gradients, polygons,
// curves and paths, at DPI scales 1 and 2. They draw with AddLine, AddRect, AddPolyline and AddConcavePolyFilled
// directly, whose placement an ImGui update may change (1.93 made coordinates describe outlines), so an update that
// moves them by a pixel or blurs them fails here; the scene also shows a gradient's bands or a glow's ring.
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

// A Canvas scene with the painter's polygons, gradients, curves and paths (a weather app's sky): a three-stop sky,
// a sun's glow fading to transparent (no ring may show), a cloud and hills filled with gradients, a crescent moon of
// two arcs, a lightning bolt (a concave polygon), waves of quadratic curves, an arc and a cubic curve.
TEST(DrawingSnapshotTest, CanvasPainterScene) {
    for (const float s : scales) {
        Scene scene{"canvas painter scene", s, 240, 160};
        scene.run(R"(root = ApplicationWindow { titleBar = false, padding = 0, scrollable = false,
            Canvas { width = 240, height = 160, onPaint = function(_, p)
                p:gradientRect(0, 0, 240, 160, { "#1b3a6b", { 0.55, "#4f86c6" }, { 1, "#f3c27a" } })
                p:radialGradient(60, 70, 50, { "#fff3b0", { 0.25, "#ffe08080" }, "#ffd06000" })
                p:circle(60, 70, 12, "#fff6d0")

                -- The moon: the part of a circle outside another one, its two arcs meeting where the circles cross.
                local x1, y1, r1, x2, y2, r2 = 212, 30, 14, 218, 25, 12
                local dx, dy = x2 - x1, y2 - y1
                local d = math.sqrt(dx * dx + dy * dy)
                local toward = math.deg(math.atan(dy, dx))
                local spread = math.deg(math.acos((r1 * r1 - r2 * r2 + d * d) / (2 * d * r1)))
                local function angleFrom(x, y, a) -- the angle from (x, y) of the point at angle `a` on the first circle
                    local px, py = x1 + r1 * math.cos(math.rad(a)), y1 + r1 * math.sin(math.rad(a))
                    return math.deg(math.atan(py - y, px - x))
                end
                local a0, a1 = toward + spread, toward - spread + 360
                local b1 = angleFrom(x2, y2, a1)
                local b0 = angleFrom(x2, y2, a0)
                if b1 < b0 then b1 = b1 + 360 end
                p:radialGradient(x1, y1, 26, { "#ffffff40", "#ffffff00" })
                p:path():arcTo(x1, y1, r1, a0, a1):arcTo(x2, y2, r2, b1, b0):close():fill("#f4f1de")

                p:path():moveTo(0, 120):cubicTo(40, 95, 80, 100, 120, 115):cubicTo(160, 128, 200, 100, 240, 108)
                    :lineTo(240, 160):lineTo(0, 160):close()
                    :fill({ linear = { "#3f7d4a", "#1d3f26" }, from = { 0, 100 }, to = { 0, 160 } })

                local cloud = p:path():arcTo(116, 54, 10, 135, 270):arcTo(134, 48, 14, 200, 340)
                    :arcTo(152, 55, 10, 270, 405):close()
                cloud:fill({ radial = { "#ffffff", "#c9d6e8" }, center = { 130, 44 }, radius = 30 })
                cloud:stroke("#ffffff80", 1)

                p:polygon({ 190, 70, 202, 70, 196, 88, 206, 88, 188, 118, 193, 95, 184, 95 }, "#ffe35a")

                local waves = p:path():moveTo(0, 145)
                for i = 0, 5 do
                    waves:quadTo(i * 40 + 10, 139, i * 40 + 20, 145):quadTo(i * 40 + 30, 151, i * 40 + 40, 145)
                end
                waves:stroke("#9fd3ff", 2)
                p:arc(120, 160, 70, 180, 360, "#ff6b6b80", 3)
                p:bezier(10, 20, 40, 0, 70, 40, 100, 20, "#ffffff60", 1.5)
            end } })");
        scene.expectSnapshot(s == 1.0f ? "1x" : "2x", 0, 0, 240, 160);
    }
}

// The painter's transforms: a sun's rays as one wedge turned around the sun, a cloud path built once and drawn moved
// and scaled, a rounded rect and a gradient rect turned, a glow squeezed into an ellipse, an outlined ellipse, turned
// and mirrored text, a turned icon and a large scaled number (rasterized at its size, crisp).
TEST(DrawingSnapshotTest, CanvasPainterTransforms) {
    for (const float s : scales) {
        Scene scene{"canvas painter transforms", s, 240, 160};
        scene.run(R"(root = ApplicationWindow { titleBar = false, padding = 0, scrollable = false,
            Canvas { width = 240, height = 160, onPaint = function(_, p)
                p:rect(0, 0, 240, 160, "#20324f")
                p:save()
                p:translate(40, 40)
                for i = 0, 11 do
                    p:save()
                    p:rotate(i * 30)
                    p:polygon({ 14, -2, 30, 0, 14, 2 }, { linear = { "#ffe08a", "#ffe08a00" }, from = { 14, 0 }, to = { 30, 0 } })
                    p:restore()
                end
                p:circle(0, 0, 11, "#ffd24a")
                p:restore()

                local cloud = p:path():arcTo(10, 0, 10, 90, 270):arcTo(26, -6, 14, 180, 360):arcTo(42, 0, 10, 270, 450):close()
                for i, k in ipairs({ { 80, 40, 1 }, { 108, 30, 1.6 }, { 180, 60, 0.7 } }) do
                    p:save()
                    p:translate(k[1], k[2])
                    p:scale(k[3])
                    cloud:fill({ linear = { "#ffffff", "#c9d6e8" } })
                    p:restore()
                end

                p:save(); p:rotate(20, 40, 110); p:rect(15, 95, 50, 30, "#5ec27a", 8); p:restore()
                p:save(); p:rotate(-15, 110, 110); p:gradientRect(85, 95, 50, 30, { "#ff6b6b", "#6b8bff" }, { direction = "horizontal" }); p:restore()
                p:save(); p:translate(185, 110); p:scale(1.8, 0.7)
                p:radialGradient(0, 0, 20, { "#fff3b0", "#fff3b000" })
                p:circle(0, 0, 18, "#ffffff", true, 1.5)
                p:restore()

                p:save(); p:rotate(-30, 20, 150); p:text(20, 140, "turned", "#ffffff", "labelLarge"); p:restore()
                p:save(); p:translate(150, 140); p:scale(-1, 1); p:text(0, 0, "mirror", "#ffffff", "labelLarge"); p:restore()
                p:save(); p:rotate(45, 225, 146); p:icon(225, 146, "home", 20, "#ffffff"); p:restore()
                p:save(); p:translate(196, 0); p:scale(1.5); p:text(0, 0, "21", "#ffffff", "headlineSmall"); p:restore()
            end } })");
        scene.expectSnapshot(s == 1.0f ? "1x" : "2x", 0, 0, 240, 160);
    }
}

// A Text larger than the type scale (`size`, a weather app's hero temperature): rasterized at its size at each scale,
// so it is as crisp at 2x as at 1x (a bitmap scaled up would blur).
TEST(DrawingSnapshotTest, TextLargerThanTheTypeScale) {
    for (const float s : scales) {
        Scene scene{"text larger than the type scale", s, 160, 110};
        scene.run(R"(root = ApplicationWindow { titleBar = false, padding = 0, scrollable = false,
            Text { "21" .. utf8.char(176), style = "displayLarge", size = 96 } })");
        scene.expectSnapshot(s == 1.0f ? "1x" : "2x", 0, 0, 160, 110);
    }
}
