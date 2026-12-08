// The pickers next to what else uses a press or the clipboard: a calendar that is dragged (`dragValue`), in a draggable
// card or in a scroll view a finger swipes, a field dropped on, and copy and paste in a field; and a field that stops
// rendering while it is edited.
#include <gtest/gtest.h>

import std;

import imlui.lua.errors;
import imlui.test.headless_frame;
import imlui.theme.theme;

using namespace imlui;

namespace {

class PickerPointerTest : public ::testing::TestWithParam<std::string_view> {
protected:
    void SetUp() override {
        run("os.date = function() return '2026-12-07 14:20:00' end; ui.native.injectDatePreferences({})");
        run(std::format("theme {{ design = '{}' }}", GetParam()));
        applyPendingTheme();
        run("s = state { date = '2026-12-18', drag = false, dropped = '' }");
    }
    void TearDown() override {
        for (const std::string& e : luaui::errors())
            ADD_FAILURE() << e;
        run("ui.native.injectDatePreferences(nil)");
        setTheme(Theme{});
        applyPendingTheme();
    }

    [[nodiscard]] static bool material() { return GetParam() == "material"; }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void show(std::string_view root) {
        run(root);
        m_h.renderFrames("root", 5);
    }
    void aim(std::string_view id, std::string_view part) {
        run(std::format("local r = assert(ui.rectOf('{}', '{}'), 'no such part')\n"
                        "x, y = r.x + r.width / 2, r.y + r.height / 2",
                        id, part));
    }
    void mouse(std::string_view arguments) {
        run(std::format("ui.native.injectMouse({})", arguments));
        m_h.renderFrames("root", 3);
    }
    void click(std::string_view id, std::string_view part) {
        aim(id, part);
        mouse("x, y, true");
        mouse("x, y, false");
    }
    /// A press on the part, moved by (dx, dy) in steps and let go there.
    void drag(std::string_view id, std::string_view part, int dx, int dy, std::string_view during = "") {
        aim(id, part);
        mouse("x, y, true");
        for (int i = 1; i <= 5; ++i)
            mouse(std::format("x + {}, y + {}, true", dx * i / 5, dy * i / 5));
        run(during);
        mouse(std::format("x + {}, y + {}, false", dx, dy));
    }
    void key(std::string_view name, bool ctrl = false) {
        for (const char* down : {"true", "false"}) {
            run(std::format("ui.native.injectKey('{}', {}, {})", name, down, ctrl));
            m_h.renderFrames("root", 2);
        }
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.width = 800, .height = 700, .builtins = true}};
};

} // namespace

TEST_P(PickerPointerTest, ADraggedCalendarPicksNothing) {
    show("root = Column { Calendar { id = 'c', date = bind(s, 'date'), dragValue = 'month', dragging = bind(s, 'drag') "
         "} }");
    drag("c", "2026-12-10", 60, 40, "assert(s.drag, 'it is dragged')");
    run("assert(not s.drag); assert(s.date == '2026-12-18', s.date)");
    click("c", "2026-12-10");
    run("assert(s.date == '2026-12-10', s.date)");
}

TEST_P(PickerPointerTest, APressInTheCalendarDoesntDragItsCard) {
    show(
        R"(root = Column { Card { dragValue = 'card', dragging = bind(s, 'drag'), onDraggingChanged = function() n = 1 end,
        Calendar { id = 'c', date = bind(s, 'date') } } })");
    drag("c", "2026-12-10", 60, 40);
    run("assert(not n, 'the card was not dragged'); assert(s.date == '2026-12-18', s.date)");
    click("c", "2026-12-10");
    run("assert(s.date == '2026-12-10', s.date)");
}

// Its popup isn't part of what is dragged.
TEST_P(PickerPointerTest, APressInThePopupDoesntDragTheField) {
    show(R"(n = nil; root = Column { DatePicker { id = 'd', date = bind(s, 'date'), dragValue = 'field',
        onDraggingChanged = function() n = 1 end, dragging = false } })");
    click("d", "open");
    drag("d", "2026-12-10", 60, 40);
    run("assert(not n, 'the field was not dragged'); assert(s.date == '2026-12-18', s.date)");
    click("d", "2026-12-10");
    if (material()) click("d", "ok");
    run("assert(s.date == '2026-12-10', s.date)");
}

TEST_P(PickerPointerTest, ASwipeOverACalendarScrolls) {
    show(R"(root = Column { ScrollView { id = 'v', height = 300, Calendar { id = 'c', date = bind(s, 'date') },
        Spacer { height = 900 } } })");
    aim("c", "2026-12-10");
    run("ui.native.injectTouch(1, 'down', x, y)");
    m_h.renderFrames("root", 2);
    for (int i = 1; i <= 8; ++i) {
        run(std::format("ui.native.injectTouch(1, 'move', x, y - {})", i * 10));
        m_h.renderFrames("root", 2);
    }
    run("ui.native.injectTouch(1, 'up', x, y - 80)");
    m_h.renderFrames("root", 3);
    run("local v = ui.rectOf('c', '2026-12-10'); assert(not v or v.y + v.height / 2 < y - 20, 'it scrolled')");
    run("assert(s.date == '2026-12-18', s.date)");
}

TEST_P(PickerPointerTest, ADropSetsTheDate) {
    show(R"(root = Column { DatePicker { id = 'd', date = bind(s, 'date'),
        onDropped = function(_, drop) s.date = drop.text end } })");
    aim("d", "open");
    run("ui.native.injectDrop('over', x, y)");
    m_h.renderFrames("root", 2);
    run("ui.native.injectDrop('drop', x, y, { text = '2027-01-05' })");
    m_h.renderFrames("root", 3);
    run("assert(s.date == '2027-01-05', s.date)");
}

TEST_P(PickerPointerTest, CopyAndPasteInAField) {
    show(R"(root = Column { DatePicker { id = 'd', label = 'D', date = bind(s, 'date'), clearable = true } })");
    run("local r = ui.rectOf('d'); x, y = r.x + 40, r.y + r.height - 12");
    mouse("x, y, true");
    mouse("x, y, false");
    key("A", true);
    key("C", true);
    EXPECT_EQ(test::HeadlessFrame::clipboardText(), "12/18/2026");
    run("ui.setClipboardText('2027-01-05')"); // another program's: an ISO date
    key("V", true);
    key("Enter");
    run("assert(s.date == '2027-01-05', s.date)");
}

// Leaving the field reads its text, also when it is left by no longer being shown (a tab switched by a Shortcut): that
// ended the editing unnoticed, and the field kept the text, uncommitted, over any value set from then on. Read when the
// field shows again, unless the script set another value meanwhile.
TEST_P(PickerPointerTest, AFieldHiddenWhileItIsEdited) {
    struct Case {
        std::string_view type, value, typed, taken, other, shown, typedToo;
    };
    for (const Case& c :
         {Case{"DatePicker { date", "2026-12-18", "12/24/2026", "2026-12-24", "2027-03-04", "03/04/2027", "1/2/2027"},
          Case{"TimePicker { time", "09:30", "10:45", "10:45", "13:15", "1:15 PM", "11:20"}})
        for (const int away : {1, 2, 10}) {
            SCOPED_TRACE(std::format("{} {}", c.type, away));
            const std::string id = std::format("{}{}", c.type.substr(0, 4), away);
            const std::string aimAtText =
                std::format("local r = ui.rectOf('{}'); x, y = r.x + 40, r.y + r.height - 12", id);
            run(std::format("s = state {{ value = '{}', shown = true }}", c.value));
            show(std::format("root = Column {{ {} = bind(s, 'value'), id = '{}', label = 'F', "
                             "visible = function() return s.shown end }} }}",
                             c.type, id));
            const auto edit = [&](std::string_view text) {
                run(aimAtText);
                mouse("x, y, true");
                mouse("x, y, false");
                key("A", true);
                run("ui.native.injectKey('A', false)"); // and Ctrl up
                m_h.renderFrames("root", 2);
                run(std::format("ui.native.injectText('{}')", text));
                m_h.renderFrames("root", 2);
                run("s.shown = false");
                m_h.renderFrames("root", away);
            };
            edit(c.typed);
            run(std::format("assert(s.value == '{}', 'not read while it is edited'); s.shown = true", c.value));
            m_h.renderFrames("root", 3);
            run(std::format("assert(s.value == '{}', s.value)", c.taken));

            edit(c.typedToo);
            run(std::format("s.value = '{}'; s.shown = true", c.value));
            m_h.renderFrames("root", 3);
            run(std::format("assert(s.value == '{}', s.value)", c.value));
            run(std::format("s.value = '{}'", c.taken));
            m_h.renderFrames("root", 3);

            edit(c.typed); // to the text it had
            run(std::format("s.value = '{}'; s.shown = true", c.other));
            m_h.renderFrames("root", 3);
            run(std::format("assert(s.value == '{}', s.value)", c.other));
            // The field shows it: copied from there.
            run(aimAtText);
            mouse("x, y, true");
            mouse("x, y, false");
            key("A", true);
            key("C", true);
            EXPECT_EQ(test::HeadlessFrame::clipboardText(), c.shown);
            key("Escape");
        }
}

INSTANTIATE_TEST_SUITE_P(Designs, PickerPointerTest, ::testing::Values("material", "fluent"),
                         [](const auto& info) { return std::string{info.param}; });
