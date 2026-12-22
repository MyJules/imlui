// The calendar feature, alone (imlui_add_feature_tests: the core and this feature, under Material and Fluent): the
// DatePicker, Calendar and TimePicker elements registered with the program's types and their Lua names, the looks found
// per skin (Material's and Fluent's own, a skin built on one of them inheriting it, a skin with neither drawing the
// neutral look), and the neutral look drawing the calendar and both popups under both skins. That each skin's look
// draws the calendar's views footprint-exact and balanced is the skin test kit's (imlui_feature_calendar_tests_skins);
// the pickers' behaviour, the date model and the locales are imlui_tests' (date_time_snapshot, picker_*, calendar_*).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.calendar;
import imlui.controls;
import imlui.features.calendar.calendar_element;
import imlui.features.calendar.date_picker;
import imlui.features.calendar.look;
import imlui.features.calendar.looks.fluent;
import imlui.features.calendar.looks.material;
import imlui.features.calendar.neutral;
import imlui.features.calendar.time_picker;
import imlui.features.linked;
import imlui.features.looks;
import imlui.lua.errors;
import imlui.skin;
import imlui.test.headless_frame;
import imlui.theme.theme;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.widgets.calendar_view;

using namespace imlui;

namespace {

/// Runs CalendarCall::body in its frame.
class CalendarCall final : public Element {
public:
    static void declare(TypeBuilder<CalendarCall>&) {}
    void render(Frame&) override {
        if (body) body();
        ImGui::Dummy({1.0f, 1.0f});
    }
    static inline std::function<void()> body;
};

constexpr calendar::Date day{std::chrono::year{2026}, std::chrono::December, std::chrono::day{18}};

class CalendarFeatureTest : public ::testing::Test {
protected:
    CalendarFeatureTest() { m_h.registerType<CalendarCall>("CalendarCall"); }
    ~CalendarFeatureTest() override {
        CalendarCall::body = nullptr;
        setTheme(Theme{});
        applyPendingTheme();
    }
    void SetUp() override { luaui::clearErrors(); }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    void applyTheme(std::string_view code) {
        run(code);
        ASSERT_TRUE(applyPendingTheme());
    }
    /// What drawing `body` in each of `frames` frames added to the window's draw list (vertices, the last frame's).
    int drawn(const std::function<void()>& body, int frames = 1) {
        int vertices = 0;
        CalendarCall::body = [&] {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const int before = dl->VtxBuffer.Size;
            body();
            vertices = dl->VtxBuffer.Size - before;
        };
        EXPECT_EQ(m_h.run("call = CalendarCall {}"), "");
        m_h.renderFrames("call", frames);
        CalendarCall::body = nullptr;
        return vertices;
    }
    CalendarOptions options() const {
        CalendarOptions o;
        o.selected = day;
        o.today = calendar::addDays(day, -3);
        o.locale = &m_locale;
        return o;
    }

    calendar::Locale m_locale;
    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

bool hasPart(const std::vector<PickerPart>& parts, std::string_view name) {
    return std::ranges::any_of(parts, [&](const PickerPart& p) { return p.name == name; });
}

} // namespace

TEST_F(CalendarFeatureTest, IsLinkedWithItsElementsAndLuaNames) {
    const LinkedFeature* feature = linkedFeature("calendar");
    ASSERT_NE(feature, nullptr);
    EXPECT_NE(feature->registerTypes, nullptr);
    ASSERT_NE(feature->controls, nullptr);
    EXPECT_EQ(feature->controls().size(), 3u); // the calendar's three views
    for (const char* type : {"DatePicker", "Calendar", "TimePicker"}) {
        EXPECT_TRUE(feature->sampleElements.contains(std::format("{} {{ id = \"k_{}\"", type, type))) << type;
        EXPECT_TRUE(std::ranges::contains(m_h.types().typeNames(), std::string{type})) << type;
    }
    run(R"(
        assert(DatePicker ~= nil and Calendar ~= nil and TimePicker ~= nil)
        local found = false
        for _, f in ipairs(features()) do found = found or f == "calendar" end
        assert(found, "features() lacks calendar")
        root = Column { DatePicker { id = "d", date = "2026-12-18" }, TimePicker { id = "t", time = "09:30" },
                        Calendar { id = "c", date = "2026-12-18" } })");
    m_h.renderFrames("root", 2);
    EXPECT_NE(m_h.instance<DatePicker>("d"), nullptr);
    EXPECT_NE(m_h.instance<TimePicker>("t"), nullptr);
    EXPECT_NE(m_h.instance<Calendar>("c"), nullptr);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(CalendarFeatureTest, MaterialAndFluentHaveTheirOwnLooks) {
    for (const std::string_view skin : {"material", "fluent"}) {
        const LookResolution r = resolveLook("calendar", skin);
        EXPECT_EQ(r.source, LookSource::Own) << skin;
        EXPECT_EQ(r.from, skin);
    }
    applyTheme(R"(theme { design = "fluent" })");
    EXPECT_NE(dynamic_cast<const calendar::FluentCalendarLook*>(&calendar::calendarLook()), nullptr);
    EXPECT_EQ(calendar::calendarLook().pickerChrome().dateIcon, "calendar_ltr");
    applyTheme(R"(theme { design = "material" })");
    EXPECT_NE(dynamic_cast<const calendar::MaterialCalendarLook*>(&calendar::calendarLook()), nullptr);
    EXPECT_EQ(calendar::calendarLook().pickerChrome().timeIcon, "schedule");
}

// A skin built on Material draws with Material's look; one with no base draws the neutral look, whose fields take the
// first of a few well-known icon names the active skin's pack has (Material's calendar and clock, Fluent's calendar and
// chevron).
TEST_F(CalendarFeatureTest, LooksFallBackAlongTheBaseChainThenToNeutral) {
    registerSkinBase("calendar_test_child", "material");
    EXPECT_EQ(resolveLook("calendar", "calendar_test_child").source, LookSource::Inherited);
    EXPECT_NE(dynamic_cast<const calendar::MaterialCalendarLook*>(&calendar::calendarLookOf("calendar_test_child")),
              nullptr);
    EXPECT_EQ(resolveLook("calendar", "calendar_test_unrelated").source, LookSource::Neutral);
    EXPECT_EQ(&calendar::calendarLookOf("calendar_test_unrelated"), &calendar::neutralCalendarLook());
    applyTheme(R"(theme { design = "material" })");
    EXPECT_EQ(calendar::neutralCalendarLook().pickerChrome().dateIcon, "calendar_today");
    EXPECT_EQ(calendar::neutralCalendarLook().pickerChrome().timeIcon, "schedule");
    applyTheme(R"(theme { design = "fluent" })");
    EXPECT_EQ(calendar::neutralCalendarLook().pickerChrome().dateIcon, "calendar_ltr");
    EXPECT_FALSE(calendar::neutralCalendarLook().pickerChrome().timeIcon.empty());
}

// The neutral look draws through the active skin and the theme: each view, its item exactly its size, with a part per
// day (and per month, per year) and the header's.
TEST_F(CalendarFeatureTest, TheNeutralLookDrawsTheCalendarUnderEachSkin) {
    const calendar::NeutralCalendarLook& look = calendar::neutralCalendarLook();
    for (const std::string_view design : {"material", "fluent"}) {
        applyTheme(std::format(R"(theme {{ design = "{}" }})", design));
        for (const CalendarView view : {CalendarView::Days, CalendarView::Months, CalendarView::Years})
            for (const bool large : {false, true}) {
                CalendarOptions o = options();
                o.large = large;
                CalendarState st;
                st.view = view;
                st.month = calendar::monthOf(day);
                st.focus = day;
                st.selected = day;
                st.firstYear = 2020;
                ImVec2 size, item;
                CalendarResult res;
                EXPECT_GT(drawn([&] {
                              size = look.calendarSize(o);
                              res = look.calendar("##neutral", st, o);
                              item = ImGui::GetItemRectSize();
                          }),
                          0)
                    << design;
                EXPECT_GT(size.x, 0.0f);
                EXPECT_FLOAT_EQ(item.x, size.x) << design << " view " << static_cast<int>(view);
                EXPECT_FLOAT_EQ(item.y, size.y) << design << " view " << static_cast<int>(view);
                EXPECT_TRUE(hasPart(res.parts, "previous") && hasPart(res.parts, "title") &&
                            hasPart(res.parts, "next"));
                const std::string_view part = view == CalendarView::Days     ? "2026-12-18"
                                              : view == CalendarView::Months ? "2026-12"
                                                                             : "2026";
                EXPECT_TRUE(hasPart(res.parts, part)) << design << " " << part;
            }
    }
    EXPECT_TRUE(luaui::errors().empty());
}

// The years page at the calendar's start begins before year 1: its empty cells aren't its Tab stop (no year drawn
// was one, so Tab passed the years by). Found by the audit of December 2026.
TEST_F(CalendarFeatureTest, TheFirstYearsPageHasATabStop) {
    EXPECT_EQ(widgets::firstYearCell(2020), 0);
    EXPECT_EQ(widgets::firstYearCell(1), 0);
    EXPECT_EQ(widgets::firstYearCell(-8), 9); // -8 .. 0 are empty: year 1 is the tenth cell
    CalendarOptions o = options();
    CalendarState st;
    st.view = CalendarView::Years;
    st.month = calendar::monthOf(day);
    st.focus = day;
    st.selected = day;
    st.firstYear = -8;
    CalendarResult res;
    EXPECT_GT(drawn([&] { res = calendar::neutralCalendarLook().calendar("##neutral", st, o); }), 0);
    EXPECT_TRUE(hasPart(res.parts, "0001"));
    EXPECT_FALSE(hasPart(res.parts, "0000"));
}

// Its date popup holds the calendar (and Clear); its time popup is the skin's menu, a row per step (15 minutes when
// the field has none), only those in view drawn.
TEST_F(CalendarFeatureTest, TheNeutralLookDrawsThePopupsUnderEachSkin) {
    const calendar::NeutralCalendarLook& look = calendar::neutralCalendarLook();
    for (const std::string_view design : {"material", "fluent"}) {
        applyTheme(std::format(R"(theme {{ design = "{}" }})", design));
        DatePopupState date;
        DatePopupResult dateRes;
        CalendarOptions o = options();
        o.clearable = true;
        (void)drawn(
            [&] {
                if (!ImGui::IsPopupOpen("##date")) ImGui::OpenPopup("##date");
                dateRes = look.datePopup("##date", {10, 10}, {200, 40}, date, o);
            },
            2);
        EXPECT_TRUE(dateRes.open) << design;
        EXPECT_TRUE(hasPart(dateRes.parts, "2026-12-18")) << design;
        EXPECT_TRUE(hasPart(dateRes.parts, "clear")) << design;

        TimePopupState time;
        TimePopupResult timeRes;
        TimePopupOptions t;
        t.selected = calendar::Time{9, 30, 0};
        t.minuteStep = 15;
        t.locale = &m_locale;
        (void)drawn(
            [&] {
                if (!ImGui::IsPopupOpen("##time")) ImGui::OpenPopup("##time");
                timeRes = look.timePopup("##time", {10, 10}, {200, 40}, time, t);
            },
            3);
        EXPECT_TRUE(timeRes.open) << design;
        EXPECT_TRUE(hasPart(timeRes.parts, "09:30")) << design;
        EXPECT_TRUE(hasPart(timeRes.parts, "09:45")) << design;
        EXPECT_FALSE(hasPart(timeRes.parts, "clear")) << design;

        TimePopupState byDefault;
        t.minuteStep = 0;
        (void)drawn(
            [&] {
                if (!ImGui::IsPopupOpen("##quarters")) ImGui::OpenPopup("##quarters");
                timeRes = look.timePopup("##quarters", {10, 10}, {200, 40}, byDefault, t);
            },
            3);
        // A row a quarter of an hour, the 96 of them longer than the popup: those around the selected one are drawn.
        EXPECT_TRUE(hasPart(timeRes.parts, "09:15") && hasPart(timeRes.parts, "09:30") &&
                    hasPart(timeRes.parts, "09:45"))
            << design;
        EXPECT_FALSE(hasPart(timeRes.parts, "09:40")) << design;
        EXPECT_LT(timeRes.parts.size(), 24u * 4u) << design;
    }
    EXPECT_TRUE(luaui::errors().empty());
}

// A list a minute apart between 08:07 and 17:53 has 587 rows: only those in view are drawn (and are parts). The selected
// time's row is scrolled into the window and is a part, the first, one in the middle and the last alike, with the rows
// next to it, and none beyond the limits. The neutral look under both skins, and Fluent's own list.
TEST_F(CalendarFeatureTest, AMinutesTimeListShowsTheSelectedRow) {
    struct Case {
        calendar::Time selected;
        std::string_view name, before, after; ///< the rows next to it; "" where the limits end the list
    };
    const std::array<Case, 3> cases{{{{8, 7, 0}, "08:07", "", "08:08"},
                                     {{12, 30, 0}, "12:30", "12:29", "12:31"},
                                     {{17, 53, 0}, "17:53", "17:52", ""}}};
    int popup = 0;
    for (const std::string_view design : {"material", "fluent"}) {
        applyTheme(std::format(R"(theme {{ design = "{}" }})", design));
        std::vector<const calendar::CalendarLook*> looks{&calendar::neutralCalendarLook()};
        if (design == "fluent") looks.push_back(&calendar::calendarLook()); // Material's has boxes, not a list
        for (const calendar::CalendarLook* look : looks)
            for (const Case& c : cases) {
                SCOPED_TRACE(std::format("{} {} {}", design, look == looks.front() ? "neutral" : "own", c.name));
                TimePopupState st;
                TimePopupResult res;
                TimePopupOptions t;
                t.selected = c.selected;
                t.limits = {calendar::Time{8, 7, 0}, calendar::Time{17, 53, 0}};
                t.minuteStep = 1;
                t.locale = &m_locale;
                const std::string id = std::format("##minutes{}", popup++);
                float viewH = 0;
                (void)drawn(
                    [&] {
                        if (!ImGui::IsPopupOpen(id.c_str())) ImGui::OpenPopup(id.c_str());
                        res = look->timePopup(id.c_str(), {10, 10}, {200, 40}, st, t);
                        viewH = ImGui::GetMainViewport()->Size.y;
                    },
                    3);
                ASSERT_TRUE(res.open);
                const auto row = std::ranges::find_if(res.parts, [&](const PickerPart& p) { return p.name == c.name; });
                ASSERT_NE(row, res.parts.end());
                EXPECT_GE(row->rect.y, 0.0f); // scrolled to: unscrolled, the 12:30 row is thousands of pixels down
                EXPECT_LE(row->rect.y + row->rect.height, viewH);
                if (!c.before.empty()) EXPECT_TRUE(hasPart(res.parts, c.before));
                if (!c.after.empty()) EXPECT_TRUE(hasPart(res.parts, c.after));
                EXPECT_FALSE(hasPart(res.parts, "08:06"));
                EXPECT_FALSE(hasPart(res.parts, "17:54"));
                EXPECT_LT(res.parts.size(), 100u);
            }
    }
    EXPECT_TRUE(luaui::errors().empty());
}
