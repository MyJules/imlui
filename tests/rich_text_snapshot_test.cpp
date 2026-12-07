// Screenshots of a Text with parts, links and a selection, under both designs, light and dark, at DPI scales 1 and 2
// (golden PNGs in tests/data/snapshots/rich_text_snapshot_test/, as drawing_snapshot_test.cpp): mixed sizes on one
// baseline, a paragraph that wraps across its parts, backgrounds, underlines, the lines' spacing, a focused link and the
// context menu.
//
// To accept new images (look at them first): IMLUI_UPDATE_SNAPSHOTS=1 imlui_tests --gtest_filter=RichTextSnapshotTest.*
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.lua.errors;
import imlui.testing.headless_frame;
import imlui.testing.rasterizer;
import imlui.testing.snapshots;
import imlui.theme.dpi;
import imlui.theme.theme;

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

struct Look {
    std::string_view design;
    bool dark = false;
    float scale = 1.0f;
};

/// A window of one size in dp, under `look`.
class Scene {
public:
    Scene(const Look& look, std::string_view test, float width, float height, std::string_view code)
        : m_width{width * look.scale}, m_height{height * look.scale},
          m_name{std::format("{}-{}-{}x", look.design, look.dark ? "dark" : "light", static_cast<int>(look.scale))},
          m_snapshots{{
              .goldenDir = std::filesystem::path{IMLUI_TEST_DATA_DIR} / "snapshots",
              .outputDir = std::filesystem::current_path() / "imlui_tests-snapshots",
              .update = updateSnapshots(),
              .testFile = "rich_text_snapshot_test",
              .testName = std::string{test},
          }} {
        setContentScale(look.scale);
        m_h = std::make_unique<imlui::testing::HeadlessFrame>(imlui::testing::HeadlessFrame::Options{
            .width = m_width,
            .height = m_height,
            .builtins = true,
            .rootWindow = false,
            .afterRender =
                [this] {
                    if (m_snapshots.wantsCapture())
                        m_snapshots.captured(imlui::testing::rasterize(*ImGui::GetDrawData(), m_h->textures()));
                },
        });
        run(std::format("theme {{ design = '{}', dark = {} }}", look.design, look.dark));
        run(code);
        frames(3);
    }
    ~Scene() {
        for (const std::string& e : luaui::errors())
            ADD_FAILURE() << m_name << ": " << e;
        setTheme(Theme{});
        applyPendingTheme(); // in the harness's ImGui context
        m_h.reset();
        setContentScale(1.0f);
    }
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;

    void run(std::string_view code) { EXPECT_EQ(m_h->run(code), "") << code; }
    void frames(int n) { m_h->renderFrames("root", n); }
    void expectSnapshot() {
        frames(30);
        m_snapshots.capture();
        frames(1);
        EXPECT_EQ(m_snapshots.check(m_name, 0.0, 0.0, static_cast<double>(m_width), static_cast<double>(m_height), 8.0,
                                    0.0),
                  "");
    }

private:
    float m_width, m_height;
    std::string m_name;
    imlui::testing::Snapshots m_snapshots;
    std::unique_ptr<imlui::testing::HeadlessFrame> m_h;
};

} // namespace

TEST(RichTextSnapshotTest, PartsLinksAndASelection) {
    for (const Look& look : {Look{"material"}, Look{"material", true}, Look{"material", false, 2.0f}, Look{"fluent"},
                             Look{"fluent", true}, Look{"fluent", false, 2.0f}}) {
        Scene scene{look, "parts", 380, 330, R"(
            root = ApplicationWindow { titleBar = false, padding = 16, spacing = 12, scrollable = false,
                Text { wrap = true, spans = {
                    "One paragraph with ", { "bold", bold = true }, ", ", { "colored", color = "primary" }, ", ",
                    { "underlined", underline = true }, " and ", { "struck", strikethrough = true }, " parts, ",
                    { "inline code", code = true }, ", a ", { "highlight", background = "tertiaryContainer" },
                    " and a ", { "link that goes on over the end of its line", link = "https://example.com/long" }, ".",
                } },
                Text { style = "bodyMedium", wrap = true, spans = {
                    { "$", size = 18 }, { "42", size = 40 }, " / month, billed ", { "yearly", size = 22, bold = true },
                    ".\nThe next line is of the paragraph's own size again, and so is the one after it.",
                } },
                Text { id = "md", style = "bodyMedium", wrap = true, selectable = true, format = "markdown",
                    text = "Markdown: **bold**, `code`, ~~struck~~ and a [link](https://example.com). Its text is "
                        .. "selectable: the selection goes on over the ends of the lines.\n\nAnd over an empty one." },
                Row { width = -1, spacing = 8,
                    Text { width = 150, spans = { "A line that is ", { "too long", bold = true }, " for its box" } },
                    Text { align = "end", spans = { "to the ", { "end", color = "error" } } },
                },
            })"};
        // From "bold" in the first line to the last paragraph.
        scene.run(R"(
            local r, k = ui.rectOf(ui.ids.md), ui.dpiScale()
            ex, ey = (r.x + 60) * k, (r.y + r.height - 6) * k
            native.injectMouse((r.x + 80) * k, (r.y + 8) * k, true))");
        scene.frames(1);
        scene.run("native.injectMouse(ex, ey)");
        scene.frames(2);
        scene.run("native.injectMouse(ex, ey, false)");
        scene.expectSnapshot();
    }
}

TEST(RichTextSnapshotTest, AFocusedLinkAndTheMenu) {
    for (const Look& look : {Look{"material", false, 2.0f}, Look{"material", true}, Look{"fluent", false, 2.0f},
                             Look{"fluent", true}}) {
        {
            Scene scene{look, "focus", 220, 80, R"(
                root = ApplicationWindow { titleBar = false, padding = 16, scrollable = false,
                    Text { wrap = true, spans = { "A focused ", { "link over the end of a line", link = "x" }, "." } } })"};
            scene.run("native.injectKey('Tab', true)");
            scene.frames(2);
            scene.run("native.injectKey('Tab', false)");
            scene.expectSnapshot();
        }
        Scene scene{look, "menu", 260, 170, R"(
            root = ApplicationWindow { titleBar = false, padding = 16, scrollable = false,
                Text { id = "t", "A selected text", selectable = true } })"};
        scene.run("ids.t:selectAll(); native.injectMouse(40 * ui.dpiScale(), 24 * ui.dpiScale())");
        scene.frames(1);
        ImGui::GetIO().AddMouseButtonEvent(1, true);
        scene.frames(1);
        ImGui::GetIO().AddMouseButtonEvent(1, false);
        scene.expectSnapshot();
    }
}
