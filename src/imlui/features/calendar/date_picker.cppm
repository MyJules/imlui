// DatePicker: a text field for a date that opens a calendar, as a typed element.
export module imlui.features.calendar.date_picker;

import std;

import imgui;
import imlui.calendar;
import imlui.controls;
import imlui.lua.wall_clock;
import imlui.features.calendar.neutral;
import imlui.types.calendar_convert;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.features.calendar.date_props;
import imlui.features.calendar.picker_field;

export namespace imlui {

/// A field that shows a date, typed in or picked in the calendar it opens.
///
/// Props:   date = "", min = "", max = "", dateEnabled = unset (a function), label = "", placeholderText = unset,
///          supportingText = "", variant = "filled" ("outlined"), error = false, required = false,
///          labelPosition = "top" ("side"), clearable = false, editable = true, locale = unset
/// Raw:     width
/// Signals: onDateChanged(self, date), onRejected(self, text)
/// Two-way: date
class DatePicker final : public PickerField, public DateProps {
public:
    static void declare(TypeBuilder<DatePicker>& type);

protected:
    [[nodiscard]] std::string valueText() override;
    [[nodiscard]] std::string typeHint() override;
    [[nodiscard]] std::string_view icon() const override;
    bool takeText(std::string_view text) override;
    void clearValue() override;
    Popup renderPopup(Frame& frame, ImVec2 a, ImVec2 b) override;

private:
    void take(std::optional<calendar::Date> date);

    DatePopupState m_popup;
};

} // namespace imlui

module :private;

namespace imlui {

void DatePicker::declare(TypeBuilder<DatePicker>& type) {
    type.doc("A text field for a `date` (two-way) that opens a calendar: Material's docked date picker, whose choice "
             "is taken by OK, or Fluent's, which takes a click. The date can be typed too, in the locale's order with "
             "any separators, or as `YYYY-MM-DD`.\n"
             "Natural size: 280dp wide (`width`, raw); 56dp high in Material; 32dp in Fluent and one row in a "
             "terminal, with a line above for a `label`, plus a line for the supporting text.");
    dateProps(type);
    type.extends<PickerField>();
    type.signal<DateValue>("onDateChanged", {"date"})
        .doc(
            "Called when the user picked, typed or cleared the date, with the new `date` (after it was written back).");
}

std::string DatePicker::valueText() {
    if (!m_date.date) return {};
    const calendar::Locale& locale = resolvedLocale();
    return calendar::formatDate(*m_date.date, locale.dateFormat, locale);
}
std::string DatePicker::typeHint() { return calendar::dateHint(resolvedLocale().dateFormat); }
std::string_view DatePicker::icon() const { return calendar::calendarLook().pickerChrome().dateIcon; }

void DatePicker::take(std::optional<calendar::Date> date) {
    if (m_date.date == date) return;
    m_date.date = date;
    notify("date"); // writes it back and emits onDateChanged(date)
}
void DatePicker::clearValue() { take(std::nullopt); }

bool DatePicker::takeText(std::string_view text) {
    const auto date = calendar::parseDate(text, resolvedLocale(), luaui::wallClock(luaState()).date);
    // The date it has already is no change, whatever is allowed.
    if (!date || (date != m_date.date && !dateAllowed(*date))) return false;
    take(date);
    return true;
}

PickerField::Popup DatePicker::renderPopup(Frame& frame, ImVec2 a, ImVec2 b) {
    if (!ImGui::IsPopupOpen(popupId)) {
        m_popup = {};
        return {};
    }
    const luaui::WallClock now = luaui::wallClock(luaState());
    frame.requestFrameAfter(now.secondsToCheck());    // today changes at midnight
    const calendar::Locale& locale = resolvedLocale(); // the element's own: dateEnabled may change the app's
    CalendarOptions o = calendarOptions(now, locale);
    o.large = large();
    o.clearable = clearable();
    DatePopupResult res = calendar::calendarLook().datePopup(popupId, a, b, m_popup, o);
    if (res.cleared)
        clearValue();
    else if (res.picked)
        take(res.picked);
    const bool chosen = res.cleared || res.picked;
    return {.open = res.open && !chosen, .chosen = chosen, .parts = std::move(res.parts)};
}

} // namespace imlui
