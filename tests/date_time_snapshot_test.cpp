// The DatePicker, the Calendar and the TimePicker in both designs, light and dark, on a desktop and on a phone: golden
// images in tests/data/snapshots/date_time_snapshot_test/ (drawn on the CPU, as material_phone_test does), and that
// their popups stay inside a 360dp wide phone's safe area and above its on-screen keyboard.
//
// To accept new images (look at them first): IMLUI_UPDATE_SNAPSHOTS=1 imlui_tests --gtest_filter=DateTimeSnapshot*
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

/// A window `width` x `height` dp at content scale `scale`, at 14:20 on Monday, December 7th 2026.
class Scene {
public:
    Scene(std::string_view test, std::string_view design, bool dark, float width, float height, float scale)
        : m_width{width}, m_height{height}, m_scale{scale} {
        setContentScale(scale);
        m_snapshots = std::make_unique<imlui::testing::Snapshots>(imlui::testing::Snapshots::Settings{
            .goldenDir = std::filesystem::path{IMLUI_TEST_DATA_DIR} / "snapshots",
            .outputDir = std::filesystem::current_path() / "imlui_tests-snapshots",
            .update = updateSnapshots(),
            .testFile = "date_time_snapshot_test",
            .testName = std::string{test},
        });
        m_h = std::make_unique<imlui::testing::HeadlessFrame>(imlui::testing::HeadlessFrame::Options{
            .width = std::round(width * scale),
            .height = std::round(height * scale),
            .builtins = true,
            .rootWindow = false,
            .afterRender =
                [this] {
                    if (m_snapshots->wantsCapture())
                        m_snapshots->captured(imlui::testing::rasterize(*ImGui::GetDrawData(), m_h->textures()));
                },
        });
        run("ui.native.injectDatePreferences({})");
        run("os.date = function() return '2026-12-07 14:20:00' end");
        run(std::format("theme {{ design = '{}', dark = {} }}", design, dark));
    }
    ~Scene() {
        run("ui.native.injectSafeArea(nil); ui.native.injectKeyboard(); ui.native.injectDatePreferences(nil)");
        setTheme(Theme{});
        applyPendingTheme(); // in the harness's ImGui context
        m_h.reset();
        setContentScale(1.0f);
    }
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;

    void run(std::string_view code) { ASSERT_EQ(m_h->run(code), "") << code; }
    void frames(int n) { m_h->renderFrames("root", n); }
    /// Clicks the middle of element `id`, or of its part `part`.
    void click(std::string_view id, std::string_view part) {
        run(std::format("local r = assert(ui.rectOf('{}', '{}'), 'no such part'); "
                        "x, y = (r.x + r.width / 2) * ui.window.zoom, (r.y + r.height / 2) * ui.window.zoom",
                        id, part));
        press("ui.native.injectMouse(x * {0}, y * {0}, {1})", "true", "false");
        run("ui.native.injectMouse(-100, -100)");
        frames(40);
    }
    void tap(std::string_view id, std::string_view part) {
        run(std::format("local r = assert(ui.rectOf('{}', '{}'), 'no such part'); "
                        "x, y = (r.x + r.width / 2) * ui.window.zoom, (r.y + r.height / 2) * ui.window.zoom",
                        id, part));
        press("ui.native.injectTouch(1, {1}, x * {0}, y * {0})", "'down'", "'up'");
        frames(40);
    }
    void snapshot(const std::string& name) {
        m_snapshots->capture();
        m_h->renderFrame("root");
        EXPECT_EQ(m_snapshots->check(name, 0.0, 0.0, static_cast<double>(std::round(m_width * m_scale)),
                                     static_cast<double>(std::round(m_height * m_scale)), 8.0, 0.001),
                  "");
        noErrors();
    }
    void noErrors() const {
        for (const std::string& e : luaui::errors())
            ADD_FAILURE() << e;
    }

private:
    void press(std::string_view code, std::string_view down, std::string_view up) {
        for (const std::string_view state : {down, up}) {
            run(std::vformat(code, std::make_format_args(m_scale, state)));
            frames(2);
        }
    }

    float m_width, m_height, m_scale;
    std::unique_ptr<imlui::testing::Snapshots> m_snapshots;
    std::unique_ptr<imlui::testing::HeadlessFrame> m_h;
};

constexpr std::string_view form = R"(
    values = {}
    root = ApplicationWindow { padding = 16, spacing = 16, scrollable = false,
        DatePicker { id = 'due', label = 'Due date', date = '2026-12-18', clearable = true, width = WIDTH,
                     min = '2026-12-03', dateEnabled = function(d) return d ~= '2026-12-25' end,
                     onDateChanged = function(_, date) values.due = date end },
        TimePicker { id = 'at', label = 'Starts at', time = '09:30', variant = 'outlined', width = WIDTH,
                     seconds = SECONDS,
                     onTimeChanged = function(_, time) values.at = time end },
    })";

struct Look {
    std::string_view design;
    bool dark;
};
void PrintTo(const Look& l, std::ostream* out) { *out << l.design << (l.dark ? " dark" : " light"); }
std::string nameOf(const Look& l) { return std::string{l.design} + (l.dark ? "-dark" : "-light"); }

class DateTimeSnapshotTest : public ::testing::TestWithParam<Look> {
protected:
    [[nodiscard]] Scene scene(std::string_view what, float w, float h, float scale) const {
        return Scene{std::string{what} + "-" + nameOf(GetParam()), GetParam().design, GetParam().dark, w, h, scale};
    }
};

} // namespace

TEST_P(DateTimeSnapshotTest, Desktop) {
    Scene s = scene("desktop", 640, 600, 1.0f);
    s.run("WIDTH, SECONDS = 280, false");
    s.run(form);
    s.frames(10);
    s.click("due", "open");
    s.snapshot("date");
    s.run("ui.native.injectKey('RightArrow', true); ui.native.injectKey('RightArrow', false)");
    s.frames(10);
    s.snapshot("date-focused");
    s.click("due", "year");
    s.snapshot("years");
    s.run("ui.native.injectKey('Escape', true); ui.native.injectKey('Escape', false)");
    s.frames(40);
    s.click("at", "open");
    s.snapshot("time");
}

TEST_P(DateTimeSnapshotTest, Inline) {
    Scene s = scene("inline", 700, 440, 1.0f);
    s.run(R"(
        root = ApplicationWindow { padding = 16, spacing = 16, scrollable = false,
            Row { spacing = 24,
                Calendar { id = 'a', date = '2026-12-18' },
                Calendar { id = 'b', width = 280, enabled = false, date = '2026-12-18',
                           locale = { firstDayOfWeek = 'monday' } },
            },
        })");
    s.frames(10);
    s.snapshot("calendars");
}

TEST_P(DateTimeSnapshotTest, Phone) {
    Scene s = scene("phone", 360, 740, 2.0f);
    s.run("WIDTH, SECONDS = 'fill', false; ui.native.injectSafeArea(24, 0, 24, 0)");
    s.run(form);
    s.frames(10);
    s.tap("due", "open");
    s.snapshot("date");
    s.run("ui.native.injectKey('Escape', true); ui.native.injectKey('Escape', false)");
    s.frames(40);
    s.tap("at", "open");
    if (GetParam().design == "material") s.run("ui.native.injectKeyboard(280)"); // its boxes ask for one
    s.frames(40);
    s.snapshot("time");
}

// Every part of an open popup is in the window, inside its safe area and above its on-screen keyboard, also in a small
// window, on a phone held sideways and zoomed in.
TEST_P(DateTimeSnapshotTest, PopupsFit) {
    if (GetParam().dark) return; // the same sizes as light
    struct Window {
        float width, height, zoom, top, bottom, keyboard;
    };
    for (const Window w :
         {Window{360, 740, 1, 24, 24, 0}, Window{360, 740, 1, 24, 24, 280}, Window{320, 568, 1, 0, 0, 0},
          Window{740, 360, 1, 0, 0, 0}, Window{640, 480, 1.25f, 0, 0, 0}, Window{1200, 800, 2, 0, 0, 0}}) {
        SCOPED_TRACE(std::format("{} x {} zoom {} keyboard {}", w.width, w.height, w.zoom, w.keyboard));
        Scene s = scene("fit", w.width, w.height, 1.0f);
        s.run(std::format("WIDTH, SECONDS = 280, true; ui.native.injectSafeArea({}, 0, {}, 0); ui.window.zoom = {}", w.top,
                          w.bottom, w.zoom));
        s.run(form);
        s.frames(6);
        const auto fits = [&](std::string_view id, std::string_view parts) {
            s.frames(6);
            s.run(std::format(R"(
                for part in ('{}'):gmatch('%S+') do
                    local r = assert(ui.rectOf('{}', part), part)
                    local low = ({} - math.max({}, {})) / ui.window.zoom
                    if r.x < 0 or r.y < {} or r.x + r.width > {} / ui.window.zoom or r.y + r.height > low then
                        error(('%s: %g %g %g %g'):format(part, r.x, r.y, r.width, r.height))
                    end
                    assert(r.width > 8 and r.height > 8, part)
                end)",
                              parts, id, w.height, w.bottom, w.keyboard, w.top, w.width));
        };
        const bool material = GetParam().design == "material";
        // Only Material's time boxes show a keyboard.
        if (w.keyboard == 0) {
            s.click("due", "open");
            fits("due", material ? "previous next 2026-11-29 2027-01-09 ok cancel"
                                 : "previous next 2026-11-29 2027-01-09 today");
            s.run("ui.native.injectKey('Escape', true); ui.native.injectKey('Escape', false)");
            s.frames(10);
        }
        if (w.keyboard > 0 && !material) continue;
        s.click("at", "open");
        s.run(std::format("ui.native.injectKeyboard({})", w.keyboard));
        if (material)
            fits("at", "hour minute second am pm ok cancel");
        else
            fits("at", "09:30");
        s.run("ui.window.zoom = 1");
        s.frames(2);
    }
}

// Fluent's time list a minute apart between 08:07 and 17:53: 587 rows, only those in view drawn. The field's time is
// scrolled into view as the list opens and is a part, the first, one in the middle and the last alike, none is beyond
// the limits, a row far from it isn't drawn, and the row next to it is picked with the mouse.
TEST_P(DateTimeSnapshotTest, AMinutesTimeList) {
    if (GetParam().design != "fluent" || GetParam().dark) return; // Material's popup has boxes, not a list
    struct Case {
        std::string_view time, next, far;
    };
    for (const Case c : {Case{"08:07", "08:08", "12:00"}, Case{"12:30", "12:31", "10:00"},
                         Case{"17:53", "17:52", "12:00"}}) {
        SCOPED_TRACE(c.time);
        Scene s = scene("minutes", 640, 600, 1.0f);
        s.run(std::format(R"(
            values = {{}}
            root = ApplicationWindow {{ padding = 16, spacing = 16, scrollable = false,
                TimePicker {{ id = 'at', label = 'Starts at', time = '{}', minuteStep = 1, min = '08:07',
                             max = '17:53', width = 280, onTimeChanged = function(_, time) values.at = time end }},
            }})",
                          c.time));
        s.frames(10);
        s.click("at", "open");
        s.run(std::format(R"(
            local r = assert(ui.rectOf('at', '{0}'), 'the selected row')
            assert(r.y >= 0 and r.y + r.height <= 600, ('not scrolled to: %g'):format(r.y))
            assert(not ui.rectOf('at', '08:06') and not ui.rectOf('at', '17:54'), 'beyond the limits')
            assert(not ui.rectOf('at', '{1}'), 'a row out of view is drawn'))",
                          c.time, c.far));
        s.click("at", c.next);
        s.run(std::format("assert(values.at == '{}', values.at)", c.next));
        s.noErrors();
    }
}

// The theme changes under an open popup: it is drawn in the new one, and works.
TEST_P(DateTimeSnapshotTest, AThemeChangeWhileOpen) {
    Scene s = scene("switch", 640, 600, 1.0f);
    s.run("WIDTH, SECONDS = 280, false");
    s.run(form);
    s.frames(6);
    s.click("due", "open");
    const bool toMaterial = GetParam().design != "material";
    s.run(std::format("theme {{ design = '{}', dark = {} }}", toMaterial ? "material" : "fluent", !GetParam().dark));
    s.frames(6);
    s.click("due", "2026-12-24");
    if (toMaterial) s.click("due", "ok");
    s.run("assert(values.due == '2026-12-24', values.due)");
    s.click("at", "open");
    s.run(std::format("theme {{ design = '{}', dark = {} }}", GetParam().design, GetParam().dark));
    s.frames(6);
    if (toMaterial) {
        s.click("at", "10:00");
        s.run("assert(values.at == '10:00', values.at)");
    } else {
        s.click("at", "pm");
        s.click("at", "ok");
        s.run("assert(values.at == '21:30', values.at)");
    }
}

INSTANTIATE_TEST_SUITE_P(Designs, DateTimeSnapshotTest,
                         ::testing::Values(Look{"material", false}, Look{"material", true}, Look{"fluent", false},
                                           Look{"fluent", true}),
                         [](const ::testing::TestParamInfo<Look>& info) {
                             return std::string{info.param.design} + (info.param.dark ? "Dark" : "Light");
                         });
