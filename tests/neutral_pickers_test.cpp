// The pickers' neutral looks, under "plain" (plain_skin/: a skin with no BASE, so the calendar and colorpicker features
// draw it their neutral looks, as for a skin written from scratch): the fields typed in the locale's format, a text
// refused with the error state and Escape putting the value back; the time list a row per 15 minutes (or per
// `minuteStep`), worked with the keyboard; the days, months and header drawn as the skin's buttons (Skin::buttonFace())
// with one focused day; the color popup's hex box. And golden images, light and dark, in
// tests/data/snapshots/neutral_pickers_test/ (drawn on the CPU, as date_time_snapshot_test does).
//
// To accept new images (look at them first): IMLUI_UPDATE_SNAPSHOTS=1 imlui_tests --gtest_filter=NeutralPickers*
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.controls;
import imlui.features.calendar.neutral;
import imlui.features.colorpicker.neutral;
import imlui.lua.errors;
import imlui.skin;
import imlui.testing.headless_frame;
import imlui.testing.rasterizer;
import imlui.testing.snapshots;
import imlui.test.scoped_skins;
import imlui.theme.theme;
import example.plain_skin;

using namespace imlui;

namespace {

bool updateSnapshots() {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    const char* env = std::getenv("IMLUI_UPDATE_SNAPSHOTS");
#pragma clang diagnostic pop
    return env && std::string_view{env} == "1";
}

using Face = Skin::ButtonFace;

/// A window under "plain", at 14:20 on Monday, December 7th 2026, in the en-US locale.
class NeutralPickersTest : public ::testing::TestWithParam<bool> {
protected:
    void SetUp() override {
        example::registerPlainSkin();
        luaui::clearErrors();
        run("ui.native.injectDatePreferences({})");
        run("os.date = function() return '2026-12-07 14:20:00' end");
        run(std::format("theme {{ design = 'plain', dark = {} }}", GetParam()));
        frames(1);
    }
    void TearDown() override {
        for (const std::string& e : luaui::errors())
            ADD_FAILURE() << e;
        run("ui.native.injectDatePreferences(nil)");
        setTheme(Theme{});
        applyPendingTheme();
    }

    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void frames(int n) { m_h.renderFrames("root", n); }
    void show(std::string_view root) {
        run(root);
        frames(10);
    }
    /// The middle of element `id`'s part `part` (its whole rect when empty) in `x, y`.
    void aim(std::string_view id, std::string_view part = {}) {
        run(std::format("local r = assert(ui.rectOf('{}'{}), 'no such part'); "
                        "x, y = r.x + r.width / 2, r.y + r.height / 2",
                        id, part.empty() ? "" : std::format(", '{}'", part)));
    }
    void mouse(std::string_view down) {
        run(std::format("ui.native.injectMouse(x, y, {})", down));
        frames(2);
    }
    void click(std::string_view id, std::string_view part = {}) {
        aim(id, part);
        mouse("true");
        mouse("false");
        frames(20);
    }
    void key(std::string_view name, bool ctrl = false) {
        for (const char* down : {"true", "false"}) {
            run(std::format("ui.native.injectKey('{}', {}, {})", name, down, ctrl));
            frames(2);
        }
    }
    /// Clicks the text of field `id` (left of its icon), selects it all and types `text`.
    void type(std::string_view id, std::string_view text) {
        run(std::format("local r = ui.rectOf('{}'); x, y = r.x + 40, r.y + r.height - 12", id));
        mouse("true");
        mouse("false");
        selectAllAndType(text);
    }
    void selectAllAndType(std::string_view text) {
        run("ui.native.injectKey('A', true, true)");
        frames(2);
        run("ui.native.injectKey('A', false)"); // and Ctrl up, or the text typed is taken for shortcuts
        frames(2);
        run(std::format("ui.native.injectText('{}')", text));
        frames(2);
    }
    /// The faces drawn in one frame.
    std::vector<Face> facesOfAFrame() {
        example::PlainSkin::clearFaces();
        frames(1);
        return example::PlainSkin::faces;
    }
    void snapshot(const std::string& name) {
        m_snapshots->capture();
        frames(1);
        EXPECT_EQ(m_snapshots->check(name, 0.0, 0.0, width, height, 8.0, 0.001),
                  "");
    }

    static constexpr double width = 640, height = 560;
    std::unique_ptr<imlui::testing::Snapshots> m_snapshots =
        std::make_unique<imlui::testing::Snapshots>(imlui::testing::Snapshots::Settings{
        .goldenDir = std::filesystem::path{IMLUI_TEST_DATA_DIR} / "snapshots",
        .outputDir = std::filesystem::current_path() / "imlui_tests-snapshots",
        .update = updateSnapshots(),
        .testFile = "neutral_pickers_test",
        .testName = std::string{::testing::UnitTest::GetInstance()->current_test_info()->name()},
    });
    test::ScopedSkins m_skins; ///< the skins and Lua designs the test registers go with it
    imlui::testing::HeadlessFrame m_h{imlui::testing::HeadlessFrame::Options{
        .width = width,
        .height = height,
        .builtins = true,
        .rootWindow = false,
        .afterRender =
            [this] {
                if (m_snapshots->wantsCapture())
                    m_snapshots->captured(imlui::testing::rasterize(*ImGui::GetDrawData(), m_h.textures()));
            },
    }};
};

} // namespace

// "plain" has no base: both features draw it their neutral looks, the fields with the skin's pack's calendar and clock.
TEST_P(NeutralPickersTest, PlainDrawsTheNeutralLooks) {
    EXPECT_EQ(&calendar::calendarLook(), &calendar::neutralCalendarLook());
    EXPECT_EQ(&colorpicker::colorFieldLook(), &colorpicker::neutralColorFieldLook());
    EXPECT_EQ(calendar::calendarLook().pickerChrome().dateIcon, "calendar_today");
    EXPECT_EQ(calendar::calendarLook().pickerChrome().timeIcon, "schedule");
}

TEST_P(NeutralPickersTest, TheFieldsAreTypedIn) {
    run("s = state { date = '2026-12-18', time = '09:30', rejected = '' }");
    show(R"(root = ApplicationWindow { padding = 16, spacing = 16, scrollable = false,
        DatePicker { id = 'd', label = 'Due', date = bind(s, 'date'), width = 280,
                     onRejected = function(_, text) s.rejected = text end },
        TimePicker { id = 't', label = 'At', time = bind(s, 'time'), width = 280,
                     onRejected = function(_, text) s.rejected = text end } })");
    run("assert(ui.rectOf('d', 'open') and ui.rectOf('t', 'open'), 'the fields have their icon')");

    type("d", "12/24/2026");
    key("Enter");
    run("assert(s.date == '2026-12-24', s.date)");
    type("d", "13/45/2026");
    key("Enter");
    run("assert(s.date == '2026-12-24', s.date); assert(s.rejected == '13/45/2026', s.rejected)");
    type("d", "1/2/2027");
    key("Escape");
    frames(4);
    run("assert(s.date == '2026-12-24', 'Escape kept ' .. s.date)");

    type("t", "10:45");
    key("Enter");
    run("assert(s.time == '10:45', s.time)");
    type("t", "4:05 PM");
    key("Tab"); // leaving the field commits it too
    run("assert(s.time == '16:05', s.time)");
    type("t", "25:99");
    key("Enter");
    run("assert(s.time == '16:05', s.time); assert(s.rejected == '25:99', s.rejected)");
    if (!GetParam()) snapshot("rejected");
}

TEST_P(NeutralPickersTest, TheTimeListStepsByAQuarterAndTakesTheKeyboard) {
    run("s = state { time = '09:30' }");
    show(R"(root = ApplicationWindow { padding = 16, spacing = 16, scrollable = false,
        TimePicker { id = 't', label = 'At', time = bind(s, 'time'), width = 280 },
        TimePicker { id = 'f', label = 'Every 5', time = '09:30', minuteStep = 5, width = 280 } })");
    click("t", "open");
    run("assert(ui.rectOf('t', '09:15') and ui.rectOf('t', '09:45'), 'a row per 15 minutes')");
    run("assert(not ui.rectOf('t', '09:10'), 'no 5 minute rows')");
    snapshot("time");
    key("DownArrow"); // from the selected row, which has the focus
    key("Enter");
    frames(20);
    run("assert(s.time == '09:45', s.time)");
    click("f", "open");
    run("assert(ui.rectOf('f', '09:35'), 'minuteStep = 5')");
    key("Escape");
}

// Each day is the skin's button: the selected one filled, today outlined, the others text buttons; hovered under the
// mouse; the focus ring on the one focused day, moved with the arrow keys (the grid is one tab stop).
TEST_P(NeutralPickersTest, TheDaysAreTheSkinsButtons) {
    run("s = state { date = '2026-12-18' }");
    show(R"(root = ApplicationWindow { padding = 16, spacing = 16, scrollable = false,
        Calendar { id = 'c', date = bind(s, 'date') }, Button { id = 'after', text = 'After' } })");
    const auto count = [](const std::vector<Face>& faces, auto&& pred) { return std::ranges::count_if(faces, pred); };
    std::vector<Face> faces = facesOfAFrame();
    EXPECT_EQ(count(faces, [](const Face& f) { return f.variant == ButtonVariant::Filled; }), 1); // the 18th
    EXPECT_EQ(count(faces, [](const Face& f) { return f.variant == ButtonVariant::Outlined; }), 1); // today, the 7th
    EXPECT_GE(count(faces, [](const Face& f) { return f.variant == ButtonVariant::Text; }), 28 + 3); // days, header
    EXPECT_EQ(count(faces, [](const Face& f) { return f.focused; }), 0);

    aim("c", "2026-12-10");
    run("ui.native.injectMouse(x, y)");
    frames(3);
    faces = facesOfAFrame();
    EXPECT_EQ(count(faces, [](const Face& f) { return f.hovered && !f.pressed; }), 1);
    run("ui.native.injectMouse(x, y, true)");
    frames(1);
    faces = facesOfAFrame();
    EXPECT_EQ(count(faces, [](const Face& f) { return f.pressed; }), 1);
    run("ui.native.injectMouse(x, y, false)");
    frames(3);
    run("assert(s.date == '2026-12-10', s.date); ui.native.injectMouse(-100, -100)");
    frames(3);

    key("RightArrow");
    key("DownArrow");
    faces = facesOfAFrame();
    EXPECT_EQ(count(faces, [](const Face& f) { return f.focused; }), 1);
    snapshot("calendar-focused");
    key("Enter");
    run("assert(s.date == '2026-12-18', s.date)"); // the 10th, a day on and a week down
    key("Tab"); // the grid is one stop: Tab leaves it
    faces = facesOfAFrame();
    EXPECT_EQ(count(faces, [](const Face& f) { return f.focused; }), 0);
}

TEST_P(NeutralPickersTest, TheDatePopupAndItsViews) {
    show(R"(root = ApplicationWindow { padding = 16, spacing = 16, scrollable = false,
        DatePicker { id = 'd', label = 'Due', date = '2026-12-18', clearable = true, width = 280,
                     min = '2026-12-03' } })");
    click("d", "open");
    snapshot("date");
    click("d", "title");
    snapshot("months");
}

// The hex box has the keyboard as the popup opens; a text that isn't a color is kept with the error state, Escape puts
// back the color from before the edit.
TEST_P(NeutralPickersTest, TheColorPopupsHexBox) {
    run("s = state { color = '#3366CC' }");
    show(R"(root = ApplicationWindow { padding = 16, spacing = 16, scrollable = false,
        ColorPicker { id = 'c', label = 'Accent', color = bind(s, 'color'), width = 280 } })");
    click("c");
    example::PlainSkin::fieldErrors.clear();
    selectAllAndType("#12");
    key("Enter");
    frames(2);
    run("assert(s.color == '#3366CC', s.color)");
    EXPECT_TRUE(example::PlainSkin::fieldErrors["##hex"]);
    snapshot("color-rejected");
    selectAllAndType("#ff8800");
    frames(2);
    EXPECT_FALSE(example::PlainSkin::fieldErrors["##hex"]);
    run("assert(s.color == '#FF8800', s.color)"); // a whole color applies as it is typed
    key("Escape");
    frames(4);
    run("assert(s.color == '#3366CC', 'Escape kept ' .. s.color)");
}

INSTANTIATE_TEST_SUITE_P(Themes, NeutralPickersTest, ::testing::Values(false, true),
                         [](const auto& info) { return info.param ? std::string{"dark"} : std::string{"light"}; });
