// Calendar: a month to pick a date in, in the layout, as a typed element. DatePicker shows one in a popup.
export module imlui.features.calendar.calendar_element;

import std;

import imgui;
import imlui.calendar;
import imlui.controls;
import imlui.lua.wall_clock;
import imlui.features.calendar.neutral;
import imlui.theme.dpi;
import imlui.types.calendar_convert;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.features.calendar.date_props;
import imlui.features.calendar.picker_locale;

export namespace imlui {

/// A month's days, one of them selected.
///
/// Props:   date = "", min = "", max = "", dateEnabled = unset (a function), locale = unset
/// Raw:     width
/// Signals: onDateChanged(self, date)
/// Two-way: date
class Calendar final : public Element, public DateProps, public PickerLocale {
public:
    static void declare(TypeBuilder<Calendar>& type);

    void render(Frame& frame) override;
    /// Its width (the design's, fixed, or a fill of `maxWidth`), and the header and the rows of days.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

private:
    CalendarState m_state;
};

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// Cells a finger hits: the app's window is as narrow as a phone.
bool largeCells() { return ImGui::GetMainViewport()->WorkSize.x < dp(600); }

} // namespace

void Calendar::declare(TypeBuilder<Calendar>& type) {
    type.doc("A month's days in the layout, to pick a `date` (two-way): what a DatePicker shows in its popup. It shows "
             "the date's month, else today's, and draws no background: put it in a Card for one.\n"
             "Natural size: 336 x 392dp (Material), 196 x 255dp (Fluent; 308 x 399dp in a window narrower than 600dp). "
             "`width` (raw) makes the cells wider or narrower.");
    dateProps(type);
    localeProp(type);
    type.signal<DateValue>("onDateChanged", {"date"})
        .doc("Called when the user picked a day, with the new `date` (after it was written back).");
}

void Calendar::render(Frame& frame) {
    const luaui::WallClock now = luaui::wallClock(luaState());
    frame.requestFrameAfter(now.secondsToCheck());    // today changes at midnight
    const calendar::Locale& locale = resolvedLocale(); // the element's own: dateEnabled may change the app's
    CalendarOptions o = calendarOptions(now, locale);
    o.width = frame.size("width");
    o.large = largeCells();
    const CalendarResult res = calendar::calendarLook().calendar("##calendar", m_state, o);
    for (const PickerPart& part : res.parts)
        frame.recordRect({part.rect.x, part.rect.y}, {part.rect.width, part.rect.height}, part.name);
    if (res.picked && res.picked != m_date.date) {
        m_date.date = res.picked;
        notify("date"); // writes it back and emits onDateChanged(date)
    }
}

std::optional<ImVec2> Calendar::intrinsicSize(const Frame& frame, float maxWidth) {
    CalendarOptions o;
    o.width = frame.widthIn(maxWidth);
    o.large = largeCells();
    return calendar::calendarLook().calendarSize(o);
}

} // namespace imlui
