// The pickers when the script is reloaded while their popup is open: it closes, as every popup does (it belongs to an
// element of the old tree), the value is kept, and the new field opens its own.
#include <gtest/gtest.h>

import std;

import imlui.lua.errors;
import imlui.test.headless_frame;
import imlui.theme.theme;

using namespace imlui;

namespace {

constexpr std::string_view app = R"(
    os.date = function() return '2026-12-07 14:20:00' end
    ui.native.injectDatePreferences({})
    s = state { date = '2026-12-18', time = '09:30' }
    root = Column { spacing = 8,
        DatePicker { id = 'due', date = bind(s, 'date') },
        TimePicker { id = 'at', time = bind(s, 'time') },
    })";

class PickerReloadTest : public ::testing::TestWithParam<std::string_view> {
protected:
    void load() {
        ASSERT_EQ(m_h.reload(app), "");
        m_h.renderFrames("root", 3);
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void click(std::string_view id, std::string_view part) {
        run(std::format("local r = assert(ui.rectOf('{}', '{}'), 'no such part')\nx, y = r.x + r.width / 2, r.y + "
                        "r.height / 2",
                        id, part));
        for (const std::string_view down : {"true", "false"}) {
            run(std::format("ui.native.injectMouse(x, y, {})", down));
            m_h.renderFrames("root", 3);
        }
    }
    void TearDown() override {
        for (const std::string& e : luaui::errors())
            ADD_FAILURE() << e;
        run("ui.native.injectDatePreferences(nil)");
        setTheme(Theme{});
        applyPendingTheme();
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

TEST_P(PickerReloadTest, WhileTheirPopupsAreOpen) {
    load();
    run(std::format("theme {{ design = '{}' }}", GetParam()));
    applyPendingTheme();
    m_h.renderFrames("root", 3);
    const bool material = GetParam() == "material";

    click("due", "open");
    run("assert(ui.rectOf('due', '2026-12-24'))");
    load();
    run("assert(not ui.rectOf('due', '2026-12-24'), 'its element is gone, and the popup with it')");
    click("due", "open");
    click("due", "2026-12-24");
    if (material) click("due", "ok");
    run("assert(s.date == '2026-12-24', s.date)");
    load();
    run("assert(s.date == '2026-12-24', s.date)");

    const std::string_view time = material ? "pm" : "10:00";
    click("at", "open");
    run(std::format("assert(ui.rectOf('at', '{}'))", time));
    load();
    run(std::format("assert(not ui.rectOf('at', '{}'))", time));
    click("at", "open");
    click("at", time);
    if (material) click("at", "ok");
    run(std::format("assert(s.time == '{}', s.time)", material ? "21:30" : "10:00"));
}

INSTANTIATE_TEST_SUITE_P(Designs, PickerReloadTest, ::testing::Values("material", "fluent"),
                         [](const auto& info) { return std::string{info.param}; });
