// The definitions of imlui.features.calendar.linked. Compiled into the target that holds the feature's files
// (imlui_feature_calendar in the build tree, imlui_feature_calendar_files_install for an install), not with the
// modules, as a skin's linked.cpp is. Module-only translation unit.
module imlui.features.calendar.linked;

import std;

import imgui;
import imlui.calendar;
import imlui.controls;
import imlui.embedded.imlui_feature_calendar;
import imlui.features.calendar.calendar_element;
import imlui.features.calendar.date_picker;
import imlui.features.calendar.look;
import imlui.features.calendar.neutral;
import imlui.features.calendar.time_picker;
import imlui.features.linked;
import imlui.resources;
import imlui.resources.package;
import imlui.types.registry;

namespace imlui::calendar {

namespace {

/// The kit's day: its selection, with today 11 days before it and nothing before 20 days before it.
constexpr Date kitDay{std::chrono::year{2026}, std::chrono::December, std::chrono::day{18}};

/// The kit's calendar: `on` has the large cells (a phone's) and Clear.
CalendarOptions kitOptions(const FeatureControlArgs& a) {
    static const Locale english;
    CalendarOptions o;
    o.selected = kitDay;
    o.today = addDays(kitDay, -11);
    o.limits.min = addDays(kitDay, -20);
    o.locale = &english;
    o.width = a.width;
    o.large = a.on;
    o.clearable = a.on;
    return o;
}

template <CalendarView view>
void drawKitCalendar(const FeatureControlArgs& a) {
    CalendarState st;
    st.month = monthOf(kitDay);
    st.focus = kitDay;
    st.selected = kitDay;
    st.view = view;
    st.firstYear = 2020;
    calendarLook().calendar("##calendar", st, kitOptions(a));
}

ImVec2 kitCalendarSize(const FeatureControlArgs& a) { return calendarLook().calendarSize(kitOptions(a)); }
Outset kitOutset() { return calendarLook().drawOutset(); }

constexpr std::array<FeatureControl, 3> calendarKitControls{{
    {.name = "view days", .draw = &drawKitCalendar<CalendarView::Days>, .size = &kitCalendarSize, .outset = &kitOutset},
    {.name = "view months",
     .draw = &drawKitCalendar<CalendarView::Months>,
     .size = &kitCalendarSize,
     .outset = &kitOutset},
    {.name = "view years",
     .draw = &drawKitCalendar<CalendarView::Years>,
     .size = &kitCalendarSize,
     .outset = &kitOutset},
}};

} // namespace

void registerTypes(TypeRegistry& types) {
    types.registerType<DatePicker>("DatePicker");
    types.registerType<Calendar>("Calendar");
    types.registerType<TimePicker>("TimePicker");
}

std::span<const FeatureControl> controls() { return calendarKitControls; }

std::vector<ResourcePackage> packages() { return embedded::imlui_feature_calendar::packages(); }

void mount(Resources& resources) { embedded::imlui_feature_calendar::mount(resources); }

} // namespace imlui::calendar
