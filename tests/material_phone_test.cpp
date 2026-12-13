// The Material skin on a phone: a 411 x 914dp window at a content scale of 2.625 (a Pixel-class phone), drawn on the
// CPU (imlui.testing.rasterizer). Golden images in tests/data/snapshots/material_phone_test/ (through
// imlui.testing.snapshots, as t:snapshot does) of a two-line and one-line list under a top app bar, the bar lifted over
// a scrolled list, and a button and a list row mid-ripple; and the behavior behind them, checked by pixels: the top
// app bar's on-scroll color (imlui.ui.scroll_link), the press ripple (md::drawStateLayer) and its tap delay in a list.
//
// To accept new images (look at them first): IMLUI_UPDATE_SNAPSHOTS=1 imlui_tests --gtest_filter=MaterialPhoneTest.*
// A mismatch writes <name>.actual.png and <name>.diff.png under imlui_tests-snapshots/ in the working folder.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.color;
import imlui.lua.errors;
import imlui.testing.headless_frame;
import imlui.testing.rasterizer;
import imlui.testing.snapshots;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.system_colors;
import imlui.theme.theme;
import imlui.ui.scroll_link;
import imlui.widgets.theme_access;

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

constexpr float phoneScale = 2.625f;
constexpr float phoneWidth = 411.0f, phoneHeight = 914.0f;

/// A phone-sized scene under Material (light): its frames rasterized when asked, its snapshots one test's.
class Phone {
public:
    explicit Phone(std::string_view test) {
        setContentScale(phoneScale);
        m_snapshots = std::make_unique<imlui::testing::Snapshots>(imlui::testing::Snapshots::Settings{
            .goldenDir = std::filesystem::path{IMLUI_TEST_DATA_DIR} / "snapshots",
            .outputDir = std::filesystem::current_path() / "imlui_tests-snapshots",
            .update = updateSnapshots(),
            .testFile = "material_phone_test",
            .testName = std::string{test},
        });
        m_h = std::make_unique<imlui::testing::HeadlessFrame>(imlui::testing::HeadlessFrame::Options{
            .width = std::round(phoneWidth * phoneScale),
            .height = std::round(phoneHeight * phoneScale),
            .builtins = true,
            .rootWindow = false,
            .afterRender =
                [this] {
                    if (m_snapshots->wantsCapture() || m_grab)
                        m_last = imlui::testing::rasterize(*ImGui::GetDrawData(), m_h->textures());
                    if (m_snapshots->wantsCapture()) m_snapshots->captured(m_last);
                },
        });
        run(R"(theme { design = "material", dark = false })");
    }
    ~Phone() {
        run("ui.native.injectSafeArea(nil)");
        setTheme(Theme{});
        applyPendingTheme(); // in the harness's ImGui context
        m_h.reset();
        setContentScale(1.0f);
    }
    Phone(const Phone&) = delete;
    Phone& operator=(const Phone&) = delete;

    void run(std::string_view code) { ASSERT_EQ(m_h->run(code), "") << code; }
    void frames(int n) { m_h->renderFrames("root", n); }
    /// The mouse at (x, y) dp, its button `down` (nil: unchanged), the wheel moved by `wheel` notches.
    void mouse(float x, float y, std::string_view down = "nil", float wheel = 0.0f) {
        run(std::format("ui.native.injectMouse({}, {}, {}, {})", x * phoneScale, y * phoneScale, down, wheel));
    }
    void touch(std::string_view phase, float x, float y) {
        run(std::format("ui.native.injectTouch(1, '{}', {}, {})", phase, x * phoneScale, y * phoneScale));
    }
    /// Renders a frame and returns its color at (x, y) dp.
    Color pixel(float x, float y) {
        m_grab = true;
        m_h->renderFrame("root");
        m_grab = false;
        const auto px = static_cast<std::size_t>(std::round(x * phoneScale));
        const auto py = static_cast<std::size_t>(std::round(y * phoneScale));
        const std::size_t at = (py * static_cast<std::size_t>(m_last.width) + px) * 4;
        return Color{static_cast<float>(m_last.rgba[at]) / 255.0f, static_cast<float>(m_last.rgba[at + 1]) / 255.0f,
                     static_cast<float>(m_last.rgba[at + 2]) / 255.0f, 1.0f};
    }
    /// Renders a frame (no fades waited for) and compares the rect (x, y, w, h) in dp with snapshot `name`.
    void expectSnapshot(const std::string& name, float x, float y, float w, float h) {
        m_snapshots->capture();
        m_h->renderFrame("root");
        const auto px = [](float v) { return static_cast<double>(v * phoneScale); };
        EXPECT_EQ(m_snapshots->check(name, px(x), px(y), px(w), px(h), 8.0, 0.001), "");
        for (const std::string& e : luaui::errors())
            ADD_FAILURE() << e;
    }

private:
    std::unique_ptr<imlui::testing::Snapshots> m_snapshots;
    std::unique_ptr<imlui::testing::HeadlessFrame> m_h;
    imlui::testing::RasterImage m_last;
    bool m_grab = false;
};

/// Whether two colors are the same to 2/255 a channel.
bool same(Color a, Color b) {
    const auto near = [](float x, float y) { return std::fabs(x - y) <= 2.5f / 255.0f; };
    return near(a.r, b.r) && near(a.g, b.g) && near(a.b, b.b);
}

std::string str(Color c) { return std::format("({:.3f}, {:.3f}, {:.3f})", c.r, c.g, c.b); }

/// A page as the demo app has it: a top app bar over a list of 40 rows (two-line, then one-line from row 4 on), the
/// status bar's 24dp above it.
constexpr std::string_view listPage = R"(
    ui.native.injectSafeArea(24, 0, 0, 0)
    local icons = { "mail", "person", "folder", "favorite", "settings" }
    root = ApplicationWindow { padding = 0, spacing = 0, scrollable = false,
        Column { height = "fill", spacing = 0,
            TopAppBar { title = "List", IconButton { "search" }, liftOnScroll = lift ~= false },
            ListView { id = "list", height = "fill", model = 40, spacing = 0, delegate = function(i)
                return ListItem { ("Item %d"):format(i),
                    supportingText = i <= 3 and ("Row %d of 40"):format(i) or "",
                    icon = icons[(i - 1) % #icons + 1], trailingText = ("#%03d"):format(i) }
            end },
        },
    })";

/// The bar's container at (200, 40) dp (below the status bar, away from the title and the action), the list's
/// background far right in its third row.
constexpr float barX = 200.0f, barY = 40.0f;

} // namespace

// Rows of Material 3's heights (72dp two-line, 56dp one-line), their text on M3's line heights; the top app bar at rest
// in the surface color, under the status bar too.
TEST(MaterialPhoneTest, ListUnderTopAppBar) {
    Phone phone{"list"};
    phone.run(listPage);
    phone.frames(10);
    phone.expectSnapshot("rest", 0, 0, phoneWidth, 24 + 64 + 3 * 72 + 3 * 56);
}

// Scrolled, the bar takes surfaceContainer (eased), under the status bar too; back at the top it rests again. With
// liftOnScroll = false it stays.
TEST(MaterialPhoneTest, TopAppBarLiftsOverScrolledContent) {
    Phone phone{"lift"};
    phone.run(listPage);
    phone.frames(10);
    const Color surface = widgets::scheme().surface, container = widgets::scheme().surfaceContainer;
    ASSERT_FALSE(same(surface, container));
    EXPECT_TRUE(same(phone.pixel(barX, barY), surface)) << str(phone.pixel(barX, barY));
    EXPECT_TRUE(same(phone.pixel(barX, 10), surface)) << "under the status bar";

    phone.mouse(200, 400, "nil", -3.0f); // the wheel scrolls the list down
    phone.frames(60);
    EXPECT_TRUE(same(phone.pixel(barX, barY), container)) << str(phone.pixel(barX, barY));
    EXPECT_TRUE(same(phone.pixel(barX, 10), container)) << "under the status bar";
    phone.expectSnapshot("scrolled", 0, 0, phoneWidth, 24 + 64 + 2 * 72);

    phone.mouse(200, 400, "nil", 30.0f); // back to the top
    phone.frames(60);
    EXPECT_TRUE(same(phone.pixel(barX, barY), surface)) << str(phone.pixel(barX, barY));
    EXPECT_EQ(scroll_link::openLinks(), 0u) << "a link outlived its bar's parent";
}

TEST(MaterialPhoneTest, TopAppBarWithoutLiftOnScrollStays) {
    Phone phone{"no lift"};
    phone.run("lift = false");
    phone.run(listPage);
    phone.frames(10);
    phone.mouse(200, 400, "nil", -3.0f);
    phone.frames(60);
    EXPECT_TRUE(same(phone.pixel(barX, barY), widgets::scheme().surface)) << str(phone.pixel(barX, barY));
}

// A bar whose parent shows no scroll view after it, or one only before it, rests: the link goes to what follows the
// bar inside its parent.
TEST(MaterialPhoneTest, TopAppBarLinksOnlyToContentAfterIt) {
    Phone phone{"link scope"};
    phone.run(R"(
        root = ApplicationWindow { padding = 0, spacing = 0, scrollable = false,
            Column { height = "fill", spacing = 0,
                Column { spacing = 0, TopAppBar { title = "Inner" } },
                ScrollView { id = "page", height = "fill", contentY = 200,
                    Column { height = 3000, Text { "tall" } } },
            },
        })");
    phone.frames(20);
    EXPECT_TRUE(same(phone.pixel(barX, 20), widgets::scheme().surface)) << str(phone.pixel(barX, 20));
}

// A press spreads a ripple from the press point in the button's content color; it fades once let go.
TEST(MaterialPhoneTest, ButtonRipple) {
    Phone phone{"button ripple"};
    phone.run(R"(
        root = ApplicationWindow { padding = 16, spacing = 16, scrollable = false,
            Button { "Tap me", icon = "add", variant = "tonal", width = 200 },
            Button { "Outlined", variant = "outlined", width = 200 },
        })");
    phone.frames(10);
    // At rest, a point of the tonal button away from its content is its container.
    const Color rest = phone.pixel(30, 36);
    phone.mouse(40, 36, "true"); // near its left end
    phone.frames(6);             // 100ms: spreading
    phone.expectSnapshot("pressed-100ms", 0, 0, 240, 72);
    phone.frames(30);
    const Color held = phone.pixel(200, 36); // spread to the far end, held
    EXPECT_FALSE(same(held, rest)) << "the held ripple covers the button";
    phone.mouse(40, 36, "false");
    phone.mouse(-100, -100); // away: no hover layer either
    phone.frames(30);
    EXPECT_TRUE(same(phone.pixel(30, 36), rest)) << str(phone.pixel(30, 36)) << " vs " << str(rest);
}

// A touch on a list row shows no ripple while a scroll may still take it; a tap shows one; a swipe that scrolls the
// list shows none.
TEST(MaterialPhoneTest, ListRowRippleWaitsForTheTouchToBeTheRows) {
    Phone phone{"row ripple"};
    phone.run(listPage);
    phone.frames(10);
    // Row 2 (two-line) spans 24 + 64 + 72 .. + 144 dp; its right part, away from the text.
    const float rowY = 24 + 64 + 72 + 36, x = 300;
    const Color rest = phone.pixel(x, rowY);

    phone.touch("down", x, rowY);
    phone.frames(2); // 33ms: undecided, no ripple yet
    EXPECT_TRUE(same(phone.pixel(x, rowY), rest)) << "a ripple before the press was the row's";
    phone.touch("up", x, rowY); // a tap
    phone.frames(4);
    EXPECT_FALSE(same(phone.pixel(x, rowY), rest)) << "a tap ripples";
    phone.expectSnapshot("tapped", 0, 24 + 64 + 72, phoneWidth, 72);
    phone.frames(60);
    EXPECT_TRUE(same(phone.pixel(x, rowY), rest)) << "faded";

    // A swipe up from the row: the list takes it, the row shows nothing.
    phone.touch("down", x, rowY);
    phone.frames(1);
    for (int i = 1; i <= 6; ++i) {
        phone.touch("move", x, rowY - 10.0f * static_cast<float>(i));
        phone.frames(1);
    }
    phone.touch("up", x, rowY - 60);
    phone.frames(1);
    // The rows moved up; the list's background shows where any of them is now (no text this far right).
    phone.frames(1);
    for (float y = 100.0f; y <= 240.0f; y += 20.0f)
        EXPECT_TRUE(same(phone.pixel(x, y), rest)) << "at " << y << ": " << str(phone.pixel(x, y));
}

// A touch held still on a row is the row's after Android's tap timeout (100ms): its ripple shows while it is held.
TEST(MaterialPhoneTest, HeldListRowRipples) {
    Phone phone{"held row"};
    phone.run(listPage);
    phone.frames(10);
    const float rowY = 24 + 64 + 72 + 36, x = 300;
    const Color rest = phone.pixel(x, rowY);
    phone.touch("down", x, rowY);
    phone.frames(12); // 200ms
    EXPECT_FALSE(same(phone.pixel(x, rowY), rest)) << "held past the tap timeout";
    phone.touch("up", x, rowY);
    phone.frames(60);
}

// With reduced motion the press shows at once, but the wait for the tap timeout stays: a touch that may still scroll
// the list shows none.
TEST(MaterialPhoneTest, ReducedMotionKeepsTheTapTimeout) {
    Phone phone{"reduced motion row"};
    phone.run(listPage);
    setSystemColors({.reducedMotion = true});
    phone.frames(10);
    const float rowY = 24 + 64 + 72 + 36, x = 300;
    const Color rest = phone.pixel(x, rowY);
    phone.touch("down", x, rowY);
    phone.frames(2); // 33ms
    EXPECT_TRUE(same(phone.pixel(x, rowY), rest));
    phone.frames(7); // 150ms
    const Color pressed = phone.pixel(x, rowY);
    EXPECT_FALSE(same(pressed, rest));
    phone.frames(20);
    EXPECT_TRUE(same(phone.pixel(x, rowY), pressed)) << "it doesn't spread or fade in";
    phone.touch("up", x, rowY);
    phone.frames(3);
    EXPECT_TRUE(same(phone.pixel(x, rowY), rest)) << "nor out";
    setSystemColors({});
}

// A checkbox's and a switch's ripples stay in their 40dp state-layer circles; a press on the label spreads from the
// circle's center.
TEST(MaterialPhoneTest, SelectionControlRipples) {
    Phone phone{"selection ripple"};
    phone.run(R"(
        root = ApplicationWindow { padding = 16, spacing = 8, scrollable = false,
            Checkbox { "Remember me" },
            Switch { "Wi-Fi" },
        })");
    phone.frames(10);
    phone.mouse(120, 36, "true"); // the checkbox's label
    phone.frames(5);
    phone.expectSnapshot("checkbox-pressed", 0, 0, 200, 64);
    phone.mouse(120, 36, "false");
    phone.mouse(-100, -100);
    phone.frames(60);
}
